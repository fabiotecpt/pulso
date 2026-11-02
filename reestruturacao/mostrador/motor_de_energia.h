// ============================================================================
//  motor_de_energia.h — Os totalizadores transformados em energia no tempo
//
//  MÓDULO PURO: não conhece o Arduino, o FreeRTOS, as tarefas nem as tabelas.
//  Só contas sobre inteiros, e o que precisa de fora entra pelas ligações
//  (a hora legal, os períodos da ERSE, para onde vai a energia, quando ceder o
//  processador). É assim para o mesmo código poder correr no ESP32 e, mais
//  tarde, compilado para WebAssembly, no browser (arquitetura.md, ponto 22).
//
//  UM MOTOR POR SÉRIE: o total, com os totalizadores agregados, e no trifásico
//  cada fase, com os dela. O método é o mesmo nas quatro.
//
//  OS POSTES
//    Tudo o que se conta passa por postes: um par A+/A− válido com o seu UTC.
//    Entre dois postes seguidos, a energia é a diferença deles, e o que se faz
//    com ela depende de quantos registos de 5 min faltam pelo meio: com um ou
//    nenhum, é um intervalo medido, repartido pelo tempo; com mais, é uma
//    lacuna, repartida pelo perfil ou a potência constante. Dois postes que
//    não se podem usar juntos são um corte.
//
//  AS TRÊS CONTAS do saldo quarto-horário: consumo, excedente e cancelado. O
//  balanço é do quarto inteiro, nunca de cada intervalo. É por elas que tudo
//  se guarda, nunca pelo A+ e pelo A−.
//
//  O REGIME
//    As leituras do contador decidem os limites de 5 min: cada limite dá o
//    registo do ficheiro de energia, e um poste ou um registo em falta. A
//    primeira leitura depois de uma falta é o poste que fecha a lacuna.
//
//  O ANEL de quartos (arquitetura.md, ponto 20) é do motor, e só ele lhe
//  escreve. A memória é de quem cria o motor.
//
//  O DIA TÍPICO sai do anel: as 24 horas legais das últimas 168 h, cada uma
//  com as três contas nos dois ciclos, por período. É o perfil das lacunas,
//  e o dono do motor tira dele a média e a estimativa. A memória também é de
//  quem cria o motor.
// ============================================================================

#pragma once

#include <stdint.h>
#include <stddef.h>

#include "vocabulario.h"

//  A marca do motor. Muda sempre que o método muda, para o .wasm embutido no
//  firmware se poder conferir contra o motor que compilou com ele.
static const uint16_t VERSAO_DO_MOTOR_DE_ENERGIA = 3;

// ---------------------------------------------------------------------------
//  Medidas, em segundos de UTC
// ---------------------------------------------------------------------------
static const int64_t MOTOR_INTERVALO_S = 300LL;    // um registo do ficheiro de energia
static const int64_t MOTOR_QUARTO_S    = 900LL;
static const int64_t MOTOR_HORA_S      = 3600LL;
static const int64_t MOTOR_DIA_S       = 86400LL;

//  Distância máxima entre uma leitura e o limite de 5 min para entrar na
//  conta do registo. É a margem única: passado este tempo, nenhuma leitura
//  pode contar para o limite, e ele decide-se sem esperar mais.
static const int64_t MOTOR_TOLERANCIA_DO_LIMITE_S = 60LL;

//  Quantos registos em falta entre dois postes ainda se interpolam. Mais do
//  que isto é uma lacuna.
static const int64_t MOTOR_REGISTOS_A_INTERPOLAR = 1;

//  O dia típico: os dias que entram, quantos têm de contar numa hora, quanto
//  tempo com hora certa faz um dia contar, e quantas horas válidas o tornam
//  útil.
static const uint8_t  MOTOR_DIAS_DO_DIA_TIPICO          = 7;
static const uint16_t MOTOR_QUARTOS_DO_DIA_TIPICO       = 7 * 96;
static const uint8_t  MOTOR_DIAS_MINIMOS_NA_HORA        = 2;
static const int64_t  MOTOR_SEGUNDOS_MINIMOS_NA_HORA    = 1800LL;
static const uint8_t  MOTOR_HORAS_DO_DIA                = 24;
static const uint8_t  MOTOR_HORAS_MINIMAS_DO_DIA_TIPICO = 12;

//  Uma lacuna longa reparte-se por milhares de quartos: de tantos em tantos,
//  cede-se o processador.
static const uint16_t MOTOR_QUARTOS_ENTRE_PAUSAS = 512;

//  Hoje e os sete dias anteriores, uma casa por quarto UTC: 8 × 96 + 4, para
//  caber o dia de 100 quartos de outubro.
static const uint16_t NUMERO_DE_CASAS_DO_ANEL = 772;

