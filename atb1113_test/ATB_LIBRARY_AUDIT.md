> **Registro histórico:** esta auditoria descreve o estado anterior à extração da biblioteca. Para a API publicada atualmente, use `../lib/atb1113/README.md`; as referências externas abaixo são nomes de origem, não dependências deste projeto.

# Auditoria de reutilização do cliente ATB1113 no Puppy

**Escopo:** `riscv-summit/puppy-samples/atb1113_test/`.  
**Natureza:** auditoria estática; nenhuma alteração de firmware, fontes, configuração ou testes.  
**Classificação:** **B — módulos parcialmente reutilizáveis, sem biblioteca pública independente de alto nível.**

## 1. Parecer executivo

Há separação efetiva entre o núcleo de comunicação e o menu. `atb_uart.c`, `atb_protocol.c` e `atb_client.c` não chamam funções do menu nem usam `printk`. Com o codec C original do ATB e os headers correspondentes, esses três módulos podem ser incluídos como fontes em outra aplicação Zephyr, sem copiar ou modificar suas implementações.

Isso não equivale a uma biblioteca BLE pronta para consumo. Não existe um target de biblioteca independente, Kconfig próprio, fachada BLE tipada ou registro de callbacks. Consulta de estado, construção do BLE_SEND, validação de CCC/MTU e correlação de TX_DONE estão majoritariamente em funções `static` do programa de testes. A aplicação de vazão implementa parte dessa lógica novamente.

**Resposta à pergunta central: sim, para reutilizar o núcleo de baixo nível por referência aos fontes; não, se a expectativa for uma API BLE de alto nível já pronta, sem implementar adaptação na nova aplicação.** É possível dispensar completamente menu e ensaios, mas a segunda aplicação precisa conhecer payloads e eventos do protocolo ou criar seus próprios wrappers.

A classificação B é justificada por essa combinação. Não é A porque o contrato público e o empacotamento ainda não constituem uma biblioteca independente. Não é C porque o núcleo funciona sem dependência reversa do menu e já contém framing, transporte, transações e fila assíncrona reutilizáveis.

## 2. Arquivos, responsabilidades e dependências

Todos os arquivos de implementação da aplicação e suas interfaces foram examinados. Arquivos gerados em `build/` não são interfaces públicas; documentação, testes e ferramentas foram considerados como apoio à interpretação.

| Arquivos | Responsabilidade | Reutilização atual |
|---|---|---|
| [src/atb_uart.c](../lib/atb1113/src/atb_uart.c), [.h](../lib/atb1113/src/atb_uart.h) | Adaptador Zephyr UART1, IRQ, rings, timestamps e estatísticas | Reutilizável no mesmo hardware, com restrições de DT/configuração |
| [src/atb_protocol.c](../lib/atb1113/src/atb_protocol.c), [.h](../lib/atb1113/src/atb_protocol.h) | Sessão de transação, sequência, correlação, timeout e roteamento | Algoritmo portável; header agrega interfaces do firmware ATB |
| [src/atb_client.c](../lib/atb1113/src/atb_client.c), [.h](../lib/atb1113/src/atb_client.h) | Integração UART/protocolo, thread RX, mutexes, espera de resposta e fila de eventos | Núcleo Zephyr independente do menu; singleton |
| [src/atb_tests.c](src/atb_tests.c), [.h](src/atb_tests.h) | Console, comandos de menu, wrappers BLE, jobs TX e ensaios | Mistura apresentação, política BLE e utilidades; não incluir na nova aplicação |
| [src/main.c](src/main.c) | Inicialização e seleção interativa dos testes | Exclusivo da aplicação de testes |
| [src/atb_throughput.c](src/atb_throughput.c), [.h](src/atb_throughput.h) | Auditor específico de vazão, protocolo de ensaio e jobs próprios | Acoplado ao menu e a `printk`; não é API BLE geral |
| [src/atb_tput_model.c](src/atb_tput_model.c), [.h](src/atb_tput_model.h) | Codec de payload do ensaio, bitmap, integridade e cálculo de taxa | Portável, mas específico do benchmark |
| [CMakeLists.txt](CMakeLists.txt) | Compila núcleo, menu e benchmark diretamente no target `app` | Sem seleção independente da biblioteca |
| [prj.conf](prj.conf), [app.overlay](app.overlay) | Recursos Zephyr, console e associação UART1 | Há requisitos úteis ao núcleo e decisões exclusivas do exemplo |
| [tests/gen_diag_names.py](tests/gen_diag_names.py) | Gera rótulos dos diagnósticos a partir do cliente Python ATB | Necessário à apresentação atual; dispensável ao núcleo |
| [tests/](tests/run_host_tests.sh) | Testes C, fakes Zephyr/UART, schema e testes JS | Infraestrutura de validação, sem dependência runtime do cliente |
| [tools/throughput_peer.html](tools/throughput_peer.html), [.js](tools/throughput_peer.js) | Peer Web Bluetooth e contagem remota | Somente benchmark, não dependência de futuras aplicações |
| [README.md](README.md), [THROUGHPUT.md](THROUGHPUT.md), [.gitignore](.gitignore) | Documentação e exclusão de artefatos | Não participam da comunicação |

