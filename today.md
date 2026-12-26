# Sessão 26/12/2026 — peso por carreta/cavalo + aderência

## Ficha de estacionada apagada no engate (11:38 — compilada e instalada)

Cenário do usuário: desatrelou T2, reatrelou T2 no cavalo, atrelou o
conjunto T0+T1 atrás — voltou ao conjunto nativo — e no carregamento
as carretas voaram. A ficha de "estacionada" (marca de solta + pose
estacionada + teleporte pendente + pin de 300 frames) sobrevivia ao
re-engate e a restauração de carga executava a ficha velha, teleportando
carreta atrelada pra posição antiga no respawn. Corrigido: o engate
(botão, tecla do plugin e tecla T nativa) mata a ficha INTEIRA, e o
vigia do pin confere a junta a cada frame — atrelou, o pin para.

## Crashes dos obstáculos extras — resolvido de vez (12:05)

Três crashes seguidos, todos 1-90ms após o plugin inserir os dois clones
de obstáculo na lista da pista. O clone era um memcpy de 0x100 bytes,
mas o jogo lê campos até +0x344 perseguindo ponteiros internos — cada
crash num campo diferente (+0x228, +0x2f0, +0x344). Evolução: (1) clone
só nasce quando a carreta PERDEU o obstáculo dela (nunca por cima de
obstáculo vivo); (2) fim do buffer fabricado — o clone agora reutiliza
um elemento MORTO real do mesmo container, ressuscitado e reposicionado
(todos os ponteiros internos válidos). Quando a carreta atrela, o
elemento volta ao estado morto — sem gambiarra na lista.

## Hook de proteção no unlink (13:10 — compilada e instalada)

Crash com o jogo parado: rotina nativa de "tirar da lista" encontrou
nó com flag "estou na lista" ligada mas elos zerados — escreveu em
endereço 0. Novo hook na rotina (exe+0x237A10): elo morto + flag ligada
→ só apaga a flag e o código nativo pula a parte que quebrava. Loga
"unlink: elo morto" quando age.

## Sistema de peso implementado (12:05 — compilada, instalada)

Reclamação do usuário: caminhão vazio (25t) e carregado (74t) dirigem
igual. Investigação ao vivo: a massa EXISTE no jogo — o corpo físico
das carretas carrega ~30t carregadas e cada carreta publica em +0x4B8
o peso que empurra no veículo da frente (tare+carga, sobe ao carregar).
O ETS2 só transforma pouco disso em dificuldade.

- `trailer+0x4B8` = empurrão de massa no veículo da frente — o jogo
  recalcula por evento (não por frame), escrita persistida funciona.
- `chassis+0x18C` (chassis = veículo+0x1F8) = massa efetiva própria:
  cavalo 10410 (tara 7000 + combustível/motorista), carretas
  4400+carga. Mesmo modelo: recompute por evento, escrita persiste.

Implementado o vigia `weight_watch` (fn320, trailer_loadunload.cpp):
lê a base nativa, soma o extra do usuário, reescreve UMA vez por
mudança; se o jogo recalcula (evento de carga), o vigia rebaseia e
reaplica. `[weight]` no ini: `trailer_N` (extra por slot),
`total` (dividido igual entre as carretas), `truck` (extra do cavalo).

UI na aba Carretas, seção "Peso": "Peso da carga" (total dividido
por N), "Peso do cavalo" (extra na massa do caminhão), e por coluna
"Peso" (extra só daquela carreta). O extra entra nos DOIS canais da
carreta: +0x4B8 (empurra mais no da frente) e +0x18C (ela pesa mais).

## Aderência proporcional ao peso (14:22 — compilada e instalada)

Tabela do usuário: multiplicador de grip = 1 + toneladas/10
(0t=x1, 10t=x2, 20t=x3 ... 70t=x8). Automático por veículo — esvaziou
volta a ~x1, carregado escala sozinho. O peso que conta pro grip de
cada veículo = massa própria + massa de TUDO que está atrás na
corrente (a última carreta pressiona o dolly, o dolly+traseira
pressionam a T0, o conjunto inteiro pressiona o cavalo) — é a carga
real que os pneus sustentam. Implementado em weight_watch como
fator `1 + tail_mass[i]/10000` multiplicando o grip_native e o
grip_step manual (que continua valendo por cima).

## Dolly sem peso de carga (14:15 — compilada e instalada)

Regra nova do usuário: o dolly não é carreta de carga — a carga divide
só entre as carretas de verdade. Detecção do dolly: posição do meio da
corrente (i>0 e i<count-1) E `chassis_data+0x628 == 2` (gancho traseiro
tipo slave/dolly — mesmo marcador que o acoplamento já usa em
trailer_coupling.cpp:446). Dolly fica 100% nativo (massa e empuxo).
Ex: 47.250kg com carreta+dolly+carreta → 23.625kg em cada carreta.

PENDENTE de verificação ao vivo: confirmar que o dolly real lê +0x628==2
(se não ler, o campo não distingue e o fallback é posição do meio).

## Dolly sem peso de carga (14:06 — compilada e instalada)

Regra nova do usuário: o dolly não é carreta de carga. Posições do
meio da corrente (i>0 e i<count-1) ficam com peso nativo — sem parte
da carga, sem empuxo extra. A parte de cada dolly transfere para a
ÚLTIMA carreta (ela pesa e empurra tare + share×(1+dollies)). T0 e
demais não-middles seguem com share normal. Texto da UI: "N kg na
última, dolly nativo" quando count>2.

Obs da investigação: is_trailer_obj (vtbl[99]==0x140789C20) FALHA nas
carretas atuais do conjunto — vf99 real = 0x7755d0 (classe de carreta
diferente). Anchor + hold pulam trailers por causa disso — só o
cavalo é ancorado de fato; trailers congelam por estarem jointados.
Provável causa residual do dolly escorregar. Pendente: aceitar a
classe 0x7755d0 no check.

## Âncora de velocidade no freio de mão (13:44 — compilada e instalada)

Sintoma persistente: mesmo com o empuxo corrigido, T1/T2 deslizavam de
lado com o freio de mão puxado (rodas travadas perdem atrito lateral).
Diagnóstico do usuário confirmado: a física de pneu do jogo não segura
veículo pesado parado — forçar mais freio/aderência só piora.

Solução: `parking_hold_update` agora também ANCORA — com o freio de mão
puxado e o cavalo abaixo de ~0.5 m/s, zera a velocidade linear
(inner+0xD0, vec4) do cavalo e de cada carreta do comboio por frame.
O conjunto não pode ganhar movimento, em qualquer direção. Soltou o
freio de mão, para de escrever no mesmo instante.

13:49 — a âncora só zerava velocidade LINEAR; o dolly girava no engate
(velocidade angular inner+0xE0..0xE8 viva: T1 com 0.44 rad/s de guinada)
e arrastava a última carreta de lado. Layout do corpo confirmado ao vivo:
+0xA0 pos vec4, +0xB0 rotação quat (norma 1), +0xD0 vel linear vec4,
+0xE0 vel angular vec3 (+0xEC = FLT_MAX, não tocar). Âncora agora zera
os dois: linear (4 floats em +0xD0) e angular (3 floats em +0xE0).

13:55 — zerar velocidade não bastava: o solver REGERA a velocidade
angular a cada tick de física (dolly pende no engate como pêndulo).
A âncora virou ÂNCORA DE POSE: no engate, captura posição (+0xA0)
e rotação (+0xB0) de cada corpo; a cada frame restaura a pose e zera
vel linear+angular. Se a pose divergir >1.5m (teleporte), recaptura.
Diag paralelo: carga por roda (wheelset+0x260, Newtons) reflete só a
massa NATIVA (~5.6t/carreta) — os pneus não sentem o peso extra; e o
jogo recalcula o array por tick (escrita revertida <1s). Fonte real
da carga fica na suspensão — investigação futura se quiser física
natural sem âncora.

## Força fantasma no engate corrigida (13:37 — compilada e instalada)

Sintoma: o conjunto era puxado para trás com o freio de mão puxado —
no plano, subindo ou descendo, independente da direção. Não era
gravidade: era força artificial constante.

Causa raiz cravada no exe: `trailer+0x4B8` é multiplicado por 9.81
(constante lida em exe+0x202647d) e vira FORÇA real no engate
(leitores em exe+0x54e87f e exe+0x5e3b7b). A carreta empurrava
carga nativa + parte dividida — T0 empurrava 27t pesando 21.6t →
~54 kN de empuxo fantasma arrastando o conjunto.

