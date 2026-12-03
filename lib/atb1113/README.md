# Cliente ATB1113 para Zephyr/Puppy

Biblioteca estática independente do menu e dos benchmarks. Não utiliza console,
`printk`, heap ou arquivos da aplicação `atb1113_test`. Usa o codec original do
firmware ATB, incorporado sem mudanças em `src/wire/`, sem depender da árvore
do firmware para compilar. Protocolo e timeouts
padrão preservados; ADC API v1 disponível. PM fase 1 usa idle com UART ativa.

## Integração em outra aplicação

Para uma aplicação irmã em `puppy-samples/minha_aplicacao`, após
`find_package(Zephyr REQUIRED ...)` e `project(...)` no CMake:

```cmake
add_subdirectory(../lib/atb1113 ${CMAKE_CURRENT_BINARY_DIR}/atb1113)
target_link_libraries(app PRIVATE atb1113)
target_sources(app PRIVATE src/main.c)
```

Criar `Kconfig` na aplicação:

```kconfig
mainmenu "Minha aplicacao"
source "Kconfig.zephyr"
rsource "../lib/atb1113/Kconfig"
```

Configuração mínima relevante em `prj.conf`:

```ini
CONFIG_SERIAL=y
CONFIG_UART_INTERRUPT_DRIVEN=y
CONFIG_UART_USE_RUNTIME_CONFIGURE=y
CONFIG_MAIN_THREAD_PRIORITY=10
CONFIG_MAIN_STACK_SIZE=4096
CONFIG_HEAP_MEM_POOL_SIZE=0
```

As opções específicas da placa/MCUboot devem seguir o projeto Puppy existente.
Console é opcional à biblioteca. Manter UART0 como console, caso habilitado.
No overlay da aplicação, para PoodleToy v1:

```dts
/ { aliases { atb-uart = &uart1; }; };
&uart1 {
    status = "okay";
    current-speed = <115200>;
};
```

Confirmar ligação física e pinmux na placa. UART1 Puppy em `0x1a102480` liga à
UART0 ATB: TX Puppy → RX ATB GPIO13; RX Puppy ← TX ATB GPIO12; GND comum e níveis
elétricos compatíveis. UART0 Puppy `0x1a102080` permanece console. A biblioteca
seleciona `DT_ALIAS(atb_uart)`, lê `current-speed` e configura 8N1, sem flow
control. Impede usar o nó do console como transporte. Não presume endereços
físicos na implementação; exige driver com API UART por interrupções e
configuração em runtime. Outra UART/placa exige overlay e validação do driver.

A biblioteca é **autocontida** em `puppy-samples/lib/atb1113/`. Não precisa
copiar headers do ATB para a aplicação nem possuir `samples/puppy_coprocessor`
para compilar. O parâmetro `ATB_SOURCE` não é mais necessário.

O codec preservado e o esquema de comunicação ficam em `src/wire/`, incluindo
as definições PM. O gerador `generate_diag.py` usa o header local de diagnóstico
para produzir `atb_diag_fields.h` e `atb_diag_names.h` no diretório de build;
não lê nem executa `tools/puppy_uart.py`. Ambos são exportados pelo target CMake.
A aplicação de testes usa os mesmos índices/rótulos, sem outra fonte externa.

Mudanças futuras do protocolo exigem revisão explícita da compatibilidade com
o firmware ATB; a comparação opcional está documentada em
[src/wire/README.md](src/wire/README.md). O firmware ATB não foi alterado nesta
separação. Não adicionar individualmente arquivos C ao target da aplicação.

Exemplos independentes: [Peripheral](../../atb1113_demo/README.md) e
[Central](../../atb1113_central_demo/README.md).

## Módulos e API pública

