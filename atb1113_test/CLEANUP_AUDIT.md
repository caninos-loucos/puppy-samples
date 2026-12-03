# Auditoria e limpeza dos projetos Puppy–ATB1113

**Data:** 02/11/2026.  
**Escopo:** esta aplicação e `samples/puppy_coprocessor/`, a partir da raiz do repositório.  
**Resultado:** somente artefatos regeneráveis removidos; nenhum código funcional, teste, ferramenta ou documento preexistente alterado.

## 1. Estado inicial e critérios

A raiz `/home/ggouveia/ble` não disponibiliza um repositório Git consultável: `git status` retorna “not a git repository”. O diretório `.git` ali está presente, mas não funciona como metadado Git neste ambiente. Não se presumiu que arquivos do SDK fossem descartáveis por não haver histórico acessível.

Em `riscv-summit/puppy-samples`, Git funciona e retorna:

```text
?? atb1113_test/
```

Assim, toda a aplicação é trabalho não rastreado. Ela foi preservada; não foram executados git clean, reset ou comandos de exclusão por status Git. Não havia arquivos rastreados de `atb1113_test/build` no índice consultado.

Antes da limpeza, foram registrados hashes SHA-256 dos **122 arquivos fora do build** dos dois projetos. Todos permaneceram presentes e idênticos após os testes e a compilação. Este relatório é o único documento novo. A falta de histórico Git do SDK impede comparação com commits, mas não impediu conferir integridade em relação ao início desta tarefa.

Critérios aplicados:

- Artefato removível: origem CMake/west confirmada, localização no build verificada e possibilidade de regeneração demonstrada.
- Teste: avaliar finalidade e integração no runner ou no build, sem exigir chamada pelo firmware.
- Fonte/script/documento: preservar se usado, com informação única ou sem substituto integral.
- Extensão/data isoladamente não caracteriza obsolescência.

## 2. Aplicação Puppy — limpeza executada

### 2.1 Artefatos removidos

Foi removido exclusivamente `atb1113_test/build/`, cujo `CMakeCache.txt` confirmava a aplicação de origem. O conteúdo foi inventariado antes da remoção e comparado novamente antes de excluir. Os 651 arquivos foram removidos individualmente; em seguida, somente diretórios vazios foram retirados. Não houve exclusão recursiva ampla.

| Grupo no build | Arquivos | Conteúdo |
|---|---:|---|
| Raiz do build | 12 | Cache, Ninja, compile_commands, metadados, rótulos GET_DIAG gerados |
| `CMakeFiles/` | 22 | Dependências, detecção e metadados CMake |
| `Kconfig/` | 14 | Listas e saídas de configuração geradas |
| `app/` | 1 | Biblioteca compilada da aplicação |
| `modules/` | 2 | Arquivos gerados de integração de módulos |
| `zephyr/` | 600 | Objetos, ELF/BIN, mapas, linker, headers, DTS e demais saídas |

**Espaço dos arquivos removidos:** 16.138.240 bytes alocados (**15,39 MiB**), além dos diretórios. Tamanho lógico: 14.325.969 bytes. A contagem considera o inventário dos arquivos, não uma promessa de redução líquida do filesystem inteiro; a validação também gera arquivos em `/tmp`.

Não foram encontrados caches Python, logs experimentais ou binários soltos fora desse build. O projeto passou de aproximadamente 17 MiB para 264 KiB antes da inclusão deste relatório, conforme `du -sh`.

### 2.2 Auditoria dos testes

Todos os itens abaixo permanecem úteis. Os casos executáveis passaram na suíte nesta tarefa; o gerador é uma dependência do build, não um teste obsoleto.