Correção: o empuxo agora é o peso real da carreta — `tara + parte`
(o mesmo alvo da massa em chassis+0x18C). Carreta pesa X e empurra X,
zero força fantasma. Sem tara conhecida ainda, mantém o nativo.

## Freio de mão proporcional à massa (13:30 — compilada e instalada)

Sintoma: o conjunto escorregava para trás com o freio de mão puxado —
até em lugar plano, com a carga original ou multiplicada.

Diagnóstico ao vivo: freio aplicado normal (+0x760=1.0 em tudo) mas o
conjunto de ~75t excedia o limite de atrito. Além disso o empuxo
(+0x4B8) das carretas somava a carga nativa + a parte dividida —
T0 empurrava 27t pesando 21.6t, força fantasma na junta.

Implementado (ordem do usuário): `parking_hold_update()` — enquanto o
freio de mão está puxado (canal `parking_brake` da telemetria), cada
veículo recebe fator `1 + massa/20000` (cap 8) no canal de freio.
Cavalo recebe fator proporcional à massa dele + soma do empuxo das
carretas. Força de parada cresce com a carga → conjunto fica parado.

## Hover das barras removido (13:19 — compilada e instalada)

Pedido: o realce de hover nas barras/seletores atrapalhava a
visualização (quase da cor da barra). Fix: FrameBgHovered,
FrameBgActive, SliderGrab e SliderGrabActive fixados iguais às cores
normais no bloco de estilo da janela — sliders, combos e campos não
mudam mais de cor ao passar o mouse, em todas as abas. PopStyleColor
16 -> 20.

## Peso do cavalo automático pela tabela (13:13 — compilada e instalada)

O usuário corrigiu de novo: o peso do cavalo é AUTOMÁTICO e fixo —
2 eixos = 7t, 3 eixos = 9.5t, 4 eixos = 11t, sem opção.

Causa real do "0 kg": a contagem de eixos usava chassis_data+0x5D0,
que só existe nas carretas — no cavalo lê sempre 0. Fonte correta
verificada ao vivo: eixos = rodas do wheelset (veículo+0x150 -> +0x178)
dividido por 2. Cavalo = 6 rodas = 3 eixos; as 3 carretas = 4 rodas =
2 eixos cada (bate com lc+0x08=2 e cd+0x5D0=2).

A aba Opções -> Cavalo mostra o resultado: "Peso do cavalo: X kg
(N eixos)" com a massa viva do chassi lida todo frame
(`truck_weight_axles` novo em trailer_shared.hpp).

## Peso do cavalo manual + slider por carreta removido (13:08 — compilada e instalada)

Pedido do usuário:

- Slider "Peso" individual removido de cada carreta — a divisão da
  carga é sempre automática (`weight_manual_kg` removido das settings).
- "Peso do cavalo" saiu da aba Carretas e virou um seletor na aba
  Opções, seção Cavalo: `original / 7.000 (2e) / 9.500 (3e) / 11.000
  (4e)` (`[weight] truck_sel` 0-3). Ao lado mostra o peso vivo lido do
  chassi.
- O bug do "0 kg" foi contornado de vez: antes o valor dependia de
  contar os eixos do cavalo (a leitura falhava e nada era escrito);
  agora o alvo vem direto do seletor. `truck_weight_written` mostra a
  massa viva do chassi todo frame, não só quando o plugin escreve.

## Fonte da carga corrigida: evento "job" da telemetria (12:49 — compilada e instalada)

Bug reportado: "Peso da carga: vazio" com carreta carregada. A leitura
por `trailer+0x148 -> +0x164` falhava — ao vivo, +0x148 aponta para um
objeto compartilhado (0x257806d8090, o mesmo nas 3 carretas), não para
o `trailer_u`. O peso que o jogo mostra no Esc/F3 vem da configuração
do frete.

Fonte nova: evento `SCS_TELEMETRY_EVENT_configuration`, config id
"job" -> atributo `cargo.mass` (float, kg) + `cargo.loaded` (bool).
`weight_telemetry_config` publica em `job_cargo_kg` (atômico);
`weight_watch` usa esse total em vez da varredura de unidades.
Registrado em `weight_register_events()` no init do módulo.

## Multiplicador de carga (12:43 — compilada e instalada)

Pedido do usuário: multiplicar o peso da carga lido do jogo para rodar
mais pesado de propósito. Novo seletor na seção Peso da aba Carretas:
x1/x2/x3/x4 (`[weight] mult` 0-3). O texto mostra o valor já
multiplicado — ex: 17t lidas do jogo ×3 = 51t, divididas pelas
carretas. O valor manual por carreta continua prevalecendo por cima.

## Peso refeito conforme a ordem do usuário (12:42 — compilada e instalada)

O usuário corrigiu a especificação — a versão anterior (3 sliders) não
era o pedido:

- **Peso da carga**: 100% automático — lido do jogo (`trailer_u+0x164`
  por carreta, soma = total), dividido pelo número de carretas. Na tela
  aparece só texto ("Peso da carga: X kg — Y kg em cada carreta"), sem
  barra para mexer.
- **Peso do cavalo**: automático pela tabela do usuário — conta os
  eixos do caminhão (chassis_data+0x5D0) e escreve a massa efetiva
  (chassis+0x18C): 2 eixos = 7000 kg, 3 eixos = 9500 kg, 4 eixos =
  11000 kg. Valor absoluto, não extra.
- **Por carreta**: cada coluna mostra o peso dividido dela; se o
  usuário arrasta para outro valor, o manual prevalece (`[weight]
  trailer_N`; 0 = volta ao automático).
- **Aderência**: seletor fixo em vez de porcentagem — 1.00x, 1.25x,
  1.50x, 1.75x, 2.00x sobre o multiplicador nativo do wheelset
  (`[grip] step` 0-4).

O slider antigo de "Peso da carga" e o de "Peso do cavalo" saíram da
tela — os dois são automáticos agora.

## Aderência + carga automática (12:24 — compilada e instalada)

**Aderência:** com o peso extra, carreta estacionada em ladeira com
freio de mão escorregava — o torque máximo de frenagem por roda é
limitado pelo multiplicador do wheelset (`veículo+0x150` → `+0x2A8`,
nativo 1.0), que entra na fórmula do solver de freio
(0x1408EAC24 → 0x1408EAED4). Slider "Aderência" na seção Peso
(`[grip] boost`, 0-200%): o vigia multiplica `+0x2A8` nas carretas e
no cavalo — mais força segurando a roda na subida. Se ainda deslizar,
o próximo candidato é o atrito do pneu em si (`+0x2C4`).

**Carga automática (pedido do usuário):** o vigia lê a massa de carga
de cada carreta pela unidade de jogo — `carreta+0x148` (core_vehicle_u)
→ `+0x164` (cargo_mass, trailer_u.hpp). Quando o total muda (carregou/
descarregou), o plugin escreve sozinho o "Peso da carga" = soma das
cargas, que divide igual entre as carretas. Exemplo do usuário: 15t
em 3 carretas = 5t cada. Os extras manuais por carreta NÃO são
tocados — o usuário soma por cima se quiser. Total manual também
sobrevive: só atualiza quando a carga real muda.

## ABA DEBUG implementada (10:14 — compilada e instalada)

Pedido do usuário: uma aba escondida de debug, depois da aba Logs, para
ver EM TEMPO REAL o que está marcado engatado no cavalo e quais carretas
estão conectadas — a ferramenta para acompanhar o desatrelamento ao vivo.

`trailer_manipulation.cpp/hpp` (fn317 `render_debug_tab`, a 7ª aba
"Debug"): leitura pura, nada escreve:
- o cavalo: a seta (truck+0x1580) com o slot que ela aponta, o estado de
  acoplamento e a cabeça da corrente (+0xC8) com o slot;
- por slot canon (c0, c1, c2...): o objeto, a junta, o pai (com o slot),
  o escravo (com o slot), as marcas det/pdet, o byte de estacionada e o
  nó físico guardado (phys_node_of);
- por nó físico: os elos cima (+0x60), baixo (+0x68), registrado
  (+0x210) e o host (+0xF0) — o sistema onde os ciclos se formam;
- rodapé: os cortes do monitor aparecem no log.
- Pendente: o usuário acompanha um desatrelamento ao vivo na aba e
  reporta o que vê (o estado no momento do crash).

## MONITOR de corrente implementado (09:30 — compilada e instalada)