| Módulo | Responsabilidade |
|---|---|
| `src/atb_uart.*` | IRQ, rings estáticos, timestamps de chegada e estatísticas |
| `src/atb_protocol.*` | Transação, sequência e parser sobre codec original |
| `src/atb_client.*` | Serialização, threads RX/dispatch, fila e ciclo de vida |
| `src/atb_ble_model.*` | Estado tipado, sessões, gerações e eventos Central/GATT |
| `src/atb_central.c` | API tipada Central/GATT sobre o transporte compartilhado |
| `src/atb_mode.*` | Validação do estado e eventos de seleção do papel BLE |
| `src/atb_api.c` | Comandos públicos e validação dos payloads |
| `src/atb_pm.c` | API PM, transições e estado remoto confirmado/desconhecido |
| `src/wire/` | Codec preservado e esquemas UART/BLE/PM/diagnóstico locais |
| `include/atb1113.h` | Única interface normal para aplicações |
| `include/atb1113_test.h` | Hooks explicitamente habilitados para testes |

Funções públicas:

- `atb_hw_reset`, `atb_init`, `atb_confirm_reset`.
- `atb_ping`, `atb_get_info`, `atb_get_caps`, `atb_get_diag` (páginas 0–4).
- `atb_ble_get_state`, `atb_ble_cached_state`, `atb_ble_advertise`.
- `atb_ble_send`, `atb_ble_send_session`, `atb_ble_disconnect`.
- `atb_ble_get_mode`, `atb_ble_set_mode`.
- `atb_central_scan_start`, `atb_central_scan_stop`, `atb_central_connect`,
  `atb_central_connect_cancel`, `atb_central_disconnect`,
  `atb_central_get_state`, `atb_central_get_diag`.
- `atb_gatt_discover`, `atb_gatt_read`, `atb_gatt_write`,
  `atb_gatt_write_no_rsp`, `atb_gatt_subscribe`, `atb_gatt_unsubscribe`,
  `atb_gatt_get_mtu`, `atb_gatt_exchange_mtu`, `atb_gatt_get_state`.
- `atb_ble_uuid_from_string`, `atb_ble_uuid_equal`.

### Seleção do papel BLE

Após reset e `PM_WAKE`, o papel padrão é Peripheral; aplicações existentes não
precisam selecionar esse modo. `atb_ble_get_mode()` consulta `selected`,
`active`, `requested`, `phase`, `generation`, `transition_id`, `last_status` e
`last_error`. `atb_ble_set_mode()` aceita Peripheral ou Central e devolve o ID
da transição. O retorno `0` confirma apenas a aceitação; a conclusão vem por
`ATB_EVENT_BLE_MODE_CHANGED` ou `ATB_EVENT_BLE_MODE_FAILED`. Associe o evento
ao pedido por `transition_id`. Se o evento não chegar, consulte novamente
`atb_ble_get_mode()`. Os eventos usam a mesma política exclusiva de fila ou
callback dos demais eventos da biblioteca. Uma chamada para o modo já ativo é
idempotente e não gera evento.

Central implementa scan, conexão e GATT Client. Os papéis são mutuamente
exclusivos; a biblioteca não inicia scan ou reconexão automaticamente. Uma
resposta de comando informa aceite/rejeição, enquanto a conclusão BLE chega
por evento assíncrono. O modo selecionado é retido em sleep/wake e volta a
Peripheral após reset completo do ATB1113.

### Reset físico e inicialização do coprocessador

`atb_hw_reset()` aciona o reset físico ativo-baixo do ATB1113 pelo GPIO22 do
Puppy e configura a mux do pad 10 para GPIO. A função prepara o latch em LOW
antes de conectar a mux, mantém a linha em LOW por 200 ms e a libera
configurando o pino como entrada sem pull interno. O reset é
emulado como open-drain por software: a aplicação nunca dirige a linha para
HIGH, permitindo que o pull-up externo de 3,3 V compartilhe a linha com o botão
de reset. Chame a função em contexto de thread e antes de `atb_init()`.

Após `atb_init()`, aguarde o firmware ATB1113 responder a `atb_ping()` antes de
enviar outros comandos. Os exemplos Puppy fazem tentativas limitadas de PING e
encerram com erro se o coprocessador não ficar pronto; uma aplicação própria
pode seguir o mesmo padrão:

