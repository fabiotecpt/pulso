// ============================================================================
//  relogio.h — O contrato da tarefa relogio
//
//  A HORA DO PRODUTO. Tem uma fonte só: o relógio do contador, que o
//  codec_mundo publica cru (o dado relogio, número 1). Não fala com a Base, e
//  não há NTP.
//
//  É TAMBÉM QUEM FAZ TODAS AS CONVERSÕES DE HORAS: o UTC de um instante do
//  Mostrador, o UTC para hora legal de qualquer instante, e as formas ISO.
//  Mais ninguém converte horas.
//
//  DUAS ESCALAS, cada uma com a unidade do que mede:
//    instantes   agoraEmMs(), em ms, no relógio interno; podem ser negativos
//                (uma leitura do contador de antes do arranque).
//    UTC         segundos desde 1970, a convenção de toda a gente. O contador
//                só dá o segundo, e não há mais precisão do que essa para dar.
//  A ponte é o acerto (relogio_dados.h).
//
//  SEM HORA, AS FUNÇÕES DEVOLVEM FALSO e deixam o destino a zero ou vazio.
//  Quem grava trata o falso como "sem hora": um registo em falta é melhor do
//  que um no sítio errado. A hora não sobrevive a um reinício.
//
//  Correm na tarefa de quem chama e não esperam por nada: copiam o acerto e a
//  região do estado, debaixo da tranca, e fazem as contas fora dela. Antes de
//  o relogioIniciar() correr devolvem falso.
// ============================================================================

#pragma once

#include "comum.h"

#define LISTA_DADOS "relogio_dados.h"
#define ESTADO      EstadoRelogio
#include "gerar_estado.h"

//  Uma hora legal decomposta. São componentes de calendário, não quantidades
//  de tempo: ficam curtos.
struct HoraLegal {
  uint16_t ano;
  uint8_t  mes;            // 1..12
  uint8_t  dia;            // 1..31
  uint8_t  diaDaSemana;    // 1 = segunda .. 7 = domingo, como o DiaDaSemana
  uint8_t  hora;           // 0..23
  uint8_t  minuto;         // 0..59
  uint8_t  segundo;        // 0..59
  bool     eVerao;         // hora de verão em vigor nesse instante, pela regra
  int16_t  desvioEmMinutos;   // hora legal − UTC
};

//  Inicia o estado, regista a tabela e os tradutores dos logs, e cria a
//  tarefa. Corre no setup().
void relogioIniciar();

//  A fotografia: o estado inteiro, de uma publicação só.
void relogioLer(EstadoRelogio& destino);

//  A leitura parcial: a função recebe o estado debaixo da tranca e copia o que
//  lhe interessa, e mais nada.
void relogioConsultar(void (*funcao)(const EstadoRelogio& estado, void* contexto),
                      void* contexto);

//  O UTC de um instante do Mostrador, em segundos, com a divisão por defeito:
//  um instante anterior ao acerto fica no segundo certo.
bool relogioUtcDe(int64_t instanteEmMs, int64_t& utc);

//  O UTC de agora.
bool relogioAgora(int64_t& utc);

//  O contrário da relogioUtcDe: o instante do Mostrador em que começou este
//  segundo de UTC, pelo acerto em vigor. Serve a quem dá nascimento a um
//  valor que só conhece pelo UTC (um registo lido de um ficheiro).
bool relogioInstanteDe(int64_t utc, int64_t& instanteEmMs);

//  UTC para hora legal, para QUALQUER instante, passado ou futuro. Não usa o
//  bit de verão do contador, que só vale para o instante lido: sai da regra
//  da UE e do desvio da região.
bool relogioParaHoraLegal(int64_t utc, HoraLegal& destino);

//  O contrário, para uma hora certa: o primeiro UTC depois de depoisDeUtc em
//  que a hora legal marca horaLegal:00:00. Atravessa as mudanças da hora: num dia
//  em que essa hora não existe, dá a que a substitui. Falso sem região.
bool relogioUtcDoProximoInicioDaHora(int64_t depoisDeUtc, uint8_t horaLegal, int64_t& utc);

//  As formas ISO 8601, com LARGURA_DA_HORA_LEGAL carateres no máximo; o
//  destino deve ter TAMANHO_DA_HORA_ISO:
//    UTC     "2026-10-10T18:27:03Z"
//    legal   "2026-10-10T19:27:03+01:00" — o desvio é o que desambigua a hora
//            repetida de outubro.
bool relogioFormatarIsoUtc(int64_t utc, char* destino, size_t tamanho);
bool relogioFormatarIsoLegal(int64_t utc, char* destino, size_t tamanho);

//  A hora ISO de um instante do Mostrador: a legal, ou a UTC se a legal não
//  se souber. Falso sem hora. É o que o TEMPO_ISO escreve.
bool relogioFormatarInstanteIso(int64_t instanteEmMs, char* destino, size_t tamanho);
