# VAL-005/B6 — ADC → Puppy → BLE

## Estado

Implementação, validações de software e quatro execuções físicas concluídas:
20 ms por 30 s e 60 s, 40 ms por 30 s e 60 ms por 30 s. **PASS funcional nos
perfis executados; misses ADC foram 434/837/60/0 e persiste uma divergência não
resolvida no contador de gaps de bloco do peer.** A rodada de 60 s repetiu a
perda de cadência em 20 ms; zero misses em 60 ms foi observado em uma execução
de 30 s e não garante cadência prolongada. O fluxo de dados é ADC real no
ATB1113 → `ADC_STREAM`/UART → API pública `lib/atb1113` no Puppy → BLE Notify →
peer BLE no computador. O ATB não
encaminha ADC diretamente ao BLE.

## Reuso e limites conhecidos

- Opção **37** adicionada a `atb1113_test`; as opções existentes permanecem.
- Reutiliza `atb_adc_stream_start/stop`, os eventos tipados da biblioteca,
  `atb_ble_send_session`, tags `TX_DONE`, e o protocolo de benchmark `PT` usado
  em B3/B4.
- O ATB forma blocos ADC de até 80 amostras e os envia pela UART. A biblioteca
  os entrega em `ATB_EVENT_ADC_STREAM_BLOCK`, com sequência e slots; o canal não
  vem no evento de bloco e é associado ao canal selecionado pelo Puppy.
- VAL-011 validou LRADC2/AVG4 com transmissão em período nominal de 20.000 µs
  ou maior. B6 limita o período a 20.000–60.000 µs e começa em 20.000 µs. Isso
  não transforma a taxa nominal de 50 Hz em garantia física de tempo.
- A transferência BLE é serializada: o Puppy envia um fragmento e aguarda o
  `TX_DONE` local antes do próximo. `TX_DONE` não prova recepção no Central;
  o relatório do peer, recebido no fim, confirma pacotes/amostras validados.
- Há uma fila estática de dois blocos no app. Se encher, o ensaio falha e conta
  descarte; não há crescimento dinâmico nem descarte silencioso.
- Estado global B6: 1.160 bytes no ELF medido; o build completo usa 115.680 B
  de 256 KiB de RAM. O valor global inclui a fila e os contadores; não foi
  coletado um build baseline isolado para comparação.
- O peer exporta timestamps de recepção no host, não timestamps físicos de
  conversão ADC. Slots são índices de aquisição, não timestamps calibrados.

## Formato B6

Todos os pacotes são GATT values do protocolo `PT` (máximo efetivo `data_max`,
limitado a 62 bytes). Cabeçalho comum de 12 bytes: magic `PT`, versão, tipo,
run ID u32 e sequência u32, little-endian. START/GO/END e relatórios usam
20 bytes. DATA contém ainda canal, índice/total de fragmentos, offset e total
de amostras do bloco, sequência do bloco ADC, primeiro slot; cada amostra é
slot u32 + valor ADC bruto u16; CRC-16/Modbus fecha o fragmento. Os pacotes DATA
são fragmentados para caber no limite negociado, com até cinco amostras por
fragmento no limite de 62 bytes. Bytes úteis de sinal são os dois bytes do valor
bruto por amostra; cabeçalhos, slots, CRC e overhead de UART/BLE não entram na
taxa útil.

O peer valida run/sessão, canal, CRC, sequências, fragmentos, slots e valores
estruturais, detecta lacunas/duplicatas/reordenações e grava uma linha por
amostra em `adc_samples.csv`. O CRC detecta corrupção acidental, sem ser uma
garantia criptográfica.

## Pré-condições

1. Rebuildar e carregar no Puppy o firmware da aplicação com opção 37. O
   firmware ATB não precisa ser alterado.