```c
int rc = atb_hw_reset();
if (rc != 0) {
    return rc;
}
rc = atb_init();
if (rc != 0) {
    return rc;
}
static const uint8_t ping[] = {0, 0x7e, 0x7d, 0xff};
for (unsigned int attempt = 0; attempt < 20; ++attempt) {
    rc = atb_ping(ping, sizeof(ping), NULL);
    if (rc == 0) {
        break;
    }
    k_msleep(250);
}
if (rc != 0) {
    return rc;
}
```

O bridge UART transparente também aplica o reset, mas usa uma espera fixa de
inicialização antes de abrir o fluxo de bytes; não pode enviar PING sem deixar
de ser transparente. A chamada não modifica o estado das UARTs da biblioteca.

### Scanning, conexão e GATT Client

`struct atb_central_scan_config` seleciona scan ativo/passivo, duração
(zero = contínua), intervalo/janela em unidades BLE de 0,625 ms, limite de
resultados e filtros opcionais por nome, endereço/tipo, RSSI mínimo, UUID
anunciado e conectabilidade. Filtros ativos combinam por AND; informação
ausente não satisfaz o filtro. Nome e AD são bytes, não UTF-8 garantido.
Advertising e scan response podem aparecer em resultados distintos.
`atb_central_scan_stop()` solicita parada e `SCAN_DONE` comunica o término.

Exemplo de seleção, scan e conexão:

```c
#include <atb1113.h>
static void on_event(const struct atb_event *e, void *user)
{
    (void)user;
    if (e->type != ATB_EVENT_CENTRAL) return;
    const struct atb_central_event *c = &e->value.central;
    if (c->kind == ATB_CENTRAL_EVENT_DEVICE_FOUND && c->connectable) {
        (void)atb_central_scan_stop(NULL);
        uint16_t op;
        (void)atb_central_connect(&c->address, 15, &op, NULL);
    } else if (c->kind == ATB_CENTRAL_EVENT_CONNECTED) {
        /* Use c->session para as chamadas GATT desta conexão. */
    }
}
/* Em thread: atb_init(); atb_callback_set(on_event, NULL);
 * atb_pm_wake(NULL, NULL);
 * uint32_t transition;
 * atb_ble_set_mode(ATB_BLE_MODE_CENTRAL, &transition, NULL);
 * Aguarde BLE_MODE_CHANGED antes de iniciar scan explicitamente. */
```

`DEVICE_FOUND` inclui endereço/tipo, RSSI, advertising type, conectabilidade,
truncamento e tamanhos dos dados. Acesse bytes com
`atb_central_event_name()`/`atb_central_event_data()`; ponteiros valem somente
durante o callback ou vida do evento recebido. `atb_central_get_state()` e
`atb_central_get_diag()` recuperam estado e contadores.

Discovery publica resultados incrementais por `GATT_RESULT` e termina com
`GATT_DONE`. Em characteristic, `handle` é o declaration handle e `end_handle`
é o value handle conforme o firmware. Para serviço, start/end delimitam o
serviço; para descritor, `handle` é o handle do descritor. UUID tem 2 ou 16
bytes em little-endian de wire; `atb_ble_uuid_from_string()` aceita UUID curto
de 4 dígitos hex ou UUID canônico de 128 bits.

`atb_gatt_read()` entrega fragmentos com offset por eventos `GATT_READ_DATA`;
a aplicação decide se os agrega. Write Request tem conclusão/status ATT.
Write Without Response confirma somente a admissão/conclusão local, não o
recebimento remoto. O tamanho máximo de escrita da API é 248 bytes, também
limitado pelo MTU e firmware. O ATB admite uma operação GATT de host por vez e
até três inscrições simultâneas. Subscribe recebe value handle, CCCD e modo;
Notifications/Indications chegam continuamente, inclusive durante outra
operação GATT.

`atb_gatt_get_mtu()` consulta MTU atual e `atb_gatt_exchange_mtu()` solicita
negociação; o resultado vem por evento. Consulte MTU por sessão: não há valor
negociado garantido. Para um PDU ATT, payload típico é MTU−3 e permanece
sujeito aos limites do firmware/UART.

