# O ICP da página

1. **O que é**: compila as regras do ICP do `motor_eletrico.cpp` (o limiar, se as fases contam, o limite por fase, o tempo de disparo e o contador de tempo) para WebAssembly, e escreve-as em `pagina\nucleo\icp_do_motor.js`, em base64, dentro de um script simples. A potência contratada recomendada da página corre-as no browser (`pagina\nucleo\disjuntor.js`).

2. **Porquê**: a página e a placa usam o mesmo código para as regras do ICP. Uma regra escrita duas vezes acaba por ficar diferente. O script simples deixa a página continuar a ser uma lista de scripts que se juntam num ficheiro só.

3. **Como se corre**, nesta pasta:
   ```
   node gerar.js
   ```
   - 3.1. Precisa do LLVM (`C:\Program Files\LLVM`, o clang com o `wasm-ld`), como os ensaios, e do Node.
   - 3.2. O `icp_da_pagina.cpp` dá às funções do motor uma porta em C, com os números em `double`, para o JavaScript não precisar de BigInt. Guarda também os contadores de tempo, numa tabela, e a página diz qual usa.
   - 3.3. Corre-se outra vez depois de mexer nas funções do ICP do motor elétrico, e o `icp_do_motor.js` novo vai no mesmo commit.
