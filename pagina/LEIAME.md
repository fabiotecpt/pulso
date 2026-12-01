# A página

A página do produto, servida pela flash do Mostrador e, pelo túnel, pelo `servidor_pulso`. Faz-se no PC, uma secção de cada vez, e só no fim de cada uma vai para o firmware (documentação geral, a página).

Hoje é ainda o protótipo dos custos: o formato dos tarifários, os passos para os escrever, a comparação e as contas, como ficaram validados com o utilizador (documentação do dinheiro, 21). É a referência para as contas do firmware; não lê o código de `mostrador`.

## Como se abre

Abre-se o `index.html` no browser, com um duplo clique. Corre só no browser: os tarifários guardam-se no armazenamento local dele, e a zona "Só no protótipo" da Configuração simula a subscrição, a internet, a exportação e o relógio.

A versão publicada, para ver sem o ficheiro: https://claude.ai/artifact/9Uswsh3Dch9nZKeMhjDoJk

## O ensaio das faturas

```
node ensaio.js
```

Refaz as duas faturas com as contas do `index.html` e sai com erro se alguma não bater: a de janeiro ao cêntimo, a de abril com até 2 cêntimos (ela arredonda linha a linha). Corre-se depois de mexer nas contas do protótipo, e as contas do firmware ensaiam-se contra os mesmos números.

## Os ficheiros de exemplo

```
node gerar_exemplos.js
```

Gera, a partir do `index.html`, os dois ficheiros no formato que o firmware vai ler: o `tarifarios_local.json` (o ficheiro local, só com os tarifários do cliente; o modelo fica no firmware) e o `tarifarios_remoto.json` (o que o servidor manda, com as regiões de cada tarifário e um indexado, que ainda não se calcula). São os exemplos para o firmware validar e calcular. Voltam a gerar-se depois de mexer no formato do protótipo.
