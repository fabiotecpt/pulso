#!/usr/bin/env bash
# Monta o firmware de diagnóstico da RAM: copia o projeto para fora da árvore,
# junta-lhe o diag_ram.cpp e compila com o --wrap. Nada muda em reestruturacao.
#
#   montar.sh <pasta de trabalho> [versão] [patch extra (script sh, cwd na cópia)]
#
# Deixa <pasta>/saida/mostrador.ino.bin e mostrador.ino.elf
set -e
TRABALHO="$1"; VERSAO="${2:-0.0.2}"; EXTRA="$3"
AQUI="$(cd "$(dirname "$0")" && pwd)"
PROJETO="$AQUI/../../reestruturacao/mostrador"
COPIA="$TRABALHO/mostrador"
CLI="/c/Program Files/Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe"
FQBN='esp32:esp32:esp32s3:UploadSpeed=921600,USBMode=hwcdc,CDCOnBoot=cdc,MSCOnBoot=default,DFUOnBoot=default,UploadMode=default,CPUFreq=240,FlashMode=qio,FlashSize=16M,PartitionScheme=custom,DebugLevel=none,PSRAM=opi,LoopCore=1,EventsCore=1,EraseFlash=none,JTAGAdapter=default,ZigbeeMode=default'

mkdir -p "$COPIA" "$TRABALHO/saida" "$TRABALHO/obra"
cp "$PROJETO"/*.h "$PROJETO"/*.cpp "$PROJETO"/*.ino "$PROJETO"/partitions.csv "$COPIA"/
cp "$AQUI/diag_ram.cpp" "$COPIA"/
# O limiar da PSRAM desde o arranque (variável LIMIAR).
[ -n "$LIMIAR" ] && sed -i "1i #define DIAG_LIMIAR_ARRANQUE $LIMIAR" "$COPIA/diag_ram.cpp"

cd "$COPIA"
# A tarefa de diagnóstico é a primeira da tabela, para ver as reservas todas.
sed -i 's|^struct DescritorDeTarefa {|void diagIniciar();\nstruct DescritorDeTarefa {|' mostrador.ino
sed -i 's|{"logs",           logsIniciar},|{"diag", diagIniciar},\n    {"logs",           logsIniciar},|' mostrador.ino
# A versão da compilação (uma abaixo da publicada faz a ota descarregar).
sed -i "s|#define VERSAO_DO_FIRMWARE .*|#define VERSAO_DO_FIRMWARE        \"$VERSAO\"|" vocabulario.h
# O gatilho da ota sem série.
cat >> ota.cpp <<'FIM'

void diagPedirVerificacaoDaOta() {
  portENTER_CRITICAL(&otaTranca);
  if (!otaPartilhado.ocupada && !otaPartilhado.aConfirmar) otaPartilhado.pedidoDeVerificar = true;
  portEXIT_CRITICAL(&otaTranca);
  otaAcordar();
}
FIM
if [ -n "$EXTRA" ]; then . "$EXTRA"; fi

WRAP=""
for f in heap_caps_malloc heap_caps_calloc heap_caps_realloc heap_caps_free heap_caps_malloc_default \
         heap_caps_realloc_default heap_caps_aligned_alloc heap_caps_aligned_alloc_default heap_caps_aligned_calloc \
         heap_caps_malloc_prefer heap_caps_calloc_prefer heap_caps_realloc_prefer; do
  WRAP="$WRAP -Wl,--wrap=$f"
done

"$CLI" compile --fqbn "$FQBN" \
  --build-property upload.maximum_size=3145728 \
  --build-property "compiler.c.elf.extra_flags=$WRAP" \
  --build-path "$(cygpath -w "$TRABALHO/obra")" \
  --output-dir "$(cygpath -w "$TRABALHO/saida")" \
  "$(cygpath -w "$COPIA")" > "$TRABALHO/saida.log" 2>&1; R=$?; grep -E "error|Sketch uses|Global variables" "$TRABALHO/saida.log" | head -12; exit $R