| Arquivo/grupo em `tests/` | Finalidade e cobertura própria | Integração |
|---|---|---|
| `test_protocol.c` | Codec original + transações Puppy: CRC, 257 tamanhos, escaping, corrupção, eventos, sequências, respostas tardias/duplicadas, timeout e wrap | `run_host_tests.sh` |
| `test_uart.c` | Transporte Puppy com driver fake: callback inline, FIFO parcial, rings, timestamps, overflow e erro de hardware | Runner |
| `test_throughput.c` | Payload do ensaio, tamanhos 13–62, 65.535 sequências, perdas/duplicatas/ordem/corrupção e cálculo de taxa | Runner, ASan/UBSan |
| `test_throughput_peer.js` | Codec e contadores JavaScript; vetor coerente com o C | Runner quando Node está disponível |
| `test_throughput_browser.js` | Handshake e GATT/navegador simulados nos dois sentidos, relatórios e rejeição de perdas | Runner quando Node está disponível |
| `gen_diag_names.py` | Extrai rótulos do schema Python ATB e gera header C | CMake e runner; indispensável ao menu atual |
| `fakes/zephyr/**` | Headers para compilar o transporte real no host | Include paths dos testes |
| `run_host_tests.sh` | Compila em temporários, aplica sanitizers e executa os grupos | Entrada única de regressão |

Não são duplicatas: `test_protocol.c` do Puppy testa especialmente o cliente/transações; o homônimo do ATB exercita codec/dispatcher/rings daquele firmware. Os testes C de vazão e os JS verificam pontas e responsabilidades diferentes.

**Obsoletos comprovados:** nenhum.  
**Candidatos à exclusão aguardando aprovação:** nenhum recomendado nesta revisão.

### 2.3 Itens preservados

- `src/` integral, CMake, prj.conf e overlay: necessários ao build, ao transporte e à integração.
- `tools/throughput_peer.html/.js`: utilizados para confirmar entrega remota, não substituídos pelo nRF Connect.
- `ATB_LIBRARY_AUDIT.md`: preservado explicitamente, pois fundamenta a extração futura da biblioteca.
- `TODO.md`: mantém investigação da perda durante desconexão, aferição temporal e extração adiada.
- `README.md` e `THROUGHPUT.md`: procedimentos, limites e interpretação dos resultados.
- `.gitignore`: já exclui build e caches; não foi alterado.

A próxima etapa ADC não justifica remover o benchmark ou os testes BLE: são referências para verificar concorrência e regressão quando a aquisição for integrada.

## 3. Firmware ATB — auditoria e preservação

### 3.1 Artefatos

O diretório contém **88 arquivos** fora de qualquer build. Não foram encontrados objetos, imagens ELF/BIN/AXF, caches, logs ou temporários candidatos à limpeza. Tamanho observado: aproximadamente **944 KiB alocados**, 675.776 bytes lógicos.

**Remoções efetivas:** nenhuma.  
**Espaço recuperado nesse diretório:** zero.

Não foram tocados `build/` na raiz do SDK, `analise/`, `lote_22/` ou logs históricos na raiz: ficam fora dos dois caminhos autorizados e contêm evidências referenciadas pela documentação.

### 3.2 Regressões mantidas

Todos os grupos estão integrados em `tests/run_host_tests.sh`, direta ou indiretamente. A suíte completa passou.

| Arquivo/grupo | Justificativa de preservação |
|---|---|
| `test_protocol.c` | Protocolo, dispatcher, limites e rings do ATB |
| `test_uart_transport.c` | FIFO/IRQ, enqueue, pressão e buffers; também compilado com medição de ISR habilitada |
| `test_ble_service.c` | Filas, MTU, sessões, controle de fluxo e cancelamentos no core BLE |
| `test_ble_sdk.c` | Adaptador GATT/SDK, referências de conexão, worker e observação temporal |
| `test_diag.c` | Schema, snapshots, contadores, páginas inválidas e framing de diagnóstico |
| `test_gap_trace.c` | Captura de gaps e processamento atrasado, limites e perda de metadados |
| `check_integration.py` | Entradas Keil, configuração efetiva, reserva de pinos, prioridades e ausência de operações inadequadas em callbacks |
| `test_uart_client.py` | Cliente serial, transações, falhas, eventos e diagnóstico, incluindo transporte de host |
| `test_ble_stress.py` | Auditor do harness: correlação, integridade, timeouts, contadores e campanhas |
| `test_ble_cancel.py` | Cancelamento autorizado por job/causa, recuperação e limites de callbacks tardios |
| `test_uart_boundary.py` | Abertura persistente/reabertura, falhas e escopo de settle |
| `test_ble_uart_boundary.py` | Fronteira BLE/UART, controle persistente, reabertura e perda de prefixo |
| `timer/run_tests.py` e `test_uptime.c` | Preempção, publicação de ticks, callbacks, igualdade e wrap com código real do SDK |
| `scheduling/run_tests.py` e `test_scheduling.c` | Ready queue/workqueue reais, main sempre pronta, progresso e guard de prioridades |
| `fakes/**` e `timer/fakes/**` | Dependências de compilação dos testes do código real |
| `run_host_tests.sh` | Orquestração e validação sintática da main |

