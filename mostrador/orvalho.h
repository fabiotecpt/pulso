// ============================================================================
//  orvalho.h — As contas de Magnus, puras
//
//  A pressão de saturação do vapor de água e o ponto de orvalho, com os
//  coeficientes da Sensirion (sobre água, −45 a 60 °C). Não dependem de nada
//  da placa: o ambiente usa-as em cada leitura, e a página corre-as em
//  WebAssembly (ferramentas\placa_na_pagina) para o ponto de orvalho de cada
//  quarto de hora do gráfico.
// ============================================================================
#pragma once

#include <math.h>

static const float MAGNUS_B = 17.62f;
static const float MAGNUS_C = 243.12f;   // °C

//  A pressão de saturação do vapor de água, em hPa.
static inline float orvalhoPressaoDeSaturacao(float graus) {
  return 6.112f * expf(MAGNUS_B * graus / (MAGNUS_C + graus));
}

//  O ponto de orvalho, em °C, da temperatura (°C) e da humidade relativa (%).
//  Só existe com humidade acima de 0: devolve false sem ela.
static inline bool orvalhoPontoDeOrvalho(float graus, float humidade, float& orvalho) {
  if (!(humidade > 0.0f)) return false;
  const float gama = logf(humidade / 100.0f) + MAGNUS_B * graus / (MAGNUS_C + graus);
  orvalho = MAGNUS_C * gama / (MAGNUS_B - gama);
  return true;
}
