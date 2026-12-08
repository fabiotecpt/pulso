// O math.h mínimo para o WebAssembly: sem biblioteca C, o expf e o logf vêm do
// browser (Math.exp e Math.log), que o gerar.js dá ao módulo ao carregá-lo.
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
__attribute__((import_module("env"), import_name("expf"))) float expf(float x);
__attribute__((import_module("env"), import_name("logf"))) float logf(float x);
#ifdef __cplusplus
}
#endif
