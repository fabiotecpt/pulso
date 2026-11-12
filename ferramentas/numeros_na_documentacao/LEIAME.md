# Números na documentação

1. **O que é**: confere os dados citados na documentação (`documentacao` e o `CLAUDE.md`) com as linhas DADO do código. Um dado cita-se pelo nome e pelo número, `criterioEmFalta` (17021) ou `bytesGravados`, 17014, e a ferramenta diz quais já não batem com o código.

2. **Porquê**: em desenvolvimento os números renumeram-se à vontade, e nada avisava a documentação. Um número errado num `.md` lê-se como certo.

3. **Como se corre**, nesta pasta:
   ```
   python -I conferir.py
   python -I conferir.py --sem-numero
   ```
   3.1. Corre primeiro o `extrair.py` da `existencia_por_mundo`, que passa cada `_dados.h` pelo pré-processador do LLVM, e lê o `saida/linhas.json` dele. Assim entram também os dados que nascem de macros.
   3.2. Sai com 1 se houver erros, e com 0 se não houver.

4. **O que aponta como erro**:
   - 4.1. um nome que existe no código com outro número;
   - 4.2. um nome que não existe, com um número que é de outro dado (um dado que mudou de nome).

5. **O que só conta**, e mostra com `--sem-numero`: os dados citados só pelo nome. Numa linha, que nos `.md` é um parágrafo, basta o número uma vez. Os nomes que todas as tarefas têm (a `cadenciaMs`, o `estadoAtualizadoEmMs`) ficam de fora, porque sem a tarefa não há um número só.

6. **O que não vê**:
   - 6.1. um número escrito sem o nome entre acentos graves ao lado;
   - 6.2. os códigos de log (`AVISO` 1710), que não são dados;
   - 6.3. um nome e um número que não são de nenhum dado: passam por outra coisa (uma constante, um tamanho).
