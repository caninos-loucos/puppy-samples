# Testes Puppy ↔ ATB1113

A aplicação utiliza a [biblioteca ATB1113](../lib/atb1113/README.md).
Extração e validação: [MIGRATION.md](MIGRATION.md). Pendências: [TODO.md](TODO.md).

A opção **43** abre o submenu BLE Central/GATT Client, usando somente a API
pública da biblioteca. Oferece seleção/consulta de modo, scan, conexão,
cancelamento/desconexão, estado/diagnósticos, discovery, Read, os dois modos de
Write, Subscribe/Unsubscribe e MTU. Os eventos Central, GATT e dados recebidos
são exibidos pelo event pump da aplicação enquanto a entrada do usuário é
solicitada. Use apenas sessão/handles da conexão e discovery atuais; Read é
apresentado incrementalmente. A opção 42 foi mantida como acesso legacy.
No submenu, as opções 17 e 18 configuram e consultam o nome de advertising;
a opção 17 lê o nome de volta após uma configuração bem-sucedida. A opção 44
do menu principal realiza reset físico do ATB1113, invalida o estado local da
biblioteca e confirma a recuperação por PING.

As novas opções **18/19** medem vazão nos dois sentidos com um peer de contagem.
Consulte [THROUGHPUT.md](THROUGHPUT.md) para preparar o celular, compilar e
interpretar taxa GATT, taxa útil e confirmação remota. Essas opções precisam
de rebuild/gravação do Puppy, sem alteração na imagem do ATB.

A opção **35** executa B3 / VAL-010 no sentido Puppy → ATB → computador.
A opção **36** executa B4 no sentido computador → ATB → Puppy; os perfis físicos
registrados passaram sem perdas ou erros de integridade. A opção **37** executa
VAL-005/B6 no caminho ADC ATB → UART → Puppy → Notify BLE → computador. O peer
Python (`tools/b3_ble_peer.py`) oferece `--mode b3` (padrão), `--mode b4`,
`--mode b6` e `--mode b7`. B3 e B4 passaram nos perfis físicos documentados; B6 teve PASS
funcional em quatro perfis. Em 20 ms/30 s, 20 ms/60 s, 40 ms/30 s e 60 ms/30 s,
houve 434, 837, 60 e zero missed deadlines, respectivamente. Permanece
divergência no contador peer de gaps de bloco.
Procedimento, formato e limitações B6:
[B6_ADC_BLE.md](B6_ADC_BLE.md). Métricas B3/B4:
[THROUGHPUT.md](THROUGHPUT.md).

A opção **38** prepara VAL-007: PING periódico, BLE Write Request e ADC → BLE
Notify simultâneos. O peer `--mode b7` executa C1/C2/C3. Build e testes de
software passaram; **a validação física permanece pendente**. Consulte
`ATB1113_VAL007_RESULTS.md` no workspace ATB1113 Coprocessor para perfis,
comandos e critérios.

A opção **39** prepara VAL-001-E-INT: PINGs Puppy→ATB e BLE_SEND identificados
por sessão, com coleta de GET_DIAG antes/depois e log compacto dos eventos UART,
TX_DONE e estado BLE; consulta diagnósticos também após LINK_DOWN e erros UART.
O peer tools/val001_e_int_peer.py opera como Central
Windows e oferece baseline, ciclos de desconexão e varredura de fase. A
reativação de advertising após LINK_DOWN ocorre somente durante esta opção de
diagnóstico. Build e testes de software passaram; **não houve execução física**.
Procedimento e limitações: ATB1113_VAL001_INTEGRATED_RESULTS.md.

Aplicação Zephyr para a placa `poodle-toy-v1`, com menu na UART0 do Puppy
e protocolo binário na UART1. Não altera o firmware do ATB1113 nem os exemplos,
drivers e arquivos de placa compartilhados. Nenhum comando é enviado
automaticamente ao iniciar: os testes são selecionados no menu.

## Estado e escopo

Em 02/11/2026, o núcleo foi extraído para `../lib/atb1113`. As 19 opções do
menu foram migradas para a API pública, sem alteração do protocolo ou das
fórmulas/janelas de vazão. Regressões de host e builds da aplicação e demo
passaram. **As 19 opções da extração foram posteriormente validadas pelo usuário no
Puppy**. A extensão PM apresentada abaixo ainda requer validação física.
A auditoria histórica [ATB_LIBRARY_AUDIT.md](ATB_LIBRARY_AUDIT.md) foi preservada.


