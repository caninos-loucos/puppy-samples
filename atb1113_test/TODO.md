# Tarefas futuras

## Investigar frame UART parcial durante desconexão BLE

**Prioridade:** alta para robustez da integração. **Estado:** aberto, causa não determinada.

Evidência: desconexão manual no nRF Connect durante a opção 12; BLE_SEND 22592
recebido parcialmente no ATB, com expiração do parser após 258 ms. Os 279 envios
anteriormente aceitos foram concluídos, e o PING posterior funcionou. Detalhes
no [README](README.md#frame-parcial-durante-desconexão-ble).

- [ ] Arquivar as saídas originais dos dois processadores e identificar as imagens usadas.
- [ ] Instrumentar de forma limitada o avanço TX/uDMA do Puppy e os erros/recepção de hardware da UART do ATB, distinguindo enqueue, aceitação pelo driver e transmissão completa.
- [ ] Reproduzir a desconexão com baseline e captura posterior, correlacionando sequência, bytes e estado das filas.
- [ ] Localizar e demonstrar a causa antes de alterar o comportamento; preservar protocolo e timeouts durante a investigação.
- [ ] Adicionar regressão da causa identificada e repetir carga, desconexão, reconexão e recuperação na ligação direta.

**Critério de saída:** causa demonstrada, correção justificada e ausência da
perda nas repetições documentadas. Rejeições/cancelamentos BLE devem permanecer
explícitos; resposta UART ausente não deve virar sucesso nem retry cego.
Não confundir com a falha de reabertura USB/WSL ou com o antigo falso gap do uptime.

## Aferir temporização e janelas dos testes de vazão

**Prioridade:** antes de qualificar taxas periódicas/timestamps ADC e precisão
das medições de desempenho. **Estado:** aberto.

Evidência: no RX, o PC mediu 30.058/30.060 ms e o Puppy 29.857/29.500 ms para
payloads de 20/62 bytes. A entrega de 238/248 pacotes foi íntegra, mas as taxas
permanecem aproximadas. Não há causa comprovada para a diferença.

- [ ] Arquivar relatórios e registrar os marcos de início/fim e as bases de tempo de cada lado.
- [ ] Auditar a medição do benchmark e a base de tempo do Puppy, sem presumir a mesma falha já corrigida no SDK ATB.
- [ ] Comparar intervalos com referência independente e quantificar resolução, desvio e efeito das janelas/handshake.
- [ ] Repetir configurações e durações, separando taxa GATT, dados úteis e taxa nominal UART.
- [ ] Atualizar os resultados com as limitações/precisão demonstradas e validar a temporização usada na aquisição periódica ADC.

**Critério de saída:** discrepância explicada por evidência, janelas bem
definidas e erro temporal caracterizado frente aos requisitos de aquisição.
Não exigir igualdade artificial entre relógios nem compensar valores sem aferição.

Essas tarefas permitem iniciar em paralelo a auditoria e leitura ADC sob
demanda; não substituem a qualificação de recuperação e aquisição periódica.

## Extrair biblioteca reutilizável do cliente ATB1113

- [x] Separar o núcleo UART/protocolo/transações em um target de biblioteca Zephyr, preservando o codec compartilhado e o protocolo existente.
- [x] Criar API BLE pública tipada para estado, advertising, envio, desconexão e diagnóstico, extraindo a lógica útil dos testes sem dependência de menu ou `printk`.
- [x] Centralizar sessões, MTU/CCC, jobs de transmissão e correlação de TX_DONE; oferecer eventos com espera e/ou callbacks em contexto documentado.
- [x] Formalizar inicialização única, concorrência, timeouts, BUSY, perda de eventos e recuperação após reset, mantendo diagnósticos acessíveis.
- [x] Resolver a divergência de payload do comando DISCONNECT com teste de regressão antes de exportar seu wrapper.
- [x] Isolar hooks de injeção de falhas e geração de rótulos de diagnóstico na aplicação de testes.
- [x] Migrar menu e benchmark para consumir a biblioteca, preservando os ensaios existentes.
- [x] Demonstrar reutilização em uma segunda aplicação mínima, sem menu, que anuncie, envie dados periodicamente e receba eventos.

**Critério de conclusão:** duas aplicações usam a mesma biblioteca por interface pública, sem copiar implementações ou gerenciar frames manualmente; regressões de host e integração física verificadas. Resultado indeterminado de comando e conclusão local versus entrega remota permanecem explícitos.

**Estado:** implementação, regressões de host e builds de duas aplicações concluídos em 02/11/2026; validação física da refatoração pendente. Não implica correção automática das falhas de comunicação em investigação.

- [ ] Repetir as 19 opções no Puppy físico, carga/duplex, cancelamentos, reset independente e demo com reconexão.
- [ ] Aferir stacks e latência IRQ da versão extraída em carga.

Detalhes em [MIGRATION.md](MIGRATION.md) e [biblioteca](../lib/atb1113/README.md).

Escopo, dependências e prioridades detalhados em [ATB_LIBRARY_AUDIT.md](ATB_LIBRARY_AUDIT.md).


## Validar gerenciamento de energia — fase 1

Implementado: boot dormente, PM_WAKE/SLEEP/GET_STATE, enable único supervisionado,
quiescência BLE, drenagem TFES/UTBB e API/menu/demo. Host e builds Puppy aprovados.

- [ ] Compilar/gravar imagem ATB no Keil/ArmClang; conferir mapa e stack PM.
- [ ] Revalidar opções 1–19 após wake explícito e novas opções 20–24.
- [ ] Executar demo, centenas/milhares de ciclos e resets independentes.
- [ ] Verificar UTBB/último stop bit, tempo de enable e continuidade do uptime.
- [ ] Medir consumo antes/depois do primeiro enable; sem promessa de economia.

A auditoria PM permanece histórica. S3, remux GPIO, ADC e desligamento completo
da stack não fazem parte desta fase. As falhas anteriores acima seguem abertas.

## Validação da integração ADC

- [ ] Build ArmClang e revisão de mapa/stacks do firmware integrado ATB.
- [ ] Validar START/READ/SCAN dos seis canais, máscaras e ordem no Puppy real.
- [ ] Cancelamento e PM_SLEEP durante PD, bloco parcial e backpressure.
- [ ] Carga ADC + UART/PING + BLE, sem starvation/drops silenciosos.
- [ ] Ciclos prolongados e resets independentes; comparar consumo dormente.
- [ ] Caracterizar clocks/divisores, bias/AVG/SCAL além do perfil já ensaiado.
- [ ] Referência externa GPIO1 permanece sem suporte; exige confirmação elétrica.

Implementação ADC, APIs e menu concluídos em software; estes itens são ensaios
físicos pendentes, não autorização para alterar timer ou protocolo existente.
