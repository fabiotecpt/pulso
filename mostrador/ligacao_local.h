// ============================================================================
//  ligacao_local.h — O contrato da tarefa ligacao_local
//
//  A PORTA DE ENTRADA LOCAL: o servidor HTTP, que atende o AP e a rede de
//  casa sem os distinguir. Procura o caminho no registo das rotas (rotas.h) e
//  serve com a origem local; não sabe o que as rotas fazem.
//
//  As rotas dos dados (/api/estados e /api/configuracao) não são desta
//  tarefa: são do publicador (publicador.h), que é genérico e só trabalha
//  sobre as tabelas. A ligacao_local só as manda registar.
// ============================================================================

#pragma once

#include "comum.h"

#define LISTA_DADOS "ligacao_local_dados.h"
#define ESTADO      EstadoLigacaoLocal
#include "gerar_estado.h"

//  Inicia o estado, regista a tabela, os tradutores e as rotas genéricas, e
//  cria a tarefa, que arranca o servidor quando o AP sobe. Corre no setup(),
//  depois de todas as tarefas que registam rotas.
void ligacaoLocalIniciar();

//  A fotografia: o estado inteiro, de uma publicação só.
void ligacaoLocalLer(EstadoLigacaoLocal& destino);

//  A leitura parcial: a função recebe o estado debaixo da tranca e copia o que
//  lhe interessa, e mais nada.
void ligacaoLocalConsultar(void (*funcao)(const EstadoLigacaoLocal& estado, void* contexto),
                           void* contexto);