### 2.1 Onde realmente estão framing e CRC

O codec não foi duplicado no Puppy. O CMake compila diretamente:

- `puppy_protocol.c` no projeto ATB1113 Coprocessor: `puppy_encode`, `puppy_parser_feed`, `puppy_parser_expire` e `puppy_crc16`.
- `puppy_protocol.h` no projeto ATB1113 Coprocessor: frames, parser, status, tamanhos e comandos básicos.

`atb_protocol.c` acrescenta transações ao codec; não implementa outro CRC ou outro escaping. O modelo `atb_tput_model` codifica dados de teste dentro do BLE, não o enquadramento UART.

O header `atb_protocol.h` também inclui:

- `ble_service.h`: constantes de comandos/eventos e tipos da implementação BLE do **ATB**.
- `command_dispatcher.h`: capacidades e declaração do dispatcher do **ATB**.
- `puppy_diag.h`: comandos/enums de diagnóstico, com inclusão transitiva de `uart_transport.h` do **ATB**.

Essas declarações não exigem linkar o dispatcher ou a stack BLE ATB no Puppy, desde que não sejam chamadas. Entretanto, ampliam a superfície exposta desnecessariamente. Funções `puppy_ble_*` declaradas em `ble_service.h` pertencem ao firmware ATB; **não são funções cliente prontas para a aplicação Puppy**.

### 2.2 Grafo real

```text
Aplicação atual:
  main
    -> atb_client_init
    -> atb_tests
         -> atb_client / atb_uart (estatísticas)
         -> atb_throughput
              -> atb_client / atb_uart / atb_tput_model
              -> atb_tests (prompts, serviço de eventos, jobs)
         -> atb_diag_names.h gerado

Núcleo separável:
  nova aplicação
    -> atb_client
         -> atb_protocol -> codec puppy_protocol.c
         -> atb_uart -> API UART/IRQ do Zephyr -> driver uart_puppy.c
```

Existe dependência circular de aplicação entre `atb_tests` e `atb_throughput`: o primeiro chama o benchmark e encaminha eventos para ele; o benchmark usa `atb_test_service`, `atb_test_pending_jobs` e prompts do primeiro. Isso limita reutilização dos testes, mas **não prende o núcleo à UI**.

## 3. API pública existente

### 3.1 Cliente e transporte