Implementados e compilados: comandos básicos, páginas GET_DIAG 0–4, controle
BLE, recepção de eventos, PING contínuo, payload binário, transações inválidas
com timeout e recuperação, sessões antigas e carga TX com BUSY e probe de
recuperação na mesma sessão. Os testes de host descritos abaixo passaram.
**A aplicação já foi executada no Puppy físico**, com comandos UART, carga
simultânea BLE, sessões/CCC e recuperação após falhas injetadas. As opções
18/19 tiveram entrega contada com o computador como peer BLE. As saídas recentes
foram fornecidas na conversa de bancada; os arquivos originais ainda precisam
ser arquivados. Isso não constitui qualificação para produção.

O recebimento remoto pelo celular não é automatizado nesta aplicação. O VAL-004
validou funcionalmente ADC individual, SCAN, cancelamento e recuperação usando
o cliente Python diretamente no ATB; isso não equivale à validação da integração
Puppy. O VAL-003 validou PM funcional com ressalvas. O VAL-006 cobriu parte da
robustez BLE diretamente no ATB, e o VAL-010/B2 caracterizou BLE direto; nenhum
deles valida por si só os caminhos ponta a ponta desta aplicação. O frame UART
parcial em desconexão investigado no VAL-001 permanece aberto.

## Pendências prioritárias da integração

### Frame parcial durante desconexão BLE

**Aberta; prioridade de robustez.** Ao desconectar pelo nRF Connect durante a
opção 12, 279 envios aceitos terminaram corretamente, mas o BLE_SEND de sequência
22592 expirou na UART. O ATB capturou comando `0x13`, sessão 4, comprimento
declarado de 22 bytes e somente 15 bytes de corpo: cabeçalho, sessão e sete bytes
de dados. Faltavam 13 bytes de dados, dois de CRC e o delimitador final.
O parser expirou em idle após 258 ms, com ring RX vazio, sem overflow ou gap
parcial do transporte. O PING posterior respondeu normalmente.

Uma rejeição BLE ou um TX_DONE de cancelamento é esperado durante desconexão;
um pedido UART incompleto não é um resultado esperado do teste. A causa ainda
não foi localizada entre TX/uDMA do Puppy, ligação física e RX de hardware do
ATB. `TXfifo` confirma aceitação pelo driver, não transmissão física completa.
Não aumentar timeouts nem atribuir a falha ao uptime anteriormente corrigido
sem evidência. Esta falha é distinta da perda de resposta após reabertura de
CP210x no WSL. Investigação e critérios de saída: [TODO.md](TODO.md).

### Divergência temporal nas medições de vazão

**Aberta; precisão das taxas ainda não aferida.** Nas medições computador →
Puppy de 30 segundos, com intervalo BLE de 60 ms:

| Payload | Tempo de envio no PC | Janela GO→END no Puppy |
|---|---:|---:|
| 20 bytes | 30.058 ms | 29.857 ms |
| 62 bytes | 30.060 ms | 29.500 ms |

Os ensaios confirmaram respectivamente 238/238 e 248/248 pacotes, sem erros,
mas as durações diferem em aproximadamente 0,7% e 1,9%. As janelas e os relógios
são diferentes; isso não demonstra, por si só, defeito no timer ou sua causa.
É necessário aferir a base de tempo do Puppy e os marcos de início/fim do
instrumento. Até lá, tratar as vazões como aproximadas; não substituir a janela
de recepção pelo tempo de envio sem identificar a mudança de métrica.

Essas pendências não impedem auditar o ADC ou começar uma leitura sob demanda.
A recuperação durante desconexão deve ser investigada antes da qualificação
final; a temporização deve ser aferida antes de confiar em taxas de aquisição
periódica e timestamps precisos. O relatório relacionado no projeto ATB1113
Coprocessor é `docs/RELATORIO_TECNICO.md`; a matriz central de validação desse
projeto distingue evidência arquivada de resultados informados pelo operador.

## Mapeamento confirmado no repositório

| Dispositivo | Nó / endereço | Uso nesta aplicação |
|---|---|---|
| Puppy UART0 | `uart0`, `uart-id=0`, `0x1a102080` | Console, menu e `printk` |
| Puppy UART1 | `uart1`, `uart-id=1`, `0x1a102480` | Binário exclusivo para ATB |
| ATB UART0 | TX GPIO12, RX GPIO13 | Firmware existente do coprocessador |