A prova que faltava veio dos logs de ontem (a sessão 19:42–19:46): **cada
engate no cavalo cria um CICLO na corrente** — o joint_walk detectou e
cortou 4 ciclos (2 por engate: 19:45:23 e 19:45:55). O mecanismo do
crash (provado ontem pelo desassemblamento): a caminhada nativa de
desconexão segue o elo de escravo para memória reciclada e crasha; as
caminhadas do jogo não têm guarda. O combustível de tudo: laços e elos
mortos deixados pelos engates.

Monitor implementado (`trailer_loadunload.cpp` fn316 `chain_monitor`,
por tick no coupling_parked_update, com o cadeado de claim):
- caminha a corrente de escravo de cada carreta rastreada com conjunto
  de visitados e checagem de classe (is_trailer_obj);
- auto-elo, laço (visitado de novo), elo para fora de classe/memória
  reciclada ou profundidade estourada → **corte único registrado**:
  escravo nulo + clear_claim_edge (o mesmo corte do laço do gancho);
- pula enquanto há operação de engate/desengate em andamento e durante
  load (o early-return do pai);
- uma escrita por detecção — sem guerra de escrita (a lei do projeto).
Com as correntes sempre sem laço e só com elos vivos, as caminhadas do
jogo (a de desconexão e o resolvedor de raiz) ficam sem combustível —
atrelar/desatrelar infinitos sem crash.
- Pendente: teste do usuário (o ciclo que crashava: desatrelar tudo →
  atrelar no cavalo → atrelar por cima → repetir).

# Sessão 22/12/2026 — bloqueio de teleporte do load game (investigação)

## MONITOR do slot do cavalo (19:11 — compilada e instalada)

O crash do usuário (19:00, o engate da T1 no cavalo) provado no log: a
T2 estava ENGATADA no cavalo (18:59:42, `towed=0x206d88a3608`), o usuário
atrelou a T1 por cima SEM limpeza do slot — o fluxo de engate do jogo
despachou uma desconexão no conteúdo velho, o impl nativo de desconexão
(`exe+0x77567C`) caminhou em objeto reciclado (registradores = dados de
string) e crashou lendo 0x1. A MESMA assinatura crashou duas vezes
(dump do plugin). Hipótese do usuário CONFIRMADA: o mecanismo não limpa
quem está conectado atrás do cavalo.

Monitor implementado (`trailer_loadunload.cpp` fn316
`truck_slot_monitor`, por tick no coupling_parked_update):
- a seta (truck+0x1580) só pode apontar para carreta com JUNTA VIVA;
- solta, destruída ou lixo → limpa: `set_towed(truck,true,null)` +
  seta nula + estado de acoplamento 0 (a seta pronta para o próximo
  engate);
- seta vazia com estado 5 → o estado volta a 0;
- pula enquanto há operação de engate/desengate em andamento.
- Pendente: teste do usuário (o ciclo desatrelar tudo → reatrelar — o
  crash do engate por cima do slot ocupado).

## G3 ATRASADO — o comando depois de tudo assentado (18:28)

O usuário validou o port: "o teleport manteve as carretas na posição
correta" ✓. Falta o cabo: o G3 passava JUNTO com a entrega — as carretas
tinham acabado de ser teleportadas e o jogo re-pareou as mangueiras por
proximidade (T0→T1 desenhada). O comando na mão do usuário, vindo
DEPOIS com tudo assentado, desfaz.

Correção (compilada e instalada 18:28): o G3 fica ATRASADO — armado na
entrega (`cables_cmd_due_ms = now + 6s`, nos dois caminhos: a foto e o
laço antigo) e passado pelo laço por frame quando o prazo vence (fora de
load). No log: "cabo: g_trailer_cables_mode 3 passado apos a entrega" —
agora ~6s depois da entrega, com tudo assentado.
- Pendente: teste do usuário (o cenário do par unido → as poses certas →
  o G3 6s depois → os cabos entre T0→T1 desfeitos).

## PORT do sistema do USA: restauração por aresta com bloco unido (18:19)

O teste do usuário (18:14) provou o bug: T0 engatada no cavalo, T1
DESATRELADA de T0, T2 engatada na T1 (o par unido solto) — a restauração
processou SÓ o slot 1 (a cabeça do bloco) e o slot 2 nunca foi
restaurado ("Restoring detached trailer 2" não apareceu) — as poses
trocaram e tudo se chocou na remontagem. O MESMO problema que o usuário
teve no USA Trailer Control, corrigido lá com a restauração por aresta
(validada em 8 testes).

Port aplicado (compilada e instalada 18:19) — do
`USA_trailer_controls/src/windows/trailer_unload.cpp`:
- `cargo_slot_snap_t` + `cargo_slot_snapshot[]` (trailer_shared.hpp): a
  fotografia por slot — pose, junção, pai (cavalo ou slot canon) e marcas.
- `snapshot_cargo_graph()` (fn do loadunload): fotografa a formação no
  BLOQUEIO do teleporte (o mesmo momento do USA); guarda durante a
  janela de carga (não re-fotografa).
- `restore_cargo_detached()`: classifica cabeças/membros pela cadeia de
  pais da fotografia, DESFAZ as juntas do bloco de trás pra frente,
  TELEPORTA CADA MEMBRO pela própria pose salva (sem depender do elo com
  a da frente — ordem do usuário), RELIGA os membros nos pais salvos em
  passadas (com guarda idempotente para o re-tento), confere o relink e
  restaura as marcas de cada slot conforme a fotografia.
- `restore_parked` (fn116): quando a fotografia existe, ela manda; no
  sucesso consome a foto, passa o G3 e sai; na falha a foto fica para o
  re-tento (a chegada de cada objeto re-dispara). O laço antigo fica
  para o caso sem fotografia.
- O gatilho da foto: no bloqueio do teleporte (`trailer_loadstate.cpp`,
  o ramo any_detached — o mesmo lugar do USA).
- Pendente: teste do usuário (o cenário exato: T0 no cavalo, T1+T2
  unidas soltas → descarregar → cada uma na própria pose, religadas).

## Carry vazando no load game — corrigido (18:12 — compilada e instalada)