| Função pública real | Contrato observado | Limitação |
|---|---|---|
| `atb_client_init()` | Inicializa sessão/UART e cria thread RX | Sem handshake de prontidão/versão; sem guarda de segunda inicialização |
| `atb_client_command(type, payload, length, reply, rtt_ms)` | Executa uma transação síncrona; sequência gerada internamente | Payload e resposta brutos; retorno zero não implica status ATB zero |
| `atb_client_event(out)` | Retira um frame de evento por `K_NO_WAIT` | Sem callback, filtro, fan-out ou espera configurável |
| `atb_client_stats_get(out)` | Snapshot dos contadores do cliente/parser | Não consulta diagnóstico remoto |
| `atb_client_fault(which)` | Injeta transação inválida e espera timeout | Função de teste exposta junto da API funcional |
| `atb_uart_init/send/get/wait/stats_get` | Operações de transporte e estatísticas | Devem ter dono exclusivo; chamadas externas podem disputar bytes com o cliente |
| `atb_session_init/begin/feed/tick` | Máquina de transação portável | Requer serialização externa se usada diretamente |

As funções UART e de sessão são públicas por estarem declaradas em headers, mas convém tratá-las como interfaces internas quando `atb_client` já controla o enlace.

`atb_client_command` monta o frame, calcula CRC, escapa bytes e escolhe sequência; o chamador **não precisa montar o frame UART**. Precisa, porém:

1. Informar o opcode e montar o payload do comando.
2. Fornecer `struct puppy_frame` para a resposta.
3. Verificar o retorno de transporte.
4. Examinar `reply.payload[0]` e validar o tamanho/schema dos dados.

Por exemplo, retorno zero com `payload[0] == PUPPY_BUSY` significa resposta UART válida, mas BLE_SEND rejeitado. Confundir os dois níveis produz falso aceite.

### 3.2 Operações desejadas versus o que existe

| Operação | Como é feita hoje |
|---|---|
| PING / INFO / CAPS | `atb_client_command` com constantes do protocolo; sem wrappers públicos tipados |
| Estado BLE | Mesmo comando genérico; interpretação em `state()`, que é `static` em `atb_tests.c` |
| Advertising start/stop | Comando genérico com payload vazio |
| BLE_SEND | Comando genérico com sessão u16 little-endian + dados; helper `send_ble()` é `static` e usa jobs/console |
| DISCONNECT | Disponível pelo comando genérico, mas há divergência de payload no menu, descrita adiante |
| Eventos BLE | Retirada de frames por `atb_client_event`; aplicação decodifica `E0/E1/E2/E3` |
| Callback registrado pela aplicação | **Não existe** |
| Diagnóstico remoto | Comando GET_DIAG com página u8; apresentação/validação estão no teste |
| Reconexão automática / recuperação de reset | **Não existem como política do cliente** |

Em `atb_tests.c`, `command()`, `state()` e `send_ble()` misturam lógica útil e impressão/estado de ensaio. Não podem ser chamadas de outro arquivo como uma API exportada.

O cliente gera automaticamente a sequência do pedido. Entretanto, **sessão BLE, limites MTU/CCC e correlação entre BLE_SEND aceito e TX_DONE continuam a cargo da aplicação**. É preciso preservar a sequência retornada na resposta para associar o evento posterior.

## 4. Acoplamentos e riscos

### 4.1 Build e dependências externas

Não há target `atb1113` nem módulo Zephyr com `zephyr/module.yml`/Kconfig próprio nesta aplicação. O CMake atual agrega todos os fontes ao `app`, incluindo `main.c`. Usá-lo integralmente por `add_subdirectory` não equivale a consumir uma biblioteca e pode trazer main/menu/benchmark indevidamente.

`ATB_SOURCE` já é configurável por cache CMake. Mesmo assim, o build completo exige a árvore externa do firmware ATB e `tools/puppy_uart.py` para gerar `atb_diag_names.h`. O **núcleo separável** precisa dos fontes/headers C, mas não dessa geração Python. Um novo CMake pode omiti-la sem modificar os fontes.

Compartilhar uma fonte única de definição do protocolo é positivo; o problema é importar interfaces internas de firmware e obrigar o empacotamento da UI para acessar funcionalidades comuns.

### 4.2 UART e console

O dispositivo é selecionado por `DT_ALIAS(atb_uart)`, mas duas verificações fixam:

