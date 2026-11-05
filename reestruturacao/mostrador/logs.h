// ============================================================================
//  logs.h — O contrato da tarefa logs
//
//  Quem regista entrega e continua: a mensagem vai para uma fila, e não há
//  resultado para colher. Uma tarefa presa à espera de um log é pior do que
//  um log perdido; com a fila cheia, perde-se, e conta-se.
//
//  O SIGNIFICADO DO VALOR é de quem regista o código: escreve o tradutor, e
//  entrega-o no seu Iniciar() pela LOGS_REGISTAR_TRADUTOR. A logs mostra o texto
//  ao lado do número e não sabe o que nenhum dos dois quer dizer.
//
//  OS LOGS NÃO SE ESCREVEM SOZINHOS EM LADO NENHUM: guardam-se — no anel, e
//  do anel nos ficheiros da flash — e vê-os quem os pedir, pela logsPercorrer.
// ============================================================================

#pragma once

#include "comum.h"
#include "rotas.h"

//  A SituacaoDosLogs vem da lista (logs_dados.h).
#define LISTA_DADOS "logs_dados.h"
#define ESTADO      EstadoLogs
#include "gerar_estado.h"

//  Os quatro primeiros falam do PRODUTO, por ordem de gravidade. O EVENTO é um
//  facto da instalação que tem de sobreviver a um corte de energia (o excesso
//  de potência no ICP, a hora legal que mudou). A FALHA e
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
  //  = ainda não se sabe, ou sem flash.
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
//  fundidas e já filtradas. Devolve falso para parar. Corre na tarefa de quem
//  pede.
typedef bool (*VisitanteDeLog)(void* contexto, const MensagemDeLog& mensagem);

//  O que se pede ao percorrer, igual em todos os canais: quem recebe o pedido
//  só traduz os argumentos para aqui. O "saltar" e o "quantos" contam-se
//  DEPOIS da sessão e do nível: saltar=10 com o nível de aviso salta os dez
//  avisos mais recentes. É assim que se vê às páginas: saltar=300 quantos=300
//  é a segunda página.
//
//  A SESSÃO conta-se para trás a partir da atual, como as entradas: 0 é a
//  atual, 1 a anterior. Sem flash, só há a 0.
static const int32_t TODAS_AS_SESSOES = -1;

struct FiltroDeLogs {
  uint16_t   saltar          = 0;                           // as mais recentes que não se mostram
  uint16_t   quantos         = MAXIMO_DE_LOGS_POR_PEDIDO;
  NivelDeLog nivelMinimo     = LOG_DETALHE;
  int32_t    sessoesParaTras = TODAS_AS_SESSOES;
};

//  Cria a fila e a tranca, regista a tabela e os tradutores, e cria a tarefa.
//  Corre no setup() antes de todos os outros Iniciar(): as mensagens deles
//  têm de ter para onde ir.
void logsIniciar();

//  A fotografia: o estado inteiro, de uma publicação só.
void logsLer(EstadoLogs& destino);

//  A leitura parcial: a função recebe o estado debaixo da tranca e copia o que
//  lhe interessa, e mais nada.
void logsConsultar(void (*funcao)(const EstadoLogs& estado, void* contexto), void* contexto);

//  Entrega e devolve de imediato, sem nunca bloquear. Antes do logsIniciar()
//  não faz nada.
void registarLog(NivelDeLog nivel, uint16_t codigo, int32_t valor);

//  Um código, um dono: um segundo tradutor para o mesmo código é recusado, e
//  diz-se no log ("Tradutor recusado", com o código), logo no arranque.
//  Chama-se no Iniciar(), antes de as tarefas correrem, SEMPRE PELA MACRO de
//  baixo: é ela que não deixa compilar um código sem nome na
//  NOMES_DOS_CODIGOS_DE_LOG, que é onde ele ganha o lugar do tradutor.
bool logsRegistarTradutor(uint16_t codigo, TradutorDeValorDeLog tradutor);

#define LOGS_REGISTAR_TRADUTOR(codigo, tradutor)                                             \
  do {                                                                                       \
    static_assert(posicaoDoNomeDoCodigoDeLog(codigo) >= 0,                                   \
                  "codigo de log sem nome na NOMES_DOS_CODIGOS_DE_LOG (vocabulario.h)");     \
    logsRegistarTradutor((codigo), (tradutor));                                              \
  } while (0)

//  Os argumentos de um pedido para o filtro, iguais em todos os canais: a
//  consola e a rota só passam os textos que receberam (nullptr os que não
//  vieram). Sem argumentos nenhuns, só a sessão atual; com filtros, mandam
//  eles, e sem a sessão percorrem-se todas. Falso com o erro escrito.
bool logsFiltroDosArgumentos(bool semArgumentos, const char* sessao, const char* nivel, const char* quantos,
                             const char* saltar, FiltroDeLogs& filtro, char* erro, size_t tamanhoDoErro);

//  Um ficheiro dos logs (/logs-NNNNNN.bin) em texto, com as linhas da
//  consola, para o /api/descarregar com formato=texto. Sai com o
//  Content-Length, como os outros ficheiros.
void logsDescarregarEmTexto(const char* nome, RespostaDaRota& resposta);

//  Do mais recente para trás: primeiro o anel, depois os ficheiros, do mais
//  novo ao mais velho. Devolve quantas entregou ao visitante.
uint16_t logsPercorrer(const FiltroDeLogs& filtro, VisitanteDeLog visitante, void* contexto);

//  O "já salvei" que o sistema pergunta antes de reiniciar: a fila vazia e o
//  anel todo nos ficheiros. Sem flash, verdadeiro — não há onde salvar;
//  enquanto a montagem não estiver decidida, falso.
bool logsJaSalvou();

//  Uma entrada em texto, em duas metades: os tempos, e o resto — o nível, o
//  nome, a tradução (ou o valor cru) e as repetições. As medidas dos dois
//  buffers são as do vocabulario.h; um buffer mais curto corta a linha no fim.
void logsFormatarMensagem(const MensagemDeLog& mensagem, char* tempos, size_t tamanhoDosTempos,
                          char* texto, size_t tamanhoDoTexto);
