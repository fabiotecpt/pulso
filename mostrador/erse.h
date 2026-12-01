// ============================================================================
//  erse.h — O contrato da tarefa erse
//
//  DIZ EM QUE PERÍODO HORÁRIO CAI UM INSTANTE, pela tabela da ERSE: no ciclo
//  diário, no ciclo semanal, e o que se aplica ao cliente (erse_dados.h).
//
//  DUAS PORTAS PARA A MESMA RESPOSTA:
//    erseClassificarPeriodo   os períodos de um instante QUALQUER, pelo UTC
//                             dele. É o que a agregacao usa: quem fecha às 08:00
//                             o quarto que acumulou desde as 07:45 pergunta pelo
//                             UTC da medição, e não pelo agora. A variante
//                             ...DaHoraLegal recebe a hora legal já feita.
//    o estado                 os períodos do agora, republicados a cada
//                             passagem, para o ecrã, a consola e a API.
//  As duas saem da mesma função: o estado é só a classificação do agora.
//
//  NÃO SE CLASSIFICA PELO PERÍODO QUE O CONTADOR PUBLICA (o 11): lê-se de
//  tempos a tempos e chega atrasado nas transições. Serve para o ecrã e para a
//  comparação, não para classificar.
// ============================================================================

#pragma once

#include "comum.h"
#include "relogio.h"

#define LISTA_DADOS "erse_dados.h"
#define ESTADO      EstadoErse
#include "gerar_estado.h"

//  O que a erseClassificarPeriodo devolve. Com a situação pronta, os
//  períodos vêm todos preenchidos; sem ela, não vem nenhum, e a situação diz
//  o que falta.
struct ClassificacaoDoPeriodo {
  SituacaoDaErse situacao;
  PeriodoHorario periodoNoCicloDiario;
  PeriodoHorario periodoNoCicloSemanal;
  PeriodoHorario periodoNoCicloEmVigor;    // o diário ou o semanal, pelo ciclo do contador
  bool           temOpcaoTarifaria;        // há um tarifário atual do consumo (o dinheiro)
  PeriodoHorario periodoNaOpcaoTarifaria;  // só com temOpcaoTarifaria
  int64_t        inicioDoQuartoEmUtc;      // o quarto de hora a que o UTC pertence
};

//  Inicia o estado, regista a tabela e os tradutores dos logs, e cria a
//  tarefa. Corre no setup().
void erseIniciar();

//  A fotografia: o estado inteiro, de uma publicação só.
void erseLer(EstadoErse& destino);

//  A leitura parcial: a função recebe o estado debaixo da tranca e copia o que
//  lhe interessa, e mais nada.
void erseConsultar(void (*funcao)(const EstadoErse& estado, void* contexto), void* contexto);

//  O dinheiro chama-a quando o tarifário atual do consumo muda: a erse acorda
//  e lê a opção nova, sem esperar pelo quarto de hora seguinte.
void erseAvisarOpcao();

//  Os períodos do instante com este UTC, em segundos. Verdadeiro com a
//  situação pronta. Corre na tarefa de quem chama e não espera por nada: lê as
//  folhas já extraídas debaixo de uma tranca, e mais nada.
bool erseClassificarPeriodo(int64_t utc, ClassificacaoDoPeriodo& destino);

//  O mesmo, para quem já tem a hora legal deste UTC (da relogioParaHoraLegal,
//  do mesmo instante): poupa a segunda conversão. É a mesma classificação,
//  quarto a quarto; uma hora legal de outro instante dá o período errado.
bool erseClassificarPeriodoDaHoraLegal(int64_t utc, const HoraLegal& horaLegal, ClassificacaoDoPeriodo& destino);

//  O texto JSON da tabela e o tamanho dele, sem terminador: a que está em uso
//  (o origemDaTabela diz de onde vem), e a do código. Antes de a tarefa
//  decidir, a tabela em uso é a do código. O texto vive para sempre.
void erseTabelaEmUso(const char*& texto, size_t& tamanho);
void erseTabelaDoCodigo(const char*& texto, size_t& tamanho);