- UART do ATB em `0x1a102480`, correspondente à UART1 do Puppy.
- `DT_CHOSEN(zephyr_console)` em `0x1a102080`, correspondente à UART0.

Baudrate 115200, buffers e formato 8N1 são constantes. Portanto, há configuração por DT **parcial**, não um transporte arbitrariamente configurável. É coerente com a placa atual, mas não com uma biblioteca genérica para qualquer UART.

O núcleo não chama console, menu ou `printk`. A existência do nó `chosen` de console é exigida em compilação; isso **não exige usar o console em runtime**. Uma aplicação sem console pode manter o chosen do DTS da placa e desabilitar a saída por Kconfig. Remover esse nó, porém, faz o transporte falhar na compilação. Essa dependência estrutural é desnecessária ao enlace binário.

### 4.3 Concorrência e contextos

Há proteção real, mas não um contrato irrestrito de uso multithread:

- `command_lock` serializa chamadas de comandos; somente uma transação está em voo.
- `state_lock` protege parser, resposta e contadores entre thread RX e chamadores.
- As filas Zephyr e a cópia de eventos permitem consumo sem ponteiro para buffer reutilizado.
- Rings e estatísticas UART usam `irq_lock`, adequado ao Puppy single-core auditado; não se presume proteção SMP.
- Comandos usam mutexes e espera: **não são API para ISR**.
- A espera por `command_lock` usa `K_FOREVER`. O limite de dois segundos é da transação após obter o lock; não limita o tempo total de uma chamada concorrente.
- O guard exige main com prioridade numérica maior que 4. Outra aplicação com prioridade padrão incompatível precisa ajustar a configuração. Threads adicionais mais prioritárias continuamente prontas ainda podem atrasar RX; o guard verifica apenas a main.
- Vários leitores de `atb_client_event` dividem os eventos entre si; não recebem cópias. Pode-se perder a correlação TX_DONE para o interessado mesmo sem overflow.
- `atb_tests` e `atb_throughput` usam estado global próprio sem proteção para execução concorrente por múltiplas threads.

Assim, **o cliente suporta emissores concorrentes serializados sob condições**, não BLE multithread de alto nível já resolvido. É recomendável um único proprietário do fluxo de eventos e proibir acesso paralelo direto ao transporte.

### 4.4 Inicialização, memória e ciclo de vida

UART, sessão, thread, semáforos, buffers e filas são singletons estáticos; não há instâncias independentes nem heap no código da comunicação. O chamador fornece buffers de payload/resposta/evento, mas não precisa gerenciar os rings internos.

Não há `deinit`, cancelamento de operação, guarda de inicialização única ou reset coordenado do cliente. Chamar `atb_client_init` novamente enquanto a thread está ativa pode limpar sessão/reconfigurar UART e reutilizar o objeto da thread; **não é procedimento seguro de recuperação**. Os índices/contadores da UART e a fila de eventos tampouco são explicitamente restaurados por uma segunda inicialização.

Pré-condições de ponteiros e de “inicializar antes de usar” não estão suficientemente formalizadas. `reply` é obrigatório no caminho de sucesso, enquanto `rtt_ms` é opcional. Não há tratamento explícito de todos os argumentos nulos.

### 4.5 Eventos, controle de fluxo e recuperação

A thread RX continua trabalhando sem `atb_events_pump`: ela alimenta o parser e enfileira os eventos. `atb_events_pump` é somente consumidor de aplicação, associado ao console/benchmark. Uma nova aplicação deve consumir a fila diretamente.

A fila tem 16 eventos. Se não for drenada, há descarte com `event_drops`; o aviso impresso pertence ao teste. No núcleo, não existe callback de perda nem estado “enlace degradado” entregue automaticamente à aplicação.

Timeout, CRC, sequência e respostas inesperadas são tratados no nível de transação, com ressincronização. Isso não resolve:

- Resultado indeterminado de comando com efeitos após resposta ausente.
- Jobs BLE aceitos sem conclusão observada após reset/perda de evento.
- Revalidação de versão, prontidão, sessão e CCC após reset do ATB.
- Reanúncio/reconexão: deve ser decidido pela aplicação; a imagem ATB atual não reinicia advertising implicitamente em todo cenário.
- Reutilização da mesma sequência através de wrap completo/reset, sem época de boot no protocolo.

BUSY é devolvido no status bruto; não há agendador de retry/backpressure BLE no cliente. O teste de vazão tem retry apenas para rejeição BUSY e controle de jobs próprio; não deve ser promovido a biblioteca copiando todo o benchmark.

### 4.6 Divergência concreta em DISCONNECT

A opção 10 de [atb_tests.c](src/atb_tests.c) envia sessão u16 como payload. O `ble_service.c` no projeto ATB1113 Coprocessor, em `puppy_ble_dispatch`, rejeita comprimento não zero para todo comando diferente de SEND. DISCONNECT atual atua sobre a conexão corrente com pedido vazio.

Consequências:

- A opção 10, como escrita, recebe BAD_LENGTH antes de desconectar.
- O comando genérico pode emitir o pedido vazio compatível com o firmware atual.
- Esse pedido vazio não oferece validação atômica de uma sessão esperada transmitida pelo cliente.
- Não basta exportar o helper do menu para produzir uma API correta.

É constatação estática, não reprodução física nova, e não explica automaticamente o timeout UART observado durante desconexão manual. A falha intermitente de integração e a discrepância temporal do benchmark permanecem problemas separados da reutilização.

## 5. Exercício conceitual: segunda aplicação

**Este exercício não cria nem compila uma nova aplicação.** Demonstra as dependências necessárias no estado atual.

### 5.1 Fontes e build próprios

Plano de extração histórico: incluir por referência o transporte UART, cliente e
camada de transações que então viviam na aplicação `atb1113_test`, além do codec
de protocolo originado no projeto ATB1113 Coprocessor. As implementações atuais
do transporte/cliente estão em `lib/atb1113`; o codec wire necessário foi
incorporado a `lib/atb1113/src/wire`. Não use os caminhos do workspace antigo.

Não incluir `main.c` do teste, `atb_tests`, `atb_throughput`, `atb_tput_model` ou `gen_diag_names.py`. Não linkar `ble_service.c`, `ble_sdk.c` ou o dispatcher do ATB no Puppy.

O CMake da nova aplicação precisaria listar explicitamente esses fontes e os da própria aplicação. Não existe hoje um único `target_link_libraries(... atb1113)` disponível. Esta recomendação é histórica: a biblioteca atual é autocontida e não depende de `ATB_SOURCE`; consulte `../lib/atb1113/README.md`.

Requisitos de configuração:

- `CONFIG_SERIAL=y`.
- `CONFIG_UART_INTERRUPT_DRIVEN=y`.
- `CONFIG_UART_USE_RUNTIME_CONFIGURE=y`.
- Main preemptível abaixo de RX=4; por exemplo, `CONFIG_MAIN_THREAD_PRIORITY=10`.
- Memória de stack adequada; 4096 bytes na main é a referência do exemplo, não mínimo medido.
- Alias `atb-uart = &uart1`, UART1 habilitada e chosen console mantendo UART0 para satisfazer os asserts.
- Configuração MCUboot/gravação própria da placa, separada dos requisitos da comunicação.

Não há exigência funcional de `CONFIG_PRINTK=y` ou menu para esses quatro fontes. Não há Kconfig específico da biblioteca. Não é necessário modificar o driver UART compartilhado para esse exercício na mesma placa.

### 5.2 Fluxo com funções reais