Prova no log (18:09): no LOAD GAME o carry rodou ("carrying detached
slot 1/2" às 18:09:11.864) e a restauração separou as carretas por cima
do save ("Restoring detached trailer 1" às 18:09:11.957). O janelão de
2 minutos do carry não distinguia load game de descarregamento lento.

Discriminador provado pelos logs: o load game tem dip LONGO fora do
mundo (o menu + a tela de carga, sempre > 8s); o descarregamento tem
dips CURTOS (1,5–2s — a regeneração lenta acontece com o mundo de pé, o
usuário dirigindo, enquanto as carretas voltam pelo streaming).

Correção (`trailer_loadgame.cpp` fn147): o detector mede a duração do
dip (`world_left_ms`); no fim de um dip ≥ 8s (load de verdade, passou
pelo menu) o carry é FECHADO (`carry_arm_tick = 0`) antes do reset — as
marcas salvas não atravessam um load game. Dips curtos (o
descarregamento e as fases dele) mantêm a janela armada. A ida e volta
ao menu sem load (menu_round_trip) continua não mexendo em nada.
- Pendente: teste do usuário (load game → as carretas vêm como o save
  diz; descarregamento lento → as separadas continuam voltando).

## Comando das mangueiras: G3 fixo (17:55 — compilada e instalada)

O modo pela contagem (1/2) FALHOU no teste (log 17:51): o comando deixou
o ajuste do jogo em 1 — e o ajuste é PERSISTENTE: quando o usuário
atrelou T1 e T2, o trabalho de cabos rodou com mode=1 (o log mostra
"apply_cables ... mode=1" duas vezes) → T0→T1 e T1→T2 sem cabo; o
usuário resolveu na mão.

Ordem do usuário: voltar pro **G3 fixo** — `g_trailer_cables_mode 3`
sempre (o transcritor de voz tinha gerado o "Q3"/a contagem; é G3).
Em `restore_parked` (fn116), no fim (após a entrega): o comando G3 pelo
console do jogo. Com o ajuste em 3, os atrelamentos posteriores constroem
os cabos certos (o modo nativo).
No log: "cabo: g_trailer_cables_mode 3 passado apos a entrega".
- Pendente: teste do usuário (descarregamento → separadas → G3 →
  reatrelar T1/T2 → cabos entre T0→T1 e T1→T2 corretos).

## Comando das mangueiras: modo pela contagem (17:48 — REVERTIDO)

Tentativa com o modo pela contagem de engatadas (1/2/nada) — falhou no
teste (o ajuste persistente ficou em 1 e quebrou os atrelamentos
posteriores). Revertida pela ordem do usuário; substituída pelo G3 fixo.

## Comando das mangueiras POR ÚLTIMO (17:41 — compilada e instalada)

O teste do comando fixo modo 3 FALHOU (log 17:44): o comando refaz os
cabos do jogo INTEIRO e o jogo re-pareia as mangueiras POR PROXIMIDADE —
desenhou mangueiras nas carretas SOLTAS (paradas perto do cavalo nas
poses salvas), por cima do esconder do plugin (set_lines 0,1 rodou
antes). O comando na mão do usuário funcionou antes porque naquele teste
as carretas estavam UNIDAS (não havia solta perto).

Regra do usuário (implementada): o modo do comando = quantas carretas
estão ENGATADAS na corrente, medido na entrega:
- 1 engatada (T0 somente) → `g_trailer_cables_mode 1`;
- 2 engatadas (T1 mais T2) → `g_trailer_cables_mode 2`;
- todas engatadas → NADA (o jogo originalmente já constrói tudo);
- 0 engatadas → nada.
Em `restore_parked` (fn116), no fim (após a entrega — o flag `entregue`
liga no "OK: teleporte slot"): conta engatadas/total no canon e passa o
comando do modo certo. Nenhuma lógica existente alterada.
No log: "cabo: g_trailer_cables_mode N passado apos a entrega
(engatadas=N total=M)".
- Pendente: teste do usuário.

## Comando das mangueiras POR ÚLTIMO (17:41 — compilada e instalada)

Ordem do usuário: o comando `g_trailer_cables_mode 3` deve ser passado
DEPOIS do que já acontece — após as carretas serem colocadas nas
posições corretas, as conexões conferidas e a entrega feita. Feito em
`restore_parked` (fn116): um flag `entregue` ligado no "OK: teleporte
slot" (a entrega) e, no FIM da função, o comando é passado pelo console
do jogo. Nenhuma lógica existente alterada; nada roda antes da entrega.
No log: "cabo: g_trailer_cables_mode 3 passado apos a entrega".
- Pendente: teste do usuário.

## Descarregamento validado; correção das mangueiras REVERTIDA

- O usuário validou: o descarregamento com separadas FUNCIONOU (as
  carretas voltaram separadas como deixadas; reengate de T1/T2 ok).
- A correção do visual das mangueiras (reescrever
  `g_trailer_cables_mode 3` no respawn) foi APLICADA e REVERTIDA: piorou
  — os cabos ligaram em todas as carretas soltas. O código está sem ela.
- Bug visual das mangueiras entre cavalo e T0 após o respawn: EM ABERTO
  (o usuário corrige na mão com `g_trailer_cables_mode 3`).

## CORREÇÃO 2 do descarregamento (17:21 — compilada e instalada)

O teste com a correção 1 falhou de novo (log 17:12–17:13): o carry armou
as marcas DUAS vezes (17:13:07.038 e 17:13:09.156 — o descarregamento
recarrega o mundo em DUAS fases, dois resets com 2,1s) e mesmo assim a
restauração não rodou; as carretas novas voltaram TODAS ENGATADAS
(jnt=3 às 17:13:09.018). Dois limpadores matavam as marcas carregadas:

1. O laço limpador dos slots acima de `trailer_count`
   (trailer_loadunload.cpp): logo após cada reset o contador vale 0 →
   o laço apagava TODAS as marcas, incluindo as carregadas, no tick
   seguinte ao reset.
2. A manutenção do comboio (trailer_manipulation.cpp ~2323): com a
   carreta regluda no cavalo (`live_to_truck`) e `carry_hold` falso,
   limpava a marca de desatrelada.

Correção 2 (a janela do carry protegendo o estado salvo):
- `trailer_shared.hpp`: `carry_window_active()` — a janela de 2 minutos
  num lugar só.
- `trailer_loadunload.cpp` (o laço limpador): durante a janela, os slots
  com marca carregada (`detached_idx && parked_xform_valid`) não são
  limpos — são o estado salvo do descarregamento.
- `trailer_manipulation.cpp` (a manutenção): não desmarca durante a
  janela (a restauração é quem consome a marca).
- `trailer_garage.cpp` + o reset (fn074): usam o helper.
- Com as marcas vivas, a máquina de re-reatrelamento que JÁ EXISTE
  (`rejoined_frames` — 30 frames com a marca ativa e o objeto engatado →
  restore_parked) é quem executa a devolução; o gatilho da recarga do
  vazio (correção 1) continua como caminho extra.
- Pendente: teste do usuário (descarregamento com separadas → separadas).

## CORREÇÃO do descarregamento unindo as cargas (15:59 — compilada e instalada)

Prova no log (15:29–15:35, teste do usuário): o CARREGAMENTO restaurou
(separadas ✓ — a janela escura curta, a detecção pegou); o
DESCARREGAMENTO não restaurou (unidas ✗ — a janela escura LONGA: dois
resets com 1,5s, o canon vazio por vários ticks; o jogo recriou as
carretas TODAS ENGATADAS às 15:35:24.964 e o gatilho cegou — ele só
dispara quando o canon do tick ANTERIOR está preenchido). O SALVAR
funcionou nos dois (o carry rodou nos dois); falhou só o APLICAR.

Correção (3 peças, autorizada pelo usuário — o monitor armado até 2min):
1. `trailer_manipulation.cpp` (reset fn074): a janela do carry 15s →
   **120s** — as coordenadas ficam prontas mesmo com o respawn lento.
2. `trailer_garage.cpp` (fn166): pausada enquanto a janela do carry está
   ativa — era ela que derrubava as marcas 1,5s após o respawn
   ("garage: dead canon slot marks dropped" às 15:35:24.066).
3. `trailer_loadunload.cpp` (fn118): o gatilho agora também dispara na
   RECARGA DO VAZIO — objeto novo de slot destacado carregado chega no
   canon com o tick anterior vazio → restore_parked (o laço salta o que
   já está solto; cada slot é processado quando o objeto dele chega).
- Pendente: teste do usuário (descarregamento com separadas → as cargas
  devem voltar separadas; no log: "Restoring detached trailer" +
  "OK: teleporte slot" DEPOIS da recriação).

## CHECKUP do usuário (22/12, tarde) — estado das funções

**Funcionando (confirmado pelo usuário):**
- Erguer os eixos — por carreta separadamente.
- Botões de desatrelar.
- Salvar a suspensão (tela de carretas).
- Tela de teclas — tudo. Direcionais — tudo. Opções.
- Teleportes (bloqueio de teleporte) — com o código aprovado restaurado.
- Compressor de ar original.
- Eixos no chão + carreta vazia = todas as rodas travam.

**Incerto / a validar:**
- "Carreta freia mais": no 0 com carreta vazia sem diferença (esperado);
  no 200 "parece que funciona" — falta teste direto comparando 0 vs 200.
- Compressor com boost: funciona "vez ou outra" (intermitente) — rever.
- Vazamento de ar: deve funcionar, sem teste dedicado.
- Eixo no alto: só segura depois de um tempo travando os eixos
  (observação do usuário — comportamento a conferir).
- Carga/descarga com carretas separadas: o usuário ainda não sabe se
  funciona — validar.
- Desatrelamento/reatrelamento: os botões funcionam; falta validar o
  ciclo completo SEM gerar erros (o item pendente apontado).

**Foco acordado:** terminar o que falta hoje — validar o ciclo de
desatrelar/reatrelar sem erros e a carga/descarga com separadas.

## PROVADO NO LOG (11:05–11:06, variante "viagem rápida para a oficina mais perto")

- O jogo usou o caminho destruir+reconstruir (dtor c2/c1/c0 às
  11:06:00.875, objetos novos 11:06:01.624, mundo final jnt=3 às
  11:06:20) — e o SLOT NÃO ARMOU: nesta variante o estado do jogo cai
  ANTES das carretas morrerem (o "trailer state reset" às 11:06:01.012,
  137ms após o destruidor, é o fim de um dip breve que começou antes).
  A condição "estado em 2" da armação recusou.
- Nenhum "actor teleport request" nesta sessão — o caminho do teleporte
  (bloqueado com sucesso no teste anterior) não foi usado nesta.
- Conclusão: a relocação tem VÁRIAS variantes (teleporte; destruir+
  reconstruir com estado em 2; destruir+reconstruir com estado caindo
  antes). O sinal único e estável é o DESTRUIDOR das carretas
  rastreadas — a armação não pode depender do estado.

**Correção 4 (compilada 11:06; INSTALAÇÃO PENDENTE — o jogo estava
aberto, DLL travada):**
- `relocation_arm` sem a condição de estado (arma em qualquer destruição
  de carreta rastreada; a proteção contra load real continua na
  devolução: cavalo trocado/identidade divergente libera o slot).
- Instrumentação de eventos nos pontos de decisão: "mundo saiu:
  estado=N" (dip start), "mundo voltou: estado=N cavalo_trocado=b" (fim
  de carga) e "relocacao: aguardando (motivo)" na mudança de motivo da
  devolução. O próximo teste mostra os valores de estado e o motivo
  exato de qualquer liberação.