Callbacks rodam na thread dispatch, não na thread UART RX/ISR, e podem chamar
APIs síncronas. Mantenha-os curtos: não espere neles por um evento que só será
entregue pelo mesmo callback. Copie dados que precisarem sobreviver ao evento.
Desconexão, mudança de modo ou PM que encerre o vínculo invalida sessão e
inscrições; wake não restaura conexão, scan ou subscribe.

`GET_CAPS` bit `ATB_CAP_BLE_MODE` identifica seleção de papel. Os bits
`ATB_CAP_BLE_CENTRAL_SCAN`, `ATB_CAP_BLE_CENTRAL_CONN`,
`ATB_CAP_BLE_GATT_DISCOVERY`, `ATB_CAP_BLE_GATT_READ`,
`ATB_CAP_BLE_GATT_WRITE`, `ATB_CAP_BLE_GATT_SUBSCRIBE` e
`ATB_CAP_BLE_GATT_MTU` representam os recursos efetivos. Verifique capacidades
antes de usar firmware antigo; o transporte e os opcodes continuam internos.
- `atb_event_get`, `atb_callback_set`.
- `atb_ble_pending`, `atb_events_pending`, `atb_stats_get`, `atb_uart_stats_get`.

`atb_result` opcional informa sequência, RTT, status, geração e dados sem o byte
de status. Retorno zero significa sucesso; positivo é status ATB (ou rejeição
local equivalente); negativo é errno local. `sent=false` distingue preflight
local de resposta do firmware. Em erro negativo, não consumir saídas tipadas
como válidas. `-ENODEV`: inicializar; `-ENODATA`: consultar BLE_STATE;
`-EINVAL/-EBADMSG`: argumento/esquema inválido; `-EBUSY`: espera por exclusão
expirou; `-ETIMEDOUT`: resultado remoto indeterminado; `-ECONNRESET`: INIT
observado durante transação. `ATB_BUSY` é rejeição explícita, sem retry automático.

```c
#include <atb1113.h>
static void evento(const struct atb_event *e, void *user)
{
    (void)user;
    if (e->type == ATB_EVENT_RX) {
        /* Processar e->value.rx.data[0..length), ou copiar para fila própria. */
    }
    if (e->type == ATB_EVENT_TX_DONE) {
        /* receipt.tag identifica o envio; verificar matched e result. */
    }
}
/* Em thread: verificar todos os retornos na aplicação real. */
/* atb_init(); atb_callback_set(evento, NULL); */
/* atb_ble_advertise(true, NULL); */
/* struct atb_ble_state s; atb_ble_get_state(&s, NULL); */
/* atb_ble_send(payload, tamanho, tag_da_aplicacao, NULL, NULL); */
```

Envio normal usa a sessão em cache e verifica conexão, CCC e `data_max` sob
lock antes de admitir o comando. Cache é atualizado pelas respostas/eventos,
mesmo sem consumidor. Consultar estado inicialmente; não montar frames ou
prefixo de sessão. Mudança entre leitura inicial e envio pode produzir rejeição
de sessão: consultar novamente. `send_session` permite intenção explícita.
Limite local 62 bytes e limite negociado MTU−3 devem ser respeitados; sem
fragmentação automática. `disconnect(expected_session)` verifica sessão
localmente e envia payload vazio, conforme firmware atual. Essa verificação
não é uma operação atômica remota: o protocolo não transporta sessão nesse
comando. Corrige o antigo menu que enviava dois bytes incompatíveis.

## Eventos, callbacks e filas

Eventos tipados: estado (inclui reason, flags, sessão, CCC/MTU), RX, TX_DONE,
overflow remoto e invalidação local por reset conhecido. Dados são copiados;
nenhum ponteiro para ring/ISR é exposto. Bytes brutos no evento servem apenas
para diagnóstico/apresentação avançada.

Por padrão, **uma única thread consumidora** chama `atb_event_get`. Ao registrar
um callback, a mesma fila passa a ser consumida exclusivamente pela thread de
dispatch: leituras manuais retornam `-EBUSY`. Não há fan-out nem cópia duplicada.
Eventos já enfileirados seguem ao novo modo; trocar enquanto houver leitor
bloqueado retorna `-EBUSY`. Remover com `atb_callback_set(NULL, NULL)` aguarda o
callback ativo terminar antes de liberar `user`; eventos remanescentes ficam
para a fila. Um getter que descarta RX obsoleto pode retornar vazio antes do
prazo solicitado; repetir a espera conforme política da aplicação.

