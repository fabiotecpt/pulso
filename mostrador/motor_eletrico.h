// ============================================================================
//  motor_eletrico.h — A tensão e a aparente no tempo, e a curva do ICP
//
//  MÓDULO PURO, como o motor_de_energia: não conhece o Arduino, o FreeRTOS,
//  as tarefas nem as tabelas. Só contas sobre inteiros; o que precisa de fora
//  entra pelas ligações (a hora legal, para onde vão os minutos e os extremos
//  que fecham). Corre no ESP32 e, mais tarde, compilado para WebAssembly, no
//  browser (pendente, documentação geral, 65).
//
//  OS CANAIS: a tensão de cada fase (0 a 2, a L1 a L3) e a aparente de cada
//  série, com as séries da energia (SERIE_TOTAL e SERIE_L1 a L3). No
//  monofásico há a tensão da L1 e a aparente total, como no codec_mundo.
//
//  AS JANELAS
//    Cada leitura nova entra na janela do SEU instante, e não no de quem a
//    vê: o minuto (as médias) e os 5 min (os extremos). Um intervalo fecha
//    quando todos os canais de que depende já mostraram uma leitura depois do
//    fim dele, ou, no máximo, quando o relógio passa o fim do intervalo
//    seguinte. Por isso há até duas janelas abertas de cada. Uma leitura de
//    um intervalo já fechado ignora-se e conta-se.
//
//  AS MÉDIAS DO MINUTO: a da tensão é quadrática, a da aparente aritmética.
//  No trifásico, a aparente total do minuto é a soma das médias das fases (é
//  o que se guarda no ficheiro e o que a reconstrução refaz); a aparente
//  total lida só serve o máximo dos extremos, que é o das leituras e não a
//  soma dos máximos das fases, que podem ter acontecido em instantes
//  diferentes.
//
//  OS RESUMOS DOS DIAS: um por dia legal, num anel de 31 dias, com os
//  extremos, as somas das médias e o tempo conhecido de cada canal. Os
//  indicadores dos últimos N dias saem deles, e a mínima e a máxima contam
//  também com as janelas ainda abertas do motor. A memória é de quem os
//  cria.
//
//  O ICP: a curva de disparo do DEF-C44-506 (E-REDES, JUL 2020, anexo B1),
//    Tdisp = Q / (S / Slimite − k)
//  contada só enquanto S > k × Slimite. O contador de tempo sobe com o tempo
//  entre leituras e volta a zero logo que se desce.
// ============================================================================

#pragma once

#include <stdint.h>
#include <stddef.h>

#include "vocabulario.h"
#include "motor_de_energia.h"   // as datas legais e a HoraLegalDoMotor

//  A marca do motor. Muda sempre que o método muda, para o .wasm embutido no
//  firmware se poder conferir contra o motor que compilou com ele.
static const uint16_t VERSAO_DO_MOTOR_ELETRICO = 1;

// ---------------------------------------------------------------------------
//  Medidas
// ---------------------------------------------------------------------------
static const int64_t ELETRICO_MINUTO_S    = 60LL;
static const int64_t ELETRICO_INTERVALO_S = 300LL;    // os extremos

static const uint8_t ELETRICO_FASES  = 3;
static const uint8_t ELETRICO_SERIES = NUMERO_DE_SERIES_DA_ENERGIA;

static const uint8_t ELETRICO_JANELAS_ABERTAS = 2;

//  Hoje e os 30 dias anteriores.
static const uint16_t ELETRICO_DIAS_DOS_RESUMOS = 31;

// ---------------------------------------------------------------------------
//  O que entra e sai do motor
// ---------------------------------------------------------------------------

//  Um extremo, com o momento em que aconteceu. Medido é o de uma leitura
//  deste arranque, com o instante dela; o de um ficheiro tem o início do
//  intervalo de 5 min e o instante a zero. Adaptado é o que veio de uma
//  média de 1 min, e não de leituras: uma origem indireta. Num empate, fica
//  o mais recente; no mesmo segundo, a leitura ganha à média. Injetada só se
//  marca na aparente que conta, quando o maior sentido foi o exportado.
struct ExtremoEletrico {
  bool     existe;
  bool     medido;
  uint32_t valor;          // décimas de V ou VA
  int64_t  utc;
  int64_t  instanteEmMs;   // 0 = do ficheiro
  bool     adaptado;
  bool     injetada;
};