// ---------------------------------------------------------------------------
//  O anel
// ---------------------------------------------------------------------------
//  A casa de um quarto é o número dele (utc / 900) módulo o número de casas.
//  Não guarda a data nem o período: classificam-se ao ler. Uma casa limpa a
//  zeros é um quarto sem energia conhecida. As energias cabem em 32 bits: um
//  quarto não leva mais do que a potência contratada consegue em 15 min.
struct CasaDoAnel {
  uint32_t energia[NUMERO_DE_CONTAS_DA_ENERGIA];              // Wh, pela ordem CONTA_*
  uint32_t energiaHoraIncerta[NUMERO_DE_CONTAS_DA_ENERGIA];   // Wh, de lacunas que mudaram de hora
  uint32_t energiaPeriodoIncerto;                             // Wh, das três contas
  uint16_t segundosConhecidos;                                // 0..900
  uint16_t segundosHoraIncerta;                               // 0..900
};

static_assert(sizeof(CasaDoAnel) == 32, "uma casa do anel tem de ter 32 B");

// ---------------------------------------------------------------------------
//  O dia típico
// ---------------------------------------------------------------------------
//  Cada quarto do anel entra na hora legal dele, classificado pelo período
//  verdadeiro desse dia: a mistura de períodos de uma hora fica a da semana.
//  Só conta a energia com a hora certa. No fim, cada hora válida passa a uma
//  hora inteira, em mWh, e as inválidas interpolam-se, balde a balde, entre
//  as válidas mais próximas, com a volta pela meia-noite.
static const uint8_t MOTOR_CICLO_DIARIO  = 0;
static const uint8_t MOTOR_CICLO_SEMANAL = 1;

struct HoraDoDiaTipico {
  //  Pelo índice do período (o número da PeriodoHorario menos um), e o que
  //  entrou sem período. Em mWh de uma hora inteira.
  int64_t porCiclo[2][NUMERO_DE_CONTAS_DA_ENERGIA][PERIODOS_POR_CICLO];
  int64_t porClassificar[NUMERO_DE_CONTAS_DA_ENERGIA];
  int64_t energiaPeriodoIncerto;
  int64_t segundos;                      // com a hora certa, na janela
  uint8_t dias;                          // com pelo menos 30 min conhecidos
  bool    valida;
};

struct DiaTipico {
  HoraDoDiaTipico horas[MOTOR_HORAS_DO_DIA];
  int64_t         ateQuarto;             // a janela acaba no início deste quarto; 0 = nunca feito
  int64_t         segundos;              // com a hora certa, na janela
  uint8_t         horasValidas;
  bool            util;                  // com horas válidas que cheguem
};

// ---------------------------------------------------------------------------
//  O que entra e sai do motor
// ---------------------------------------------------------------------------

//  Uma hora legal, decomposta. Só o que o motor usa.
struct HoraLegalDoMotor {
  int32_t ano;
  uint8_t mes;
  uint8_t dia;
  uint8_t hora;
  uint8_t minuto;
  uint8_t segundo;
};

//  Uma peça de energia num quarto: o que entra no anel, e o que o dono do
//  motor soma aos baldes. As três contas pela ordem CONTA_*.
struct PecaDeEnergia {
  int64_t quarto;                                    // utc / 900
  int64_t energia[NUMERO_DE_CONTAS_DA_ENERGIA];      // Wh
  int64_t segundos;                                  // com energia conhecida
  bool    horaIncerta;                               // de uma lacuna que mudou de hora
  bool    periodoIncerto;                            // de uma lacuna que mudou de período ou de dia
};

struct LigacoesDoMotor {
  void* contexto;

  //  A hora legal de um UTC. Falso sem hora legal.
  bool (*horaLegal)(void* contexto, int64_t utc, HoraLegalDoMotor& destino);

  //  Os períodos de um UTC nos dois ciclos, pelos números da PeriodoHorario.
  //  Falso = a ERSE não sabe, e o quarto fica por classificar.
  bool (*classificar)(void* contexto, int64_t utc, int8_t& noCicloDiario, int8_t& noCicloSemanal);

  //  Uma peça que entrou no anel: o dono soma-a aos baldes que lhe couberem.
  //  É o ÚNICO ponto por onde passa a energia que se conta.
  void (*peca)(void* contexto, uint8_t serie, const PecaDeEnergia& peca);

  //  Um limite de 5 min decidido: o registo do ficheiro de energia.
  void (*registoDecidido)(void* contexto, uint8_t serie, int64_t utc, bool temImportada,
                          int64_t importada, bool temExportada, int64_t exportada);

