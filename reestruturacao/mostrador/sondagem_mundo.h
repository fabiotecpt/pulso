// ============================================================================
//  sondagem_mundo.h — O contrato da tarefa sondagem_mundo
//
//  O que as outras tarefas podem usar: o EstadoSondagemMundo, com o retrato do
//  contador, e os enums das opções dela. A lista dos dados é o
//  sondagem_mundo_dados.h.
//
//  QUEM LÊ O RETRATO CONFERE O apurado PRIMEIRO. Falso é sempre parar: nada de
//  leituras novas, nada de acumular. O retrato não muda em execução, e quem lê
//  não tem de tratar uma mudança de mundo.
// ============================================================================

#pragma once

#include "comum.h"

#define LISTA_DADOS "sondagem_mundo_dados.h"
#define ESTADO      EstadoSondagemMundo
#include "gerar_estado.h"

//  Inicia o estado, regista a tabela e os tradutores dos logs, e cria a
//  tarefa. Corre no setup().
void sondagemMundoIniciar();

//  A fotografia: o estado inteiro, de uma publicação só.
void sondagemMundoLer(EstadoSondagemMundo& destino);

//  A leitura parcial: a função recebe o estado debaixo da tranca e copia o que
//  lhe interessa, e mais nada.
void sondagemMundoConsultar(void (*funcao)(const EstadoSondagemMundo& estado, void* contexto),
                            void* contexto);

//  O mundo do retrato, com uma opção por eixo, para a marcarExistenciaNoMundo
//  (comum.h). Só vale com o retrato apurado.
inline uint8_t sondagemMundoDoRetrato(const EstadoSondagemMundo& e) {
  return mundoDe(e.numeroDeFases.valor == FASES_TRIFASICO, e.temExportacao.valor, e.versaoHan.valor);
}