Callback executa na thread dedicada (prioridade 6, stack 4096), **nunca na ISR
ou thread RX**. Pode executar comando síncrono: nenhuma trava de transação ou
estado está mantida durante a chamada. Não pode registrar/remover callback
nesse contexto (`-EDEADLK`); não pode consumir a fila (`-EBUSY`). Deve ser curto,
sem espera indefinida. A barreira de remoção espera seu término. O ponteiro de
evento vale somente durante a chamada; copiar dados para retenção posterior.
Não destruir `user` antes de remover. Aplicação define sua própria fila caso
precise distribuir eventos para vários consumidores.

Fila cheia descarta o evento novo e incrementa `event_drops`, sem bloquear RX.
Estado e jobs são atualizados antes da entrega; portanto job pode estar
concluído internamente mesmo que seu evento tenha sido perdido. Monitorar
contadores, não inferir entrega somente de `pending==0`. Eventos RX antigos
são filtrados na recepção e novamente na entrega se sessão/geração mudou.
TX_DONE de sessão anterior continua entregue se necessário para concluir um
job antigo; campos `receipt`, `matched` e `stale` distinguem associação.

## Concorrência e ciclo de vida

Singleton, UART exclusiva e sem deinit/reconfiguração após início. Inicialização
serializada; repetição bem-sucedida é no-op; falha UART permite nova tentativa
sem criar threads duplicadas. APIs são para contexto de thread. Não há alocação
dinâmica. Múltiplas threads podem comandar: uma transação no fio por vez, mutex
com herança de prioridade; estado protegido por outro mutex, sem callbacks sob
essa trava. Espera pelo mutex e pela resposta são separadamente limitadas a
2000 ms por padrão: chamada concorrente pode levar aproximadamente 4 s.

RX prioridade 4 deve preemptar emissores; main 10 e dispatch 6 são padrões.
Asserções verificam main/RX/dispatch; outras threads da aplicação também devem
respeitar essa relação. Não executar laço sempre pronto com prioridade maior
que RX. RX bloqueia no semáforo quando ociosa. Seções IRQ preservadas do
transporte protegem rings e cópia TX até 530 bytes; aferir latência no hardware.
A ISR não executa parser/callback. Timestamp por byte armazena observação do
lote drenado da FIFO, não instante elétrico individual.

Sequências 1..65535; respostas atrasadas/incompatíveis contam `unexpected`.
Codec preserva recuperação CRC/escaping e timeout parcial 250 ms. Reservas de
TX são criadas antes do envio: TX_DONE pode preceder resposta de aceite e
retornar antes da chamada terminar. Usar `tag` previamente escolhido, não uma
tabela criada depois da resposta. Slots locais: oito; reserva com sequência
pendente repetida após wrap é rejeitada BUSY. Protocolo não tem boot-ID remoto;
uma resposta extremamente atrasada após volta completa das sequências é
intrinsecamente ambígua.

Aceite BLE_SEND, TX_DONE e entrega na aplicação remota são três etapas distintas.
Timeout de comando mantém reserva, pois pode ter sido aceito. Não repetir
cegamente: duplicação remota é possível. Em desconexão/CCC, aguardar conclusões
ou cancelamentos do ATB. Não expirar jobs localmente nem aumentar timeouts para
esconder falhas. Oito resultados indeterminados podem bloquear novos envios;
necessitam diagnóstico e recuperação explícita.

INIT recebido invalida cache/jobs, avança geração local, limpa eventos pendentes
e interrompe comando ativo com `-ECONNRESET`. `invalidated_jobs` informa perda
de conclusões. Um reset pode não ser observado se INIT se perder; não há
detecção infalível de reboot nem GPIO presumido. Após **reset físico confirmado**,
`atb_confirm_reset` invalida estado/jobs e parser, preserva sequências e produz
LOCAL_RESET. Não reinicia hardware, não deve ser usado como retry arbitrário
e não garante remover bytes antigos ainda no caminho físico. Revalidar PING,
identificação e BLE_STATE antes de novos envios. Sem watchdog automático.