  //  Um totalizador que desceu, ou subiu mais do que pode.
  void (*descontinuidade)(void* contexto, uint8_t serie, bool exportada, int64_t salto);

  //  Uma lacuna repartida, para o registo.
  void (*lacunaRepartida)(void* contexto, uint8_t serie, int64_t desdeUtc, int64_t ateUtc,
                          bool peloPerfil);

  //  Cede o processador numa conta longa. Pode ser nulo.
  void (*ceder)(void* contexto);
};

struct ParametrosDoMotor {
  bool    comExportacao;
  int64_t potenciaContratadaEmVa;        // 0 = não se confere o salto para cima
  uint8_t fatorDeImportacaoEmDecimas;    // o salto máximo, em potência contratada
  uint8_t fatorDeExportacaoEmDecimas;
  bool    lacunasPeloPerfil;             // falso = sempre a potência constante
  bool    cicloSemanal;                  // o ciclo do contador, para o período incerto
};

//  O que se passou desde que o motor começou, reconstrução incluída.
struct ContadoresDoMotor {
  uint32_t registosSemPoste;             // posições antes do primeiro poste
  uint32_t registosEmFalta;              // posições entre postes
  uint32_t quartosMedidos;               // quartos cuja parte medida fechou
  uint32_t interpolacoes;                // intervalos com um registo em falta
  uint32_t lacunas;                      // repartidas
  uint32_t lacunasPeloPerfil;
  uint32_t lacunasAPotenciaConstante;
  uint32_t cortes;
  uint32_t descontinuidades;
  uint32_t amostrasIgnoradas;            // leituras antigas demais
  uint32_t registosDecididos;
};

//  O quarto em vigor: a parte medida, mais a última leitura. É o que se
//  mostra como provisório; os baldes só recebem o quarto quando ele fecha.
struct ProvisorioDoQuarto {
  bool    existe;
  int64_t quarto;
  int64_t importado;                     // Wh
  int64_t exportado;                     // Wh
  int64_t segundos;
  int64_t instanteEmMs;                  // da leitura mais recente que entrou
};

// ---------------------------------------------------------------------------
//  O motor
// ---------------------------------------------------------------------------
static const uint8_t MOTOR_IMPORTADA = 0;
static const uint8_t MOTOR_EXPORTADA = 1;

struct PosteDoMotor {
  bool     existe;
  int64_t  utc;
  int64_t  importada;                    // Wh
  int64_t  exportada;                    // Wh; 0 sem exportação
  uint32_t epocaDaImportada;
  uint32_t epocaDaExportada;
  int64_t  instanteEmMs;                 // da leitura que o deu; 0 se veio de um ficheiro
};

struct LeituraDoMotor {
  bool     existe;
  int64_t  utc;
  int64_t  valor;                        // Wh
  int64_t  instanteEmMs;
  uint32_t epoca;
};

struct LimiteDoMotor {
  int64_t        utc;                    // 0 = lugar por usar
  LeituraDoMotor antes[2];
  LeituraDoMotor depois[2];
};

struct MotorDeEnergia {
  uint8_t           serie;
  ParametrosDoMotor parametros;
  LigacoesDoMotor   ligacoes;

  CasaDoAnel* anel;                      // nulo = sem anel: sem dia típico
  int64_t     quartoLimpo;               // o mais recente já limpo; -1 = nenhum
  DiaTipico*  diaTipico;                 // nulo = sem dia típico: sem média e sem perfil

  PosteDoMotor ultimoPoste;

  //  A parte medida do quarto: os ΔA+ e ΔA− dos intervalos medidos, que se
  //  balançam uma vez, quando o quarto fecha.
  int64_t medidoQuarto;                  // -1 = nenhum
  int64_t medidoImportado;
  int64_t medidoExportado;
  int64_t medidoSegundos;

  int64_t ultimaLacunaPeloPerfilUtc;     // o início dela; 0 = nenhuma

  bool    lacunaAberta;
  int64_t lacunaDesdeUtc;                // o poste antes da lacuna aberta

  //  O regime: os dois limites por decidir, a última leitura de cada
  //  totalizador, a época (uma descida abre outra) e o último limite sem
  //  valor.
  LimiteDoMotor  limites[2];
  LeituraDoMotor ultimaLeitura[2];
  uint32_t       epoca[2];
  int64_t        ultimaFaltaUtc;

  ContadoresDoMotor contadores;
};

//  Tudo a zero, com o anel e o dia típico limpos.
void motorIniciar(MotorDeEnergia& m, uint8_t serie, CasaDoAnel* anel, DiaTipico* diaTipico,
                  const ParametrosDoMotor& parametros, const LigacoesDoMotor& ligacoes);