Fontes no workspace west de desenvolvimento: DTS da placa
`zephyr/boards/caninos/poodle-toy-v1/poodle-toy-v1.dts`, DTS do SoC
`zephyr/dts/riscv/caninos/puppy_v2.dtsi`, driver
`zephyr/drivers/serial/uart_puppy.c` e binding
`zephyr/dts/bindings/serial/caninos,puppy-uart.yaml`. Esses arquivos pertencem
ao workspace/SDK e não são dependências documentais internas deste repositório.
Embora a placa se chame v1, seu DTS inclui `puppy_v2.dtsi`.
Não se utiliza a ordem de `DT_INST()` nem o nome textual do dispositivo para
selecionar a UART: o overlay define `atb-uart = &uart1`, e a aplicação verifica
em compilação os endereços do binário e do console.

Ambas já estão habilitadas no DTS da placa a 115200 baud. O overlay local
explicita 8N1 da UART1. Não habilita controle de fluxo. O driver confirma RX/TX
por interrupções: `fifo_read/fill`, callbacks, enable/disable, ready/pending.
Internamente usa uDMA de um byte e FIFOs de software de 32 bytes. As fontes do
event controller são RX=0/TX=1 para UART0 e RX=32/TX=33 para UART1; não são os
números globais de IRQ já traduzidos pelo Zephyr. O driver conecta as IRQs com
prioridade 0. Nenhum driver compartilhado foi modificado.

**Limite da confirmação física:** os arquivos examinados não fornecem a
associação explícita UART1 TX/RX → pads/pinos do conector. O driver não configura
pinmux; o binding UART não contém `pinctrl`, e não foi localizada uma seleção
de pads UART na inicialização do SoC/placa. Confirmar a ligação e eventual
configuração prévia de pads pelo bootloader no esquema/RTL da placa. Não inferir
os pinos da UART1 dos comentários do conector Arduino nem configurar GPIOs
arbitrários. Esse ponto pode impedir comunicação mesmo com a aplicação compilada.

Conexões necessárias, depois dessa confirmação:

- Puppy UART1 TX → ATB GPIO13/RX.
- Puppy UART1 RX ← ATB GPIO12/TX.
- GND comum e níveis elétricos compatíveis, a confirmar no esquema.
- Terminal do computador somente no console UART0 do Puppy.

Não manter outro transmissor USB–UART conectado ao RX do ATB durante o teste
direto com o Puppy. A UART1 não recebe logs, menu ou `printk`.

## Build e gravação

A partir da raiz deste repositório:

```bash
source riscv-summit/.venv/bin/activate
cd riscv-summit/puppy-samples
west build -p -b poodle-toy-v1 atb1113_test -d atb1113_test/build
```

O diretório separado preserva o `build/` dos exemplos existentes. O build usa
o Zephyr local **4.2.99**, distinto do Zephyr 2.5.0 do ATB. Toda a implementação
de comunicação e suas definições estão em `puppy-samples/lib/atb1113/`.
Basta atualizar essa pasta completa junto da aplicação; não é necessário
`ATB_SOURCE` nem manter uma cópia de `samples/puppy_coprocessor` para compilar.

O codec e os esquemas UART/BLE/PM estão versionados em `lib/atb1113/src/wire`.
A biblioteca gera índices e nomes GET_DIAG desse esquema local, mantendo os
rótulos e tamanhos anteriores sem depender do cliente Python serial.

Se o ambiente restringir escrita no cache padrão do ccache, executar o mesmo
comando com `CCACHE_DIR=/tmp/puppy-atb-ccache`. Essa variável foi necessária na
compilação realizada neste ambiente; não é uma configuração do firmware.

Arquivos gerados incluem `build/zephyr/zephyr.elf`, `zephyr.bin` e
`zephyr.signed.bin`. O runner da placa seleciona `zephyr.signed.bin` para
MCUboot; isso não implica uso de uma chave de produção. A aplicação mantém as
opções de imagem MCUboot/RAM-load dos exemplos existentes.

Para gravar **somente o Puppy**, substituir a porta abaixo pela do seu console:

```bash
west flash -d atb1113_test/build --port /dev/ttyUSB_PUPPY
```

