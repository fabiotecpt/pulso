// ============================================================================
//  reiniciar.h — O contrato da tarefa reiniciar
//
//  Quem pede um reinício entrega e continua: a função devolve de imediato, e o
//  reinício acontece pouco depois. É esse prazo que deixa a resposta de quem
//  pediu chegar a sair.
// ============================================================================

#pragma once

#include "comum.h"

//  QUEM PEDE REINÍCIOS, E PORQUÊ. Vive aqui e não em quem pede: acrescentar um
//  motivo é uma linha no enum e uma na tabela dos nomes, no reiniciar.cpp.
//
//    configuração   um dado gravado ou uma reposição. É o reinício que a faz
//                   valer.
//    consola        o comando de reinício, pela série.
enum MotivoDoReinicio : uint8_t {
  REINICIO_POR_CONFIGURACAO = 0,
  REINICIO_POR_OTA          = 1,
  REINICIO_POR_CONSOLA      = 2,
  REINICIO_POR_ROTA         = 3,
  REINICIO_POR_MUNDO        = 4,
  REINICIO_POR_HORA         = 5
};

void reiniciarIniciar();

void pedirReinicio(MotivoDoReinicio motivo);

//  "configuração", "consola"…; "?" para um número que não é motivo.
const char* reiniciarNomeDoMotivo(uint8_t motivo);