//  O anel em dia até este quarto: as casas que ficaram para trás limpam-se.
void motorLimparAte(MotorDeEnergia& m, int64_t quarto);

//  A casa de um quarto, se estiver no anel; nulo se não.
const CasaDoAnel* motorCasa(const MotorDeEnergia& m, int64_t quarto);

//  Um poste, com as épocas do regime (zero na reconstrução) e o instante da
//  leitura que o deu (zero se veio de um ficheiro).
void motorReceberPoste(MotorDeEnergia& m, int64_t utc, int64_t importada, int64_t exportada,
                       uint32_t epocaDaImportada, uint32_t epocaDaExportada, int64_t instanteEmMs);

//  Uma posição de 5 min sem valor.
void motorRegistoEmFalta(MotorDeEnergia& m, int64_t utc);

// --- o regime ---------------------------------------------------------------

//  Os primeiros dois limites, a seguir a este UTC.
void motorIniciarLimites(MotorDeEnergia& m, int64_t depoisDe);

//  A leitura de um totalizador com que o regime começa, sem a pôr em limite
//  nenhum.
void motorUsarLeituraViva(MotorDeEnergia& m, uint8_t totalizador, int64_t utc, int64_t valor,
                          int64_t instanteEmMs);

//  Uma leitura nova de um totalizador (MOTOR_IMPORTADA ou MOTOR_EXPORTADA).
void motorAmostrar(MotorDeEnergia& m, uint8_t totalizador, int64_t utc, int64_t valor,
                   int64_t instanteEmMs);

//  Decide os limites que já se podem decidir: os totalizadores já passaram o
//  limite, ou o relógio já passou a tolerância depois dele.
void motorDecidirLimites(MotorDeEnergia& m, int64_t agoraUtc);

//  Com a lacuna aberta, a primeira leitura depois da falta é o poste final.
void motorFecharLacunaPelaLeitura(MotorDeEnergia& m);

//  O provisório do quarto em vigor. Falso sem ele.
bool motorProvisorio(const MotorDeEnergia& m, ProvisorioDoQuarto& destino);

// --- contas -----------------------------------------------------------------

//  O balanço de um ΔA+ e de um ΔA− nas três contas.
void motorBalanco(int64_t importado, int64_t exportado, int64_t energia[NUMERO_DE_CONTAS_DA_ENERGIA]);

//  Divisão inteira ao mais próximo, com o meio para longe do zero. O
//  denominador é sempre positivo.
int64_t motorDividirArredondado(int64_t numerador, int64_t denominador);

//  a × b ÷ c ao mais próximo, sem transbordar no produto. c positivo; um
//  quociente que não caiba em 64 bits sai no limite.
int64_t motorMultiplicarDividir(int64_t a, int64_t b, int64_t c);

// --- o dia típico -----------------------------------------------------------

//  O dia típico das 168 h que acabam no início deste quarto, refeito do anel.
//  Cede o processador de tantos em tantos quartos.
void motorRefazerDiaTipico(MotorDeEnergia& m, int64_t ateQuarto);

//  Uma conta de uma hora do dia típico, sem olhar ao período, em mWh.
int64_t motorSimplesDaHora(const HoraDoDiaTipico& hora, uint8_t conta);

//  A potência média de uma hora do dia típico, em W. Zero sem dia típico.
uint32_t motorPerfilEmWatts(const MotorDeEnergia& m, uint8_t hora, uint8_t conta);

// --- datas legais -----------------------------------------------------------
//  Uma data escreve-se AAAAMMDD num int32_t. As contas de dias passam pelo
//  número de dias desde 1970-01-01, pelo algoritmo civil de Howard Hinnant.
int32_t motorData(int32_t ano, int32_t mes, int32_t dia);
int64_t motorDiasDesdeEpoca(int32_t data);
int32_t motorDataDeDias(int64_t dias);
int32_t motorDataMenosDias(int32_t data, int32_t dias);
int32_t motorMesSeguinte(int32_t data);

//  O dia em que começou a fatura a que pertence esta data: o dia de faturação
//  deste mês, ou do anterior se ainda não chegou. De 1 a 28.
int32_t motorInicioDaFatura(int32_t data, uint8_t diaDeFaturacao);

//  A data legal de um UTC. Zero sem hora legal.
int32_t motorDataLegal(const LigacoesDoMotor& ligacoes, int64_t utc);

//  O UTC da meia-noite legal em que começa a data, corrigido pela hora legal
//  num dia com mudança de hora. Zero sem hora legal.
int64_t motorMeiaNoite(const LigacoesDoMotor& ligacoes, int32_t data, int64_t referenciaUtc);

//  O início do mês UTC anterior ao de um UTC.
int64_t motorInicioDoMesUtcAnterior(int64_t utc);