Seguir o procedimento de reset do [README dos exemplos](../README.md): iniciar
a gravação, pressionar RESET para atualização e, ao concluir, resetar para
executar. A gravação não foi executada nesta etapa. Não regravar o ATB.

Depois de fechar a ferramenta de gravação, abrir o console em 115200, 8N1,
sem RTS/CTS e sem echo local. Exemplo com o pyserial do ambiente:

```bash
python -m serial.tools.miniterm /dev/ttyUSB_PUPPY 115200 --raw
```

Usar a UART0 do Puppy, não a porta que anteriormente acessava diretamente o ATB.
O menu aparece após o boot; Enter aceita o parâmetro padrão, números aceitam
decimal ou `0x...`, e `q`/Ctrl-C interrompe testes contínuos. Uma transação já
iniciada pode levar até dois segundos para retornar. O receptor UART1 permanece
ativo mesmo durante essa espera ou enquanto o usuário digita.

## Arquitetura e limites

```text
UART1 IRQ -> ring RX + chegada em ms -> thread RX (prioridade 4)
                                         | parser / transação
                                         + resposta -> semáforo
                                         + evento -> fila estática
UART0 menu/main (prioridade 10) -> comando -> ring TX -> UART1 IRQ
              + consome eventos e imprime somente no console UART0
```

- `../lib/atb1113/src/atb_uart.c/.h`: UART por alias, RX/TX IRQ e contadores.
- `../lib/atb1113/src/atb_protocol.c/.h`: transações sobre codec original.
- `../lib/atb1113/src/atb_client.*`: RX, dispatch opcional, transações e fila.
- `../lib/atb1113/src/atb_api.c` e `atb_ble_model.*`: API tipada, sessões e TX_DONE.
- `atb_tests.c/.h`: console, apresentação e testes selecionáveis.
- `main.c`: inicialização e menu iterativo.

Alocações são estáticas, sem chamadas a malloc/free e com heap de kernel zero.
Ring RX: 1024 bytes + 1024 timestamps u32; TX: 1024 bytes. Timestamp por byte
armazenado, obtido uma vez por lote drenado da FIFO, mede a observação no driver,
não a borda física no fio. Parser usa chegada, não o instante de impressão/menu;
bytes pendentes são drenados antes da expiração por inatividade.

Cada envio admite o frame completo ou retorna falta de espaço; não enfileira
metade de um frame. Overflow RX/erro UART faz descartar o ring e resetar somente
o parser, para não concatenar bytes através de uma perda conhecida. As IRQs
não fazem parsing, impressão, espera ou alocação. O enqueue TX protege uma
cópia limitada de até 530 bytes com IRQ lock; seu custo/latência ainda deve ser
medido em hardware. O driver pode chamar o callback imediatamente no enable:
o ring é publicado antes disso. `tx_fifo_bytes` significa aceitação pela FIFO
do driver, não transmissão física completa nem confirmação pelo ATB.

Thread RX: stack 3072 bytes; dispatch: 4096; main: 4096. O menu usa o modo
fila exclusivo; a biblioteca também oferece callbacks opcionais em outra thread. Há uma transação UART pendente por vez,
fila de 16 eventos completos e oito reservas BLE_SEND, inclusive resultados
indeterminados após timeout.
Fila cheia incrementa `event_drops` e gera aviso no console, sem bloquear RX.
Imprimir grandes volumes de Writes pode saturar essa fila; modo TX contínuo
suprime o detalhamento de RX/TX_DONE, preservando contadores. Esses limites
locais são distintos das filas RX8/TX4 do ATB.

Mutex serializa emissores; outro protege estado do parser/transação, acessado
somente por threads. Não há mutex nem semáforo com espera na ISR. A main não
impede o progresso da thread RX, que bloqueia em semáforo quando ociosa. Eventos
são retirados da fila antes da impressão, sem manter o mutex do cliente.

## Protocolo e transações

Formato inalterado: `7e | versão:u8 tipo:u8 seq:u16 len:u16 payload CRC:u16 | 7e`.
Campos multibyte little-endian; bytes `7e` e `7d` no corpo/CRC são escapados com
`7d` e XOR `20`. Versão 1; CRC-16 CCITT-FALSE (poly 0x1021, init 0xffff,
sem reflexão/xorout). Payload até 256 bytes, frame codificado até 530 bytes;
timeout do parser 250 ms. PING comporta **255 bytes de dados**, pois a resposta
reserva um byte para status. O limite informado por GET_CAPS é o do frame.