Os modos `--expect-legacy` dos testes de timer/escalonamento não são versões abandonadas: documentam a reprodução anterior à correção, para uso com fontes compatíveis. Não devem ser executados como se fossem o modo normal das fontes corrigidas.

**Obsoletos comprovados:** nenhum.  
**Candidatos à exclusão aguardando aprovação:** nenhum recomendado.

### 3.3 Ferramentas e inputs que parecem gerados

| Item | Dependência verificada / decisão |
|---|---|
| `tools/puppy_uart.py` | CLI serial, self-test e fonte dos rótulos GET_DIAG para o Puppy; preservar |
| `tools/ble_stress.py` | Harness de carga, integridade, sessões, cancelamentos e fronteira UART; preservar |
| `tools/run_ble_campaign.py` | Orquestra etapas do harness, para na primeira falha e preserva resultados; documentado e testado; preservar |
| `keil/linker_conf.h` | Referenciado por `-imacros` no projeto Keil; não é cache descartável |
| `keil/linker_pass_final.sct` | Referenciado como scatter file; necessário ao link |
| `keil/linker_flag.txt` | Referenciado por `--via`; necessário ao link |
| `keil/UserCommand.bat` | Pós-build fromelf/bin/listagem; referenciado no projeto |
| `keil/PackCommand.bat` | Empacotamento SDK; referenciado no projeto |
| `keil/mdk_clang.uvprojx` | Projeto de compilação ATB |
| `nvram.prop` | Input de configuração/empacotamento, sem comprovação de inutilidade; preservar |
| `src/main/sys_monitor*`, `sys_standby*`, `sys_wakelock*` e `soc_sleep_cfg.c` | Suporte de inicialização/PM e preservação da UART; não remover porque sleep/wake do protocolo ainda não está implementado |

Não foi identificado um script que substitua integralmente outro. CLI, harness e orquestrador têm finalidades complementares.

### 3.4 Documentação

Foram preservados os 14 Markdown do ATB: README, relatório consolidado, versão anterior, diagnósticos, captura de gaps, temporização BLE, correções de uptime/escalonamento, robustez, cancelamento, lote 43 e três documentos de fronteira UART/settle.

A versão anterior do relatório contém o estado histórico e foi mantida por solicitação anterior; não é duplicata sem valor. Os documentos de investigação continuam úteis porque as falhas de reabertura e o frame parcial durante desconexão não foram encerrados. Ressalvas antigas podem ser contextualizadas futuramente, sem apagar as evidências.

## 4. Validação após limpeza

| Verificação | Resultado |
|---|---|
| Hash dos 122 arquivos preexistentes fora do build | Iguais; nenhuma remoção ou alteração |
| Suíte Puppy | PASS: protocolo/transações, UART, schema, modelo de vazão e testes JS |
| Suíte ATB | PASS: C/sanitizers, cliente, BLE, diagnóstico, gaps, timer, escalonamento e grupos Python |
| Compilação Puppy | PASS, do zero, board `poodle-toy-v1`, ambiente `riscv-summit/.venv` |
| Resultado Puppy | ELF e imagens gerados; RAM 72.832 B / 256 KiB, 27,78% |
| Compilação ATB | Não executada: ArmClang/Keil não disponíveis no PATH deste ambiente |
| Hardware | Nenhum novo ensaio; resultados não requalificam fisicamente o firmware |

