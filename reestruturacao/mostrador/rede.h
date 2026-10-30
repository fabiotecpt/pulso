// ============================================================================
//  rede.h — O contrato da tarefa rede
//
//  O que as outras tarefas podem usar da rede: o EstadoRede, os enums das
//  opções dela, e as funções de baixo. A lista dos dados é o rede_dados.h.
//
//  Só a rede escreve no EstadoRede. Qualquer outra tarefa pode lê-lo, inteiro
//  pela redeLer, ou em parte pela redeConsultar.
// ============================================================================

#pragma once

#include "comum.h"

//  Os códigos das razões do Wi-Fi, que a lista de opções RazaoDoWifi usa.
#include <esp_wifi_types.h>

#define LISTA_DADOS "rede_dados.h"
#define ESTADO      EstadoRede
#include "gerar_estado.h"

//  Inicia o estado, regista a tabela e os tradutores dos logs, e cria a
//  tarefa. Corre no setup(), antes de qualquer tarefa trabalhar.
void redeIniciar();

//  A fotografia: o estado inteiro, de uma publicação só.
void redeLer(EstadoRede& destino);

//  A leitura parcial: a função recebe o estado debaixo da tranca e copia o que
//  lhe interessa, e mais nada.
void redeConsultar(void (*funcao)(const EstadoRede& estado, void* contexto), void* contexto);