| Comando | Tipo | Payload do pedido |
|---|---|---|
| PING / GET_INFO / GET_CAPS | `01/02/03` | Dados de echo / vazio / vazio |
| GET_DIAG | `04` | Página u8, 0 a 4 |
| ADV_START / ADV_STOP / BLE_STATE | `10/11/12` | Vazio |
| BLE_SEND | `13` | Sessão u16 + dados, até `min(data_max, 62)` |
| BLE_DISCONNECT | `14` | Sessão u16 |

Resposta usa tipo OR `80`, mesma sequência e status no primeiro byte. Status:
0 OK, 1 comando desconhecido, 2 comprimento inválido, 3 não pronto,
4 desconectado, 5 Notify desabilitado, 6 BUSY, 7 erro I/O, 8 sessão antiga.
GET_DIAG exibe os campos nomeados e valida versão/página/comprimento/quantidade.
As páginas 0–4 são snapshots independentes, não uma captura atômica conjunta.

Eventos independem da transação atual: `e0` estado BLE, `e1` RX (sessão u16 +
dados), `e2` TX_DONE (sequência do pedido u16, sessão u16, resultado u8,
erro SDK i32), `e3` overflow de controle. O menu exibe o estado E0 em hexadecimal;
BLE_STATE interpreta flags, sessão, MTU e limites. Flags 01=pronto,
02=advertising, 04=conectado, 08=Notify habilitado (bits combináveis).

Timeout de comando: dois segundos, sem retry automático. Respostas válidas
precisam coincidir em tipo e sequência; atrasadas, duplicadas ou inesperadas
incrementam contador e não completam outro pedido. Eventos continuam recebidos
enquanto se aguarda resposta. Sequência começa em 1, usa 65535 e volta a 1,
sem reutilizar a sequência que acaba de expirar no pedido seguinte. Limitação
inerente: um frame retido durante uma volta inteira das 65535 sequências ou
através de reset do Puppy pode ser indistinguível de um novo frame do mesmo
tipo/seq; não há época de boot no protocolo atual. Não se promete execução
exatamente uma vez para comandos que alteram estado.

## Menu e resultados esperados

| Opção | Operação / parâmetros |
|---|---|
| 1–3 | PING com `007e7dff`, GET_INFO e GET_CAPS |
| 4 | GET_DIAG, selecionar página 0–4 |
| 5 | PING contínuo: tamanho, repetições e intervalo |
| 6–8 | BLE_STATE, ADV_START e ADV_STOP |
| 9 | BLE_SEND, hex sem espaços; obtém sessão atual e exige CCC |
| 10 | BLE_DISCONNECT, sessão selecionável |
| 11 | Monitorar eventos por duração escolhida; `q` interrompe |
| 12 | BLE TX numerado: tamanho ≥4, tentativas, intervalo, PING opcional |
| 13 | PING binário até 255 bytes, contendo `00 7e 7d ff` |
| 14 | Truncado/CRC/escape inválido: timeout esperado + PING de recuperação |
| 15 | PING com eventos BLE simultâneos, mesmos parâmetros da opção 5 |
| 16 | Estatísticas locais UART1/parser/transações/eventos/TX_DONE |
| 17 | Enviar com sessão anterior: esperar status 8, sem retry |
| 18 | Vazão Puppy → peer: duração, tamanho, TX_DONE e relatório remoto |
| 19 | Vazão peer → Puppy: duração, tamanho, pacotes únicos e relatório |
| 0 | Reexibir menu, sem reiniciar nem alterar o ATB |

A opção 14 injeta falhas somente por seleção explícita, consome sequências
próprias e verifica timeout de transação antes do PING seguinte. Leva cerca de
seis segundos. Aumentos de timeout/CRC/formato nesse teste são intencionais;
coletar diagnósticos antes e depois e não compará-los com critérios de carga
sem falhas injetadas. PING contínuo para na primeira falha, registrando posição.

