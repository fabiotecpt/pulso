# A placa na página

1. **O que é**: compila o código da placa que a página usa para WebAssembly, num módulo só, e escreve-o em `pagina
ucleo\placa_na_pagina.js`, em base64, dentro de um script simples. Leva hoje:
   - 1.1. as regras do ICP do `motor_eletrico.cpp` (o limiar, se as fases contam, o limite por fase, o tempo de disparo e o contador de tempo), que a potência contratada recomendada corre no browser (`pagina
ucleo\disjuntor.js`);
   - 1.2. o ponto de orvalho do `orvalho.h`, que o gráfico da temperatura do ambiente calcula para cada quarto de hora.

2. **Porquê**: a página e a placa usam o mesmo código. Uma regra escrita duas vezes acaba por ficar diferente. É um módulo só, e não um por assunto, porque cada módulo traz o seu carregador e o seu arranque; o código novo que a página precisar da placa entra neste. O script simples deixa a página continuar a ser uma lista de scripts que se juntam num ficheiro só.

3. **Como se corre**, nesta pasta:
   ```
   node gerar.js
   ```
   - 3.1. Precisa do LLVM (`C:\Program Files\LLVM`, o clang com o `wasm-ld`), como os ensaios, e do Node.
   - 3.2. O `placa_na_pagina.cpp` dá ao código da placa uma porta em C, por assunto, com os números em `double`, para o JavaScript não precisar de BigInt. Guarda também os contadores de tempo do ICP, numa tabela, e a página diz qual usa.
   - 3.3. Não há biblioteca C: o `inc\math.h` declara o `expf` e o `logf`, que o módulo recebe do browser (`Math.exp` e `Math.log`) ao carregar. As contas ficam em precisão dupla e voltam a `float`; a diferença para as da placa está abaixo da décima que se mostra.
   - 3.4. Corre-se outra vez depois de mexer no código da placa que o módulo leva (as funções do ICP do motor elétrico, o `orvalho.h`), e o `placa_na_pagina.js` novo vai no mesmo commit.
