# Existência por mundo

1. **O que é**: uma página para rever o `.existeSe` de cada linha DADO do projeto novo (o `.existeSe`, em `documentacao/65_geral/65.4_dados.md`). Mostra, para cada linha, a máscara, os oito mundos onde o dado existe (M1 a M4, cada um em V0 e V1, com a bancada marcada) e a origem da máscara. Deixa mudar as máscaras, escrever uma nota e marcar as linhas como revistas.

2. **Porquê**: as máscaras estão espalhadas por 11 ficheiros `_dados.h`, e as que nascem nas macros (os indicadores e as séries da energia) não se leem linha a linha no código. A página mostra-as todas expandidas, como o compilador as vê, e permite revê-las de uma vez quando entrar uma opção nova (uma `HAN2`, um eixo novo) ou uma tarefa nova.

3. **Como se corre**, nesta pasta:
   ```
   python -I extrair.py
   python -I montar.py
   ```
   3.1. O `extrair.py` passa cada `_dados.h` de `reestruturacao/mostrador` pelo pré-processador do LLVM (`C:\Program Files\LLVM\bin\clang.exe`), tira o nome, o número, o rótulo, o grupo e o `.existeSe` de cada linha, e escreve `saida/linhas.json`. Nas primárias do codec_mundo, a origem diz também as tramas que as trazem.
   3.2. O `montar.py` junta o `modelo.html` e o `saida/linhas.json` em `saida/existencia_por_mundo.html`, que se publica como Artifact (com as capacidades `db` e `user`).
   3.3. A pasta `saida` não vai para o git: refaz-se a cada corrida.

4. **As decisões** ficam na base de dados da página, na coleção `decisoes`, um documento por linha (`<tarefa>-<número>`), com a máscara escolhida, a proposta, a nota e se está revista. Só se guardam as linhas alteradas, anotadas ou revistas. O Claude lê-as e passa-as ao código.

5. **A página publicada** da revisão de 2026-11-03 é https://claude.ai/artifact/Ww2TEjoBXqjpdqU7wXr9Dt. As 981 linhas foram revistas aí, e o código ficou com as mesmas máscaras.