2. Puppy e ATB acessíveis; PM em READY.
3. Advertising ativo, Central conectado e Notify habilitado antes da opção 37.
4. ADC deve estar desabilitado ou em READY com HOSC/2/32, divisor 1, AVG4 e
   `settle_ms=0` no canal escolhido. O firmware exige `settle_ms=0` para
   `ADC_STREAM_START`. Se B6 habilitar/configurar o ADC, ajusta esse campo
   temporariamente, restaura a configuração original e desabilita o ADC que
   iniciou. Um ADC ativo com configuração incompatível não é alterado:
   encerre-o/configure-o pelas opções ADC existentes antes do B6.
5. Use entrada analógica dentro dos limites elétricos; B6 não requer senoide nem
   alteração elétrica.

## Execução

No computador, a partir da raiz do workspace, escolha um diretório de saída que
ainda não exista:

PowerShell:

```powershell
py -B samples\puppy_coprocessor\tools\b3_ble_peer.py `
  --mode b6 --address F4:4E:FD:5B:F3:C3 `
  --output-dir val005\B6\run_01
```

Linux:

```bash
python3 -B samples/puppy_coprocessor/tools/b3_ble_peer.py \
  --mode b6 --address F4:4E:FD:5B:F3:C3 \
  --output-dir val005/B6/run_01
```

O peer conecta e habilita Notify, então imprime `B6 Central conectado; Notify
habilitado. Selecione 37 no Puppy.`. No menu Puppy:

1. Selecione **37**.
2. Entrada: **A0** (canal público 0, mapeado automaticamente para LRADC2) para a primeira execução.
3. Duração: **30 s**.
4. Período: **20000 µs**.
5. O Puppy verifica PM/BLE, configura ou confirma ADC, inicia a sessão
   START/READY/GO, coleta os blocos e envia DATA; ao final faz STOP/drenagem,
   restaura ADC quando aplicável, envia END e recebe os relatórios do peer.
6. Preserve o console Puppy e `events.jsonl`, `result.json` e
   `adc_samples.csv` do diretório escolhido. Depois consulte `adc-status` e
   GET_DIAG ADC page 4, se desejar registrar os contadores fora da sessão.

`--wait-timeout` controla a espera pelo START (padrão 600 s). `q` no menu
interrompe. Um diretório de saída existente é recusado para preservar evidência.
Se o teste parar por desconexão/timeout, o peer registra FAIL/INCOMPLETE e o
Puppy tenta parar/drain do ADC; não classifique uma execução parcial como PASS.

## Métricas e decisão

- ATB: conversões tentadas/concluídas, blocos gerados/transmitidos, amostras
  enviadas, `missed_deadlines`, erros/timeouts, `over_period`, overflow e
  descarte no STOP.
- Puppy: blocos/amostras de stream recebidos, gaps de bloco/slot, descartes da
  fila local, fragmentos aceitos, TX_DONE, erros e deltas UART/eventos.
- Central: pacotes e amostras únicos, faltantes, duplicados, inválidos,
  reordenados, gaps de slot, taxa útil e CSV.

PASS funcional requer transferência e reconstrução completas, igualdade dos
contadores entre blocos/amostras transmitidos pelo ATB e recebidos pelo Puppy,
nenhum overflow/descarte de bloco, nenhuma perda/corrupção na cadeia e cleanup
concluído. Deadlines ADC perdidos e slots sem conversão são reportados
separadamente; uma amostra nunca adquirida não é tratada como perda BLE. A taxa
útil do peer é `2 * amostras válidas / janela da primeira notificação DATA ao
END`, marcada em `result.json`; sua base monotônica é do host e não equivale ao
tempo físico de aquisição. `TX_DONE` e relatórios finais são métricas distintas.

## Build e validação de software

Da raiz do Puppy Samples, usando o workspace west:

```bash
source ../.venv/bin/activate
CCACHE_DIR=/tmp/puppy-atb-ccache west build -p -b poodle-toy-v1 \
  -d /tmp/val005-b6-build atb1113_test
```

Build validado em Zephyr 4.2.99 / SDK 0.17.4. Suíte host da aplicação e
regressões do peer B3/B4/B6 passaram. O perfil físico B6 de 30 s teve PASS
funcional, com as ressalvas registradas em `ATB1113_VAL005_RESULTS.md` no
workspace ATB1113.
