# ATB1113 ADC Oscilloscope

Aplicação gráfica básica para visualizar, em tempo real, o SARADC do ATB1113 conectado diretamente ao PC por USB-UART. Não usa Puppy nem modifica o firmware.

## Recursos

- Porta serial e baud rate selecionáveis (115200 baud por padrão, 8N1).
- Connect/Disconnect e Start/Stop do stream.
- Entradas PoodleToy A0–A5; começa em A0 (LRADC2). Como esta ferramenta envia comandos UART brutos e não usa `lib/atb1113`, converte a seleção A0–A5 para o LRADC físico antes de transmitir.
- AVG4 e período nominal de 2000 µs (500 S/s solicitados).
- Gráfico de raw ADC com janela de 0,5, 1, 2, 5 ou 10 segundos.
- Traçado contínuo por padrão; lacunas longas acima de 20 ms interrompem a linha.
- Atualização gráfica a 25 FPS, com taxa recebida, amostras e perdas de slots/blocos.
- Buffer limitado a 30.000 pontos.

## Instalação

Na raiz deste diretório:

```bash
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements.txt
```

No Windows, ative o ambiente com `.venv\\Scripts\\activate`.

## Execução

```bash
python adc_oscilloscope.py
```

Conecte TX/RX/GND do adaptador à UART0 do ATB1113, selecione a porta e pressione **Connect**. Pressione **Start** para solicitar PM_WAKE, configurar ADC em AVG4, habilitar o ADC e iniciar o streaming do canal selecionado. **Stop** envia `ADC_STREAM_STOP`; Disconnect também tenta parar o ADC e solicitar PM_SLEEP.

## Tempo e lacunas

O eixo X é construído pelo índice de slot transmitido no bloco, multiplicado pelo período nominal retornado pelo ATB (normalmente 2 ms). O modo **Traçado contínuo** conecta pontos reais através de pequenos saltos de slot sem preencher ou interpolar amostras. Lacunas maiores que o limite configurado (20 ms inicialmente) recebem um separador NaN. **Mostrar lacunas** interrompe a linha em qualquer salto de slot. O indicador de taxa é a taxa média de amostras recebidas pela aplicação, não a frequência exata de conversão do ADC.

O protocolo fornece slots e período nominal, não timestamps de hardware por amostra. Portanto, a GUI representa o tempo nominal do slot e não corrige jitter sub-slot nem atraso de transporte.

## Protocolo reutilizado

`adc_oscilloscope.py` reutiliza `Client`, `Decoder`, `StreamStats`, `prepare`, `encode`, IDs de comandos e layout de blocos de `../adc_stream_test.py`. `StreamStats` fornece pares `(slot, raw)` depois de validar o bloco; o gráfico não implementa outro parser.

## Testes

```bash
python -m unittest test_scope_buffer.py test_poodle_adc_channels.py
```

Os testes usam uma onda quadrada sintética de 5 Hz a 500 S/s com saltos curtos e longos. Verificam eixo temporal, conexão contínua, separação de lacunas longas, modo explícito de lacunas, ausência de amostras interpoladas e capacidade limitada do buffer.
