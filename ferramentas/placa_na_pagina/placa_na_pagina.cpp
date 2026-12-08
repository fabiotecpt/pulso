// ============================================================================
//  placa_na_pagina.cpp — O código da placa que a página corre, numa porta em C
//
//  A página usa as mesmas regras da placa, compiladas para WebAssembly num
//  módulo só. Aqui só se lhes dá uma porta em C, por assunto, com números
//  que o JavaScript passa sem BigInt (os VA e os instantes em double, que os
//  guardam exatos):
//    o ICP do motor_eletrico.cpp  a potência contratada recomendada; os
//                                 contadores de tempo vivem aqui, numa
//                                 tabela, e a página diz qual usa
//    o orvalho.h                  o ponto de orvalho de cada quarto de hora
//                                 do gráfico do ambiente
// ============================================================================

#include "motor_eletrico.h"
#include "orvalho.h"

#include <string.h>

extern "C" void* memset(void* d, int v, size_t n) {
  unsigned char* p = (unsigned char*)d;
  while (n--) *p++ = (unsigned char)v;
  return d;
}
extern "C" void* memcpy(void* d, const void* s, size_t n) {
  unsigned char*       a = (unsigned char*)d;
  const unsigned char* b = (const unsigned char*)s;
  while (n--) *a++ = *b++;
  return d;
}

#define EXPORTA(nome) extern "C" __attribute__((export_name(#nome)))

//  Chega para 13 escalões × 4 séries × 2 sentidos, com folga.
static const int CONTADORES = 1024;
static ContadorDoIcp contadores[CONTADORES];

static bool valido(int i) { return i >= 0 && i < CONTADORES; }

EXPORTA(icpLimiar) double icpLimiar(int toleranciaEmDecimas, double limiteVa) {
  return (double)eletricoLimiarDoIcp((uint8_t)toleranciaEmDecimas, (int64_t)limiteVa);
}

EXPORTA(icpControlaAsFases) int icpControlaAsFases(double contratadaVa, int soASoma, double contratadaMaximaDaSomaVa) {
  return eletricoIcpControlaAsFases((int64_t)contratadaVa, soASoma != 0, (int64_t)contratadaMaximaDaSomaVa) ? 1 : 0;
}

EXPORTA(icpLimitePorFase) double icpLimitePorFase(double contratadaVa, double potenciaMaximaPorFaseVa, int toleranciaEmDecimas) {
  return (double)eletricoLimiteDoIcpPorFase((int64_t)contratadaVa, (int64_t)potenciaMaximaPorFaseVa, (uint8_t)toleranciaEmDecimas);
}

//  Em ms; −1 abaixo do limiar.
EXPORTA(icpTempoDeDisparoMs) double icpTempoDeDisparoMs(int constanteQ, int toleranciaEmDecimas, double limiteVa, double aparenteVa) {
  return (double)eletricoTempoDeDisparoMs((uint16_t)constanteQ, (uint8_t)toleranciaEmDecimas, (int64_t)limiteVa, (int64_t)aparenteVa);
}

EXPORTA(icpReiniciar) void icpReiniciar(int i) {
  if (valido(i)) memset(&contadores[i], 0, sizeof(ContadorDoIcp));
}

//  Uma leitura nova no contador i. Devolve o instante previsto do disparo, em
//  ms, ou −1 fora do excesso.
EXPORTA(icpAmostrar) double icpAmostrar(int i, double instanteEmMs, double aparenteVa, int constanteQ,
                                        int toleranciaEmDecimas, double limiteVa) {
  if (!valido(i)) return -1;
  ContadorDoIcp& c = contadores[i];
  eletricoAmostrarIcp(c, (int64_t)instanteEmMs, (int64_t)aparenteVa, (uint16_t)constanteQ,
                      (uint8_t)toleranciaEmDecimas, (int64_t)limiteVa);
  return c.emExcesso ? (double)c.disparoPrevistoEmMs : -1;
}

// ---------------------------------------------------------------------------
//  O ambiente
// ---------------------------------------------------------------------------

//  O ponto de orvalho, em °C, da temperatura (°C) e da humidade (%); NaN sem
//  humidade.
EXPORTA(ambPontoDeOrvalho) double ambPontoDeOrvalho(double graus, double humidade) {
  float orvalho = 0.0f;
  return orvalhoPontoDeOrvalho((float)graus, (float)humidade, orvalho) ? (double)orvalho : __builtin_nan("");
}
