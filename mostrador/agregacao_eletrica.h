// ============================================================================
//  agregacao_eletrica.h — O contrato da tarefa agregacao_eletrica
//
//  A TENSÃO E A APARENTE NO TEMPO. Lê do codec_mundo a tensão, a aparente e a
//  potência ativa, e apura:
//    - as médias de cada minuto e os extremos de cada 5 min, que entrega ao
//      armazenamento (as famílias elétrico e extremos, mono ou tri);
//    - os resumos dos dias, de onde saem os indicadores de hoje e dos últimos
//      30 dias;
//    - a potência ativa mínima do dia, entre duas horas dos parâmetros;
//    - o ICP simulado pela curva de disparo do contador, que diz quando há
//      excesso e quando o ICP abriria.
//
//  O MÉTODO é o do motor_eletrico.h, puro. Esta tarefa dá-lhe as leituras e
//  a hora legal, e recebe os minutos e os extremos fechados.
//
//  O QUE AS OUTRAS TAREFAS USAM é o estado. Os indicadores numeram-se pela
//  numeroDoIndicadorEletrico (vocabulario.h).
// ============================================================================

#pragma once

#include "comum.h"

#define LISTA_DADOS "agregacao_eletrica_dados.h"
#define ESTADO      EstadoAgregacaoEletrica
#include "gerar_estado.h"

//  Inicia o estado, regista a tabela e os tradutores dos logs, e cria a
//  tarefa. Corre no setup().
void agregacaoEletricaIniciar();

//  A fotografia: o estado inteiro, de uma publicação só. Tem uns 180 dados:
//  quem a tira não a põe na pilha.
void agregacaoEletricaLer(EstadoAgregacaoEletrica& destino);

//  O "já salvei" que o sistema pergunta antes de reiniciar: o minuto e os
//  5 min que estavam a meio já foram entregues ao armazenamento, para o
//  arranque seguinte os retomar. Fora de regime, verdadeiro: não há contas a
//  meio.
bool agregacaoEletricaJaSalvou();

//  A leitura parcial: a função recebe o estado debaixo da tranca e copia o que
//  lhe interessa, e mais nada.
void agregacaoEletricaConsultar(void (*funcao)(const EstadoAgregacaoEletrica& estado, void* contexto),
                                void* contexto);
