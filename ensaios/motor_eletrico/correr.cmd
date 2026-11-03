@echo off
rem ===========================================================================
rem  correr.cmd - Compila o motor eletrico para WebAssembly e corre o ensaio
rem
rem  Precisa do LLVM (clang 23, com o wasm-ld) e do Node. O motor e o do
rem  projeto novo, tal como vai para a placa; o ensaio so lhe da as ligacoes.
rem ===========================================================================
setlocal
set AQUI=%~dp0
set MOTOR=%AQUI%..\..\reestruturacao\mostrador
set CLANG="C:\Program Files\LLVM\bin\clang++.exe"

%CLANG% --target=wasm32 -O2 -std=c++17 -ffreestanding -fno-exceptions -fno-rtti -nostdlib ^
  -Wall -Wextra -I"%AQUI%inc" -I"%MOTOR%" ^
  -Wl,--no-entry -Wl,--export=correr -Wl,--allow-undefined -Wl,-z,stack-size=262144 ^
  "%AQUI%ensaio_motor.cpp" "%MOTOR%\motor_eletrico.cpp" "%MOTOR%\motor_de_energia.cpp" -o "%AQUI%ensaio.wasm"
if errorlevel 1 exit /b 1

node "%AQUI%correr.js"