```text
Inicializar uma única vez: atb_client_init()
Consultar PING / GET_INFO / GET_CAPS com atb_client_command()
Verificar transporte, status remoto e comprimentos

Enviar PUPPY_BLE_ADV_START com payload vazio
Um consumidor retira eventos com atb_client_event()
  E0: valida schema; atualiza flags, sessão, MTU e limite
  E1: valida sessão/comprimento; entrega dados à aplicação
  E2: associa sequência do pedido + sessão ao job aceito
  E3: registra perda/degradação e aplica política de recuperação

Periodicamente, quando conectado e subscribed:
  construir sessão u16 LE + dados dentro do limite
  chamar atb_client_command(PUPPY_BLE_SEND, ...)
  se status OK: registrar job usando reply.sequence
  se BUSY: aplicar política limitada da aplicação
  se timeout: resultado indeterminado, sem repetição cega

Ao desconectar:
  invalidar estado de transmissão e tratar jobs pendentes
  iniciar advertising novamente, se essa for a política

Quando necessário:
  GET_DIAG por comando genérico; estatísticas por stats_get()
```

O consumidor pode chamar funções da aplicação como callbacks próprios, mas terá de implementar esse despacho. A fila atual é `K_NO_WAIT`: é necessário loop com espera/yield fora dela ou outra estrutura da aplicação; não há função pública de espera bloqueante por evento.

**O que precisa ser escrito na nova aplicação:** lógica de decodificação/validação BLE, cache de estado, política de advertising, tratamento de BUSY/timeout/reset, associação de conclusões e distribuição de eventos. Isso pode ser escrito de novo sem copiar o menu. Também é possível extrair essas partes posteriormente, mas essa extração já constitui alteração do projeto, fora desta auditoria.

**O que não precisa ser copiado ou modificado:** transporte, codec e cliente de transações, sob a mesma UART/placa e os requisitos citados. Não há necessidade de copiar `atb_events_pump`, prompts, helpers de impressão ou o benchmark.

## 6. Reorganização mínima recomendada

Não se recomenda reescrever o transporte ou o codec que já possuem testes e evidência física. A transformação deve preservar comportamento antes de ampliar capacidades.

### Prioridade 0 — contratos que evitam uso incorreto

1. Documentar retorno de transporte versus status ATB, aceite versus TX_DONE, contexto de chamada e propriedade da fila.
2. Resolver a divergência DISCONNECT em uma tarefa de implementação com regressão e sem inventar silenciosamente outro payload.
3. Tornar explícitos inicialização única, validade de ponteiros e comportamento após erro; proteger inicialização repetida.
4. Definir timeout fim a fim ou documentar a espera ilimitada pelo mutex, sem aumentar o timeout UART para mascarar falhas.

### Prioridade 1 — núcleo consumível sem o exemplo

5. Empacotar os três módulos atuais e o codec em um target de biblioteca/local Zephyr. Um diretório comum, como `puppy-samples/lib/atb1113`, é suficiente inicialmente; módulo west separado não é obrigatório.
6. Exportar somente headers cliente. Separar definições wire compartilhadas das APIs internas ATB, mantendo fonte única para opcodes/layouts.
7. Remover do build do núcleo a geração de rótulos GET_DIAG e o requisito do cliente Python; mantê-los na apresentação do teste.
8. Mover `atb_client_fault` para hooks exclusivos de teste ou compilação opcional, ausentes da API funcional normal.

### Prioridade 1 — API BLE tipada e eventos

9. Extrair lógica útil de estado/envio/diagnóstico, sem console e sem prompts, em wrappers tipados sobre `atb_client_command`.
10. Centralizar controle de sessão/MTU/CCC e de jobs TX; evitar tabelas concorrentes no teste comum e no benchmark.
11. Oferecer consumidor de eventos com espera e/ou registro de callback. Começar com um dispatcher único; não é necessário implementar fan-out complexo.
12. Executar callbacks fora de locks internos e fora da ISR. Preferir fila/contexto de despacho distinto da thread RX: um callback que faça comando síncrono não pode bloquear a própria thread necessária à resposta.

Uma fachada **proposta**, ainda inexistente, poderia conter `atb_ping`, `atb_get_info`, `atb_ble_get_state`, `atb_ble_advertise`, `atb_ble_send`, `atb_ble_disconnect`, `atb_event_get/register` e `atb_get_diag`. O envio deve retornar um identificador de job ou contexto para conclusão posterior. Diagnóstico bruto deve continuar acessível.