Opção 12: primeiros quatro bytes são contador u32 little-endian; demais bytes
seguem padrão dependente do contador. Exibe aceitos, BUSY, falhas, TX_DONE e
pendências. Se houve BUSY e todos os aceitos terminaram com sucesso, faz um
probe adicional na **mesma sessão**, sem reconectar. BUSY é rejeição explícita,
não perda de envio aceito. Não se garante atingir saturação: ela depende do
intervalo, console e parâmetros BLE. Não é um substituto do script Python
de validação remota. Pendências são acompanhadas por até sete segundos e
permanecem registradas caso falte TX_DONE; eventos posteriores podem resolvê-las.

Há três resultados diferentes: **BLE_SEND aceito**, **TX_DONE local** e
**dados recebidos na aplicação remota**. Apenas os dois primeiros são auditados
por esta aplicação. O usuário deve conferir os bytes no celular. TX_DONE
result=0 é sucesso local; resultados 1/2 são cancelamento por desconexão/CCC,
3 erro SDK, 4 timeout e 5 MTU. Falha/cancelamento não prova não entrega remota.

## Primeiro ensaio físico recomendado

1. Confirmar pads/ligação UART1 no esquema. Manter o firmware ATB já testado.
2. Gravar a aplicação no Puppy e abrir seu console UART0.
3. Selecionar **1**: esperar status 0, echo `007e7dff` e `PING PASS`.
4. Executar **2**, **3** e **4** nas cinco páginas (0–4); guardar o baseline.
5. Executar **5** com 1000 PINGs, 4 bytes, intervalo zero. Conferir opção **16**:
   zero novos timeouts, CRC, overflow e drops; sucesso/RTT reportados.
6. Executar **13**, depois **14**. Após as falhas intencionais, PING deve voltar
   a funcionar sem reset. Guardar novo baseline antes dos testes BLE.
7. Executar **7**, conectar nRF Connect a `PUPPY ATB1113` e habilitar Notify
   na característica TX. Consultar **6**: flags devem incluir 04 e 08.
8. Executar **9** com `007e7dff`: verificar aceitação, TX_DONE e bytes no celular.
   Com **11**, escrever na característica RX do ATB e conferir BLE_RX no Puppy.
9. Executar **15** enquanto envia Writes pelo celular. Depois **12** com dados
   numerados; repetir com PING intercalado. Conferir conteúdo remoto, não apenas
   TX_DONE. Executar **17** para rejeição de sessão antiga.
10. Desconectar/reconectar manualmente, verificar nova sessão e repetir **9**.
    Durante **12**, desabilitar Notify/desconectar para observar cancelamentos.
    Não tratar esses cancelamentos deliberados como sucesso de entrega.

Para resets independentes fora da aplicação, use os mecanismos físicos
conhecidos da placa. A opção 44 aciona GPIO22 do Puppy por meio da API pública
`atb_hw_reset()`, chama `atb_confirm_reset()` para invalidar jobs, parser,
sessões e caches locais, e faz PINGs limitados até confirmar que o ATB voltou a
responder. O cliente UART permanece inicializado; não é necessário reiniciar
o Puppy. O reset do ATB encerra os vínculos BLE e retorna as configurações
voláteis do coprocessador aos padrões.

## Validação executada e pendências

Em 31/10/2026, o build RISC-V foi executado com Zephyr 4.2.99 e SDK 0.17.4.
A compilação inclui `-Wall -Wextra -Werror` para a aplicação, gera ELF e imagem
MCUboot e confirma console/UART1 no device tree gerado. O build inicial, anterior
à extensão de vazão, ocupou
**58.336 bytes da região RAM de 256 KB (22,25%)**, incluindo a imagem carregada
em RAM e suas reservas estáticas. Não é uma medida de stack máxima ou de pico
de uso das filas. O detalhamento está em `build/zephyr/zephyr.map`.

Executar testes de host, da raiz do repositório:

```bash
bash riscv-summit/puppy-samples/atb1113_test/tests/run_host_tests.sh
```

Os testes novos passaram com AddressSanitizer/UndefinedBehaviorSanitizer:

- CRC conhecido `123456789` → `29b1`; framing/escaping com 257 tamanhos, 0–256.
- Capacidade insuficiente, corrupção CRC, escape inválido e recuperação.
- Eventos durante transação, tipo/sequência incorretos, duplicatas e respostas
  atrasadas; timeout no limite e recuperação sem reinicializar o parser inteiro.
- Wrap de sequência e de uptime u32; uso de chegada em vez de tempo de consumo.
- Transporte real da aplicação com driver simulado: callback inline, FIFO
  parcial, wrap dos rings, enqueue integral, overflow e erro de hardware.
