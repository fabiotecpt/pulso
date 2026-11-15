// ============================================================================
//  ambiente.h — O contrato da tarefa ambiente
//
//  A TEMPERATURA E A HUMIDADE DA DIVISÃO. Lê o SHT30 por I2C de 15 em 15 s,
//  corrige as leituras pelos parâmetros, e apura:
//    - o valor atual, com os passos da correção e o ponto de orvalho;
//    - a média, a mínima e a máxima de cada quarto de hora, que entrega ao
//      armazenamento (a família ambiente);
//    - os resumos dos dias, de onde saem os indicadores de hoje e dos últimos
//      30 dias.
//
//  O I2C É SÓ DESTA TAREFA: cada transação tem prazo, e a recuperação de um
//  barramento encravado corre aqui. Um sensor que encrava deixa só o ambiente
//  sem valor.
//
//  O QUE AS OUTRAS TAREFAS USAM é o estado. Os indicadores numeram-se pela
//  numeroDoIndicadorDoAmbiente (vocabulario.h).
// ============================================================================

#pragma once

#include "comum.h"

#define LISTA_DADOS "ambiente_dados.h"
#define ESTADO      EstadoAmbiente
#include "gerar_estado.h"

//  Inicia o estado, regista a tabela e os tradutores dos logs, e cria a
//  tarefa. Corre no setup().
void ambienteIniciar();

//  A fotografia: o estado inteiro, de uma publicação só.
void ambienteLer(EstadoAmbiente& destino);

//  O "já salvei" que o sistema pergunta antes de reiniciar: o quarto de hora
//  que estava a meio já foi entregue ao armazenamento, para o arranque
//  seguinte o retomar. Fora de regime, verdadeiro: não há contas a meio.
bool ambienteJaSalvou();

//  A leitura parcial: a função recebe o estado debaixo da tranca e copia o que
//  lhe interessa, e mais nada.
void ambienteConsultar(void (*funcao)(const EstadoAmbiente& estado, void* contexto), void* contexto);
