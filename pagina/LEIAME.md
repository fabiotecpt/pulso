# A página

1. **O que é**: a página do produto, servida pela flash do Mostrador e, pelo túnel, pelo `servidor_pulso`. Faz-se no PC, uma secção de cada vez, e só no fim de cada uma vai para o firmware (documentação geral, a página).

2. **Como se abre**, nesta pasta:
   ```
   node abrir.js
   ```
   e abre-se `http://localhost:8080`.
   - 2.1. O `abrir.js` serve os ficheiros soltos da pasta e passa o `/api` ao Mostrador verdadeiro (`192.168.1.200`). Para o browser é tudo a mesma origem, e o firmware não precisa de CORS. Passa um pedido de cada vez, como o Mostrador atende. Um GET sem resposta em 15 s tenta-se outra vez, porque o Mostrador às vezes deixa um pedido sem resposta.
   - 2.2. As opções: `--porta=8080`, `--mostrador=192.168.1.200` e `--mundo=mono_exp`.
   - 2.3. Precisa de internet: no PC, as letras e o ECharts (5.6.0) vêm de fora. Na flash, vão dentro do ficheiro único.

3. **Os quatro mundos**: a bancada é monofásica com exportação. Os outros três simula-os o `abrir.js`, que transforma as respostas do Mostrador sem lhe mexer, e escolhem-se na página, na Configuração, em "Só no PC".
   - 3.1. `mono_exp` passa tudo tal como vem.
   - 3.2. `mono` tira a exportação: o A− fica parado nos registos, e os dados da exportação deixam de existir.
   - 3.3. `tri` e `tri_exp` fazem as fases a partir do total: a energia e a aparente repartem-se por pesos fixos, e as tensões das fases 2 e 3 são a da fase 1 com um desvio. As famílias trifásicas dos registos fazem-se das monofásicas.
   - 3.4. Servem para ver a página, e não provam nada sobre esses contadores.
   - 3.5. Na mesma zona escolhe-se a subscrição: por omissão, a do Mostrador (a `subscricaoAtiva`, 18022); ativa ou inativa forçam-na só nessa página e nesse browser, para ensaiar, sem mexer no Mostrador.
   - 3.5.1. **O sentido**, na mesma zona: o do Mostrador, ou forçado a importar ou a exportar, para ver os dois efeitos na página. A exportar, num trifásico, uma fase injeta e as outras duas consomem, e o "rende agora" calcula-se a 0,10 €/kWh. Sem exportação no mundo, a exportar não se aplica. Fica no `abrir.js` até ele reiniciar.
   - 3.6. **Ver como num telemóvel**: o ícone do telemóvel, na barra, ou a escolha na Configuração, abre a página dentro de uma moldura com o tamanho de um telemóvel (360 × 780, 390 × 844 ou 430 × 932), de pé ou deitado. Lá dentro, as regras de largura do CSS valem como num telemóvel. Num ecrã mais baixo, a moldura encolhe para caber, sem mudar as medidas lá dentro. Fica guardado nesse browser até se voltar ao ecrã inteiro.

4. **Os ficheiros**: scripts simples, sem módulos nem compilação, para a junção num ficheiro só ser pô-los uns a seguir aos outros, pela ordem do `index.html`.
   - 4.1. `index.html`, `estilo.css`: a moldura e o aspeto (o tema claro e o escuro, as cores dos períodos e das fases). O texto justificado não parte as palavras no fim da linha (decidido a 2026-12-20): lê-se melhor, mesmo com mais espaço entre elas.
   - 4.2. `nucleo\nucleo.js`: a barra de ícones, o tema, o acesso à API, o mundo em vigor e as peças comuns. Cada secção regista-se nele.
   - 4.3. `nucleo\registos.js`: a leitura dos registos pelo `/api/ler`, a hora legal e a energia por período. Esta parte é provisória, até os motores correrem no browser.
   - 4.4. `nucleo\graficos.js`: o ECharts com as cores do tema, e o seletor do intervalo (até 31 dias sem a subscrição).
   - 4.5. `nucleo\dinheiro.js`: o formato dos tarifários (o esquema 5), as contas, que são as da placa em WebAssembly (`ferramentas\placa_na_pagina`), com a montagem de cada tarifário pela tabela da lei, e os tarifários, o modelo (`/api/dinheiro/modelo`) e os consumos do Mostrador.
   - 4.6. `nucleo\disjuntor.js`: o disjuntor simulado sobre os registos, para a potência contratada recomendada. As regras do ICP vêm do `nucleo\placa_na_pagina.js`, que é o código da placa em WebAssembly (as regras do ICP do motor elétrico e o ponto de orvalho do ambiente), gerado pelo `ferramentas\placa_na_pagina` e que não se edita à mão.
   - 4.7. `seccoes\*.js`: uma secção por ficheiro (Resumo, Contador, Potência, Energia, Tarifários, Custos, Tensão, Ambiente, Armazenamento e Configuração). Nenhuma chama outra. A ordem dos `<script>` no `index.html` é a ordem da barra.

5. **O ensaio das faturas**:
   ```
   node ensaio.js
   ```
   Refaz as duas faturas com as contas do `nucleo\dinheiro.js`, que são as da placa em WebAssembly, e sai com erro se alguma não bater: a de janeiro ao cêntimo, a de abril com até 2 cêntimos (ela arredonda linha a linha). Corre-se depois de mexer nas contas, e as contas do firmware ensaiam-se contra os mesmos números.

6. **Os ficheiros de exemplo**:
   ```
   node gerar_exemplos.js
   ```
   Gera, a partir do `nucleo\dinheiro.js`, os dois ficheiros no formato que o firmware lê, o esquema 5: o `tarifarios_local.json` (o cliente, os valores da lei e os tarifários do cliente, com uma potência cada) e o `tarifarios_remoto.json` (as ofertas que o servidor manda, com as regiões, várias potências e um indexado, que ainda não se calcula). Voltam a gerar-se depois de mexer no formato.

7. **O protótipo antigo**, num ficheiro só, que corria sem o Mostrador: https://claude.ai/artifact/9Uswsh3Dch9nZKeMhjDoJk
