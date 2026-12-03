# Especificação da API BLE Central Puppy

## Objetivo e compatibilidade

A integração expõe a seleção de papel, scanning, conexão e GATT Client já
implementados no firmware ATB1113 por meio da biblioteca singleton
`lib/atb1113`. Transporte UART, framing, CRC, sequências e a fila/callback já
existentes são compartilhados com Peripheral, ADC e PM. Não há uma biblioteca
Central separada, reconexão automática, conexão simultânea ou handles GATT
armazenados automaticamente.

As aplicações Peripheral existentes continuam no modo padrão após reboot e
não precisam selecionar modo. A API de modo mantém a distinção entre resposta
de aceite e conclusão por evento/consulta. Central e GATT exigem firmware com
suporte a esses comandos; `GET_CAPS` permite descobrir suporte antes de usá-los.

## Tipos públicos

`atb_ble_address` contém seis bytes na ordem convencional impressa e o tipo
`PUBLIC` ou `RANDOM`. `atb_ble_uuid` contém comprimento 2 ou 16 e bytes na
ordem wire little-endian. `atb_ble_uuid_from_string()` converte o formato curto
de 16 bits ou texto UUID canônico de 128 bits para essa forma;
`atb_ble_uuid_equal()` compara sem depender da endianidade da CPU. Não há
helper de formatação UUID para texto nesta versão.

Resultados de scan carregam operação, endereço/tipo, RSSI, tipo de anúncio,
conectabilidade, flags de truncamento, nome em bytes (UTF-8 não garantido), AD
bytes e seus comprimentos. A memória do evento é uma cópia temporária: callbacks
devem copiar dados retidos. Discovery fornece tipo, declaration handle,
intervalo de serviço ou value handle, propriedades e UUID. Em characteristic,
`handle` é declaration handle e `value_handle` é o campo `end_handle` entregue
pelo firmware. Descritores têm `handle` próprio. Read fornece fragmentos com
offset e tamanho; não acumula valores arbitrariamente grandes.

## Operações e semântica

As funções Central/GATT são chamadas em thread e retornam zero para aceite,
status remoto positivo ou `errno` negativo. Operações longas retornam um ID
de operação; aceitação UART não significa conclusão BLE. Eventos terminais
relacionam operation ID, sessão e status/ATT error. Timeout da espera local
não cancela operação no ATB. Write Without Response só confirma admissão e
conclusão local do envio, nunca confirmação remota.

O host deve selecionar Central explicitamente, iniciar scan explicitamente e
conectar pelo endereço/tipo selecionado. Scanning não é iniciado
automaticamente. Uma sessão deve ser obtida no evento CONNECTED/estado e
fornecida nas chamadas GATT. Disconnect, reboot, PM que encerra vínculo ou
troca de modo invalida a sessão e inscrições; nenhum scan, reconnect ou
subscribe é restaurado automaticamente.

Filtros de scan refletem o firmware: nome, UUID anunciado (2/16 bytes),
endereço/tipo, RSSI mínimo e conectabilidade. Filtros combinam por AND;
informação ausente não satisfaz o filtro correspondente. Intervalo/janela
usam unidades BLE de 0,625 ms e devem respeitar limites do firmware. Duração
zero significa contínua até STOP/limite/transição.

Discovery, Read, Write, WNR, Subscribe/Unsubscribe e MTU usam as capacidades
do firmware Stage 3. Há uma operação GATT host iniciada por vez, mas até três
subscriptions coexistem e entregam dados enquanto outra operação ocorre.
Read é incremental. MTU consultado é efetivo; payload ATT de operação de um
PDU é MTU−3. Os dados ainda estão sujeitos ao limite do comando UART e à
fragmentação que o firmware suporta. O CCCD/value handle é informado pelo
usuário. Capacidades de firmware ausentes retornam `ATB_UNKNOWN_COMMAND` ou
`ATB_NOT_READY`; a biblioteca não altera nem emula firmware.

## Eventos, callbacks e concorrência

Todos os eventos Central/GATT são tipos adicionais de `struct atb_event` e
usam exclusivamente `atb_event_get()` ou `atb_callback_set()`. A thread RX
valida e atualiza estado/caches antes de publicar; callbacks executam na
thread de dispatch, nunca na ISR/RX, e podem iniciar APIs síncronas. Eventos
retêm `wire_type`, sequência e payload para diagnóstico, além de campos
tipados. Ponteiros para evento e seus arrays valem só durante callback ou até
a próxima reutilização da estrutura recebida por `atb_event_get`; copiar para
reter. As limitações e saturação da fila são as já documentadas no README.

Uma transação UART é serializada pela biblioteca. Operações BLE assíncronas
continuam após a resposta inicial e não ocupam o mutex UART; PING, ADC e PM
podem transacionar entre os eventos. O ATB admite uma operação GATT de host por
vez. Aplicações devem continuar drenando a fila/callback e tratar eventos
terminais como fonte de conclusão. Uma sessão/geração incompatível é marcada
obsoleta e não é associada a uma conexão nova.

## API pública implementada

Header público: `atb1113.h` (inclui os tipos abaixo). Famílias:

- `atb_ble_get_mode`, `atb_ble_set_mode` existentes.
- `atb_central_scan_start`, `atb_central_scan_stop`.
- `atb_central_connect`, `atb_central_connect_cancel`,
  `atb_central_disconnect`, `atb_central_get_state`, `atb_central_get_diag`.
- `atb_gatt_discover`, `atb_gatt_read`, `atb_gatt_write`,
  `atb_gatt_write_no_rsp`, `atb_gatt_subscribe`, `atb_gatt_unsubscribe`.
- `atb_gatt_get_mtu`, `atb_gatt_exchange_mtu`, `atb_gatt_get_state`.
- `atb_ble_uuid_from_string`, `atb_ble_uuid_equal`.

Parâmetros detalhados constam nas declarações públicas. Configurações são
validadas localmente contra os limites conhecidos do protocolo. `result` e
saídas tipadas são opcionais quando indicado no header.

## Interação com Peripheral, ADC e PM

Peripheral continua com suas APIs e eventos existentes. Chamadas do papel
inativo são recusadas pelo firmware; a biblioteca valida sessão/estado sempre
que houver estado local suficiente, sem manter uma segunda máquina de estados
autoridade. ADC e PM continuam usando os mesmos locks, transporte e fila.
Sleep/wake não restaura conexão Central nem inscrições. Aplicações devem
consultar modo/estado e iniciar operações novamente após wake.

## Limites de versão

Compatibilidade Central requer os opcodes de modo `0x15/0x16`, Central
`0x17..0x1d`, GATT `0x27..0x2f`, eventos `0xe9..0xf4` e os bits de capacidade
correspondentes. Não há negociação automática de versão; leia `GET_CAPS` e
propague status de comando desconhecido. O framing v1 e payload máximo 256
bytes permanecem inalterados.