## PROVADO NO LOG (10:59–11:00, teste com a correção do slot instalada)

- O BLOQUEIO FUNCIONOU: `11:00:09.939 — actor teleport request: 726.8m,
  27.5deg turn, a3=0 a4=0 -> BLOCKED`. O jogo tentou levar o rig 726,8m
  (a oficina da cidade escolhida) e o plugin segurou.
- O jogo deu a volta: `11:00:10.008` 3 dtor c-1 (objetos não rastreados),
  `11:00:10–16` sim parado ~6,5s (sd=388, recarga de mundo) e o rig
  REPOSICIONADO por outro caminho — sem chamada de teleporte e sem
  destruir as carretas (c0/c1/c2 com os MESMOS ponteiros às 11:00:09 e
  11:00:32). O usuário continuou sendo levado — "não vi diferença".
- A relocação do 1.62.4.2s tem DOIS caminhos: (1) o teleporte do ator
  (bloqueado com sucesso) e (2) a recarga de mundo que reposiciona o rig
  diretamente. O slot da correção anterior (destruidor) não armou neste
  teste porque as carretas NÃO foram destruídas neste caminho.

**Correção 3 APLICADA (compilada e instalada 11:03) — vigia pós-bloqueio:**
- `trailer_loadstate.cpp`: `tp_block_arm` + `tp_block_watchdog_update`
  (fn314). Todo bloqueio pelo raio dos 3000m arma o vigia com a pose do
  cavalo no instante do bloqueio. Por 15s, se o rig aparecer a mais de
  30m do lugar (o jogo mudou por outro caminho), o plugin devolve UMA
  vez (rig_force_restore → a máquina do loadunload repõe) e para. Se o
  jogo insistir, registra o conflito no log e não briga (regra
  pin_retry). Jogo quieto = vigia desarma sozinho (guincho/câmera zero
  não mudam nada).
- Chamada por tick no `coupling_parked_update` (antes do
  workshop_respawn_update).
- Pendente: teste do usuário. No log: "bloqueio: o jogo mudou o rig por
  outro caminho (Nm) - devolvendo ao lugar do bloqueio".

## Correção 2 (slot de relocação — instalada 10:56; suplantada pela 3)

### PROVADO NO LOG (10:33–10:35, a reprodução do usuário)

O log desta vez pegou o evento. Sequência registrada:

- `10:35:01.531` — "trailer state reset": o load do save (fim de carga,
  mundo no lugar salvo).
- `10:35:03–18` — no mundo, 3 carretas engatadas (jnt=3), cabos
  reconstruídos, tudo normal.
- `10:35:25.104–105` — **destruidor das 3 carretas** (dtor c2, c1, c0 +
  2 objetos desconhecidos): o jogo DESTRUIU os objetos.
- `10:35:25.196` — "trailer state reset" (91ms depois).
- `10:35:25.791` — cadeia com ponteiros NOVOS (0x2d2ee20c338...): os
  objetos já foram recriados.
- `10:35:31.546` — segundo "trailer state reset".
- `10:35:32–36` — streaming de setores (sec rebuild dirty).
- `10:35:38` — jnt=3 no lugar novo (a oficina da cidade escolhida).
- **NENHUMA linha "actor teleport request" na sessão inteira.**

**Conclusão (provada, não deduzida):** a relocação do 1.62.4.2s NÃO
chama o teleporte do ator — ela DESTRÓI as carretas e reconstrói o mundo
na oficina. O bloqueio (`hk_actor_teleport`) nunca dispara porque não
existe chamada de teleporte para bloquear.

**Por que o plugin não traz o jogador de volta:** a maquinaria existe
(`workshop_respawn_update`: canon mudou + cavalo mudou de lugar →
`rig_force_restore` → `restore_parked` repõe o conjunto na pose anterior).
Ela é neutralizada por dois guardas que tratam a relocação como "load":

1. `workshop_respawn_discard()` (chamada pelo fim de carga em
   `load_game_update`, via dip de estado OU troca do cavalo) apaga as
   poses guardadas (`hold_had_poses = false`) — o ramo de restauração
   exige `hold_had_poses`.
2. O porta `in_session` exige `now - state_bad_ms > 5000` — qualquer dip
   de estado (a relocação dá um dip curto) bloqueia a restauração por 5s,
   e a mudança de canon acontece ~0,6s depois do dip.

**Correção APLICADA (autorizada pelo usuário, compilada e instalada 10:56 — 2ª tentativa):**

A 1ª tentativa (10:41, critério por tempo do dip) NÃO disparou — o log
da sessão 10:41–10:42 provou: o dip da relocação dura ~7,5s (é recarga
de mundo com tela de carregamento), mais que os 3s do critério; e o
"trailer state reset" das 10:42:22.038 foi o AV da fn213
(hk_wheel_brake em carreta morta) engolido pelo __except do update, não
o fim de carga. Prova nova no log: **as carretas morrem com o estado do
jogo AINDA em 2** (nenhum fim de carga entre o destruidor 10:42:21.944 e
os objetos novos 10:42:22.624) — na ida ao menu o estado cai ANTES da
destruição. E o cavalo NÃO troca de ponteiro na relocação (nenhum reset
por troca de cavalo no rebuild).

Abordagem 2 — slot de relocação pelo sinal provado (o destruidor):
- `trailer_oficina.cpp`: `reloc_slot` novo. `relocation_arm()` (fn311) —
  chamada pelo destruidor (fn195) na primeira carreta rastreada que
  morre COM O ESTADO EM 2 (na relocação as carretas morrem antes do
  estado cair; no menu o estado cai antes — não arma em load real).
  Guarda as poses correntes (hold_*, as do lugar antigo) + ponteiro,
  assinatura {+0xA0,+0x150} e pose do cavalo. `relocation_restore_update()`
  (fn312) — por tick (do coupling_parked_update): espera o mundo novo
  estabilizar (canon refeito, canon_age ≥ 90, cada carreta no estado
  junta/solta que tinha), confere que é relocação (mesmo cavalo: ponteiro
  e assinatura iguais; load real troca o cavalo → libera o slot) e que o
  jogo o levou longe (≥ 30m; perto = respawn de carga/oficina → libera).
  Devolve: marca as soltas (detached_idx/parked_xform/carry) e arma o
  replay do rig (rig_force_restore) — a máquina existente do
  loadunload executa. Timeout 60s libera o slot.
- As duas peças da 1ª tentativa REVERTIDAS (loadgame fn147 e o porta da
  oficina fn145 voltaram ao original) — o slot não depende delas.
- Pendente: teste do usuário (load game com a mensagem → escolher a
  cidade → o conjunto deve voltar ao lugar antigo). No log: "relocacao:
  poses do lugar antigo guardadas" no destruidor e "relocacao: conjunto
  devolvido ao lugar antigo (o jogo o levou Nm)" na devolução.

## A ordem (teleporte do load game)

O load game com mudança no jogo (mapa/mod atualizado) mostra o aviso
"devido a alguma mudança, vamos te teleportar para uma oficina, escolha a
cidade" — e o teleporte acontece normalmente. O bloqueio de teleporte do
plugin deveria segurar esse teleporte (o jogador fica onde a carreta
estava). O usuário mandou ver como foi feito no ATS (USA_trailer_controls)
e trazer pra cá usando os endereços daqui.

## O que foi verificado (tudo conferido, nada por dedução)

1. **O sistema do ATS já está portado aqui — o código é idêntico.**
   Comparação função por função entre `USA_trailer_controls` (ATS
   1.62.3.2s) e este plugin (ETS2 1.62.4.2s):
   - `hk_actor_teleport` (fn124): idêntico. Única diferença: o ATS chama
     `snapshot_cargo_graph()` dentro do ramo `dist < 3000` (aqui a
     fotografia de carga vive em outro ponto do fluxo).
   - `block_camera_zero_teleport` (fn203): idêntico (mesmo raio 3000m).
   - `workshop_respawn_update` (fn145) + `restore_parked` replay do rig
     (fn116, `rig_force_restore`): idênticos.
   - `load_game_active` (fn146): igual; a versão daqui tem o extra
     309/310 (ida e volta ao menu não zera estado).
   - Diferença de laço observada (não é a causa provada): aqui
     `coupling_parked_update` roda sob `wake && connect_valid_` (pode
     pular frames); no ATS roda todo frame com cargo_restore ligado.
