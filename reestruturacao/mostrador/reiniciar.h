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

//  O mesmo, com a linha de log que explica porquê. A linha regista-se já, e
//  volta a registar-se no arranque seguinte, para não se perder com o anel.
//  (Na implementação mínima só se regista já: a marca na RTC que a leva ao
//  arranque seguinte vem com a tarefa reiniciar.)
void pedirReinicioComLog(MotivoDoReinicio motivo, uint16_t codigo, int32_t valor);

//  Verdadeiro desde que um reinício foi pedido e aceite. Quem pediu e não o vê
//  anunciado pode voltar a pedir: um pedido perdido não deixa o produto parado.
bool vaiReiniciar();

//  "configuração", "consola"…; "?" para um número que não é motivo.
const char* reiniciarNomeDoMotivo(uint8_t motivo);