A compilação Puppy foi feita em **`/tmp/puppy-atb-validation.8qubzf`**, para não recriar os artefatos no diretório limpo. Foi usado `CCACHE_DIR=/tmp/puppy-atb-ccache` por causa das restrições de escrita do ambiente. O build em `/tmp` e o cache são temporários da validação e não foram tratados como descarte autorizado de diretórios externos.

Registros desta operação:

- `/tmp/puppy-atb-cleanup-before.json`: hashes e inventário inicial.
- `/tmp/puppy-atb-build-removal-manifest.json`: lista exata dos 651 arquivos excluídos, tamanhos e alocação.
- `/tmp/puppy-cleanup-host-tests.log`.
- `/tmp/atb-cleanup-host-tests.log`.
- `/tmp/puppy-cleanup-build.log`.

Esses arquivos são registros temporários de auditoria, não evidências de teste físico. Os grupos Python do ATB executaram 14, 10, 7 e 9 testes nos respectivos blocos de estresse, cancelamento e fronteira UART. Node estava disponível, portanto os testes JS não foram ignorados.

A indisponibilidade de ArmClang impede afirmar que a imagem ATB foi recompilada. A suíte de host verifica entradas/configuração e caminhos de código, mas não substitui o build ARM nem resolve as falhas de hardware/comunicação já abertas.

## 5. Estrutura final

```text
riscv-summit/puppy-samples/atb1113_test/
  .gitignore
  CMakeLists.txt
  prj.conf
  app.overlay
  README.md
  TODO.md
  THROUGHPUT.md
  ATB_LIBRARY_AUDIT.md
  CLEANUP_AUDIT.md
  src/                         [13 arquivos C/headers]
  tools/                       [peer HTML/JS]
  tests/
    run_host_tests.sh
    gen_diag_names.py
    test_protocol.c
    test_uart.c
    test_throughput.c
    test_throughput_peer.js
    test_throughput_browser.js
    fakes/zephyr/              [4 headers]
  [sem build local]
```

```text
samples/puppy_coprocessor/
  README.md e 13 outros documentos técnicos
  nvram.prop
  src/
    main/
    include/
  keil/                        [projeto, scripts e inputs de link]
  tools/                       [3 ferramentas Python]
  tests/
    run_host_tests.sh
    testes C/Python
    fakes/
    timer/
      run_tests.py / test_uptime.c / fakes/
    scheduling/
      run_tests.py / test_scheduling.c
  [sem novos artefatos]
```

## 6. Organização futura e decisões pendentes

- Não há exclusão de conteúdo único proposta para aprovação nesta revisão. Se futuramente se desejar arquivar documentos históricos, tratar como movimentação com atualização de referências e preservar cópia.
- Manter builds separados dos fontes; o ignore do Puppy já cobre build/cache. Eventual política de ignore para Keil deve considerar o Git real do SDK, atualmente indisponível, e não excluir seus inputs de link.
- `gen_diag_names.py` está em `tests/`, mas é ferramenta de build. Uma mudança de localização pode melhorar a organização, porém exigiria atualizar CMake/runner; não foi feita.
- Preservar a extração de biblioteca como tarefa futura, conforme [ATB_LIBRARY_AUDIT.md](ATB_LIBRARY_AUDIT.md) e [TODO.md](TODO.md), sem iniciar refatoração.
- Antes do ADC, manter disponíveis as regressões temporais, filas BLE e cenários de tráfego simultâneo. Leituras sob demanda podem ser desenvolvidas sem eliminar as pendências de desconexão e de aferição de tempo.
- Não foi comprovada equivalência que permita substituir testes de UART Puppy pelos do ATB, nem testes do peer pelos do core C. Datas antigas e nomes iguais não justificam remoção.

**Conclusão:** os dois projetos foram preservados funcionalmente. A limpeza útil encontrada era o build local do Puppy; eliminar testes ou documentação agora reduziria a capacidade de detectar regressões na integração do ADC.

