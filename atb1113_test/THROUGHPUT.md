# Testes de vazão Puppy ↔ celular

As opções **18 (Puppy → celular)** e **19 (celular → Puppy)** medem vazão
ponta a ponta com o firmware ATB existente. Não alteram o protocolo UART, seus
timeouts, os UUIDs GATT ou os comandos do coprocessador. Usam um pequeno
protocolo de aplicação **dentro do payload BLE** para numerar dados e trocar
relatórios. Não executar com uma aplicação de movimento/motores interpretando
esses mesmos dados.

## Preparação do celular

O nRF Connect sozinho não executa o protocolo de contagem. Foi incluído o peer
[throughput_peer.html](tools/throughput_peer.html), com
[JavaScript local](tools/throughput_peer.js), sem bibliotecas externas, sem MAC
fixo e sem envio de dados a servidores. Ele recebe notificações e envia
**Write Requests**, conforme suportado pelo GATT atual do ATB.

A página exige navegador que disponibilize `navigator.bluetooth` em contexto
seguro, e permissão do usuário para conectar. A disponibilidade depende do
navegador e da plataforma; se faltar suporte, a página informa a limitação.
Servir os dois arquivos juntos por **HTTPS confiável**, ou por localhost no
próprio dispositivo. HTTP com o IP de outro computador na rede não deve ser
usado como se fosse localhost. Não é necessário publicar a página publicamente.
Referência primária: [Web Bluetooth](https://webbluetoothcg.github.io/web-bluetooth/),
interfaces `requestDevice`, `startNotifications` e `writeValueWithResponse`.

Uma alternativa de desenvolvimento, **se houver Android/ADB disponível**, é
encaminhar uma porta do localhost do celular para o computador por USB. No
computador onde o ADB já reconhece o celular:

```bash
# A partir da raiz deste repositório; deixar este processo executando.
python3 -m http.server 8765 --bind 127.0.0.1 \
  --directory riscv-summit/puppy-samples/atb1113_test/tools
```

Em outro terminal desse mesmo computador:

```bash
adb devices
adb reverse tcp:8765 tcp:8765
```

Abrir `http://localhost:8765/throughput_peer.html` no celular, com um navegador
que ofereça Web Bluetooth. Em WSL, ADB e o servidor precisam efetivamente acessar
as portas do mesmo ambiente; o encaminhamento USB/ADB não foi validado aqui.
Para remover o encaminhamento ao terminar: `adb reverse --remove tcp:8765`.
Essas ferramentas são opcionais para hospedar o peer, não dependências do build.
Não foi verificada compatibilidade com um modelo específico de celular.

## Compilação

Rebuildar e gravar **somente o Puppy**; o ATB permanece com a mesma imagem.
No layout original:

```bash
source riscv-summit/.venv/bin/activate
cd riscv-summit/puppy-samples
west build -p -b poodle-toy-v1 atb1113_test -d atb1113_test/build
```

O build usa a biblioteca autocontida `lib/atb1113`; não requer checkout do
firmware ATB nem a variável `ATB_SOURCE`. A integração e a API estão descritas
em `lib/atb1113/README.md`. O build separado preserva os demais exemplos.

## Execução

1. Fechar a conexão do nRF Connect. Iniciar advertising pela opção 7 do Puppy,
   se necessário.
2. Na página, pressionar **Conectar ao ATB**, selecionar o dispositivo e aguardar
   confirmação de Notify habilitado. Ela própria habilita Notify; não manter
   outro cliente BLE conectado.
3. Selecionar **18** no Puppy, duração **30 segundos**, payload **20 bytes**.
   A sessão e o limite são consultados antes do ensaio. O teste inicia somente
   depois do READY do peer; ausência de peer termina como incompleto.
4. Aguardar resumo no console e na página. Repetir com **19** para o sentido
   inverso, mantendo a mesma conexão.
5. Salvar os resultados de ambos os lados. Para avaliar a maior vazão média
   observada, repetir cada direção pelo menos três vezes, mantendo distância,
   payload e parâmetros BLE; comparar máximo e variação entre execuções.

A página deve permanecer em primeiro plano e a tela ligada. Mudança para
segundo plano invalida o ensaio do peer. `q` no console interrompe o ensaio do
Puppy; se o celular estiver enviando, usar também **Desconectar/interromper**
na página para parar o produtor remoto. Após cancelamento, reconectar e esperar
os eventos anteriores antes de iniciar outro ensaio. Nenhuma interrupção ou
perda é ocultada por retries de transações UART.

Limites configuráveis: duração 1–120 segundos, payload de dados 13 até
`min(data_max, 62)` bytes. Os controles precisam de 20 bytes, portanto o teste
exige `data_max >= 20`. O limite de 65.535 pacotes por ensaio mantém a memória
estática limitada; se atingido no TX, a janela termina antes da duração pedida
com aviso. A aplicação informa o tempo real utilizado.

## Métricas e interpretação

- Pacotes únicos, duplicados, inválidos, fora de ordem e ausentes.
- Dados aceitos, BUSY, TX_DONE de sucesso/falha e jobs ainda pendentes.
- Bytes GATT recebidos e taxa média em B/s e kbit/s, com kbit=1000 bits.
- Taxa de dados úteis, descontando o cabeçalho de teste de 12 bytes.
- Deltas de erros UART/parser e perdas da fila de eventos; picos locais dos
  rings são acumulados desde boot, não exclusivos do ensaio.
- Sessão, payload e snapshot dos parâmetros de intervalo/latência/supervisão BLE.

As contagens detalhadas BLE_RX/TX_DONE da opção 16 pertencem aos testes antigos;
durante 18/19, os eventos são consumidos pelo auditor próprio de vazão. Os
totais de comandos/eventos do cliente UART continuam acumulados normalmente;
para os pacotes deste ensaio, usar seu resumo específico.

No sentido Puppy → celular, **Local TX_DONE** usa o intervalo desde o início
dos dados até a conclusão dos jobs de dados. O resultado separado **Recebido
pelo peer** usa o total validado no navegador e sua janela READY → recepção de
END. A janela remota inclui o handshake READY e o escoamento da transmissão;
é uma medida conservadora de ponta a ponta, não apenas tempo de rádio.
TX_DONE sem relatório remoto completo **não produz PASS**.

No sentido celular → Puppy, o navegador conta Writes ATT concluídos. O Puppy
mede sua janela anterior ao envio de GO → processamento de END, incluindo a
latência de controle e entrega UART. Usa somente pacotes numerados válidos e
únicos no numerador e compara com o total declarado em END. Retorna seus
resultados ao navegador; a página confirma os totais nas duas pontas.

`taxa = bytes recebidos × 1000 / duração_ms`. Não se somam taxas medidas em
relógios ou janelas diferentes. Os bytes do cabeçalho de teste entram na taxa
GATT, mas não na taxa útil; controles, overhead UART, CRC e escaping não entram
no numerador GATT. Por exemplo, payload GATT de 20 contém 12 bytes de cabeçalho
e 8 de dados úteis. Isso é essencial ao comparar com outros testes BLE.

BUSY rejeita um pacote antes da aceitação; o produtor TX mantém o mesmo índice
para a próxima tentativa. Não há retry após resposta UART ausente, pois a
aceitação ficou indeterminada. No sentido RX, um erro de Write Request termina
o peer com falha, sem presumir se o conteúdo atravessou todas as camadas.

PASS exige dados não vazios, contagens coerentes, ausência de perdas/duplicatas/
corrupção/reordenação, todos os jobs concluídos e nenhum novo erro UART ou
perda local de eventos. Desconexão, CCC desabilitado, relatório ausente,
transação UART expirada ou interrupção manual produzem FAIL/INCOMPLETO. Não
executar uma desconexão deliberada durante uma medição que se pretende comparar
como vazão estável. A falha UART anteriormente observada durante desconexão
continua pendente; este teste não tenta corrigi-la nem aumenta seus timeouts.

O resultado é o máximo médio **observado naquela configuração**, não o máximo
teórico do BLE. UART 115200 8N1, escaping, comandos/respostas, MTU, filas,
intervalo BLE, browser e sistema do celular podem limitar a taxa. O teste pode
usar o navegador também em outro computador, mas nesse caso identificar o
resultado como peer computador, não como celular. Não há duplex automatizado
nestas novas opções.

## Formato do payload de aplicação

Todos os inteiros são little-endian. Cabeçalho de 12 bytes:

| Offset | Campo |
|---|---|
| 0–1 | Magic ASCII `PT` |
| 2 | Versão 1 |
| 3 | Operação |
| 4–7 | Identificador u32 do ensaio |
| 8–11 | Sequência ou contador u32 |

Operações: START=1, READY=2, GO=3, DATA=4, END=5, REPORT=6, ERRORS=7.
Controles têm exatamente 20 bytes. DATA usa o tamanho selecionado.

| Operação | Campo 8–11 | Campo 12–15 | Campo 16–19 |
|---|---|---|---|
| START | Direção: 1 TX Puppy, 2 RX Puppy | Duração ms | Tamanho GATT |
| READY | 0 | 0 | 0 |
| GO | 0 | Duração ms | Tamanho GATT |
| DATA | Índice 0–65534 | Padrão de dados, não campo u32 | Continuação |
| END | Total enviado/aceito | Tempo ms | Tamanho GATT |
| REPORT | Total único recebido | Janela de recepção ms | Total esperado |
| ERRORS | Duplicados | Inválidos | Fora de ordem |

Para DATA, cada byte de offset `i >= 12` vale `(sequência + i) & 0xff`.
O bitmap de 8192 bytes permite identificar duplicatas e ausências sem heap.
Mensagens de outro identificador de ensaio/sessão são contadas como tráfego
alheio e não viram dados válidos. Não há alteração no framing ou dispatcher do
ATB: ele transporta esses bytes como qualquer outro payload de aplicação.

## Validação desta implementação

- Build real RISC-V para `poodle-toy-v1`, Zephyr 4.2.99/SDK 0.17.4: executado.
- Testes C com ASan/UBSan: codec/padrão, tamanhos 13–62, todas as 65.535
  sequências por tamanho, perda/duplicata/reordenação/corrupção e cálculo de taxa.
- Testes Node.js: codec do peer com vetor igual ao C; navegador/GATT simulados
  para handshake, notificações, Writes e relatórios nos dois sentidos, inclusive
  rejeição de cenário com perda. Node é opcional e não participa do firmware.
- Testes anteriores de protocolo/transações/transporte: preservados e executados.
- **Não executado:** teste físico destas opções, navegador BLE real, hospedagem
  no celular, radiofrequência ou medição real de vazão. A RAM adicional inclui
  o bitmap estático de 8 KB. Nenhum número de vazão de hardware é apresentado.


## Execução após extração da biblioteca

Menu e benchmark usam `atb1113.h`; sessões, CCC/MTU e correlação TX_DONE estão
em `../lib/atb1113`. Tags da biblioteca distinguem dados e controles do teste,
sem tabela duplicada de jobs no benchmark. Codec de teste, peer HTML/JavaScript,
fórmulas de taxa e marcos das janelas foram preservados e suas regressões de
host passaram. As opções 18/19 continuam disponíveis. Rebuild/gravação somente
do Puppy; o firmware ATB não mudou. A versão extraída precisa de nova execução
física antes de atribuir a ela os resultados históricos de vazão.

## B3 / VAL-010 — Puppy → ATB1113 → computador

A opção **35** reutiliza a implementação de throughput da opção 18 e oferece
escolha entre máximo throughput observado e intervalo limitado entre envios. Os
bytes DATA são gerados deterministicamente no Puppy e passam pela API pública
`atb_ble_send_session`, UART e Notify do ATB. O Central Python fica no conjunto
de ferramentas do projeto ATB1113 Coprocessor, em `tools/b3_ble_peer.py`; ele
valida o protocolo de aplicação PT, sequência e padrão de bytes. A ferramenta
BLE direta `ble_stress.py` não substitui este fluxo, pois seus modos TX enviam
BLE_SEND pelo host serial e não geram os dados no Puppy.

### Procedimento no computador

Instale Bleak no ambiente Python e use um diretório de saída novo. Exemplos a
partir da raiz do workspace:

```powershell
py -B samples\puppy_coprocessor\tools\b3_ble_peer.py `
  --address F4:4E:FD:5B:F3:C3 `
  --output-dir val010\B3\run_01
```

```bash
python3 -B samples/puppy_coprocessor/tools/b3_ble_peer.py \
  --address F4:4E:FD:5B:F3:C3 \
  --output-dir val010/B3/run_01
```

O script conecta como Central, habilita Notify e aguarda a opção B3. No Puppy:

1. Inicie advertising pela opção 7, se necessário; conecte o Central e aguarde
   “Notify habilitado”. Não mantenha outro Central conectado.
2. Selecione **35**. Informe duração de 1–120 s e payload GATT de 13 a
   `min(data_max, 62)` bytes.
3. Escolha política `0` para máximo throughput observado ou `1` para intervalo
   limitado; neste modo informe o intervalo mínimo em milissegundos.
4. Aguarde os resultados no console Puppy e no computador. O Central grava
   `events.jsonl` incrementalmente e `result.json` ao terminar.

### Métrica e limitações

O intervalo do Central vai do timestamp monotônico da primeira notificação DATA
até o timestamp da notificação END, após os envios terem drenado. O numerador
útil é `blocos únicos válidos × (payload GATT − 12 bytes)`; header, overhead
UART, CRC e escaping não entram. O relatório também inclui bytes GATT e o tempo
reportado pelo Puppy. `TX_DONE` comprova conclusão local do job BLE no ATB; a
contagem Python comprova recepção no Central.

São registrados run ID, tamanho, MTU exposto pelo Bleak, blocos ausentes,
duplicados, inválidos, fora de ordem, tráfego alheio e descartes da fila de
callbacks. Se o backend do Central não expuser MTU, esse campo fica nulo; o ATB
limita previamente o tamanho usando `data_max`. O B3 está PASS nos seis perfis
físicos registrados (payloads 13/20/62 em máximo throughput e taxa limitada a
100 ms, 30 s). Consulte `ATB1113_VAL010_B3_RESULTS.md` no projeto ATB1113
Coprocessor para os dados e a ressalva de MTU reportado pelo Windows.

## B4 / VAL-010 — computador → ATB1113 → Puppy

A opção **36** reutiliza o receptor e o codec PT da opção 19. O Puppy anuncia
START por Notify, o Central responde READY por GATT Write Request, e o Puppy
envia GO. Em seguida, o PC gera DATA determinístico e envia cada bloco pela
característica RX; o ATB encaminha cada Write como evento BLE_RX pela UART. O
Puppy valida sessão, sequência, tamanho e padrão dos bytes. Após receber END,
enfileirado depois dos DATA, o Puppy envia REPORT/ERRORS por Notify.

A métrica principal é calculada no Puppy entre o primeiro evento DATA recebido
e o evento END processado. Ela representa a vazão útil no receptor final, não a
taxa de submissão do PC.

O firmware GATT aceita **Write Request** e rejeita Write Without Response. A
resposta ATT de sucesso confirma que o ATB aceitou a escrita em sua fila RX,
não que o Puppy já processou os dados. A fila RX do ATB tem profundidade 8; se
cheia, o servidor responde `INSUFFICIENT_RESOURCES`. A fila de eventos da
biblioteca Puppy tem profundidade configurada 16. O app mede event drops e os
diagnósticos BLE RX `accepted/rejected`; perdas, overflow, erro ou relatório
incompleto reprovam o ensaio nominal.

### Procedimento físico B4

Build/gravação do Puppy são necessários para usar a opção 36. O firmware ATB
não precisa ser alterado. Confirme PM READY, inicie advertising e conecte o
Central com Notify habilitado antes do benchmark.

PowerShell, a partir da raiz do workspace:

```powershell
py -B samples\puppy_coprocessor\tools\b3_ble_peer.py `
  --mode b4 --address F4:4E:FD:5B:F3:C3 `
  --output-dir val010\B4\run_01
```

Linux:

```bash
python3 -B samples/puppy_coprocessor/tools/b3_ble_peer.py \
  --mode b4 --address F4:4E:FD:5B:F3:C3 \
  --output-dir val010/B4/run_01
```

O peer conecta, habilita Notify e aguarda START. No Puppy, use **20** (`PM_WAKE`)
e **7** (`ADV_START`) quando necessário; depois selecione **36** e informe
duração (1–120 s), payload (13–`data_max`), política e intervalo. O Central lê
os parâmetros do START recebido. Aguarde os relatórios dos dois lados e preserve
o console Puppy mais `events.jsonl`/`result.json` em um diretório novo.

`--wait-timeout` controla a espera por START (600 s por padrão). O pacing do PC
é um intervalo mínimo entre Write Requests; a latência de cada escrita pode
reduzir a taxa. O backend Windows pode informar MTU divergente; o script registra
esse valor, mas o teste verifica o envio e recebimento reais. O script não
retransmite uma escrita ambígua: interrupções ou erros são reportados e a
sequência/END detecta as lacunas. B4 passou os perfis físicos registrados;
consulte o relatório B4 para resultados e ressalvas.

## VAL-005/B6 — ADC → Puppy → BLE → computador

A opção 37 encaminha amostras reais do `ADC_STREAM` pelo Puppy usando a API
pública ATB1113, e então as envia como BLE Notify. O peer `b3_ble_peer.py`
reconstrói fragmentos, valida CRC/ordem/slots e exporta `adc_samples.csv`.
Consulte [B6_ADC_BLE.md](B6_ADC_BLE.md) para auditoria, formato, procedimento e
limitações. Quatro perfis físicos passaram funcionalmente: 20 ms por 30 s e
60 s (434 e 837 slots perdidos), 40 ms por 30 s (60 slots perdidos) e 60 ms
por 30 s (zero). A rodada de 60 s repetiu cerca de 13,6 deadlines perdidos por
segundo em 20 ms. Permanece divergência no contador peer de gaps de bloco. Zero
misses em 60 ms foi observado uma vez e não qualifica estabilidade prolongada.
Detalhes e limites estão em
`ATB1113_VAL005_RESULTS.md` no workspace ATB1113 Coprocessor.

## VAL-007 — UART + BLE Write + ADC Notify simultâneos

A opção **38** executa C1/C2/C3 com PING concorrente, BLE Write Request do
Central e ADC real encaminhado pelo Puppy como Notify. O peer é
`tools/b3_ble_peer.py --mode b7`. C1 (`run_03`), C2 (`run_01`) e C3 (`run_01`)
passaram em 30 s; C3 registrou 55 ADC missed deadlines, sem perda de transporte.
Consulte
`ATB1113_VAL007_RESULTS.md` no workspace ATB1113 Coprocessor para evidências e
comandos.
