// ============================================================================
//  dinheiro.h — O contrato da tarefa dinheiro
//
//  OS EUROS AO LADO DA ENERGIA. Lê os tarifários dos dois ficheiros do
//  dinheiro (os do cliente e os do servidor), e faz as contas sobre os baldes
//  da agregacao_energia: o mês até hoje e a estimativa do mês, com o par atual
//  (o atual do consumo e o atual do excedente) e, na estimativa, o que se
//  ganharia com outro consumo, outro excedente ou outra combinação; e o
//  consumo e o excedente por hora da potência de agora.
//
//  AS CONTAS são as do contas_do_dinheiro.h, puras, as mesmas do protótipo da
//  página. Os tarifários não são dados: vêem-se pelo /api/descarregar, e
//  gravam-se pela rota do dinheiro, que os valida.
//
//  O QUE AS OUTRAS TAREFAS USAM é o estado, e a opção do tarifário atual do
//  consumo, que a erse lê para o período na opção do cliente.
// ============================================================================

#pragma once

#include "comum.h"
#include "erse.h"   // a OpcaoTarifaria

#define LISTA_DADOS "dinheiro_dados.h"
#define ESTADO      EstadoDinheiro
#include "gerar_estado.h"

//  Inicia o estado, regista a tabela, os tradutores dos logs e as rotas, e
//  cria a tarefa. Corre no setup().
void dinheiroIniciar();

//  A fotografia: o estado inteiro, de uma publicação só.
void dinheiroLer(EstadoDinheiro& destino);

//  A leitura parcial: a função recebe o estado debaixo da tranca e copia o que
//  lhe interessa, e mais nada.
void dinheiroConsultar(void (*funcao)(const EstadoDinheiro& estado, void* contexto), void* contexto);

//  A opção do tarifário atual do consumo. Falso sem ele (ou antes de o
//  ficheiro dos tarifários se ler). Corre na tarefa de quem chama, debaixo de
//  um spinlock; quando muda, o dinheiro acorda a erse (erseAvisarOpcao).
bool dinheiroOpcaoDoAtualDoConsumo(OpcaoTarifaria& destino);
