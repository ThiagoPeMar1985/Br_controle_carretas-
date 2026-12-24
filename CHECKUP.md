# CHECKUP — br_controle_de_carretas (ETS2)

Lista pra você checar em jogo, um item de cada vez. Faça o teste,
marque o item e me diga o resultado: **funciona** ou **falha** (e o que
aconteceu de errado). Marque aqui mesmo no arquivo ou me fale o número.

Legenda: `[ ]` = falta checar · `[X]` = funciona · `[F]` = falha

---

## 1. Desatrelar e atrelar (tecla T / janela do plugin)

Estado (24/12): **ciclo completo validado pelo usuário** — desatrelar e
atrelar funcionam, tudo ok.

- [X] 1.1 — Desatrelar a Carreta 1 (T0) do cavalo NA RUA: ela fica parada
      no lugar, visível, e não sai rodando.
- [X] 1.2 — Desatrelar a Carreta 2 (T1) da Carreta 1: só ela solta; a
      Carreta 3 e o resto não mexem.
- [X] 1.3 — Desatrelar a Carreta 3 (T2) da Carreta 2: só ela solta.
- [X] 1.4 — Reatrelar cada uma de volta (na ordem): todas voltam a
      funcionar — engata, anda, freia normal.
- [X] 1.5 — Mangueira: ao desatrelar uma aresta, a mangueira DAQUELA aresta
      some; ao reatrelar, ela volta. Nenhuma mangueira fantasma pendurada.
- [X] 1.6 — Pé de apoio: desce sozinho quando a carreta solta; sobe
      sozinho quando reatrela.
- [X] 1.7 — Freio: a carreta solta fica presa no lugar (não desce ladeira,
      não é empurrada).
- [X] 1.8 — Luz: desatrelar uma aresta apaga as luzes que vinham por ela;
      reatrelar acende de novo.
- [X] 1.9 — O mesmo ciclo funciona DENTRO DA EMPRESA (pátio).
- [X] 1.10 — Desatrelar/reatrelar várias vezes seguidas, sem crash e sem
      a carreta sumir.

## 2. Câmera 2 (câmera de perseguição)

- [X] 2.1 — Com o conjunto completo, a câmera segue ATRÁS DA ÚLTIMA
      carreta da corrente.
- [X] 2.2 — Desatrelar a última: a câmera passa a seguir a anterior.
- [X] 2.3 — Zoom com a roda do mouse funciona (aproxima e afasta).
- [X] 2.4 — A câmera não reseta nem treme ao trocar de carreta na corrente.

## 3. Carga e descarga (doca)

Estado (22/12, noite): **validado pelo usuário em todas as formações
testadas** — todas separadas ✓, o par unido (T1+T2 engatadas entre si,
soltas do cavalo) ✓, o conjunto todo montado ✓. O port da restauração
por aresta do USA + o G3 atrasado funcionando.

- [X] 3.1 — Descarregar com carretas separadas: cada uma volta exatamente
      na posição em que estava.
- [X] 3.2 — Carregar com carretas separadas: as posições se mantêm.
- [X] 3.3 — Com o par unido (T1+T2 engatadas entre si, soltas do cavalo):
      o par volta junto, cada uma na sua pose.
- [X] 3.4 — Cavalo+T0 atrelados e T2 solta longe: cada parte volta no
      lugar certo.
- [X] 3.5 — Abandono de carga e devolução da carreta: sem problema.

## 4. Teleportes (o sistema do bloqueio)

Estado (22/12): **funcionam** (o usuário confirmou: "os teleportes
funcionam" — com o código aprovado restaurado).

- [X] 4.1 — LOAD GAME normal: o conjunto fica onde estava no save.
- [X] 4.2 — LOAD GAME com mudança no jogo (a mensagem "vamos te
      teleportar para uma oficina, escolha a cidade"): o teleporte é
      BLOQUEADO — você fica onde a carreta estava, não vai pra oficina.
- [X] 4.3 — Guincho → levar pra oficina: bloqueado, o cavalo fica no lugar.
- [X] 4.4 — Guincho → trazer pra rua: bloqueado.
- [X] 4.5 — Câmera zero (Ctrl+F9): bloqueado, o cavalo fica no lugar.
- [X] 4.6 — Devolução da carreta na garagem: funciona corretamente.
      Validado (22/12) com a carreta ENGATADA e com a carreta SEPARADA.
- [X] 4.7 — Compra de itens na oficina: o jogo reconstrói a carreta e
      nada quebra (sem carreta invisível, sem crash).

## 5. Tráfego

- [X] 5.1 — Carreta solta na rodovia: os carros VÊM ela como obstáculo,
      param e esperam (não atravessam).

## 6. Controles da carreta (sliders e teclas)

- [X] 6.1 — "Carreta freia mais" (slider): funciona.
- [X] 6.2 — "Compressor" (slider): funciona.
- [X] 6.3 — Eixos erguíveis: funciona por carreta separadamente.
      Observação: eixos no chão + carreta vazia = todas as rodas travam;
      com o eixo no alto, só segura depois de um tempo travando os eixos.
- [X] 6.4 — Direcionais (painel Oversize): tudo funciona.
- [X] 6.5 — Suspensão (slider): salvar a suspensão na tela de carretas
      funciona.
- [X] — Tela de teclas: tudo funciona. Opções: funciona.
- [X] — Vazamento de ar: funciona.

---

## Como registrar

Em cada item: `[X]` funciona · `[F]` falha (escreve do lado o que
aconteceu). Me mande a lista marcada — o que der falha vira ordem de
correção, um item de cada vez.
