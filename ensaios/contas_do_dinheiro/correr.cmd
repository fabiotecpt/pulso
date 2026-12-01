@echo off
rem ===========================================================================
rem  correr.cmd - Compila as contas do dinheiro para WebAssembly e corre o ensaio
rem
rem  Precisa do LLVM (clang, com o wasm-ld) e do Node. As contas sao as do
rem  projeto, tal como vao para a placa; o ensaio refaz as duas faturas do
rem  prototipo e sai com erro se alguma nao bater.
rem ===========================================================================
setlocal
set AQUI=%~dp0
set CONTAS=%AQUI%..\..\mostrador
set CLANG="C:\Program Files\LLVM\bin\clang++.exe"

%CLANG% --target=wasm32 -O2 -std=c++17 -ffreestanding -fno-exceptions -fno-rtti -nostdlib ^
  -Wall -Wextra -I"%CONTAS%" ^
  -Wl,--no-entry -Wl,--export=correr -Wl,--allow-undefined -Wl,-z,stack-size=262144 ^
  "%AQUI%ensaio_contas.cpp" "%CONTAS%\contas_do_dinheiro.cpp" -o "%AQUI%ensaio.wasm"
if errorlevel 1 exit /b 1

node "%AQUI%correr.js"