- Geração dos nomes GET_DIAG e correspondência com o esquema local da biblioteca.

Na revisão autocontida de 03/11/2026, as regressões acima passaram também
em uma cópia isolada em `/tmp`, contendo somente a biblioteca e as duas
aplicações Puppy, sem a árvore do firmware ATB. Os builds `atb1113_test` e
`atb1113_demo` passaram para `poodle-toy-v1`. Isso verifica independência de
arquivos e compilação; não é uma nova validação física.

A regressão host do firmware ATB é uma suíte separada do projeto ATB1113
Coprocessor (`tests/run_host_tests.sh` na raiz daquele projeto); não é uma
dependência para compilar este Puppy. A suíte do ATB também passou na revisão
registrada em seu próprio relatório. Os testes
novos de host não executam o escalonador real do Puppy, o hardware uDMA, o menu
físico nem o BLE remoto. Latência das IRQs, margens de stack, filas sob carga,
baudrate/pads efetivos e recuperação de resets exigem medições na placa.

A perda intermitente do início da resposta após reabrir CP210x no WSL permanece
uma investigação separada. Este cliente mantém UART1 ativa durante todos os
testes; isso não demonstra, por si só, que aquela falha foi corrigida.

Referências cruzadas no projeto ATB1113 Coprocessor: `README.md`,
`docs/DIAGNOSTICS.md`, `src/main/puppy_protocol.c`,
`src/main/command_dispatcher.c` e `src/include/ble_service.h`. São arquivos do
outro projeto e, portanto, não são links relativos deste repositório.


## Dependência da biblioteca e regressão da extração

O CMake adiciona `../lib/atb1113` e vincula `atb1113`; os fontes do transporte,
protocolo e cliente saíram de `src/`. O Kconfig da aplicação inclui o da
biblioteca. Apenas `CONFIG_ATB1113_TEST_HOOKS=y` habilita injeções da opção 14
e o bypass de sessão da opção 17; a demo e futuras aplicações não precisam disso.
Estado, construção BLE_SEND/DISCONNECT, validação CCC/MTU e correlação de TX_DONE
pertencem à biblioteca. Menu/benchmark consomem eventos tipados, sem tabela de
jobs própria; tags distinguem dados e controles do benchmark.

A biblioteca admite callbacks ou fila, nunca ambos como consumidores
simultâneos. O menu permanece no modo fila. As páginas GET_DIAG 0–4 e os
rótulos continuam disponíveis; geração de nomes a partir do cliente Python
continua restrita ao build desta aplicação, não à biblioteca.

A opção 10 agora envia DISCONNECT vazio, compatível com o ATB existente;
antes enviava sessão no payload e seria rejeitada por comprimento. A sessão
esperada é checada localmente. Revalidar também essa opção no hardware.

Build de regressão fora da árvore:

```bash
source riscv-summit/.venv/bin/activate
cd riscv-summit/puppy-samples
CCACHE_DIR=/tmp/puppy-atb-ccache west build -p -b poodle-toy-v1 \
  -d /tmp/atb-lib-test-build atb1113_test
```

Em 02/11/2026, ambos os builds e a suíte de host passaram. Detalhes, arquivos
e limitações: [MIGRATION.md](MIGRATION.md). Antes de retomar aquisição ADC,
repetir o roteiro físico acima e as opções 18/19/35, preservando os relatórios
anteriores como referência. Esta extração não resolve a falha parcial nem a
divergência de temporização documentadas no início deste README.


## Gerenciamento de energia: novas opções 20–24

**Rebuild/gravação dos dois processadores são necessários nesta etapa.** O ATB
agora inicia DORMANT_IDLE, sem bt_enable/advertising. Os testes BLE exigem wake
explícito. O menu não desperta automaticamente; a opção 35 solicita BLE READY
e Notify/CCCD ativos antes de iniciar o benchmark.

1. Executar **22**: estado 1, UART_READY e init_calls=0 após reset do ATB.
2. Executar **1** ou **24**: PING/rejeição BLE não devem ativar stack.
3. Executar **20**: READY (3); repetir sem aumentar init_calls.
4. Executar **7**, conectar e habilitar Notify; repetir os testes 6/9/11/12/15,
   sessões e benchmarks 18/19 como antes.
