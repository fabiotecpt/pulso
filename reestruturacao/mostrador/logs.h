// ============================================================================
//  logs.h — O contrato da tarefa logs
//
//  Quem regista entrega e continua: não há resultado para colher, e uma
//  tarefa presa à espera de um log é pior do que um log perdido.
//
//  O SIGNIFICADO DO VALOR é de quem regista o código: escreve o tradutor, e
//  entrega-o no seu Iniciar() pela LOGS_REGISTAR_TRADUTOR. A logs mostra o texto
//  ao lado do número e não sabe o que nenhum dos dois quer dizer.
//
//  OS LOGS NÃO SE ESCREVEM SOZINHOS EM LADO NENHUM: guardam-se, e vê-os quem
//  os pedir — o comando logs da consola, pela logsPercorrer.
// ============================================================================

#pragma once

#include "comum.h"

//  Os quatro primeiros falam do PRODUTO, por ordem de gravidade. O EVENTO é um
//  facto da instalação que tem de sobreviver a um corte de energia. A FALHA e
//  o EVENTO gravam-se logo; os outros esperam pela cadência da logs.
enum NivelDeLog : uint8_t {
  LOG_DETALHE = 0,
  LOG_NOTA    = 1,
  LOG_AVISO   = 2,
  LOG_FALHA   = 3,
  LOG_EVENTO  = 4
};

//  Os dois tempos à frente e os campos curtos atrás: com o alinhamento de oito
//  bytes, é assim que a estrutura fica nos 32 B.
struct MensagemDeLog {
  int64_t    millisDoEvento;
  int64_t    utcDoEvento;       // 0 se ainda não havia hora fidedigna

  int32_t    valor;

  //  O arranque em que a entrada nasceu, contado nos ficheiros dos logs. Zero
  //  = ainda não se sabe.
  uint32_t   sessao;
  uint16_t   codigo;            // ver vocabulario.h

  //  Ocorrências ADICIONAIS fundidas nesta entrada: zero é uma só, três é
  //  quatro vezes. A data é a da ÚLTIMA ocorrência — é a que diz se aquilo
  //  ainda está a acontecer.
  uint16_t   repeticoes;
  NivelDeLog nivel;
};

static_assert(sizeof(MensagemDeLog) == 32, "uma mensagem de log tem de ter 32 B");

//  Recebe o valor cru e escreve no destino o texto que se mostra ao lado dele.
//  TEM DE SER PURO: só o valor, sem ler estados, sem trancas, sem logs —
//  corre na tarefa de quem pede a lista, e não na do dono. Pode deixar o
//  destino vazio, e aí sai só o número.
typedef void (*TradutorDeValorDeLog)(int32_t valor, char* destino, size_t tamanho);

//  Quem percorre recebe as entradas uma a uma, da mais recente para trás, já
//  fundidas. Devolve falso para parar. Corre na tarefa de quem pede.
typedef bool (*VisitanteDeLog)(void* contexto, const MensagemDeLog& mensagem);

void logsIniciar();

void registarLog(NivelDeLog nivel, uint16_t codigo, int32_t valor);

//  Um código, um dono: um segundo tradutor para o mesmo código é recusado, e
//  diz-se no log ("Tradutor recusado", com o código), logo no arranque.
//  Chama-se no Iniciar(), antes de as tarefas correrem, SEMPRE PELA MACRO de
//  baixo: é ela que não deixa compilar um código sem nome na
//  NOMES_DOS_CODIGOS_DE_LOG, que é onde ele ganha o lugar do tradutor.
bool logsRegistarTradutor(uint16_t codigo, TradutorDeValorDeLog tradutor);

#define LOGS_REGISTAR_TRADUTOR(codigo, tradutor)                                             do {                                                                                         static_assert(posicaoDoNomeDoCodigoDeLog(codigo) >= 0,                                                   "codigo de log sem nome na NOMES_DOS_CODIGOS_DE_LOG (vocabulario.h)");       logsRegistarTradutor((codigo), (tradutor));                                              } while (0)

//  Da entrada "desde" (zero é a mais recente) para trás, até "quantos"
//  entradas. Com soAtual, só as deste arranque.
void logsPercorrer(uint16_t desde, uint16_t quantos, bool soAtual, VisitanteDeLog visitante,
                   void* contexto);

//  Uma entrada em texto, em duas metades: os tempos, e o resto — o nível, o
//  nome, o valor cru, a tradução e as repetições. As medidas dos dois buffers
//  são as do vocabulario.h; um buffer mais curto corta a linha no fim.
void logsFormatarMensagem(const MensagemDeLog& mensagem, char* tempos, size_t tamanhoDosTempos,
                          char* texto, size_t tamanhoDoTexto);