//  Um minuto fechado: as médias, como vão para o ficheiro. A aparente vai
//  separada pelo sentido, e as duas médias são do minuto inteiro: somam a
//  aparente que passou nos cabos. Os segundos dizem a parte do minuto a
//  importar (0 é só exportação, 60 só importação), e com eles sabe-se a
//  aparente enquanto importava: importada × 60 / segundos.
struct MinutoEletrico {
  int64_t  utc;                                // o início do minuto
  bool     temTensao[ELETRICO_FASES];
  uint16_t tensao[ELETRICO_FASES];             // décimas de V, quadrática
  bool     temAparente[ELETRICO_SERIES];
  uint32_t aparente[ELETRICO_SERIES];          // VA, a importada mais a exportada
  uint32_t importada[ELETRICO_SERIES];         // VA
  uint32_t exportada[ELETRICO_SERIES];         // VA
  uint8_t  segundosAImportar[ELETRICO_SERIES]; // não há no total do trifásico
};

//  Os extremos de 5 min fechados.
struct ExtremosEletricos {
  int64_t         utc;                         // o início do intervalo
  ExtremoEletrico tensaoMinima[ELETRICO_FASES];
  ExtremoEletrico tensaoMaxima[ELETRICO_FASES];
  ExtremoEletrico importadaMaxima[ELETRICO_SERIES];
  ExtremoEletrico exportadaMaxima[ELETRICO_SERIES];
  ExtremoEletrico totalMaximo;                 // a maior soma dos dois sentidos no total: o que passou nos cabos
};

//  A aparente que conta, nos indicadores e no ICP: a importada. Com o controlo
//  da exportação ligado no contador, a do maior sentido. O contador trata os
//  dois sentidos em separado, e nunca os soma.
ExtremoEletrico eletricoAparenteMaxima(const ExtremosEletricos& extremos, uint8_t serie, bool contaExportacao);
uint32_t        eletricoAparenteMedia(const MinutoEletrico& minuto, uint8_t serie, bool contaExportacao);

//  A aparente total de um minuto trifásico, pela soma das fases; sem as três,
//  fica sem valor.
void eletricoTotalDasFases(MinutoEletrico& minuto);

struct LigacoesDoMotorEletrico {
  void* contexto;

  //  A hora legal de um UTC. Falso sem hora legal.
  bool (*horaLegal)(void* contexto, int64_t utc, HoraLegalDoMotor& destino);

  //  Um minuto fechado: o registo do ficheiro elétrico. Pode ser nulo.
  void (*minutoFechado)(void* contexto, const MinutoEletrico& minuto);

  //  Os extremos de 5 min fechados: o registo do ficheiro de extremos. Pode
  //  ser nulo.
  void (*extremosFechados)(void* contexto, const ExtremosEletricos& extremos);

  //  O controlo da exportação no ICP: com ele, os indicadores da aparente
  //  contam também a exportada.
  bool contaExportacao = false;
};

struct ParametrosDoMotorEletrico {
  bool    trifasico;
  uint8_t minimoDeAmostras;    // abaixo disto a média fica sem valor; 0 = qualquer
};

// ---------------------------------------------------------------------------
//  O motor
// ---------------------------------------------------------------------------

struct JanelaDoMinuto {
  int64_t  inicio;                                     // UTC; 0 = livre
  uint64_t somaDosQuadrados[ELETRICO_FASES];           // décimas de V ao quadrado
  uint32_t amostrasDaTensao[ELETRICO_FASES];
  uint64_t somaDaImportada[ELETRICO_SERIES];           // VA
  uint64_t somaDaExportada[ELETRICO_SERIES];           // VA
  uint32_t segundosAImportar[ELETRICO_SERIES];         // 60 por leitura a importar
  uint32_t amostrasDaAparente[ELETRICO_SERIES];
};

struct JanelaDosExtremos {
  int64_t         inicio;                              // UTC; 0 = livre
  ExtremoEletrico tensaoMinima[ELETRICO_FASES];
  ExtremoEletrico tensaoMaxima[ELETRICO_FASES];
  ExtremoEletrico importadaMaxima[ELETRICO_SERIES];
  ExtremoEletrico exportadaMaxima[ELETRICO_SERIES];
  ExtremoEletrico totalMaximo;
};

struct MotorEletrico {
  ParametrosDoMotorEletrico parametros;
  LigacoesDoMotorEletrico   ligacoes;

