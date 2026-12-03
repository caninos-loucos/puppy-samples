# ATB1113 Temperature Monitor

Aplicação Zephyr para a PoodleToy v1 que lê um AHT10 em I2C0 e envia a
temperatura por BLE Notify através do serviço GATT Peripheral já fornecido pelo
ATB1113. O firmware ATB1113 e a biblioteca pública `lib/atb1113` não são
modificados.

## Hardware

Conecte o AHT10 à alimentação compatível com o módulo, GND, SDA e SCL de I2C0.
Na configuração PoodleToy v1 usada por este projeto, I2C0 está a 100 kHz e usa
GPIO26/GPIO27. O endereço I2C de 7 bits é `0x38`; confira a pinagem e os
resistores pull-up da revisão física da placa antes de ligar o sensor.

O checkout Zephyr possui driver/binding para AHT20, mas não para AHT10. Como os
protocolos de inicialização e aquisição do AHT10 são específicos, esta aplicação
inclui uma cópia local da implementação I2C e da conversão já usadas em
`atb1113_ble_aht10`, sem declarar um nó Devicetree AHT20 incompatível e sem
depender dos arquivos de outra aplicação no build. O overlay habilita I2C0 e
UART1 do ATB1113.

## Build

No diretório `riscv-summit`:

```sh
CCACHE_DISABLE=1 .venv/bin/west build -p -b poodle-toy-v1 \
  -d build/atb1113_temperature_monitor \
  puppy-samples/atb1113_temperature_monitor
```

O artefato Zephyr fica em `build/atb1113_temperature_monitor/zephyr/`. Use o
procedimento normal de gravação da **PoodleToy**. Esta aplicação não grava o
ATB1113. Na inicialização, chama `atb_hw_reset()`, inicializa UART, confirma a
resposta a PING, solicita PM_WAKE, seleciona Peripheral, configura o nome
`PoodleToy-AHT` e inicia advertising.

## Aplicação para Windows/Linux

Requer Python 3.10 ou superior. Em um ambiente virtual:

```sh
python -m venv .venv
# Linux/macOS
. .venv/bin/activate
# Windows PowerShell: .venv\Scripts\Activate.ps1
python -m pip install -r python/requirements.txt
python python/temperature_monitor.py
```

Clique **Buscar BLE**, selecione `PoodleToy-AHT` e conecte. A aplicação habilita
Notify e consulta o período atual. Uma amostra é enviada logo após a habilitação
da inscrição. Escolha um período e pressione **Aplicar período**; o indicador
“Período confirmado” só muda ao receber a confirmação do ATB1113. O gráfico usa o
horário local do computador no recebimento, preserva o histórico ao mudar período
ou escala e só o remove com **Limpar histórico**.

## Protocolo GATT da aplicação

O serviço e as characteristics são os existentes no firmware ATB1113:

| Serviço/characteristic | UUID | Uso |
|---|---|---|
| Serviço | `7b3e0001-6a7b-4a1f-9e1b-5c9a21d01000` | Serviço do coprocessador |
| RX | `7b3e0002-6a7b-4a1f-9e1b-5c9a21d01000` | Write Request do computador |
| TX | `7b3e0003-6a7b-4a1f-9e1b-5c9a21d01000` | Notify para o computador |

Os inteiros multibyte são little endian. Cada mensagem cabe no payload ATT
padrão de 20 bytes:

| Direção | Mensagem | Formato |
|---|---|---|
| Puppy → computador | Temperatura | `01 temperature_centi_c:i16` |
| Computador → Puppy | Configurar período | `10 seconds:u16`, apenas 5, 30, 60, 300 ou 600 |
| Computador → Puppy | Consultar período | `12` |
| Puppy → computador | Período efetivo | `11 seconds:u16` |
| Puppy → computador | Erro | `7F operation:u8 error:u8` |

Uma mudança de período é confirmada depois de aceita e armazenada. O prazo da
próxima amostra é recalculado imediatamente a partir do momento da configuração;
a espera usa semáforo com timeout e não bloqueia o processamento BLE. Ao habilitar
Notify, o ATB agenda uma aquisição imediata. Se o link cair, as notificações
pendentes da sessão são descartadas e o advertising é retomado após a desconexão.

Os erros remotos usam os códigos: comprimento inválido (`1`), comando inválido
(`2`), período não permitido (`3`), falha de inicialização do sensor (`4`) e
falha de leitura (`5`). O conteúdo da notificação de erro é `operation` seguido
do código.