2. **O endereço do gancho está certo no exe atual.** Sentinela 248
   (`0x1405DE1E0 → 0x1405dce30`, assinatura
   `44 88 4c 24 20 44 88 44 24 18 55 53 41 54 41 55 41 56 48 8d`):
   - a assinatura ocorre UMA vez no eurotrucks2.exe 1.62.4.2s;
   - a função em `0x1405dce30` é byte-idêntica à que o ATS gancha em
     `0x1405ddb70` (mesmo prólogo de 79 bytes, mesmos registradores);
   - pelo `.pdata` encadeado, `0x1405dce30` é a ENTRADA da função grande
     do teleporte do ator (`0x1405dce30..0x1405ddbaa`): anda
     `trailer_slave`, chama `vfunc+0x2A8` por membro (`0x1405dd7b9`) e
     loga "[actor] Teleported from/to" (string `0x1422bec58`, xref em
     `0x1405dda4c`). É a mesma função que o ATS confirma funcionando.
3. **O estado do jogo lê bem.** `traffic_game_state` (sentinela 24,
   `0x1432a5670`) funciona: o load de 08:22:02 disparou
   "trailer state reset" e a manutenção lê estado == 2 (auto-mark roda).
4. **Configuração e DLL em dia.** `cargo_restore=1`, `debug logs=1`,
   `log_teleport=1`; a DLL instalada (21/12 21:18) é posterior a todo
   fonte (21/12 21:16).
5. **Nota de exe:** o `.pdata` do 1.62.4.2s está em `0x14374b000` — o
   AGENTS.md registra `0x143749000` (deslocou +0x2000 na atualização).
6. **Strings da relocação no exe:** aviso
   `@@sync_invalid_position_t@@`/`@@sync_invalid_position@@`
   (`0x142313c28`/`0x142313c48`); motivo de falha de carga do mundo
   `invalid_position`/`invalid_retry`/`map_version_mismatch`
   (`0x142434d28...`) referenciado pelo tratador `0x1413b3e80..0x1413b443a`.

## O que falta (a reprodução)

O log do plugin apaga a cada abertura do jogo; a sessão gravada
(08:21–08:26) tem um load normal às 08:22:02 SEM relocação e NENHUMA
linha "actor teleport request". A reprodução do usuário vai distinguir
os três caminhos possíveis:

- (a) aparecer "actor teleport request: X m -> passed" com X >= 3000 —
  o teleporte passou pelo raio do bloqueio;
- (b) nada na hora do aviso — a relocação acontece durante a carga do
  mundo (estado < 2) e `load_game_active()` deixa passar;
- (c) nada nunca — a relocação do 1.62.4.2s não passa mais pela função
  ganchada (caminho novo do jogo).

Scripts de apoio criados em `re/`: `check_tp_1624.py`,
`find_tp_xref.py`, `disas_tp.py`, `disas_tp2.py`, `disas_tp3.py`,
`find_reloc_strings.py`, `find_sync_xref.py`.

---

# Sessão 21/12/2026 — o que funcionou e o que não funcionou

## ORDEM PENDENTE: limpeza, organização e reescrita do código (a executar na continuação)

1. **A guarda anti-crash (a peça de reescrita que a sessão provou necessária):**
   a manutenção da corrente física deve RECUSAR escrever como filho (`dn=`)
   qualquer objeto que não seja nó de física válido — o check do tipo antes
   da escrita, no caminho exato da última linha do log do crash
   ("maint novo no 0x259e125c960 dn=0x0->0x259e126b0a8"). O objeto de lane
   (0x259e126b0a8, hospedeiro = a ligação da c1) entrou na corrente física e
   o jogo crashou.
2. **Código morto para remover:** o alias `cam_recompute_fn` e os restos da
   maquinaria de re-cálculo da câmera (o re-cálculo foi removido por ordem —
   os tipos/checks sobrantes morrem junto); conferir `plausible_vfunc(cam,14)`
   e similares.
3. **Organização:** os scripts da caça ao obstáculo
   (caca_obstaculo*, experimento_obstaculo*, mapa_*, acoplados_*, cadeia_*,
   snapshot_*) para uma subpasta própria com LEIA-ME explicando o que cada
   um faz e o que provou.
4. **Estado que fica intocado:** ESC, luzes, crash da T2 (janela purecall),
   câmera 2 (sem reset), o reescritor por frame da flag (fn313, sem teste),
   os 2 slots dos avisos de tráfego.
5. **O mapa do obstáculo (o ativo da sessão, em today.md abaixo):** os
   registros de obstáculo (stride 0x128, posição mundial neles), as ligações
   (6, uma por carreta), a criação da ligação (0x14125DB40), os criadores do
   registro (0x1412C04F0/0x1412C0580) — a escrita final do plugin nasce
   dessas peças.

---

Jogo: Euro Truck Simulator 2 **1.62.4.2s** (atualizado durante a sessão).
Plugin: br_controle_de_carretas. DLL instalada em
`D:\Steam\steamapps\common\Euro Truck Simulator 2\bin\win_x64\plugins`.

---

## O QUE FUNCIONOU (no código, compilada, instalada, testada pelo usuário)

### 1. Carretas não somem mais no ESC/menu

- **Arquivo:** `src/windows/trailer_loadgame.cpp` (funções 146/147 + 309/310).
- **Causa:** ao abrir o pause/menu, o sinal "está no mundo" do jogo baixa por um
  instante; o detector de fim de carregamento confundia isso com fim de load e
  **zerava todo o estado do plugin** (marcas de desatrelada, elos de
  visibilidade, rastreio). A carreta solta perdia o elo e o jogo a escondia.
- **Correção:** antes de zerar, o detector confere se o mundo sobreviveu
  (mesmo cavalo, mesmas carretas rastreadas, vivas). Ida e volta pelo menu não
  zera nada; carregamento real (objetos destruídos / cavalo trocado) zera como
  antes. Um soluço de 1 frame também não zera mais.
- **Teste do usuário:** OK — "o jogo não apagou as memórias quando eu apertei
  o ESC, fui pra tela e voltei".

### 2. Luzes só nas carretas engatadas

- **Arquivos:** `src/windows/trailer_lines.cpp` (função 161 `hk_lamp_propagate`
  + thunk) e o registro do hook em `trailer_coupling.cpp`.
- **Causa:** o propagador de luzes do jogo andava a corrente sem olhar junta —
  a luz do cavalo chegava nas carretas soltas (freio, lanterna, seta e ré
  acendiam em tudo, mesmo desatrelado).
- **Correção:** hook no propagador — propaga a máscara enquanto a junta está
  viva e **corta a alimentação no primeiro elo solto**. O lugar da função já
  era reservado no índice do projeto (161).
- **Teste do usuário:** OK — "A questão das luzes funcionou corretamente".

### 3. Crash ao desatrelar a T2 (jogo 1.62.4.2s)

- **Arquivo:** `src/windows/trailer_loadstate.cpp` (janela do hook de
  purecall, função 140).
- **Causa:** a atualização do jogo deslocou a região do sistema de lane em
  **+0x1840** (provado em 3 pontos independentes); a janela fixa do hook
  ficou velha, os pontos de purecall saíram dela, o hook devolveu nulo e o
  jogo desreferenciou o retorno — AV fatal 1,4s após o desatrelar.
- **Correção:** janela deslocada para `0x1291840..0x1297840` (mesma cobertura,
  mesmo deslocamento).
- **Teste do usuário:** OK — o crash parou.

### 4. Câmera 2 não reseta mais na troca de carreta

- **Arquivo:** `src/windows/trailer_camera.cpp`.
- **Causa:** o plugin disparava o re-cálculo da câmera 2 (vfunc 14 — o que
  zera o posicionamento da órbita) a cada troca de âncora, e fazia a
  restauração pelo setter nativo refcounted.
- **Correção:** o re-cálculo removido de **todos** os caminhos do plugin
  (troca de âncora, restauração, soltura do pino) e toda troca de âncora
  agora é **escrita direta no campo** (+0x3F0) — a forma que o registro do
  projeto exige para esse campo. A troca de alvo no meio da cadeia mantém a
  posição da câmera; só o alvo troca.
