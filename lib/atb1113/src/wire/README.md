# Esquema wire e codec do cliente Puppy

Esta pasta é parte privada e autocontida da biblioteca Puppy. O codec C e seu
header foram incorporados sem alterações algorítmicas do firmware compatível.
Os demais headers contêm somente definições necessárias ao cliente (comandos,
capacidades, estados/resultados BLE/PM e páginas de diagnóstico), sem drivers,
FSM PM, dispatcher ou implementação BLE do ATB.

Os nomes internos `puppy_*` foram preservados para evitar reescrever o codec
validado. Aplicações usam os headers públicos em `include/`.

O build e as regressões Puppy não acessam a árvore do firmware ATB.
`generate_diag.py` gera índices e rótulos a partir do header local de diagnóstico.
Para uma atualização de protocolo, revisar explicitamente os dois extremos.
Existe uma verificação opcional de compatibilidade que recebe a localização da
árvore fonte do **projeto ATB1113 Coprocessor** por `--firmware`; esse projeto é
uma referência de manutenção externa, não uma dependência de compilação ou uso
da biblioteca Puppy. O teste local pode ser executado a partir da raiz da
biblioteca com `python3 -B tests/check_wire_compatibility.py --firmware
<caminho-para-fonte-ATB>`, quando a fonte ATB estiver disponível no workspace.
