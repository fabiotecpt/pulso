@echo off
rem Compila o firmware do Mostrador e, se se pedir, carrega-o: pela COM4, ou
rem pela API se a porta não der.
rem
rem Uso: compilar.cmd <pasta da compilação> [carregar]
rem
rem O que aqui fica escrito uma só vez: o caminho do arduino-cli (não está no
rem PATH), a placa com todas as opções (para não depender dos valores por omissão
rem do core) e o tamanho da app0, que o core não lê do partitions.csv.
setlocal

if "%~1"=="" (
  echo Uso: compilar.cmd ^<pasta da compilacao^> [carregar]
  exit /b 2
)

set "CLI=C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
set "PLACA=esp32:esp32:esp32s3:UploadSpeed=921600,USBMode=hwcdc,CDCOnBoot=cdc,MSCOnBoot=default,DFUOnBoot=default,UploadMode=default,CPUFreq=240,FlashMode=qio,FlashSize=16M,PartitionScheme=custom,DebugLevel=none,PSRAM=opi,LoopCore=1,EventsCore=1,EraseFlash=none,JTAGAdapter=default,ZigbeeMode=default"
rem O tamanho da app0 no partitions.csv: 0x300000.
set "TAMANHO_DA_APP0=3145728"
set "PORTA=COM4"

rem O caminho completo de mostrador, a partir desta pasta.
for %%I in ("%~dp0..\..\mostrador") do set "CODIGO=%%~fI"

"%CLI%" compile --fqbn "%PLACA%" --build-path "%~1" --build-property upload.maximum_size=%TAMANHO_DA_APP0% "%CODIGO%"
if errorlevel 1 exit /b 1

if /i "%~2"=="carregar" (
  "%CLI%" upload --fqbn "%PLACA%" --port %PORTA% --input-dir "%~1" "%CODIGO%"
  rem Sem a porta (o cabo desligado, ou aberta noutro programa), vai pela API,
  rem que só sai com 0 depois de a imagem nova estar confirmada.
  if errorlevel 1 (
    echo A %PORTA% nao deu: o firmware vai pela API.
    python -I "%~dp0carregar_pela_api.py" "%~1"
    if errorlevel 1 exit /b 1
  )
)