5. Executar **21**: espera quiescência e confirma DORMANT pela biblioteca.
6. Executar **23**: ciclos wake/sleep, PING dormente, rejeição BLE e verificação
   de ausência de advertising automático. `q` interrompe. Termina dormente.

**22** exibe schema PM/contadores; o contrato está documentado no projeto
ATB1113 Coprocessor em `docs/POWER_MANAGEMENT_IMPLEMENTATION.md`.
Erro/timeout não significa sleep confirmado. Falha supervisionada de enable
mantém UART disponível e não dispara nova tentativa de bt_enable.
As regressões de host e os dois builds passaram; corrente, drain físico,
ciclos de hardware e stacks continuam pendentes.

## ADC integrado — opções 25–33

As opções 1–24 permanecem. Compilar/gravar também a nova imagem ATB com suporte
ADC; GET_CAPS deve incluir bit12. A integração nova ainda requer ensaio físico.

| Opção | Operação |
|---|---|
| 25 | Capacidades ADC |
| 26 | Configuração atual |
| 27 | Configurar máscara, clock/divisor, bias, SCAL, AVG por canal e prazos |
| 28 | ADC_START (somente após 20 PM_WAKE) |
| 29 | ADC_STOP; cancela aquisição e desativa |
| 30 | Ler uma entrada PoodleToy A0..A5 (0..5); a biblioteca traduz para LRADC |
| 31 | N scans, máscara decimal 1..63 e ordem crescente/inversa |
| 32 | Cancelar aquisição atual |
| 33 | Estado, progresso e último erro |

Sequência inicial: 22 PM_GET_STATE, 33 confirma ADC desabilitado; 20 PM_WAKE,
25, 26, opcional 27, 28, 30 e 31. SCAN retorna rapidamente ao menu; eventos são
exibidos enquanto se interage com o console. Por exemplo máscara 63 e N=10
produzem 60 resultados. Verificar DONE, contagens, lacunas/duplicados/ordem e
`complete`. Opção 4 agora permite página ADC 4, mantendo páginas antigas.

Referência externa recusada. Não alterar tensão aplicada antes de conferir
SCAL/IOVCC. Valores raw, sem mV; status diferente de zero é inválido. ADC_START
libera JTAG dos GPIO4/5, preservando outros bits, e reserva os seis pads.

Durante scan testar PING/BLE; para interromper usar 32, 29 ou 21 PM_SLEEP.
Depois de novo 20 PM_WAKE o ADC continua desabilitado até 28. Consumir eventos
continuamente: atraso acima de 5 s pode encerrar por backpressure. Enviar PM_SLEEP
com scan ativo deve publicar os resultados parciais e cancelamento antes de
confirmar a suspensão; se não conseguir parar/enviar, deve falhar explicitamente.

O perfil original foi validado no laboratório; nesta integração só houve testes
host e builds Puppy, sem flash. Conferir roteiro em
`samples/puppy_coprocessor/ADC_IMPLEMENTATION.md` no SDK.

## VAL-002 — recuperação após reset unilateral (opção 34)

A opção 34 não aciona resets. Ela orienta e registra duas sequências manuais:

- **A / reset do ATB:** captura baseline de PING, GET_INFO, GET_CAPS, PM,
  BLE, ADC e diagnósticos; executa PING repetido enquanto o operador reinicia
  somente o ATB; depois confirma o reset físico, chama `atb_confirm_reset()`
  (somente estado local) e repete as consultas. A biblioteca também observa o
  evento `BLE_INIT`, que cria uma nova geração e invalida jobs/caches antigos.
- **B / reset do Puppy:** a fase PRE acorda explicitamente o ATB e deixa BLE
  advertising ativo; após reiniciar somente o Puppy, a aplicação é iniciada de
  novo e a fase PÓS consulta protocolo, PM, BLE e ADC. O operador informa os
  valores `uptime_ms` e `build_id` impressos antes do reset para comparar a
  continuidade do ATB. A opção distingue advertising preservado de recuperação
  posterior por `BLE_ADV_START` explícito.

Salve a saída do console UART0 do Puppy nos dois lados do reset. A fase B é
intencionalmente dividida porque a reinicialização encerra a aplicação; não há
persistência adicional no Puppy. O procedimento e os resultados pendentes estão
registrados no relatório VAL-002 do workspace do coprocessador ATB1113.