## Limites e validação

Rings RX/TX 1024 bytes; RX inclui 1024 timestamps u32. Fila padrão 16 eventos
completos; oito recibos TX; stacks RX3072/dispatch4096. Heap zero. Profundidade,
prioridades e timeout configuráveis pelo Kconfig. Imagens de teste e demo
compiladas em 02/11/2026 para `poodle-toy-v1` com Zephyr 4.2.99/SDK 0.17.4.
Tamanho final e comandos estão em [MIGRATION.md](../../atb1113_test/MIGRATION.md).

Executando da raiz do repositório Puppy Samples:

```bash
bash atb1113_test/tests/run_host_tests.sh
# Ou apenas regressões novas da biblioteca:
bash lib/atb1113/tests/run_host_tests.sh
```

Host usa implementação real de API/modelo/transações e UART/Zephyr simulados,
com ASan/UBSan e pthreads; não mede prioridades/latência do scheduler real.
Testes antigos cobrem separadamente transporte IRQ, inline callback, FIFO parcial,
rings, CRC, sequências, recuperação e benchmark C/JavaScript. Builds demonstram
integração CMake de duas aplicações. **Extensão PM ainda sem validação física**:
repetir todos os menus, duplex, cancelamentos, resets independentes, concorrência
e carga prolongada. Investigações de frame UART parcial e divergência temporal
no Puppy continuam abertas; extração não é correção dessas falhas.


## Ciclo de vida PM — fase 1

A extração UART/BLE anterior foi exercitada nas 19 opções do menu pelo usuário.
A extensão de energia atual precisa de nova validação física e da nova imagem
ATB. `atb_init()` só inicializa o cliente; não habilita BLE.

```c
struct atb_pm_state pm;
int rc = atb_pm_wake(&pm, NULL); /* READY apenas após enable BLE */
if (!rc) {
    rc = atb_ble_advertise(true, NULL); /* sempre explícito */
}
/* Consumir RX/TX_DONE por callback ou fila como antes. */
/* Ao terminar: atb_pm_sleep(&pm, NULL); */
```

API: `atb_pm_wake`, `atb_pm_sleep`, `atb_pm_get_state`, `atb_pm_cached_state`.
Wake/sleep aceitam saídas opcionais; GET_STATE exige estrutura.
`confirmed` distingue estado remoto observado de expectativa local após
falha/timeout. Os 18 valores têm índices nomeados por `enum atb_pm_counter`.
Capacidade PM: `ATB_CAP_PM` (bit11); consultar antes de usar firmware antigo.

Somente uma transição local por vez; concorrente recebe -EBUSY. PING não altera
PM. BLE é bloqueado quando PM conhecido não está READY ou está indeterminado.
Os mesmos locks/transações/threads RX existentes são usados. A API não repete
WAKE/SLEEP automaticamente e não chama `atb_confirm_reset` após sleep.

Sleep acompanha ACK ARMING com consultas até DORMANT, preservando timeout
normal de cada transação e retorno de erro se a drenagem abortar. Não confundir
ACK com WFI medido. Uma perda de resposta exige reconciliação por GET_STATE.
Callbacks e fila continuam exclusivos; jobs/eventos não são apagados como se
sleep fosse reboot. DRAIN_UNVERIFIED sinaliza limite da confirmação UTBB.

Descrição do protocolo, concorrência, prazos e limitações:
Referência cruzada: no projeto ATB1113 Coprocessor, consulte
`docs/POWER_MANAGEMENT_IMPLEMENTATION.md` para o contrato PM e os resultados
funcionais mais recentes.

## SARADC — API v1