- **Teste do usuário:** OK — "a camera 2 esta OK".
- **Lição registrada no FALHAS.md:** janelas fixas de RVA morrem a cada
  atualização do jogo; conferir os pontos contra o exe novo a cada versão.

---

## O QUE FOI FEITO E NÃO FUNCIONOU (tudo removido do código)

O problema atacado: **o bloco de obstáculo da carreta estacionada (T0)
desaparece durante os ciclos de engate/desengate e o tráfego atropela ela.**

### 1. Re-registro periódico do obstáculo (manutenção, a cada ~2s)

- A chamada de marcação de obstáculo nas carretas com ficha, a cada ~21 ticks
  da manutenção (as carretas sem ficha já tinham esse caminho).
- **Não segurou o bloco.** Removido (o bloco voltou ao original).

### 2. Guarda `lane_element_loose` nos limpadores de lane

- Portada do plugin que funciona (USA_trailer_controls): proibia os limpadores
  (a varredura por frame e o sanitizador por nó) de tocar no elemento de
  obstáculo de carreta solta viva.
- **Não segurou o bloco** — o log provou: nenhum carimbamento/limpeza do
  elemento no momento da perda. Removida inteira (função, duas chamadas,
  declaração, registro, índice).

### 3. Vigia do obstáculo (fn311/312) + reescrita com conflito em 3 perdas

- Checagem por 3 identificações (registro da carreta no elemento / dono do
  elemento / posição) + reescrita uma vez quando a leitura provava a perda +
  conflito registrado em 3 perdas seguidas.
- **A checagem era CEGA — provado no log do teste:**
  - posição: a carreta em `(169.7, -148.4)` e os elementos de tráfego em torno
    de `(-4300, 1200)` — **espaços de coordenadas diferentes**;
  - o elemento de tráfego **não carrega a identidade da carreta** — o campo de
    registro aponta para dado fixo do exe e o dono é um objeto interno da
    estrutura, igual para todos os elementos;
  - a vigia queimou as 3 perdas **antes** do cenário do usuário (13:37:53 vs o
    primeiro desengate 13:39:38) e ficou parada durante o teste.
- Removida inteira (funções, chamada, declaração, registros, arrays, índice).

### 4. Reescritas do obstáculo nos eventos (engate + desengates)

- A sequência completa de estacionar nas carretas soltas, no fim do engate e
  no fim dos dois desengates (botão e tecla T).
- **Não restaurou o bloco.** Removidas a pedido do usuário (foram além do
  autorizado na forma).

---

## O PROBLEMA EM ABERTO (estado provado)

- O bloco de obstáculo da carreta estacionada (T0) desaparece durante os
  ciclos de engate/desengate; o tráfego passa por dentro dela.
- Provado nesta sessão:
  - a réplica de estacionar do plugin **não recria** o bloco (a mesma escrita
    funciona no desatrelar fresco — a máquina do jogo roda — e não funciona na
    carreta já estacionada — só a réplica roda);
  - o elemento de tráfego não carrega a identidade da carreta;
  - a posição dos elementos está em outro espaço de coordenadas;
  - fora dos eventos, nada toca no bloco (nenhum limpador o destrói).

## O QUE FICOU NO CÓDIGO (relacionado ao problema em aberto — NÃO testado)

### 1. fn313 `parked_flag_rewrite_update` (trailer_manipulation.cpp)

- Reescreve **por frame** a flag de estacionada (+0x1168) e o byte de registro
  (+0x1228) nas carretas soltas com ficha, e re-afirma o registro do obstáculo
  (vfunc+0x328 true) em **todas** as carretas soltas — quantas vezes forem
  necessárias, sem trava.
- Loga `flag de estacionada cN limpa - reescrevendo` quando encontra a flag
  zerada (o horário nomeia o momento em que algo limpa).
- Ordem do usuário da última rodada; ainda sem teste.

### 2. Correção de 2 linhas nos slots dos avisos de tráfego

- `trailer_coupling.cpp` (cauda de tráfego): +0x138→**+0x140** e
  +0x1E0→**+0x1E8** — os slots exatos documentados no FALHAS.md (o par que
  abre/fecha a "troca de composição" do gerenciador de tráfego). O par errado
  era o off-by-one de port documentado; o desengate manual (que funciona para
  recém-soltas) já usava os slots certos.
- Reverter somente por ordem do usuário.

---

## PRÓXIMO PASSO REGISTRADO

### A caça ao vivo (18:0x, jogo aberto, 3 carretas estacionadas em 3 faixas) — AMARRAÇÃO ENCONTRADA

- Scripts: `coletor de endereços ets2 e ats/caca_obstaculo{,2,3}.py` (reusam a
  camada de memória do coletor).
- **O elo que faltava, provado ao vivo:** o objeto de **ligação do obstáculo**
  (vtable `exe+0x241A230`) guarda **a carreta em +0x008**. A cadeia completa a
  partir do elemento de lane:
  `elemento → +0x060/+0x068 → objeto (vtbl exe+0x2415990) → +0x0F0/+0x218/+0x340 → ligação (vtbl exe+0x241A230) → +0x008 = carreta`.
- Os elementos que carregam a ligação são do tipo vtbl `exe+0x12C0EBC`
  (o terceiro tipo dos dumps); os tipos +0x129EA2C/+0x12C6A8C não yielded
  amarração nessa varredura.
- **O que isso dá ao plugin (pela primeira vez):** checagem confiável por
  carreta — seguir a cadeia desde os containers de lane e verificar se existe
  ligação com +0x008 == a carreta. Sem ligação = o obstáculo dessa carreta
  morreu.
- **Próximo passo:** achar o que CRIA e o que DESTRÓI a ligação (vtbl
  exe+0x241A230) — a criação é a escrita a replicar (a lei: o plugin
  escreve). Os donos (vtbl exe+0x2416650/+0x2417300) e o record da T0
  (+0x1158) não apontam para as carretas nem para a região de lane nos
  ranges varridos (0x300/0x400 bytes).

### A CRIAÇÃO DA LIGAÇÃO — MAPEADA POR INTEIRO (desassembly do exe atual)

- **Construtor da ligação: `0x14125DB40` (dono, carreta)** — exe atual:
  - consulta o **sub do gerenciador de tráfego** (`global → +0x2B30`,
    vfunc+0xE8) → índice → tabela de tipos em `0x1423DC220`;
  - `0x14125D120(dono, &tipo)` → índice de registro (r15d; -1 = erro);
  - aloca **0x10 bytes** (0x141D55458) = a ligação:
    `+0x000 = vtable 0x14241A230`, `+0x008 = a carreta`
    (com **refcount++** em `carreta+8` via `lock xadd`);
  - registra via `0x1412C04F0(sub, r15d)` + `0x1412C0580(sub)`;
  - **apenda a ligação no vetor do dono em `dono+0x238`**.
- **O gatilho do jogo (função da carreta em 0x62CF85..0x62D071):**
  - flag da carreta em **+0x1299**;
  - calcula uma distância² (soma de quadrados de deltas de posição);
  - flag!=0 e distância² < limiar2 → **`call 0x14125DB40(dono, carreta)`**
    e `carreta+0x1299 = 1`;
  - flag==0 e distância² > limiar1 → `call 0x14125DCF0(dono, carreta)`
    (o caminho oposto — provável remoção);
  - **o dono vem do global `0x14371BB8`** (o mesmo para os dois caminhos).
- **A escrita do plugin (a lei: o plugin escreve):** para cada carreta solta,
  `vcall 0x14125DB40(dono_do_global_0x14371BB8, carreta)` — a MESMA chamada
  que o jogo faz — nos eventos e na vigia. Falta: sentinela para
  `0x14125DB40` (função) e para o global `0x14371BB8` (dado), e confirmar o
  papel de `0x14125DCF0` (remoção) antes de escrever.
- provider/âncora: **caminho morto** — provider=0x0 para as três carretas
  (a amostragem vem do slot 0 do ator, vazio nesse estado).

### O EXPERIMENTO AO VIVO (apagar/reescrever o obstáculo da T0) — estado

- Rodada 1+3: a referência à ligação no nó/elemento (o campo 0x259E126B2C0,
  visto por 3 bases sobrepostas) foi nulificada — **o tráfego CONTINUOU
  freando** (relato do usuário). A ligação tem mais detentores.
- **A re-leitura do quadro:** o tráfego consome o **ELEMENTO de lane** (que
  nunca saiu da estrutura — só a referência à ligação saiu). A ligação é o
  elo da carreta (a contabilidade); o elemento é o obstáculo em si.
