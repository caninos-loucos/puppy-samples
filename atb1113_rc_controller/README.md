# ATB1113 RC Controller

Aplicação Zephyr independente para controlar por BLE um segundo Puppy/PoodleToy
que executa `atb1113_rc_car`. O controlador opera como BLE Central, lê os eixos
do joystick no ADC remoto do ATB1113 e lê um botão externo por GPIO. A buzina
é enviada no protocolo de controle, embora a versão atual do carrinho não tenha
um pino físico reservado para ela.

## Controles e comportamento

- VRx é conectado a A0 e VRy a A1. O ATB1113 mede os canais, usando a API
  pública `atb_adc_read()` da biblioteca Puppy.
- A aplicação faz reset físico do ATB1113, inicializa UART e confirma o boot
  com PING antes de usar BLE ou ADC.
- Seleciona Central, procura o nome exato `PoodleToy-Car` por scanning ativo,
  conecta e confirma o serviço GATT esperado por Discovery antes de habilitar
  os comandos.
- Transmite uma escrita GATT Write Request a cada 50 ms. Se uma operação BLE
  anterior ainda estiver pendente, esse período é descartado; a aplicação não
  acumula comandos antigos e lê novamente o joystick no próximo ciclo.
- Ao perder o link, volta a procurar o carrinho após um intervalo curto. Não há
  reconexão automática no firmware ATB1113; as tentativas pertencem a esta
  aplicação.
- A mistura diferencial usa `left = Y + X` e `right = Y - X`, normalizada para
  ±100. Assim, Y controla frente/ré, X modifica a curva e X com Y neutro produz
  rotação no próprio eixo.

Os limites de calibração, centro, zona morta e inversão estão no início de
`src/main.c` (`JOY_*`). O centro inicial de 32768 e extremos 0/65535 são
referências genéricas: ajuste-os à faixa real do joystick. `JOY_INVERT_Y=1`
define inicialmente o sentido positivo de Y como avanço; altere a constante se
a montagem indicar o sentido oposto.

O botão externo é ativo em nível baixo, com pull-up interno: ligue um contato a
D3 e o outro a GND. O debounce é de 20 ms. O botão SW integrado ao módulo
HW-504 não é usado.

## Mapeamento do controlador

| Conector | GPIO/periférico | Componente | Sinal |
|---|---|---|---|
| A0 | ATB1113 ADC, canal lógico A0 / LRADC2 | HW-504 VRx | Direção X |
| A1 | ATB1113 ADC, canal lógico A1 / LRADC1 | HW-504 VRy | Frente/ré Y |
| D3 | Puppy GPIO9 | Botão momentâneo para GND | Buzina remota, ativo baixo |
| 3V3 | Alimentação Puppy | HW-504 VCC | Alimentação do joystick |
| GND | Terra Puppy | HW-504 GND e botão | Referência comum |

O DTS declara A0–A5 como entradas do ADC do ATB1113; não são canais do ADC
integrado ao Puppy. A API traduz A0/A1 para LRADC2/LRADC1. A0/A1 devem receber
tensão dentro da faixa de entrada do ATB1113; o módulo do joystick deve ser
alimentado em 3,3 V.

```text
3V3 ───────────── HW-504 VCC
GND ───────────── HW-504 GND ───── botão ───── D3 / GPIO9
A0 / LRADC2 ───── HW-504 VRx
A1 / LRADC1 ───── HW-504 VRy
```

## Compilação

No diretório `riscv-summit`:

```sh
CCACHE_DISABLE=1 .venv/bin/west build -p -b poodle-toy-v1 \
  -d build/atb1113_rc_controller \
  puppy-samples/atb1113_rc_controller
```

O build inclui a biblioteca pública existente por `add_subdirectory`; não
modifica essa biblioteca nem o firmware ATB1113. Grave a imagem na PoodleToy
controladora usando o procedimento normal do projeto.