Headers públicos `atb1113.h` e `atb_adc_types.h`. A biblioteca não depende do
firmware para build; o teste integrado opcional liga o serviço remoto real.
Operações: `atb_adc_get_caps`, `atb_adc_get_config`, `atb_adc_configure`,
`atb_adc_get_status`, `atb_adc_start`, `atb_adc_stop`, `atb_adc_read`,
`atb_adc_scan`, `atb_adc_cancel`, `atb_adc_result_error`.
Canais públicos 0..5 representam as entradas PoodleToy A0..A5 e máscaras usam
essa mesma numeração. A biblioteca traduz automaticamente seleção, máscaras,
configuração AVG/SCAL e identificadores retornados para a numeração física
LRADC usada no protocolo UART e no firmware ATB1113:

| API Puppy | Canal físico ATB1113 |
|---|---|
| A0 (0) | LRADC2 |
| A1 (1) | LRADC1 |
| A2 (2) | LRADC0 |
| A3 (3) | LRADC4 |
| A4 (4) | LRADC5 |
| A5 (5) | LRADC3 |

Aplicações que usam a API pública não devem aplicar uma segunda tradução.
O conteúdo bruto de `struct atb_result` continua sendo o payload recebido no
fio; use os modelos ADC tipados para obter canais em numeração A0..A5. Máscaras
são convertidas bit a bit. Por exemplo, A0+A1 (`0x03`) vira `0x06` fisicamente;
A0+A2 (`0x05`) permanece `0x05` por coincidência. Os resultados de SCAN mantêm
a ordem física de aquisição (ascendente ou inversa conforme `reverse`); o
campo `sample.channel` identifica cada entrada lógica e as amostras não são
reordenadas.

Configurar somente desabilitado.
PM_WAKE não inicia ADC. Referência externa não suportada.

```c
struct atb_pm_state pm;
struct atb_adc_status status;
struct atb_adc_sample sample;
int rc = atb_init();
if (!rc) rc = atb_pm_wake(&pm, NULL);
if (!rc) rc = atb_adc_start(&status, NULL);
if (!rc) rc = atb_adc_read(0, &sample, NULL); /* A0, automaticamente LRADC2; valor raw */
/* Verificar rc; parar explicitamente ou usar PM_SLEEP, que cancela e desativa. */
```

SCAN retorna ID e total rapidamente; eventos `ATB_EVENT_ADC_BLOCK` e
`ATB_EVENT_ADC_DONE` são tipados, incrementais e contêm status/índices/contagens.
Não alocar buffers proporcionais a N. Usar a mesma fila ou callback exclusivo
já registrado, sem outro consumidor. A biblioteca envia ACK por bloco após
retorno do callback ou antes de `atb_event_get` retornar; não bloquear callback
esperando o evento final. Consumir eventos em menos de 5 s; caso contrário a
operação termina com erro explícito de transporte. No modo fila verificar
`value.adc_block.ack_error`. ACK idempotente tem uma repetição limitada após
 timeout; START/SCAN não possuem retry automático. Timeouts deixam resultado
remoto indeterminado: consultar status antes de decidir repetir.

`ADC_DONE.complete` confirma integridade observada pela biblioteca, não entrega
BLE. `transmitted` remoto significa admissão no ring UART, não entrega à
aplicação. IDs são válidos dentro do boot; após reset conhecido usar
`atb_confirm_reset()` e consultar o estado novamente. Configuração é preservada
em RAM entre ciclos PM, mas recursos ADC não são reativados pelo wake.

Especificação de protocolo e bancada relacionada: projeto ATB1113 Coprocessor,
`docs/ADC_IMPLEMENTATION.md`. Esse documento pertence ao outro projeto; a
biblioteca Puppy permanece compilável sem esse checkout. Testes locais:
`bash tests/run_host_tests.sh`.

### ADC streaming

