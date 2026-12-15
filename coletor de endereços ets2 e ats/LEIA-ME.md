# Coletor de endereços — ETS2 e ATS

Ferramenta para re-derivar **endereço por endereço** do plugin quando o jogo
atualiza, sem mexer em nenhuma função — só troca os endereços.

## Como funciona

Duas etapas:

1. **Estático** — lê o `eurotrucks2.exe`/`amtrucks.exe` novo em disco e
   re-deriva cada endereço de código por assinatura de 20 bytes (as mesmas da
   `va_sentinels[]`), cada padrão solto (`get_address_for_pattern`), e os
   dados globais por xref (quem referencia o quê).
2. **Ao vivo** — anexa no processo do jogo aberto, acha os objetos na
   memória (ator, caminhão, carreta, câmera) e **pede ações para você**:
   frear, ligar luzes, subir/descer suspensão, desengatar, engatar, mexer o
   zoom. Cada ação revela quais offsets mudaram — é assim que os campos
   (`trailer+0x760`, `+0xFB0`, etc.) são confirmados um por um.

## Uso

```sh
cd "coletor de endereços ets2 e ats"

# fluxo completo: scan estático + coleta guiada ao vivo (jogo aberto, carreta engatada)
python coletor.py

# só o scan estático (jogo fechado)
python coletor.py --so-scan

# ATS
python coletor.py --jogo ats

# exe em outro lugar
python coletor.py --exe "C:\caminho\eurotrucks2.exe"

# depois de revisar o relatório: grava os endereços novos no código
python coletor.py --aplicar
```

`--aplicar` reescreve **somente** o segundo VA de cada linha da
`va_sentinels[]` (a chave antiga nunca muda) e os valores dos `constexpr`
em `offsets.hpp`. Nada nas funções é tocado.

## O que sai

- `resultado_<timestamp>.json` — tudo que foi coletado (endereços novos,
  padrões, campos, objetos, vtables de carreta).
- Relatório na tela: `OK` = igual, `MOVIDO` = novo VA resolvido,
  `SEM REF` = dado sem referência (suspeito), `MANUAL` = precisa de RE manual.

## Ações que ele pede (coleta guiada)

Freio segurar/soltar · luzes ligar/desligar · suspensão subir/descer ·
desengatar (espera assentar) · engatar de novo · eixo levantável (opcional) ·
zoom da câmera 2 · compressor de ar (opcional).

Cada campo precisa passar na ida **e** na volta (ex.: sobe no freio e cai ao
soltar) para sair como CONFIRMADO.

## Observações

- Rode como administrador se o anexo falhar (`OpenProcess`).
- O jogo precisa estar **no mundo, com uma carreta engatada** para a coleta
  guiada valer.
- VTables de carreta são achadas sozinhas: toda classe de carreta tem o
  slot 99 = impl do desengate. Com isso o coletor acha os objetos-carreta
  vivos na memória sem precisar de nenhum offset.
