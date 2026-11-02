// ============================================================================
//  sistema.h — O contrato da tarefa sistema
//
//  O CICLO DE VIDA E A SAÚDE DO PRODUTO, e são a mesma coisa: o aparelho
//  reiniciar bem e saber como reiniciou da última vez. É a única tarefa que
//  distingue um reinício anunciado de um sujo, porque é ela que deixa a marca.
//
//  Quem pede um reinício entrega e continua: a função devolve de imediato, e o
//  reinício acontece depois da espera mínima. É essa espera que deixa a
//  resposta de quem pediu chegar a sair.
// ============================================================================

#pragma once

#include "comum.h"

//  O MotivoDoReinicio e a RazaoDoReset vêm da lista (sistema_dados.h).
#define LISTA_DADOS "sistema_dados.h"
#define ESTADO      EstadoSistema
#include "gerar_estado.h"

//  Colhe a marca da memória RTC, regista como acabou o arranque anterior,
//  inicia o estado e cria a tarefa. Corre no setup(), depois dos logs.
void sistemaIniciar();

//  A fotografia: o estado inteiro, de uma publicação só.
void sistemaLer(EstadoSistema& destino);

//  A leitura parcial: a função recebe o estado debaixo da tranca e copia o que
//  lhe interessa, e mais nada.
void sistemaConsultar(void (*funcao)(const EstadoSistema& estado, void* contexto),
                      void* contexto);

void pedirReinicio(MotivoDoReinicio motivo);

//  O mesmo, com a linha de log que explica porquê. A linha regista-se já, e
//  fica também na memória RTC: se não chegar ao ficheiro dos logs antes do
//  reinício, volta a registar-se no arranque seguinte. Código zero é nenhuma
//  linha.
void pedirReinicioComLog(MotivoDoReinicio motivo, uint16_t codigo, int32_t valor);

//  Verdadeiro desde que um reinício foi pedido e aceite. Quem tem algo a
//  salvar lê isto na sua cadência e salva. Quem pediu e não o vê anunciado
//  pode voltar a pedir: um pedido perdido não deixa o produto parado.
bool vaiReiniciar();

//  O rótulo do motivo ("Comando na consola"…); "?" para um número que não é
//  motivo.
const char* sistemaNomeDoMotivoDoReinicio(int32_t motivo);
