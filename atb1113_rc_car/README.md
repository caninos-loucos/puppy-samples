# ATB1113 RC Car

Aplicação Zephyr independente para transformar uma PoodleToy em carrinho BLE
Peripheral. Ela anuncia `PoodleToy-Car`, recebe comandos GATT Write Request
através do serviço Peripheral já existente no ATB1113 e controla um TB6612FNG.
Não requer alteração no firmware do ATB1113 ou na biblioteca `lib/atb1113`.

## Hardware e controle

O TB6612FNG controla os dois motores DC. PWMA e PWMB usam PWM por hardware a
20 kHz; AIN1/AIN2 e BIN1/BIN2 definem o sentido. Configure
`MOTOR_LEFT_INVERT`/`MOTOR_RIGHT_INVERT` (em `src/main.c`, se necessário durante
a montagem) para inverter cada motor individualmente.

O buzzer está no protocolo e no estado lógico do firmware Puppy: o comando
remoto é validado e acompanhado, mas **nenhuma saída física foi atribuída ao
buzzer nesta versão**. A PoodleToy continuará dirigindo os motores sem acionar
um buzzer externo. O protocolo mantém o campo para permitir que uma revisão
posterior adicione a saída sem mudar o formato BLE.

No boot, as entradas do driver e STBY são configuradas inativas antes do PWM;
PWM inicia em zero. STBY só sobe após um comando válido neutro. Depois de uma
conexão ou perda do watchdog, o carrinho exige que o joystick volte ao neutro
(ambos os motores dentro de ±5 e buzina solta) antes de rearmar.

O watchdog de 500 ms só é renovado por pacote novo, íntegro e com versão,
comprimento, valores e sequência válidos. Ao expirar, os PWMs vão a zero,
direções ficam em coast e STBY é desabilitado. Uma desconexão também desabilita
STBY imediatamente e a aplicação retoma advertising. A troca de sentido passa
por PWM zero e 20 ms de intervalo antes de aplicar a direção oposta.

## Mapeamento do carrinho

| Conector | GPIO/periférico | TB6612FNG ou carga | Sinal |
|---|---|---|---|
| D3 | Puppy GPIO9 | AIN1 | Direção motor esquerdo |
| D4 | Puppy GPIO24 | AIN2 | Direção motor esquerdo |
| D6 | PWM1, canal 2 / GPIO11 | PWMA | Velocidade motor esquerdo |
| D7 | Puppy GPIO12 | BIN1 | Direção motor direito |
| D9 | Puppy GPIO14 | BIN2 | Direção motor direito |
| D8 | PWM2, canal 0 / GPIO13 | PWMB | Velocidade motor direito |
| D10 | Puppy GPIO5 | STBY | Habilitação do driver |
| — | — | Buzzer ativo externo | Sem saída física nesta versão |

As rotas PWM vêm do driver Puppy: `pad = 4 * pwm_id + channel + 5`. PWM1/2 são
os controladores declarados para a PoodleToy v1. D5 não é usado porque o pad de
pinmux 10 é compartilhado com RESET_N do ATB1113 e remapeado para GPIO22. D0/D1
são a UART0 de console; D2 e D11–D13 estão associados ao SPI0/Flash. D10 usa
GPIO5; SPI1 não é habilitado por esta aplicação. Os demais sinais foram
selecionados conforme o `gpio-map` do Devicetree da placa.

```text
PoodleToy D3/GPIO9  ───────── AIN1       AO1 ─── motor esquerdo ─── AO2
PoodleToy D4/GPIO24 ───────── AIN2
PoodleToy D6/PWM1.2 ───────── PWMA
PoodleToy D7/GPIO12 ───────── BIN1       BO1 ─── motor direito ─── BO2
PoodleToy D9/GPIO14 ───────── BIN2
PoodleToy D8/PWM2.0 ───────── PWMB
PoodleToy D10/GPIO5 ───────── STBY
```

## Alimentação e montagem

| Ligação | Requisito |
|---|---|
| TB6612FNG VCC | 3,3 V lógico da PoodleToy |
| TB6612FNG VM | Fonte externa adequada à tensão e corrente dos motores |
| TB6612FNG GND | Terra comum com PoodleToy e fonte dos motores |
| AO1/AO2 | Motor DC esquerdo |
| BO1/BO2 | Motor DC direito |
| Buzzer | Não conectar nesta revisão; não há GPIO atribuído |

Não alimente motores pelos GPIOs nem pelo regulador de 3,3 V da placa. O TB6612
precisa de alimentação lógica e de motor separadas conforme seu datasheet. O
GND da fonte externa, do driver e da PoodleToy deve ser comum. Se um buzzer
ativo for adicionado depois, use estágio de transistor/MOSFET dimensionado para
a corrente do componente; não conecte um buzzer de corrente elevada diretamente
ao GPIO.

## Compilação

No diretório `riscv-summit`:

```sh
CCACHE_DISABLE=1 .venv/bin/west build -p -b poodle-toy-v1 \
  -d build/atb1113_rc_car \
  puppy-samples/atb1113_rc_car
```

O build inclui a biblioteca pública existente. Grave esta imagem na PoodleToy
que será o carrinho; grave `atb1113_rc_controller` na outra placa. Não foi
realizado flashing ou teste físico como parte deste desenvolvimento.