  bool tensaoExiste[ELETRICO_FASES];
  bool aparenteExiste[ELETRICO_SERIES];

  JanelaDoMinuto    minutos[ELETRICO_JANELAS_ABERTAS];
  JanelaDosExtremos extremos[ELETRICO_JANELAS_ABERTAS];
  int64_t           ultimoMinutoFechado;               // UTC do início; 0 = nenhum
  int64_t           ultimosExtremosFechados;

  //  O UTC da última leitura de cada canal; 0 = nenhuma.
  int64_t vistoTensao[ELETRICO_FASES];
  int64_t vistoAparente[ELETRICO_SERIES];

  uint32_t amostrasIgnoradas;                          // de janelas já fechadas
};

//  Tudo a zero. Os canais que existem saem dos parâmetros: no monofásico a
//  tensão da L1 e a aparente total; no trifásico as três tensões e as quatro
//  aparentes.
void eletricoIniciar(MotorEletrico& m, const ParametrosDoMotorEletrico& parametros,
                     const LigacoesDoMotorEletrico& ligacoes);

//  Uma leitura nova da tensão de uma fase (0 a 2), em décimas de V.
void eletricoAmostrarTensao(MotorEletrico& m, uint8_t fase, int64_t utc, uint16_t valor,
                            int64_t instanteEmMs);

//  Uma leitura nova da aparente de uma série (SERIE_*), em VA, nos dois
//  sentidos. Num canal só um deles passa de zero; no total de um trifásico
//  podem ser os dois, com fases a importar e outras a exportar.
void eletricoAmostrarAparente(MotorEletrico& m, uint8_t serie, int64_t utc, uint32_t importada,
                              uint32_t exportada, int64_t instanteEmMs);

//  Fecha os intervalos que já se podem fechar.
void eletricoFecharPorTempo(MotorEletrico& m, int64_t agoraUtc);

//  O que vai a meio, sem fechar: o minuto e os 5 min abertos mais recentes,
//  com o que já juntaram. É o que se grava quando um reinício é anunciado.
//  Falso sem janela aberta.
bool eletricoMinutoParcial(const MotorEletrico& m, MinutoEletrico& destino);
bool eletricoExtremosParciais(const MotorEletrico& m, ExtremosEletricos& destino);

//  Retoma o que ficou a meio antes de um reinício, logo a seguir ao
//  eletricoIniciar e antes de qualquer leitura. O minuto entra como uma
//  leitura de cada canal (a média quadrática da tensão, pelo seu quadrado):
//  as leituras seguintes juntam-se a ele, e a média parcial pesa o mesmo do
//  que uma leitura. Os extremos entram tal como estão.
void eletricoRetomarMinuto(MotorEletrico& m, const MinutoEletrico& minuto);
void eletricoRetomarExtremos(MotorEletrico& m, const ExtremosEletricos& extremos);

// ---------------------------------------------------------------------------
//  Os resumos dos dias
// ---------------------------------------------------------------------------
//  A casa de um dia é o número dele desde 1970 módulo 31. Uma casa de outro
//  dia limpa-se ao receber o primeiro valor do dia novo; um valor de um dia
//  mais antigo do que o da casa ignora-se.

struct ResumoDaTensao {
  ExtremoEletrico minima;
  ExtremoEletrico maxima;
  uint64_t        somaDosQuadrados;     // das médias de 1 min
  uint16_t        minutos;              // com média
  uint16_t        intervalos;           // de 5 min com extremos
};

struct ResumoDaAparente {
  ExtremoEletrico maxima;
  uint64_t        somaDasMedias;        // das médias de 1 min
  uint16_t        minutos;
  uint16_t        intervalos;
};

struct ResumoDoDia {
  int32_t          data;                // AAAAMMDD legal; 0 = casa vazia
  ResumoDaTensao   tensao[ELETRICO_FASES];
  ResumoDaAparente aparente[ELETRICO_SERIES];
};

void eletricoLimparResumos(ResumoDoDia* dias);

//  O dia legal em curso, com a fronteira dele: para percorrer muitos
//  minutos seguidos (a reconstrução), a hora legal só se pergunta quando um
//  UTC sai do dia. As meias-noites são as da motorMeiaNoite, que corrige os
//  dias de 23 h e de 25 h da mudança de hora.
struct DiaLegalEmCurso {
  int32_t data;          // AAAAMMDD; 0 = nenhum
  int64_t inicioUtc;
  int64_t fimUtc;        // a meia-noite seguinte, já fora do dia
};