`atb_adc_stream_start(channel, period_us, avg, transmit, &start, result)`
envia `ADC_STREAM_START` (0x3A). O canal público vai de 0 (A0) a 5 (A5), o período de 500 a
60000 µs e `avg` é a codificação 0 (uma amostra) ou 1 (quatro amostras).
O ADC deve estar habilitado e configurado para HOSC/2/32, divisor /1.
Esse intervalo é o limite aceito pela API/protocolo, não a faixa validada como
operação sustentada. VAL-011 validou no ATB direto LRADC2/AVG4 com TX e
`period_us >= 20000` (50 Hz nominal). Períodos menores ficam fora do envelope
operacional; essa evidência não cobre o caminho Puppy/BLE. Consulte o projeto
ATB1113 Coprocessor, `docs/ADC_STREAMING.md` e `ATB1113_VAL011_RESULTS.md`.
`atb_adc_stream_stop(&stats, result)` (0x3B) interrompe o stream e retorna
as estatísticas. `atb_adc_stream_stats(&stats, result)` (0x3C) as consulta
sem interromper. Os erros seguem a mesma convenção das demais APIs.

Cada `ADC_EVENT_STREAM_DATA` (0xE6) recebido gera
`ATB_EVENT_ADC_STREAM_BLOCK`. `value.adc_stream.block` contém ID do stream,
sequência do bloco, primeiro slot, contagem, valores raw de 16 bits e o slot
reconstruído de cada amostra. O evento também informa lacunas, duplicação e
ordem incorreta observadas pela biblioteca. O formato UART não contém canal
no evento; `block.channel` vale 0xFF, e o chamador deve associar o canal
configurado ao ID do stream. O estado de continuidade reinicia após um START
confirmado ou reset do modelo.

O callback da biblioteca é chamado na thread de despacho, fora do RX UART.
Copie o bloco para uma fila limitada e retorne rapidamente; não envie Notify
ou execute transações síncronas ali. A fila de eventos da biblioteca também
é limitada. Consulte `atb_stats_get().event_drops` para detectar saturação;
blocos descartados pela fila não são retransmitidos. A aplicação consumidora
deve comparar ID, sequência e slots e manter seu próprio contador de descarte.

## Auditoria conservadora de 06/11/2026

API pública, locks, callbacks/fila, prioridades e prazos preservados. A revisão
corrigiu apenas validação ADC: payload inválido não instala um ID de aquisição;
READ com canal/status contraditório retorna EBADMSG; DONE com cancelamento,
estado de erro ou amostra inválida não é marcado como completo. O schema privado
de capacidades foi sincronizado com o bit ADC já anunciado pelo firmware.

A comparação opcional `tests/check_wire_compatibility.py` cobre páginas 0..4 e
ADC, além do codec/BLE/PM. A regressão do verificador usa fixtures locais; o build
da biblioteca continua independente da árvore do firmware. APIs públicas sem
uso nas duas aplicações atuais foram mantidas para consumidores externos.

## Nome anunciado BLE

O firmware anuncia `PoodleToy` após reset. A aplicação Puppy pode configurar
um Complete Local Name de 1 a `ATB_BLE_NAME_MAX` (26) bytes ASCII imprimíveis:

```c
struct atb_result result;
int rc = atb_ble_set_name("PoodleToy-01", &result);
char current_name[ATB_BLE_NAME_MAX + 1];
size_t current_name_length;
rc = atb_ble_get_name(current_name, sizeof(current_name),
                      &current_name_length, &result);
```

O nome fica apenas em RAM no ATB1113, permanece durante mudanças de modo e
PM_SLEEP/PM_WAKE lógico e volta a `PoodleToy` após reset. Se o advertising
Peripheral estiver ativo, o firmware atualiza os dados sem pará-lo. Uma falha
de atualização retorna erro e não confirma o novo nome.

`atb_ble_get_name(buffer, capacity, &length, &result)` consulta o valor
configurado. O buffer deve comportar `length + 1` bytes; em caso de espaço
insuficiente a função retorna `-ENOSPC`, sem truncar. As funções verificam o
bit `ATB_CAP_BLE_DYNAMIC_NAME` de `GET_CAPS` e retornam `-ENOTSUP` em firmware
antigo. Erros locais são negativos (`errno`); status remoto permanece positivo
e é disponibilizado em `result->status`.

O nome configurado é somente o nome do advertising. O atributo GATT GAP Device
Name `0x2A00` permanece `PoodleToy`; não há escrita em NVRAM/Flash. Para
configurar antes de anunciar, chame `atb_ble_set_name()` durante a inicialização
da aplicação e depois selecione Peripheral/inicie advertising.
