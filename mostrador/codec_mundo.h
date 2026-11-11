// ============================================================================
//  codec_mundo.h — O contrato da tarefa codec_mundo
//
//  O que as outras tarefas podem usar: o EstadoCodecMundo, com as grandezas
//  do contador já descodificadas, os enums das opções dele e os códigos de
//  falha próprios. A lista dos dados é o codec_mundo_dados.h.
//
//  DAQUI PARA A FRENTE NINGUÉM VÊ MODBUS. Quem quer uma grandeza lê-a pelo
//  nome, por fotografia ou leitura parcial, ou pelo número com a
//  registoLerDado (registo.h): o número de uma primária é o endereço do
//  registo, REGISTO_* no vocabulario.h.
//
//  CADA GRANDEZA TRAZ O SEU INSTANTE, no campo instante do próprio Dado: o
//  agoraEmMs() em que a Base a leu. PODE SER NEGATIVO — uma leitura feita
//  antes de o Mostrador arrancar —, e as contas com ele dão certo sem cuidado
//  nenhum. Quem quer a hora UTC pede-a ao relogio.
//
//  O RELÓGIO DO CONTADOR vem cru, em doze bytes: parti-lo e julgá-lo é do
//  relogio, e de mais ninguém.
// ============================================================================

#pragma once

#include "comum.h"

#define LISTA_DADOS "codec_mundo_dados.h"
#define ESTADO      EstadoCodecMundo
#include "gerar_estado.h"

//  Códigos PRÓPRIOS do codec_mundo para o codigoDaUltimaFalha e o
//  ultimoCodigoDosDados, nos casos em que a Base respondeu 200 e mesmo assim
//  não serve. Ficam abaixo de -199 para não colidirem com os do HTTPClient (-1
//  a -11) nem com os da base (-100 a -106).
//
//  Leitura de um código de falha, por gama:
//     400, 500, ...  o HTTP com que a Base respondeu
//     -1 a -11       a Base não respondeu (HTTPClient)
//     -100 a -106    nem se tentou, ou o corpo não chegou bem (base)
//     -201 a -204    os de baixo
//     -211 a -215    o JSON não se analisa, com a causa
static const int32_t LISTA_NAO_CONFERE      = -201;   // 200, mas a lista devolvida não é a desejada
static const int32_t LISTA_NAO_COUBE        = -202;   // o corpo do POST não coube
static const int32_t LISTA_SEM_RESPOSTA     = -203;   // a base não devolveu o pedido a tempo
static const int32_t LISTA_FORMA_INESPERADA = -204;   // o JSON lê-se, mas falta o que o contrato garante

//  O JSON QUE NÃO SE ANALISA leva a causa no próprio código: este valor menos
//  o código do DeserializationError do ArduinoJson. Com a versão de hoje: -211
//  vazio, -212 incompleto, -213 inválido, -214 sem memória, -215 demasiado
//  fundo.
static const int32_t LISTA_JSON_ILEGIVEL    = -210;

//  Inicia o estado, regista a tabela e os tradutores dos logs, e cria a
//  tarefa. Corre no setup().
void codecMundoIniciar();

//  A fotografia: o estado inteiro, de uma publicação só. São uns 1,5 KB: quem
//  a tira não a põe na pilha.
void codecMundoLer(EstadoCodecMundo& destino);

//  A leitura parcial: a função recebe o estado debaixo da tranca e copia o que
//  lhe interessa, e mais nada.
void codecMundoConsultar(void (*funcao)(const EstadoCodecMundo& estado, void* contexto),
                         void* contexto);
