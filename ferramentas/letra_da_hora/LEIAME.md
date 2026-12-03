# Letra da hora

1. **O que é**: o conversor das letras do ecrã (documentação do ecra, `documentacao/19_ecra`). Desenha os caracteres no Nunito Bold, com anti-aliasing, e escreve-os no formato VLW em `mostrador/letra_da_hora.h`, quatro letras por painel (240 e 360), no tamanho exato de cada um: os algarismos grandes, o texto (com o alfabeto todo), a unidade e o ambiente (com os ícones dele, desenhados pela ferramenta).

2. **Porquê**: as letras que vêm com a LovyanGFX têm cantos, e ampliadas para o painel de 360 ficam aos degraus. Letras próprias ficam suaves e pequenas: 36,9 KB no 240 e 78,8 KB no 360, na flash. O `ecra.cpp` escolhe as do `MODELO_DO_ECRA`, e o compilador deita fora as outras.

3. **Como se corre**, nesta pasta (precisa do Pillow):
   ```
   python -I gerar.py
   ```
   3.1. O tamanho escolhe-se pela largura: "88:88" ocupa 62 % do diâmetro do ecrã (`LARGURA_DA_HORA`).
   3.2. Os algarismos ficam todos com o avanço do mais largo, centrados na sua casa: a hora não salta para os lados quando um algarismo muda.
   3.3. Um carácter novo acrescenta-se à `CARACTERES` (os algarismos grandes) ou à letra dele na `PEQUENAS`.

4. **A licença**: o `Nunito[wght].ttf` (de `github.com/google/fonts`, `ofl/nunito`, baixado em 2026-11-09) é da SIL Open Font License 1.1, no `OFL.txt` ao lado.
   4.1. Permite ir no firmware de um produto vendido, com o aviso de direitos de autor e a licença junto (no cabeçalho do `.h` e nas licenças do produto), sem vender a letra sozinha.
   4.2. A conversão é uma versão modificada. O Nunito não tem nome reservado, por isso pode continuar a chamar-se Nunito.
   4.3. **Por fazer**: o aviso da licença nas licenças do produto (a página de configuração ou o manual), quando elas existirem.
