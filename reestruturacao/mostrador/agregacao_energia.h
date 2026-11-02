// ============================================================================
//  agregacao_energia.h — O contrato da tarefa agregacao_energia
//
//  OS TOTALIZADORES TRANSFORMADOS EM ENERGIA NO TEMPO. Lê do codec_mundo o A+
//  e o A− — os agregados e, no trifásico, os de cada fase — e apura, por
//  quarto de hora UTC, as três contas do saldo: consumo, excedente e
//  cancelado. Com elas enche os baldes de hoje e da fatura em curso, por
//  período da ERSE nos dois ciclos, e o anel de quartos, de onde sai o dia
//  típico das últimas 168 h: a média diária, a estimativa da fatura e o
//  perfil das lacunas.
//
//  O MÉTODO é o do motor_de_energia.h, puro, um motor por série. Esta tarefa
//  dá-lhe as leituras, a hora legal e os períodos, e recebe a energia.
//
//  O QUE AS OUTRAS TAREFAS USAM é o estado: as grandezas por âmbito, série,
//  conta e período, numeradas pela numeroDaEnergia (vocabulario.h). O total
//  é o que se fatura; as fases não lhe somam.
//
//  O ANEL não é dado: vê-se pela agregacaoEnergiaCopiarAnel, e na consola
//  pelo comando anel.
// ============================================================================

#pragma once

#include "comum.h"
#include "motor_de_energia.h"

#define LISTA_DADOS "agregacao_energia_dados.h"
#define ESTADO      EstadoAgregacaoEnergia
#include "gerar_estado.h"

//  Inicia o estado, regista a tabela, os tradutores dos logs e o comando anel
//  da consola, e cria a tarefa. Corre no setup().
void agregacaoEnergiaIniciar();

//  A fotografia: o estado inteiro, de uma publicação só. São uns 12 KB: quem
//  a tira não a põe na pilha.
void agregacaoEnergiaLer(EstadoAgregacaoEnergia& destino);

//  A leitura parcial: a função recebe o estado debaixo da tranca e copia o que
//  lhe interessa, e mais nada.
void agregacaoEnergiaConsultar(void (*funcao)(const EstadoAgregacaoEnergia& estado, void* contexto),
                               void* contexto);

//  As casas do anel de uma série, do quarto mais recente para trás: copia até
//  "quantas" casas, a começar "desde" quartos antes do mais recente, e diz o
//  número do quarto mais recente (utc / 900). Corre na tarefa de quem pede,
//  debaixo da tranca do anel. Falso sem anel, ou se a tranca não vier a tempo.
bool agregacaoEnergiaCopiarAnel(SerieDaEnergia serie, uint16_t desde, uint16_t quantas,
                                CasaDoAnel* destino, int64_t& quartoMaisRecente);