//  A data legal de um UTC; zero sem hora legal. Com um dia em curso, usa-o e
//  atualiza-o.
int32_t eletricoDataLegal(const LigacoesDoMotorEletrico& ligacoes, int64_t utc, DiaLegalEmCurso* emCurso);

void eletricoSomarMinuto(ResumoDoDia* dias, const LigacoesDoMotorEletrico& ligacoes,
                         const MinutoEletrico& minuto, DiaLegalEmCurso* emCurso = nullptr);

//  Os extremos de 5 min fechados. Sem contar o tempo, quando não vêm de
//  leituras: os de um intervalo que se perdeu, tirados das médias dele.
void eletricoSomarExtremos(ResumoDoDia* dias, const LigacoesDoMotorEletrico& ligacoes,
                           const ExtremosEletricos& extremos, bool contaNoTempo = true,
                           DiaLegalEmCurso* emCurso = nullptr);

//  Os extremos que as médias de um minuto dão, adaptados: a média como
//  mínima e como máxima da tensão, e como máxima da aparente, com o instante
//  do minuto. Na reconstrução, cada minuto entra também assim, sem contar no
//  tempo conhecido: a mínima é a menor dos extremos e das médias, e a máxima
//  a maior. Com extremos no intervalo, quase nunca mudam nada; sem eles (um
//  corte perde o intervalo em curso, mas não os minutos que já fecharam),
//  preenchem o buraco.
void eletricoExtremosDoMinuto(const MinutoEletrico& minuto, ExtremosEletricos& destino);

// ---------------------------------------------------------------------------
//  Os indicadores dos últimos N dias
// ---------------------------------------------------------------------------
//  Os N dias legais até hoje, com hoje incluído até agora. A mínima e a
//  máxima contam também com os extremos das janelas abertas do motor, para
//  uma leitura nova aparecer logo; a média e o tempo conhecido, só com o que
//  fechou. O tempo conhecido conta-se contra a janela inteira, em décimas de
//  %; -1 sem janela.

struct IndicadoresDaTensao {
  ExtremoEletrico minima;
  ExtremoEletrico maxima;
  bool            temMedia;
  uint16_t        media;                // quadrática
  int16_t         conhecidoDosExtremos;
  int16_t         conhecidoDaMedia;
};

struct IndicadoresDaAparente {
  ExtremoEletrico maxima;
  bool            temMedia;
  uint32_t        media;
  int16_t         conhecidoDaMaxima;
  int16_t         conhecidoDaMedia;
};

struct IndicadoresEletricos {
  int64_t               inicioUtc;      // a meia-noite legal em que a janela começa; 0 = sem hora
  IndicadoresDaTensao   tensao[ELETRICO_FASES];
  IndicadoresDaAparente aparente[ELETRICO_SERIES];
};

void eletricoIndicadores(const ResumoDoDia* dias, const LigacoesDoMotorEletrico& ligacoes,
                         uint16_t numeroDeDias, int64_t agoraUtc, const MotorEletrico* abertas,
                         IndicadoresEletricos& destino);

//  O início da janela de minuto e da de 5 min mais recentes, ainda abertas;
//  0 sem nenhuma.
int64_t eletricoMinutoAberto(const MotorEletrico& m);
int64_t eletricoExtremosAbertos(const MotorEletrico& m);

// ---------------------------------------------------------------------------
//  A janela das horas da potência mínima
// ---------------------------------------------------------------------------
//  Em hora legal, com as duas horas incluídas: 3 e 4 é das 03:00 às 04:59. Um
//  início depois do fim atravessa a meia-noite; iguais são uma hora só.

bool eletricoNaJanelaHoraria(uint8_t inicio, uint8_t fim, uint8_t hora);

//  A data legal (AAAAMMDD) em que começou a janela a que esta hora pertence:
//  é ela que diz se uma leitura é da mesma janela que a anterior. Zero fora
//  da janela.
int32_t eletricoDataDaJanelaHoraria(uint8_t inicio, uint8_t fim, const HoraLegalDoMotor& hora);

// ---------------------------------------------------------------------------
//  O ICP
// ---------------------------------------------------------------------------
//  As tolerâncias em décimas (12 é 1,2), e as potências em VA.

