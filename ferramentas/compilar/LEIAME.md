# Compilar

1. **O que é**: o `compilar.cmd`, que compila o firmware de `mostrador` e, se se pedir, o carrega pela COM4.

2. **Porquê**: o caminho do arduino-cli, as opções da placa e o tamanho da `app0` escreviam-se à mão em cada compilação. Aqui ficam escritos uma só vez.

3. **Como se corre**:
   ```
   compilar.cmd <pasta da compilação>
   compilar.cmd <pasta da compilação> carregar
   ```
   3.1. A pasta da compilação fica fora de `mostrador` (no scratchpad da conversa): lá dentro, a cópia do código que ela guarda aparecia nas pesquisas e no git.
   3.2. Sai com 1 se a compilação ou o carregamento falharem.

4. **O que leva escrito**:
   - 4.1. a placa, ESP32S3 Dev Module, com todas as opções, para não depender dos valores por omissão do core;
   - 4.2. o tamanho da `app0` (0x300000, do `partitions.csv`): o core escreve 16 MB à mão para o esquema "Custom" e não lê o ficheiro, por isso passa-se pelo `upload.maximum_size`. Se a `app0` mudar no `partitions.csv`, muda aqui também;
   - 4.3. a porta, COM4.

5. O `montar.sh` do `diagnostico_ram` tem a sua cópia da placa e do tamanho, porque compila uma cópia do projeto fora da árvore.