### Prioridade 2 — configuração e recuperação

13. Tornar prioridades, stacks, capacidades e timeout parâmetros explícitos de Kconfig, preservando os defaults validados.
14. Manter a UART escolhida por DT; substituir endereços fixos e chosen console por validação adequada à placa e ao uso exclusivo. Não flexibilizar ligações físicas já definidas sem necessidade.
15. Definir estados de prontidão/reinicialização e recuperação de jobs, sem usar uma segunda chamada ao init como reset improvisado.
16. Só adicionar múltiplas instâncias se houver requisito; singleton estático é aceitável para um ATB por Puppy quando o contrato é claro.

### Prioridade 2 — prova de reutilização

17. Criar, em etapa posterior, um exemplo mínimo **sem menu e sem printk** usando apenas a API pública, com eventos e envio periódico.
18. Adicionar regressões para comandos concorrentes, consumidores de eventos, inicialização repetida, BUSY, CCC/sessão, reset e contrato DISCONNECT.
19. Testar que benchmark e menu usam a mesma fachada de cliente. Manter as validações existentes de codec/transporte; não duplicar testes que apenas espelham implementação.

Estrutura conceitual:

```text
lib/atb1113/
  include/atb1113.h           API tipada e eventos
  src/atb_uart.c             transporte privado reaproveitado
  src/atb_protocol.c         transações reaproveitadas
  src/atb_client.c           integração Zephyr reaproveitada
  src/atb_ble_client.c       wrappers/estado/jobs extraídos
  CMakeLists.txt / Kconfig
  dependência do contrato wire/codec compartilhado

atb1113_test/
  main / menu / ensaios / throughput / peer / geração de rótulos
  usa a biblioteca e não implementa outro cliente BLE
```

Nomes e localização são propostas de organização, não arquivos criados por esta auditoria.

## 7. Esforço e limites da avaliação

| Etapa | Esforço qualitativo | Motivo |
|---|---|---|
| Reusar núcleo por referência em outra aplicação | Baixo | Quatro fontes, includes e configuração; não exige menu |
| Extrair target e headers públicos | Baixo a moderado | CMake e fronteira de contrato, preservando algoritmos |
| Fachada BLE, eventos e completions | Moderado | Extrair lógica estática e formalizar propriedade/concorrência |
| Init/reset/recovery robustos | Moderado a alto | Política e testes de falhas, dependentes do hardware |
| Qualificação de biblioteca reutilizável | Moderado, com incerteza | Regressões, segunda aplicação e testes de integração |

Não há estimativa de prazo aprovada. A investigação do frame parcial durante desconexão e a aferição temporal do benchmark não são resolvidas apenas por reorganização de arquivos.

A auditoria é baseada nas dependências e nos caminhos reais do código. Não foi implementada nem compilada a segunda aplicação conceitual e não foi realizado novo teste físico. Os testes existentes demonstram comportamento de componentes e da aplicação atual, mas não comprovam por si só uma API pública estável ou segurança irrestrita multithread.

## 8. Resposta final

**“Com a implementação atual, é possível desenvolver uma nova aplicação Puppy que utilize o ATB1113 sem copiar ou modificar o código da aplicação de testes?”**

**Sim, referenciando diretamente o núcleo UART/protocolo/cliente e o codec original, sem incluir menu ou benchmark.** É necessário criar o build da nova aplicação e sua lógica de payloads, eventos, sessões e conclusões usando `atb_client_command` e `atb_client_event`. Não é necessário alterar aqueles fontes para o caso básico na mesma placa.

**Ainda não há uma biblioteca BLE de alto nível pronta.** Se o objetivo é inicializar, anunciar, enviar e registrar callbacks sem conhecer schemas e sem reimplementar a gestão BLE, é necessária a extração mínima descrita. Portanto, a classificação é **B**, e a modularidade atual é uma base reaproveitável, não o trabalho de biblioteca já concluído.