//  k × limite: acima disto o contador de tempo anda.
int64_t eletricoLimiarDoIcp(uint8_t toleranciaEmDecimas, int64_t limiteVa);

//  Se o ICP de um trifásico controla cada fase, além da soma delas.
bool eletricoIcpControlaAsFases(int64_t contratadaVa, bool soASoma, int64_t contratadaMaximaDaSomaVa);

//  O limite por fase: o maior de contratada / 3 e SPMF / k.
int64_t eletricoLimiteDoIcpPorFase(int64_t contratadaVa, int64_t potenciaMaximaPorFaseVa,
                                   uint8_t toleranciaEmDecimas);

//  O tempo de disparo para esta aparente, em ms; -1 se não passa o limiar
//  (o tempo é infinito) ou sem limite.
int64_t eletricoTempoDeDisparoMs(uint16_t constanteQ, uint8_t toleranciaEmDecimas, int64_t limiteVa,
                                 int64_t aparenteVa);

//  O contador de tempo de uma série.
struct ContadorDoIcp {
  bool    emExcesso;
  int64_t desdeEmMs;              // o instante da leitura que abriu o excesso
  int64_t tempoEmExcessoMs;       // o Ti do documento
  int64_t ultimaLeituraEmMs;
  int64_t disparoPrevistoEmMs;    // só com o excesso aberto
  int64_t aparenteVa;             // a da última leitura
};

static const uint8_t ICP_SEM_MUDANCA      = 0;
static const uint8_t ICP_EXCESSO_COMECOU  = 1;
static const uint8_t ICP_EXCESSO_TERMINOU = 2;

//  Uma leitura nova da aparente de uma série. Devolve o que mudou. Quando o
//  excesso termina, o desdeEmMs fica com o início dele, para se saber quanto
//  durou.
uint8_t eletricoAmostrarIcp(ContadorDoIcp& c, int64_t instanteEmMs, int64_t aparenteVa,
                            uint16_t constanteQ, uint8_t toleranciaEmDecimas, int64_t limiteVa);

// ---------------------------------------------------------------------------
//  A aparente nos ficheiros
// ---------------------------------------------------------------------------
//  Quatro bytes por série: 13 bits da importada, 13 da exportada e 6 dos
//  segundos a importar. Sem valor, é tudo a 1.
//
//  Cada potência grava-se num código de 13 bits, com o passo a crescer com o
//  valor: exata nos consumos de uma casa, e a chegar aos 250 kVA.
//      0 a 5 kVA      de 1 em 1 VA
//      5 a 15 kVA     de 5 em 5 VA
//     15 a 55 kVA     de 50 em 50 VA
//     55 a 250 kVA    de 500 em 500 VA
//  Um valor maior grava-se como 250 kVA. Os códigos crescem com a potência,
//  mas não se somam: as contas fazem-se com os VA já descodificados.

static const uint32_t APARENTE_SEM_VALOR_NO_REGISTO = 0xFFFFFFFFUL;
static const uint8_t  SEGUNDOS_SEM_VALOR            = 63;   // os extremos não os têm

//  Nos extremos do total de um trifásico, os 6 bits dizem o máximo que passou
//  nos cabos (os dois sentidos somados na mesma leitura). Está sempre entre o
//  maior dos dois máximos e a soma deles: grava-se o ponto desse intervalo, de
//  0 a 62. Com 63, não se sabe, e fica o maior.
static const uint8_t PASSOS_DO_TOTAL = 62;
uint8_t  eletricoPontoDoTotal(uint32_t importada, uint32_t exportada, uint32_t total);
uint32_t eletricoTotalDoPonto(uint32_t importada, uint32_t exportada, uint8_t ponto);

uint16_t eletricoCodificarVa(uint32_t va);
uint32_t eletricoDescodificarVa(uint16_t codigo);

uint32_t eletricoJuntarAparente(uint32_t importada, uint32_t exportada, uint8_t segundosAImportar);

//  Falso sem valor.
bool eletricoSepararAparente(uint32_t registo, uint32_t& importada, uint32_t& exportada,
                             uint8_t& segundosAImportar);

// ---------------------------------------------------------------------------
//  Contas
// ---------------------------------------------------------------------------

//  A raiz quadrada inteira, arredondada ao mais próximo.
uint64_t eletricoRaizArredondada(uint64_t q);
