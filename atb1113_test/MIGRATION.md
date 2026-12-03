# Extração da biblioteca ATB1113 — 02/11/2026

## Organização entregue

```text
puppy-samples/
  lib/atb1113/
    CMakeLists.txt, Kconfig, README.md, generate_diag.py
    include/atb1113.h, atb1113_test.h
    src/atb_uart.*, atb_protocol.*, atb_client.*
    src/atb_api.c, atb_ble_model.*
    tests/ (API/modelo reais com UART e kernel simulados)
  atb1113_test/
    src/main.c, atb_tests.*, atb_throughput.*, atb_tput_model.*
    tests/, tools/, documentação
  atb1113_demo/
    src/main.c, CMakeLists.txt, Kconfig, prj.conf, app.overlay, README.md
```

A biblioteca não inclui nenhum arquivo da aplicação de testes. Ambas as
aplicações adicionam o mesmo target CMake e usam seus headers públicos.
A dependência compartilhada de codec/constantes continua no firmware ATB,
selecionada por `ATB_SOURCE`; não há cópia divergente do algoritmo de framing.

## Arquivos e responsabilidades

**Movidos** de `atb1113_test/src` para `lib/atb1113/src`: `atb_uart.c/.h`,
`atb_protocol.c/.h`, `atb_client.c/.h`. O C de transações permanece idêntico ao
original; transporte mantém IRQ/rings e passa a selecionar alias/baud do DT,
sem endereços físicos fixados no código. Cliente incorpora exclusão de
inicialização, entrega de eventos e modelo BLE.

**Criados na biblioteca:** interface pública normal e hooks de teste separados;
API tipada; modelo de sessões/jobs; gerador do schema de diagnóstico; CMake,
Kconfig, documentação e testes com fakes Zephyr/pthreads. Fakes são usados
somente nos executáveis de host; as imagens Puppy vinculam o cliente real e
o transporte IRQ real.

**Modificados na aplicação:** `CMakeLists.txt`, `prj.conf`, novo `Kconfig`,
`src/main.c`, `src/atb_tests.c`, `src/atb_throughput.c/.h`,
`tests/run_host_tests.sh`, `tests/gen_diag_names.py`,
asserções do schema geradas temporariamente pelo runner, fakes de device/kernel, novo
`tests/check_library_migration.py`, `README.md`, `THROUGHPUT.md`, `TODO.md`.
Menu, apresentação, carga e benchmark continuam na aplicação; construção BLE,
decodificação de eventos, sessões e tabela de jobs saíram dela.

**Criados na demo:** CMake, Kconfig, configurações/overlay, main, README e
.gitignore. Usa somente API pública, sem menu, diagnóstico Python ou fontes
da aplicação de testes. Consulta identificação, anuncia, recebe eventos e
envia contador quando conexão/CCC permitem.

**Preservados:** auditoria histórica `ATB_LIBRARY_AUDIT.md`, firmware ATB,
drivers compartilhados, protocolo binário, codec de teste de vazão e peer
HTML/JavaScript. Conferência SHA-256 dos 88 arquivos ATB encontrou zero alterações.
O modelo de throughput C e seu header também permanecem idênticos ao original.

## API e comportamento

API normal em [atb1113.h](../lib/atb1113/include/atb1113.h): inicialização,
PING, INFO, CAPS, DIAG, estado BLE, advertising, desconexão e envio; consulta
cache/pending/stats; fila tipada ou callback exclusivo. A aplicação não monta
frames ou interpreta payloads BLE. Tag é escolhida antes do envio e retorna
com TX_DONE, inclusive quando ele precede a resposta de aceite.

O menu conserva as 19 opções e interrupção por `q`. As injeções da opção 14 e
a sessão antiga da opção 17 utilizam hooks públicos habilitados somente no
build de testes. A opção 10 envia DISCONNECT com payload vazio, conforme o
firmware: corrige a incompatibilidade antiga de dois bytes, com checagem local
de sessão e regressão específica. Nenhum comando novo foi introduzido no ATB.

Modelo de teste de vazão, fórmulas de taxa e marcos de janela permanecem os
mesmos; tags substituem tabelas duplicadas de jobs. Drains verificam também
eventos já concluídos internamente e ainda não consumidos. Aceite, TX_DONE e
confirmação remota continuam separados. Não há retry automático.

Contrato de callback, validade de dados, timeouts, limites, reset, concorrência
e exemplo de integração estão no [README da biblioteca](../lib/atb1113/README.md).

## Verificações executadas

| Verificação | Resultado |
|---|---|
| Suíte host Puppy original, caminhos atualizados | PASS |
| CRC, framing, escaping, parser, sequência/wrap, respostas atrasadas | PASS |
| UART IRQ simulada, callback inline, FIFO parcial, rings/overflow | PASS |
| Modelo de throughput C e peer JavaScript/browser simulado | PASS |
| API tipada e eventos: sessão, CCC, MTU, BUSY, TX_DONE antecipado | PASS |
| Callbacks: PING síncrono, remoção/barreira, exclusão com fila | PASS |
| Duas threads comandando, timeout, INIT durante comando, fila cheia | PASS |
| Reset confirmado, invalidação de jobs, RX antigo e colisão de sequência pendente | PASS |
| Direção de dependência e invariantes do benchmark | PASS |
| Suíte host do firmware ATB, sem alterações | PASS |
| Build Zephyr `atb1113_test`, `poodle-toy-v1` | PASS |
| Build Zephyr `atb1113_demo`, `poodle-toy-v1` | PASS |

Testes novos executam código real de cliente/API/modelo/transações com ASan e
UBSan; o kernel pthread simulado não reproduz escalonamento/IRQ da placa.
Os testes antigos continuam executáveis e foram mantidos. Builds com
Zephyr 4.2.99, SDK 0.17.4 e `-Wall -Wextra -Werror`, fora da árvore:

| Aplicação | Diretório temporário | Região RAM usada pelo linker |
|---|---|---:|
| Testes | `/tmp/atb-lib-test-build` | 81.664 B / 256 KiB (31,15%) |
| Demo | `/tmp/atb-lib-demo-build` | 55.632 B / 256 KiB (21,22%) |

Valores incluem imagem e reservas da região; não são medição de pico de stack
ou heap. A fila tipada e a stack de dispatch aumentam a reserva estática.
Os logs temporários da execução ficam em `/tmp/atb-lib-existing-host.log`,
`/tmp/atb-lib-test-build.log`, `/tmp/atb-lib-demo-build.log` e
`/tmp/atb-lib-firmware-host.log`; podem ser regenerados pelos comandos documentados.

## Validação física pendente

Nenhuma imagem refatorada foi executada no hardware nesta tarefa. Os resultados
históricos da integração não qualificam automaticamente a nova organização.
Gravar somente o Puppy, mantendo o ATB atual. Repetir:

1. Opções 1–4, 5 (1000 e depois carga prolongada), 13–14 e diagnóstico local 16.
2. Advertising, estado, Write/Notify, CCC, sessão antiga, desconexão/reconexão.
3. Carga 12 com PING e Writes; conferir eventos perdidos e reservas pendentes.
4. Throughput 18/19 com confirmação do peer, preservando janelas e payloads.
5. Cancelamentos durante carga e resets independentes; testar também a demo.
6. Aferir stacks, latência IRQ e concorrência no scheduler real.

A falha de comando UART parcial durante desconexão BLE e a divergência temporal
Puppy/PC continuam abertas no TODO. Não foram alterados driver, timeout ou
métrica para ocultá-las. Sem ADC, gerenciamento de energia ou qualificação de
produção nesta entrega.