- **Próxima rodada do experimento:** achar o CONTAINER que segura o elemento
  0x259E126B0A8 (varrer os containers por ele), removê-lo do array do
  container (shift + decremento do count) — o tráfego deve parar de frear —
  e re-inseri-lo. Isso prova o mecanismo completo: elemento dentro do
  container = obstáculo vivo; fora = morto.
- A escrita do plugin então tem as duas peças: a criação da ligação
  (0x14125DB40, mapeada) e a inserção/remoção do elemento no container.

### Rodadas 4-5 do experimento — o detentor real do elemento ainda não achado

- Rodada 4: o objeto 0x259E126AF80 NÃO é o nó com array em +0x20/+0x28
  (leitura inválida).
- Rodada 5: varredura do cluster de lane (0x259E1200000..0x259E1300000, 1MB)
  pelo ponteiro do elemento 0x259E126B0A8: **1 única referência**, em
  0x259E126B238, **entre floats** (dados de posição) — não é array. O
  detentor em forma de array está FORA do cluster varrido.
- **Conclusão honesta:** as rodadas 1-5 removeram referências que não afetam
  o tráfego. A fonte que o tráfego lê ainda não foi pinada. O elemento
  acompanhado até aqui pode ser a visão dos containers rastreados pelo
  plugin (os hooks), não a estrutura que o tráfego consome.
- **Próxima rodada:** varredura do heap INTEIRO pelo ponteiro do elemento
  (os containers do tráfego podem estar em qualquer região) — cada hit é um
  detentor; o que tiver forma de array (vizinhos ponteiros + contagem
  plausível) é o container do tráfego. Remover dali = o teste decisivo.

### Rodadas 6-8 — a varredura do heap inteiro e o teste do array

- Varredura completa (117s): o ELEMENTO tem **4 detentores** no heap:
  1. `0x259E126B238` — campo de dados entre floats (conhecido);
  2. `0x25CB4695BA8` — **array de elementos** (o vizinho anterior é outro
     elemento; lista terminada em nulo);
  3. `0x25CE1FF6C48` — estrutura que guarda os ponteiros do nó
     (0x259E126AF80/0x259E126B1D0) + o elemento — região 0x25CE1FFxxxx
     (perto do record da T0);
  4. `0x25DD9E51AC8` — objeto com **vtable exe+0x241A400** (irmã da vtable
     da ligação exe+0x241A230) apontando para o elemento.
  A LIGAÇÃO tem 1 detentor (o campo conhecido 0x259E126B2C0).
- **Rodada 8 (teste):** nulificar a entrada do elemento no array (detentor 2)
  por 45s e restaurar — **o usuário não viu diferença nenhuma** (o tráfego
  continuou freando). Esse array também não é o caminho do tráfego.
- **Detentores ainda NÃO testados: 3 e 4.** O 4 é o candidato mais forte
  (objeto com vtable irmã da ligação, segurando o elemento).
- Tudo restaurado após cada rodada (o estado do jogo intacto).

### A leitura dos acoplados (a pedido do usuário) — AS CADEIAS ENCONTRADAS

- Zero acoplados DIRETOS (0x2800 varridos, as 3 carretas) — a amarração é
  por cadeia longa, e ela foi encontrada (BFS 3+ níveis, jogo aberto):
- **A cadeia comum (as 3 carretas):**
  `carreta+0x298 → 0x2598174CEF0 → +0x48 → 0x25CB45BAA70 → +0x508 →
   0x25983037EF0 → +0x3E0 → 0x25CA9B11D10 → +0xD0 → 0x25E32073C80 →
   +0x420/+0x450/+0x480/+0x4B0/+0x4E0/+0x510/+0x540/+0x570 → objetos da
   FAMÍLIA (vtbl exe+0x24179B8 / 0x241A6C8 / 0x241A5E0) na região de lane
   (0x259E12xxxx)`.
  - O objeto 0x25E32073C80 é um **setor**: ele lista os objetos de lane da
    região (+0x420..+0x600). A estrutura do mundo é por setor.
- **A cadeia da c2 (diferente no início):**
  `c2+0x200 → 0x25C9A32AE98 → +0xE0 → 0x25C9E3FC190 → +0x640 →
   0x259E32045E8 → +0x68 → 0x25D5E2CC958 → +0x368 → 0x25D0984E420 → +0x570 →
   0x259E12A22C0 [vtbl exe+0x2417300 = A CLASSE DONA dos elementos]`.
- **Novos membros da família:** vtbl exe+0x24179B8, 0x241A6C8, 0x241A5E0
  (além dos conhecidos: elementos 0x24130B8/0x2415D88, nó 0x2415990,
  donos 0x2416650/0x2417300, ligação 0x241A230, irmã 0x241A400).
- **Próximo passo da leitura:** os DONOS (vtbl exe+0x2417300/0x2416650)
  seguram os elementos (+0x078/+0x0F8/...). O dono 0x259E12A22C0 é alcançável
  pela cadeia da c2 — mapear dono→elementos→carreta e achar o elo que o
  tráfego lê (a consulta do tráfego instrumentada continua sendo o teste
  que fecha).

### O MAPA DAS LIGAÇÕES NO HEAP INTEIRO + OS REGISTROS DE OBSTÁCULO — A ESTRUTURA DECODIFICADA

- Varredura completa do heap (2 passadas, 60s cada): **6 ligações** —
  `LIG 0x25D6477D3A0→c0, 0x25D6477D400→c2, 0x25D6477D5E0→c1,
  0x25DD6E5AC80→c2, 0x25DDA1B6EE0→c1, 0x25DDA1B70E0→c2`.
- **Todos os detentores numa mesma região, em passos fixos de 0x128** —
  um **array de REGISTROS de obstáculo** (stride 0x128), começando na
  região 0x259E126B060:
  - `+0x000`: tag empacotada (0xA873DEB0... repetida a cada registro);
  - `+0x010`: **o ponteiro da LIGAÇÃO** (→ carreta em ligação+0x008);
  - `+0x018`: ponteiro heap (objeto irmão);
  - `+0x028`: **X (float)** — `+0x030`: **Z (float)** — **A POSIÇÃO
    MUNDIAL DA CARRETA** (conferido: -206.236/-154.954 = c2;
    -232.457/-147.847 = c1 — bate com o log);
  - `+0x038..`: rotação/demais floats.
- **Os registros são a lista de obstáculos que o tráfego lê** — cada registro
  = uma carreta estacionada, com a posição mundial nela.
- **Por que as rodadas 1-10 não mudaram nada:** nulificar o ponteiro da
  ligação DENTRO do registro (0x259E126B2C0 etc.) não remove o registro —
  o tráfego lê o REGISTRO (a posição), não a ligação. O elemento/nó
  acompanhado nas rodadas era objeto vizinho na mesma região.
- **O teste decisivo (próximo):** remover o REGISTRO da c0 do array
  (deslocar os registros seguintes sobre ele, ou zerar o registro inteiro)
  — o tráfego deve passar por cima; restaurar = voltar a frear.
- **A escrita do plugin (as peças finais):** a criação da ligação
  (`0x14125DB40(dono, carreta)` — mapeada) + a criação/atualização do
  REGISTRO no array (a posição mundial da carreta). O criador do registro
  é o próximo desassembly (os registros nascem junto com a ligação —
  `0x1412C04F0/0x1412C0580` no construtor são os candidatos). O achado vem para o
  usuário autorizar antes de qualquer linha.

## 14:33 - remove multiplicador de carga + ancora so em carreta acomodada
- weight_mult removido de tudo (settings, ini, UI, formula); carga = peso nativo / carretas de verdade
- ancora de pose agora so segura carreta engatada ha 90+ frames; jointless/pending_detach livres (corrige voo no atrelar/desatrelar)

## 14:53 - dolly detectado por altura do engate frontal
- trailer+0x468 < 1.0m = langa (dolly); ~1.3m = pino-mestre (carreta de carga)
- carga divide so entre carretas de carga; dolly volta a pressionar so o peso nativo na traseira da frente
- UI mostra so o total da carga

## 14:59 - peso volta a nativo no desatrelamento + porta de acomodacao
- trailer_weight_to_native(): reverte +0x4B8 e chassis+0x18C ao nativo ANTES da junta soltar (detach.cpp e caminho nativo fn191)
- share so aplica a carreta engatada ha 90+ frames (settled) - atrelamento conclui leve, peso volta depois
- dolly via hook_locator.y<1.0 (langa vs pino-mestre)
