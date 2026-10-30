// ============================================================================
//  agregacao_energia.ino — Os totalizadores transformados em energia no tempo
//
//  PAPEL
//    Lê do codec_mundo o A+ e o A− agregados e apura, por quarto de hora UTC,
//    as três contas do saldo: consumo, excedente e cancelado. Com elas enche:
//      - o balde de hoje e o do mês da fatura, por período da ERSE;
//      - o anel de quartos de hoje e dos sete dias anteriores, de onde saem a
//        média diária, a estimativa da fatura e o perfil das lacunas;
//    e monta o registo de 5 min do ficheiro de energia, que entrega ao
//    armazenamento. Nunca toca na flash: lê-a pelo armazenamento.
//
//    No arranque reconstrói tudo isto a partir dos ficheiros de energia, pelo
//    método do reconstrucao.md. O mesmo método trata as lacunas em regime.
//    Funciona igual no monofásico e no trifásico: os totalizadores são os
//    agregados nos dois.
//
//  ESCREVE   estado_agregacao_energia
//  MOSTRA    como grandezas, para a API e o ecrã, o consumo, o excedente e o
//            cancelado de hoje, do mês da fatura e da estimativa, os
//            indicadores de hoje e do mês, o saldo e os limites do quarto em
//            vigor. O anel e o método ficam no diagnóstico
//  LÊ        o A+ e o A− do codec_mundo, pela codecMundoObter
//            os registos de energia, pela armazenamentoLerRegistos
//            estado_configuracao, estado_mundo, estado_tempo, estado_erse,
//            estado_armazenamento e as funções do relogio e da erse
//
//  ---------------------------------------------------------------------------
//  OS POSTES
//  ---------------------------------------------------------------------------
//  Tudo o que se conta passa por postes: um par A+/A− válido com o seu
//  instante. Entre dois postes seguidos, a energia é a diferença deles, e o que
//  se faz com ela depende de quantos registos de 5 min faltam pelo meio: com um
//  ou nenhum, é um intervalo medido, repartido pelo tempo; com mais, é uma
//  lacuna, repartida pelo método. Dois postes que não se podem usar juntos são
//  um corte.
//
//  Na reconstrução, os postes são os registos válidos dos ficheiros e, no fim,
//  a leitura viva. Em regime, são os registos que esta tarefa decide nos
//  limites de 5 min e, a seguir a uma falta, a primeira leitura fresca.
//
//  ---------------------------------------------------------------------------
//  O QUARTO EM VIGOR
//  ---------------------------------------------------------------------------
//  Em regime, as leituras frescas — de 10 em 10 s, ou à cadência da Base —
//  decidem os limites de 5 min e dão o provisório do quarto em vigor: a parte
//  medida do quarto mais a última leitura. É o que se mostra como hoje e como
//  mês, somado a uma cópia dos baldes; os baldes recebem o quarto quando a
//  parte medida dele fecha.
//
//  ---------------------------------------------------------------------------
//  QUANDO FALTA A BASE
//  ---------------------------------------------------------------------------
//  Os quartos da falta ficam vazios: nada se preenche antes de haver o poste
//  final. Quando a Base volta, a primeira leitura fresca é esse poste, e a
//  diferença exata dos dois postes reparte-se para trás pelo anel e pelos
//  baldes. A parte que caia num dia ou numa fatura que já não são os de agora
//  vai só para o anel, ou perde-se.
// ============================================================================

#include "tipos.h"
#include <esp_heap_caps.h>
#include <math.h>

static TaskHandle_t agregacaoEnergiaHandle = nullptr;

// ---------------------------------------------------------------------------
//  Medidas
// ---------------------------------------------------------------------------

//  Em regime, de quanto em quanto tempo se vai ver se há leituras novas. Mais
//  depressa do que a Base lê, para não deixar escapar nenhuma.
static const int64_t AGREGACAO_ENERGIA_CADENCIA_EM_MS          = 500LL;
static const int64_t AGREGACAO_ENERGIA_CADENCIA_A_ESPERA_EM_MS = 1000LL;

//  Os intervalos, em segundos de UTC.
static const int64_t AGREGACAO_ENERGIA_INTERVALO_S = 300LL;
static const int64_t AGREGACAO_ENERGIA_QUARTO_S    = 900LL;
static const int64_t AGREGACAO_ENERGIA_HORA_S      = 3600LL;
static const int64_t AGREGACAO_ENERGIA_DIA_S       = 86400LL;

//  Distância máxima entre uma leitura e o limite de 5 min para entrar na
//  conta do registo. Candidata a parâmetro de configuração.
static const int64_t AGREGACAO_ENERGIA_TOLERANCIA_DO_LIMITE_S = 60LL;

//  Uma leitura mais velha do que isto não entra em nada, e não serve de
//  leitura viva: os limites a que pertencia já fecharam pelo relógio.
static const int64_t AGREGACAO_ENERGIA_IDADE_MAXIMA_DA_LEITURA_S = 2LL * AGREGACAO_ENERGIA_INTERVALO_S;

//  Quantos registos em falta entre dois postes ainda se interpolam. Mais do
//  que isto é uma lacuna.
static const int64_t AGREGACAO_ENERGIA_REGISTOS_A_INTERPOLAR = 1;

//  O perfil: os dias que entram, quantos têm de contar numa hora, e quanto
//  tempo com hora certa faz um dia contar.
static const uint8_t AGREGACAO_ENERGIA_DIAS_DO_PERFIL           = 7;
static const uint8_t AGREGACAO_ENERGIA_DIAS_MINIMOS_NO_PERFIL   = 2;
static const int64_t AGREGACAO_ENERGIA_SEGUNDOS_MINIMOS_NA_HORA = 1800LL;
static const uint8_t AGREGACAO_ENERGIA_HORAS_DO_DIA             = 24;

//  Os dias completos antes de hoje que fazem a média da estimativa.
static const uint8_t AGREGACAO_ENERGIA_DIAS_DA_MEDIA = 7;

//  A reconstrução lê aos blocos: 128 registos de 8 B, 1 KB.
static const uint16_t AGREGACAO_ENERGIA_REGISTOS_POR_BLOCO = 128;
static const uint8_t  AGREGACAO_ENERGIA_TAMANHO_DO_REGISTO = 8;

//  Uma lacuna longa reparte-se por milhares de quartos. De tantos em tantos,
//  cede-se o processador, para o vigilante não disparar.
static const uint16_t AGREGACAO_ENERGIA_QUARTOS_ENTRE_PAUSAS = 512;

static const uint32_t AGREGACAO_ENERGIA_AUSENTE_32 = 0xFFFFFFFFUL;
static const int64_t  AGREGACAO_ENERGIA_MAXIMO_32  = 4294967294LL;

// ---------------------------------------------------------------------------
//  O estado que esta tarefa escreve
// ---------------------------------------------------------------------------
//  O agregacaoEnergiaEmCurso é o estado em construção: a tarefa trabalha nele
//  e publica-o inteiro no fim de cada volta. Só a tarefa lhe toca.

static Estado<EstadoAgregacaoEnergia> agregacaoEnergiaEstado;
static EstadoAgregacaoEnergia         agregacaoEnergiaEmCurso;

void agregacaoEnergiaLer(EstadoAgregacaoEnergia& destino) { agregacaoEnergiaEstado.ler(destino); }

// ---------------------------------------------------------------------------
//  O que se tira da configuração e do mundo
// ---------------------------------------------------------------------------
//  Não mudam em execução.

static bool               agregacaoEnergiaConfiguracaoLida  = false;
static uint8_t            agregacaoEnergiaDiaDeFaturacao    = 1;
static OpcaoTarifaria     agregacaoEnergiaOpcao             = OPCAO_SIMPLES;
static EstimacaoDeLacunas agregacaoEnergiaEstimacao         = LACUNAS_PERFIL_DE_CONSUMO;
static uint8_t            agregacaoEnergiaFatorDeImportacao = 20;   // décimas
static uint8_t            agregacaoEnergiaFatorDeExportacao = 20;   // décimas

static bool    agregacaoEnergiaComExportacao     = false;
static int64_t agregacaoEnergiaPotenciaContratada = 0;   // VA
static uint8_t agregacaoEnergiaCicloDoContador    = INDICE_DO_CICLO_DIARIO;

// ---------------------------------------------------------------------------
//  Contas pequenas
// ---------------------------------------------------------------------------

//  Divisão inteira arredondada ao mais próximo, com o meio para longe do zero.
//  O denominador é sempre positivo.
static int64_t agregacaoEnergiaDividirArredondado(int64_t numerador, int64_t denominador) {
  if (numerador >= 0) return (numerador + denominador / 2LL) / denominador;
  return -((-numerador + denominador / 2LL) / denominador);
}

static int32_t agregacaoEnergiaParaInt32(int64_t valor) {
  if (valor > (int64_t)INT32_MAX) return INT32_MAX;
  if (valor < (int64_t)INT32_MIN) return INT32_MIN;
  return (int32_t)valor;
}

static uint32_t agregacaoEnergiaParaUint32(bool existe, int64_t valor) {
  if (!existe || valor < 0 || valor > AGREGACAO_ENERGIA_MAXIMO_32) return AGREGACAO_ENERGIA_AUSENTE_32;
  return (uint32_t)valor;
}

//  Big-endian, como o cabeçalho dos ficheiros e como o contador os dá.
static void agregacaoEnergiaEscrever32(uint8_t* destino, uint32_t valor) {
  destino[0] = (uint8_t)(valor >> 24);
  destino[1] = (uint8_t)(valor >> 16);
  destino[2] = (uint8_t)(valor >> 8);
  destino[3] = (uint8_t)(valor);
}

static uint32_t agregacaoEnergiaLer32(const uint8_t* origem) {
  return ((uint32_t)origem[0] << 24) | ((uint32_t)origem[1] << 16) |
         ((uint32_t)origem[2] << 8) | (uint32_t)origem[3];
}

//  Uma soma para os campos de 32 bits das casas, que nunca passa dos limites.
static uint32_t agregacaoEnergiaSomar32(uint32_t atual, int64_t mais) {
  int64_t soma = (int64_t)atual + mais;
  if (soma < 0) soma = 0;
  if (soma > (int64_t)0xFFFFFFFFLL) soma = (int64_t)0xFFFFFFFFLL;
  return (uint32_t)soma;
}

//  E para os segundos de uma casa, que não passam de um quarto.
static uint16_t agregacaoEnergiaSomarSegundos(uint16_t atual, int64_t mais) {
  int64_t soma = (int64_t)atual + mais;
  if (soma < 0) soma = 0;
  if (soma > AGREGACAO_ENERGIA_QUARTO_S) soma = AGREGACAO_ENERGIA_QUARTO_S;
  return (uint16_t)soma;
}

//  O balanço de um ΔA+ e de um ΔA− nas três contas.
static void agregacaoEnergiaBalanco(int64_t importado, int64_t exportado, int64_t& consumo,
                                    int64_t& excedente, int64_t& cancelado) {
  consumo   = (importado > exportado) ? importado - exportado : 0;
  excedente = (exportado > importado) ? exportado - importado : 0;
  cancelado = (importado < exportado) ? importado : exportado;
  if (cancelado < 0) cancelado = 0;
}

//  O índice do balde de um período da ERSE, ou -1 se não for V, C nem P.
static int8_t agregacaoEnergiaIndiceDoPeriodo(Periodo periodo) {
  switch (periodo) {
    case PERIODO_VAZIO: return (int8_t)INDICE_DO_VAZIO;
    case PERIODO_CHEIA: return (int8_t)INDICE_DA_CHEIA;
    case PERIODO_PONTA: return (int8_t)INDICE_DA_PONTA;
    default:            return -1;
  }
}

static uint8_t agregacaoEnergiaIndiceDoCiclo(CicloHorario ciclo) {
  return (ciclo == CICLO_SEMANAL) ? INDICE_DO_CICLO_SEMANAL : INDICE_DO_CICLO_DIARIO;
}

//  A classificação de um quarto pelo seu início. Falso = a ERSE não estava
//  pronta, e os períodos vêm por apurar.
static bool agregacaoEnergiaClassificar(int64_t inicioDoQuarto, Periodo& diario,
                                        Periodo& semanal) {
  const ClassificacaoDoPeriodo c = erseClassificarPeriodo(inicioDoQuarto);
  diario  = c.periodoDiario;
  semanal = c.periodoSemanal;
  return c.situacao == ERSE_PRONTA;
}

//  O índice V/C/P de um quarto no ciclo do contador, ou -1.
static int8_t agregacaoEnergiaPeriodoNoCiclo(int64_t inicioDoQuarto) {
  Periodo diario  = PERIODO_POR_APURAR;
  Periodo semanal = PERIODO_POR_APURAR;
  if (!agregacaoEnergiaClassificar(inicioDoQuarto, diario, semanal)) return -1;
  return agregacaoEnergiaIndiceDoPeriodo(
      agregacaoEnergiaCicloDoContador == INDICE_DO_CICLO_SEMANAL ? semanal : diario);
}

// ---------------------------------------------------------------------------
//  Datas legais
// ---------------------------------------------------------------------------
//  Uma data inteira escreve-se AAAAMMDD num int32_t. As contas de dias passam
//  pelo número de dias desde 1970-01-01, pelo algoritmo civil de Howard
//  Hinnant: exato em qualquer ano, sem tabelas de meses.

static int32_t agregacaoEnergiaData(int32_t ano, int32_t mes, int32_t dia) {
  return ano * 10000 + mes * 100 + dia;
}

static int64_t agregacaoEnergiaDiasDesdeEpoca(int32_t data) {
  int64_t       ano = data / 10000;
  const int64_t mes = (data / 100) % 100;
  const int64_t dia = data % 100;
  if (mes <= 2) ano--;
  const int64_t era      = (ano >= 0 ? ano : ano - 399) / 400;
  const int64_t anoDaEra = ano - era * 400;
  const int64_t diaDoAno = (153 * (mes + (mes > 2 ? -3 : 9)) + 2) / 5 + dia - 1;
  const int64_t diaDaEra = anoDaEra * 365 + anoDaEra / 4 - anoDaEra / 100 + diaDoAno;
  return era * 146097 + diaDaEra - 719468;
}

static int32_t agregacaoEnergiaDataDeDias(int64_t dias) {
  dias += 719468;
  const int64_t era      = (dias >= 0 ? dias : dias - 146096) / 146097;
  const int64_t diaDaEra = dias - era * 146097;
  const int64_t anoDaEra =
      (diaDaEra - diaDaEra / 1460 + diaDaEra / 36524 - diaDaEra / 146096) / 365;
  const int64_t diaDoAno = diaDaEra - (365 * anoDaEra + anoDaEra / 4 - anoDaEra / 100);
  const int64_t mp       = (5 * diaDoAno + 2) / 153;
  const int64_t dia      = diaDoAno - (153 * mp + 2) / 5 + 1;
  const int64_t mes      = mp + (mp < 10 ? 3 : -9);
  const int64_t ano      = anoDaEra + era * 400 + (mes <= 2 ? 1 : 0);
  return agregacaoEnergiaData((int32_t)ano, (int32_t)mes, (int32_t)dia);
}

static int32_t agregacaoEnergiaDataMenosDias(int32_t data, int32_t dias) {
  return agregacaoEnergiaDataDeDias(agregacaoEnergiaDiasDesdeEpoca(data) - (int64_t)dias);
}

//  O dia em que começou a fatura a que pertence esta data: o dia de faturação
//  deste mês, ou do anterior se ainda não chegou. Vai de 1 a 28, portanto
//  existe em todos os meses.
static int32_t agregacaoEnergiaInicioDaFatura(int32_t data) {
  int32_t       ano = data / 10000;
  int32_t       mes = (data / 100) % 100;
  const int32_t dia = data % 100;
  if (dia < (int32_t)agregacaoEnergiaDiaDeFaturacao) {
    mes--;
    if (mes == 0) { mes = 12; ano--; }
  }
  return agregacaoEnergiaData(ano, mes, (int32_t)agregacaoEnergiaDiaDeFaturacao);
}

static int32_t agregacaoEnergiaMesSeguinte(int32_t data) {
  int32_t ano = data / 10000;
  int32_t mes = (data / 100) % 100 + 1;
  if (mes == 13) { mes = 1; ano++; }
  return agregacaoEnergiaData(ano, mes, data % 100);
}

//  A data legal de um UTC. Zero sem hora legal.
static int32_t agregacaoEnergiaDataLegal(int64_t utc) {
  HoraLegal h = {};
  if (utc <= 0 || !relogioParaHoraLegal(utc, h)) return 0;
  return agregacaoEnergiaData((int32_t)h.ano, (int32_t)h.mes, (int32_t)h.dia);
}

//  O UTC da meia-noite legal em que começa a data pedida. Parte de uma conta
//  feita a partir de um UTC de referência e corrige-a pela hora legal: num dia
//  com mudança de hora pelo meio, a conta sozinha erra uma hora. Zero sem hora
//  legal.
static int64_t agregacaoEnergiaMeiaNoite(int32_t data, int64_t referenciaUtc) {
  HoraLegal h = {};
  if (data == 0 || referenciaUtc <= 0 || !relogioParaHoraLegal(referenciaUtc, h)) return 0;

  const int32_t daReferencia =
      agregacaoEnergiaData((int32_t)h.ano, (int32_t)h.mes, (int32_t)h.dia);
  const int64_t conta =
      referenciaUtc -
      ((int64_t)h.hora * 3600LL + (int64_t)h.minuto * 60LL + (int64_t)h.segundo) -
      (agregacaoEnergiaDiasDesdeEpoca(daReferencia) - agregacaoEnergiaDiasDesdeEpoca(data)) *
          AGREGACAO_ENERGIA_DIA_S;

  static const int64_t AJUSTES[3] = {0LL, -3600LL, 3600LL};
  for (uint8_t i = 0; i < 3; i++) {
    const int64_t candidato = conta + AJUSTES[i];
    HoraLegal     m         = {};
    if (!relogioParaHoraLegal(candidato, m)) continue;
    if (m.hora == 0 && m.minuto == 0 && m.segundo == 0 &&
        agregacaoEnergiaData((int32_t)m.ano, (int32_t)m.mes, (int32_t)m.dia) == data) {
      return candidato;
    }
  }
  return conta;
}

//  Os segundos de agora até à meia-noite legal do próximo dia de faturação.
//  Falso sem hora legal.
static bool agregacaoEnergiaSegundosAteAoFimDaFatura(int64_t agora, int64_t& segundos) {
  const int32_t hoje = agregacaoEnergiaDataLegal(agora);
  if (hoje == 0) return false;
  const int32_t fim       = agregacaoEnergiaMesSeguinte(agregacaoEnergiaInicioDaFatura(hoje));
  const int64_t meiaNoite = agregacaoEnergiaMeiaNoite(fim, agora);
  if (meiaNoite == 0) return false;
  segundos = meiaNoite - agora;
  return segundos > 0;
}

//  O início do mês UTC anterior ao de um UTC: é até lá que se procura o
//  primeiro poste.
static int64_t agregacaoEnergiaInicioDoMesUtcAnterior(int64_t utc) {
  const int32_t data = agregacaoEnergiaDataDeDias(utc / AGREGACAO_ENERGIA_DIA_S);
  int32_t ano = data / 10000;
  int32_t mes = (data / 100) % 100 - 1;
  if (mes == 0) { mes = 12; ano--; }
  return agregacaoEnergiaDiasDesdeEpoca(agregacaoEnergiaData(ano, mes, 1)) * AGREGACAO_ENERGIA_DIA_S;
}

// ---------------------------------------------------------------------------
//  O anel de quartos
// ---------------------------------------------------------------------------
//  Em PSRAM, criado no arranque. Só esta tarefa lhe toca: nem a função de
//  mostrar o lê, que tem o que precisa no estado.
//
//  O quarto mais recente já limpo diz até onde o anel está em dia. Uma casa
//  pertence ao anel se o quarto dela for esse ou um dos 771 anteriores; os
//  outros quartos não têm casa.

static CasaDoAnel* agregacaoEnergiaAnel        = nullptr;
static int64_t     agregacaoEnergiaQuartoLimpo = -1;   // número do quarto; -1 = nenhum

static void agregacaoEnergiaLimparAte(int64_t quarto) {
  if (agregacaoEnergiaAnel == nullptr || quarto <= 0) return;
  if (agregacaoEnergiaQuartoLimpo < 0) {
    memset(agregacaoEnergiaAnel, 0, sizeof(CasaDoAnel) * NUMERO_DE_CASAS_DO_ANEL);
    agregacaoEnergiaQuartoLimpo = quarto;
    return;
  }
  if (quarto <= agregacaoEnergiaQuartoLimpo) return;

  int64_t desde = agregacaoEnergiaQuartoLimpo + 1;
  if (quarto - desde >= (int64_t)NUMERO_DE_CASAS_DO_ANEL) {
    desde = quarto - (int64_t)NUMERO_DE_CASAS_DO_ANEL + 1;
  }
  for (int64_t q = desde; q <= quarto; q++) {
    memset(&agregacaoEnergiaAnel[q % NUMERO_DE_CASAS_DO_ANEL], 0, sizeof(CasaDoAnel));
  }
  agregacaoEnergiaQuartoLimpo = quarto;
}

static CasaDoAnel* agregacaoEnergiaCasa(int64_t quarto) {
  if (agregacaoEnergiaAnel == nullptr || agregacaoEnergiaQuartoLimpo < 0 || quarto <= 0) {
    return nullptr;
  }
  if (quarto > agregacaoEnergiaQuartoLimpo) return nullptr;
  if (quarto <= agregacaoEnergiaQuartoLimpo - (int64_t)NUMERO_DE_CASAS_DO_ANEL) return nullptr;
  return &agregacaoEnergiaAnel[quarto % NUMERO_DE_CASAS_DO_ANEL];
}

// ---------------------------------------------------------------------------
//  Os baldes
// ---------------------------------------------------------------------------

//  A média por refazer: há energia nova num dia anterior a hoje, ou o dia
//  mudou.
static bool agregacaoEnergiaMediaPorRefazer = true;

//  As três contas de uma energia num balde, para os dois ciclos, ou para o
//  por classificar se não houver período. Serve a energia que entra e o
//  provisório do quarto em vigor.
static void agregacaoEnergiaSomarContas(BaldeDeConsumo& b, int64_t consumo, int64_t excedente,
                                        int64_t cancelado, bool classificado,
                                        Periodo noCicloDiario, Periodo noCicloSemanal) {
  b.bruto += consumo + cancelado;

  const int8_t diario  = classificado ? agregacaoEnergiaIndiceDoPeriodo(noCicloDiario) : -1;
  const int8_t semanal = classificado ? agregacaoEnergiaIndiceDoPeriodo(noCicloSemanal) : -1;

  if (diario < 0 || semanal < 0) {
    b.consumoPorClassificar   += consumo;
    b.canceladoPorClassificar += cancelado;
    b.excedentePorClassificar += excedente;
    return;
  }

  ConsumoDeUmCiclo& d = b.porCiclo[INDICE_DO_CICLO_DIARIO];
  d.consumo[diario]   += consumo;
  d.cancelado[diario] += cancelado;
  d.excedente[diario] += excedente;

  ConsumoDeUmCiclo& s = b.porCiclo[INDICE_DO_CICLO_SEMANAL];
  s.consumo[semanal]   += consumo;
  s.cancelado[semanal] += cancelado;
  s.excedente[semanal] += excedente;
}

static void agregacaoEnergiaSomarAoBalde(BaldeDeConsumo& b, int64_t consumo, int64_t excedente,
                                         int64_t cancelado, int64_t segundos, bool periodoIncerto,
                                         bool classificado, Periodo noCicloDiario,
                                         Periodo noCicloSemanal) {
  agregacaoEnergiaSomarContas(b, consumo, excedente, cancelado, classificado, noCicloDiario,
                              noCicloSemanal);
  b.segundosConhecidos += segundos;
  if (periodoIncerto) b.energiaPeriodoIncerto += consumo + excedente + cancelado;
  b.atualizadoEmMs = agoraEmMs();
}

//  UMA PEÇA DE ENERGIA NUM QUARTO: entra no anel e nos baldes a que o quarto
//  pertence. É por aqui que passa toda a energia que se conta, medida ou
//  repartida, em regime ou na reconstrução.
//
//  Hoje e a fatura são os de agora, e não os do quarto: um quarto de ontem vai
//  para o anel e para a fatura, se for desta, mas não para hoje.
static void agregacaoEnergiaSomarPeca(int64_t quarto, int64_t consumo, int64_t excedente,
                                      int64_t cancelado, int64_t segundos, bool horaIncerta,
                                      bool periodoIncerto) {
  if (quarto <= 0) return;
  if (consumo < 0) consumo = 0;
  if (excedente < 0) excedente = 0;
  if (cancelado < 0) cancelado = 0;
  if (segundos < 0) segundos = 0;

  // --- o anel ---
  agregacaoEnergiaLimparAte(quarto);
  CasaDoAnel* casa = agregacaoEnergiaCasa(quarto);
  if (casa != nullptr) {
    casa->energia[RESUMO_CONSUMO]   = agregacaoEnergiaSomar32(casa->energia[RESUMO_CONSUMO], consumo);
    casa->energia[RESUMO_EXCEDENTE] = agregacaoEnergiaSomar32(casa->energia[RESUMO_EXCEDENTE], excedente);
    casa->energia[RESUMO_CANCELADO] = agregacaoEnergiaSomar32(casa->energia[RESUMO_CANCELADO], cancelado);
    if (horaIncerta) {
      casa->energiaHoraIncerta[RESUMO_CONSUMO] =
          agregacaoEnergiaSomar32(casa->energiaHoraIncerta[RESUMO_CONSUMO], consumo);
      casa->energiaHoraIncerta[RESUMO_EXCEDENTE] =
          agregacaoEnergiaSomar32(casa->energiaHoraIncerta[RESUMO_EXCEDENTE], excedente);
      casa->energiaHoraIncerta[RESUMO_CANCELADO] =
          agregacaoEnergiaSomar32(casa->energiaHoraIncerta[RESUMO_CANCELADO], cancelado);
      casa->segundosHoraIncerta = agregacaoEnergiaSomarSegundos(casa->segundosHoraIncerta, segundos);
    }
    if (periodoIncerto) {
      casa->energiaPeriodoIncerto =
          agregacaoEnergiaSomar32(casa->energiaPeriodoIncerto, consumo + excedente + cancelado);
    }
    casa->segundosConhecidos = agregacaoEnergiaSomarSegundos(casa->segundosConhecidos, segundos);
  }

  // --- os baldes ---
  const int64_t inicio = quarto * AGREGACAO_ENERGIA_QUARTO_S;
  const int32_t data   = agregacaoEnergiaDataLegal(inicio);
  if (data == 0) return;

  Periodo diario  = PERIODO_POR_APURAR;
  Periodo semanal = PERIODO_POR_APURAR;
  const bool classificado = agregacaoEnergiaClassificar(inicio, diario, semanal);

  EstadoAgregacaoEnergia& a = agregacaoEnergiaEmCurso;
  if (data == a.dataDeHoje) {
    agregacaoEnergiaSomarAoBalde(a.doDia, consumo, excedente, cancelado, segundos,
                                 periodoIncerto, classificado, diario, semanal);
  }
  if (a.inicioDaFatura != 0 && agregacaoEnergiaInicioDaFatura(data) == a.inicioDaFatura) {
    agregacaoEnergiaSomarAoBalde(a.daFatura, consumo, excedente, cancelado, segundos,
                                 periodoIncerto, classificado, diario, semanal);
  }
  if (a.dataDeHoje != 0 && data < a.dataDeHoje) agregacaoEnergiaMediaPorRefazer = true;
}

//  Hoje e a fatura mudam pela data legal de agora. Um balde novo começa vazio,
//  com o início na meia-noite legal: é contra ela que se mede a energia
//  conhecida.
static void agregacaoEnergiaVirarAmbitos(int64_t agora) {
  const int32_t hoje = agregacaoEnergiaDataLegal(agora);
  if (hoje == 0) return;

  EstadoAgregacaoEnergia& a = agregacaoEnergiaEmCurso;
  if (hoje != a.dataDeHoje) {
    a.doDia           = BaldeDeConsumo();
    a.doDia.inicioUtc = agregacaoEnergiaMeiaNoite(hoje, agora);
    a.dataDeHoje      = hoje;
    agregacaoEnergiaMediaPorRefazer = true;
  }

  const int32_t fatura = agregacaoEnergiaInicioDaFatura(hoje);
  if (fatura != a.inicioDaFatura) {
    a.daFatura           = BaldeDeConsumo();
    a.daFatura.inicioUtc = agregacaoEnergiaMeiaNoite(fatura, agora);
    a.inicioDaFatura     = fatura;
  }
}

// ---------------------------------------------------------------------------
//  A parte medida do quarto
// ---------------------------------------------------------------------------
//  Acumula o ΔA+ e o ΔA− dos intervalos medidos de um quarto, e balança-se uma
//  vez, quando o quarto fecha — o balanço é do quarto, não de cada intervalo.

static int64_t agregacaoEnergiaMedidoQuarto    = -1;   // número do quarto; -1 = nenhum
static int64_t agregacaoEnergiaMedidoImportado = 0;
static int64_t agregacaoEnergiaMedidoExportado = 0;
static int64_t agregacaoEnergiaMedidoSegundos  = 0;

static void agregacaoEnergiaFecharMedido() {
  if (agregacaoEnergiaMedidoQuarto < 0) return;
  if (agregacaoEnergiaMedidoSegundos > 0) {
    int64_t consumo = 0, excedente = 0, cancelado = 0;
    agregacaoEnergiaBalanco(agregacaoEnergiaMedidoImportado, agregacaoEnergiaMedidoExportado,
                            consumo, excedente, cancelado);
    agregacaoEnergiaSomarPeca(agregacaoEnergiaMedidoQuarto, consumo, excedente, cancelado,
                              agregacaoEnergiaMedidoSegundos, false, false);
    agregacaoEnergiaEmCurso.motor.quartosMedidos++;
  }
  agregacaoEnergiaMedidoQuarto    = -1;
  agregacaoEnergiaMedidoImportado = 0;
  agregacaoEnergiaMedidoExportado = 0;
  agregacaoEnergiaMedidoSegundos  = 0;
}

static void agregacaoEnergiaSomarMedido(int64_t quarto, int64_t importado, int64_t exportado,
                                        int64_t segundos) {
  if (agregacaoEnergiaMedidoQuarto >= 0 && agregacaoEnergiaMedidoQuarto != quarto) {
    agregacaoEnergiaFecharMedido();
  }
  agregacaoEnergiaMedidoQuarto     = quarto;
  agregacaoEnergiaMedidoImportado += importado;
  agregacaoEnergiaMedidoExportado += exportado;
  agregacaoEnergiaMedidoSegundos  += segundos;
}

// ---------------------------------------------------------------------------
//  O perfil
// ---------------------------------------------------------------------------
//  Uma taxa por hora legal e por conta, em Wh por segundo, dos sete dias
//  completos antes do dia em que a lacuna começa. Calcula-se quando a lacuna
//  abre e serve-a inteira.

static double  agregacaoEnergiaPerfilTaxa[AGREGACAO_ENERGIA_HORAS_DO_DIA][NUMERO_DE_CONTAS_DO_RESUMO];
static bool    agregacaoEnergiaPerfilValido[AGREGACAO_ENERGIA_HORAS_DO_DIA];
static bool    agregacaoEnergiaPerfilCalculado = false;

static void agregacaoEnergiaCalcularPerfil(int64_t inicioDaLacunaUtc) {
  agregacaoEnergiaPerfilCalculado = true;
  for (uint8_t h = 0; h < AGREGACAO_ENERGIA_HORAS_DO_DIA; h++) {
    agregacaoEnergiaPerfilValido[h] = false;
    for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DO_RESUMO; c++) agregacaoEnergiaPerfilTaxa[h][c] = 0.0;
  }

  const int32_t diaDaLacuna = agregacaoEnergiaDataLegal(inicioDaLacunaUtc);
  if (diaDaLacuna == 0 || agregacaoEnergiaAnel == nullptr) return;

  double  soma[AGREGACAO_ENERGIA_HORAS_DO_DIA][NUMERO_DE_CONTAS_DO_RESUMO] = {};
  int64_t segundos[AGREGACAO_ENERGIA_HORAS_DO_DIA]                         = {};
  uint8_t dias[AGREGACAO_ENERGIA_HORAS_DO_DIA]                             = {};

  int64_t fimDoDia = agregacaoEnergiaMeiaNoite(diaDaLacuna, inicioDaLacunaUtc);
  for (uint8_t d = 1; d <= AGREGACAO_ENERGIA_DIAS_DO_PERFIL; d++) {
    const int64_t inicioDoDia =
        agregacaoEnergiaMeiaNoite(agregacaoEnergiaDataMenosDias(diaDaLacuna, d), inicioDaLacunaUtc);
    if (inicioDoDia == 0 || fimDoDia == 0) break;

    int64_t doDia[AGREGACAO_ENERGIA_HORAS_DO_DIA] = {};
    for (int64_t q = inicioDoDia / AGREGACAO_ENERGIA_QUARTO_S;
         q < fimDoDia / AGREGACAO_ENERGIA_QUARTO_S; q++) {
      const CasaDoAnel* casa = agregacaoEnergiaCasa(q);
      if (casa == nullptr) continue;
      const int64_t certos = (int64_t)casa->segundosConhecidos - (int64_t)casa->segundosHoraIncerta;
      if (certos <= 0) continue;

      HoraLegal h = {};
      if (!relogioParaHoraLegal(q * AGREGACAO_ENERGIA_QUARTO_S, h) ||
          h.hora >= AGREGACAO_ENERGIA_HORAS_DO_DIA) {
        continue;
      }
      for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DO_RESUMO; c++) {
        soma[h.hora][c] += (double)casa->energia[c] - (double)casa->energiaHoraIncerta[c];
      }
      segundos[h.hora] += certos;
      doDia[h.hora]    += certos;
    }
    for (uint8_t h = 0; h < AGREGACAO_ENERGIA_HORAS_DO_DIA; h++) {
      if (doDia[h] >= AGREGACAO_ENERGIA_SEGUNDOS_MINIMOS_NA_HORA) dias[h]++;
    }
    fimDoDia = inicioDoDia;
  }

  for (uint8_t h = 0; h < AGREGACAO_ENERGIA_HORAS_DO_DIA; h++) {
    if (dias[h] < AGREGACAO_ENERGIA_DIAS_MINIMOS_NO_PERFIL || segundos[h] <= 0) continue;
    agregacaoEnergiaPerfilValido[h] = true;
    for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DO_RESUMO; c++) {
      double taxa = soma[h][c] / (double)segundos[h];
      if (taxa < 0.0) taxa = 0.0;
      agregacaoEnergiaPerfilTaxa[h][c] = taxa;
    }
  }
}

// ---------------------------------------------------------------------------
//  A repartição
// ---------------------------------------------------------------------------

//  Quantos registos de 5 min faltam entre dois postes. Um poste fora da
//  grelha — a leitura viva, a primeira leitura fresca — fica com o lugar da
//  grelha que tem há menos de 5 min atrás de si.
static int64_t agregacaoEnergiaRegistosEmFalta(int64_t desde, int64_t ate) {
  if (ate - AGREGACAO_ENERGIA_INTERVALO_S <= desde) return 0;
  return (ate - AGREGACAO_ENERGIA_INTERVALO_S) / AGREGACAO_ENERGIA_INTERVALO_S -
         desde / AGREGACAO_ENERGIA_INTERVALO_S;
}

//  Um intervalo medido, ou com um registo interpolado, reparte-se pelos
//  quartos que toca em proporção do tempo. A parte de cada quarto entra na
//  parte medida dele.
static void agregacaoEnergiaRepartirMedido(int64_t desde, int64_t ate, int64_t importado,
                                           int64_t exportado) {
  const int64_t duracao = ate - desde;
  if (duracao <= 0) return;

  int64_t inicio         = desde;
  int64_t dadoImportado  = 0;
  int64_t dadoExportado  = 0;
  while (inicio < ate) {
    const int64_t quarto      = inicio / AGREGACAO_ENERGIA_QUARTO_S;
    const int64_t fimDoQuarto = (quarto + 1) * AGREGACAO_ENERGIA_QUARTO_S;
    const int64_t fim         = (fimDoQuarto < ate) ? fimDoQuarto : ate;

    const int64_t ateImportado =
        (fim == ate) ? importado : agregacaoEnergiaDividirArredondado(importado * (fim - desde), duracao);
    const int64_t ateExportado =
        (fim == ate) ? exportado : agregacaoEnergiaDividirArredondado(exportado * (fim - desde), duracao);

    agregacaoEnergiaSomarMedido(quarto, ateImportado - dadoImportado, ateExportado - dadoExportado,
                                fim - inicio);
    dadoImportado = ateImportado;
    dadoExportado = ateExportado;

    if (fim == fimDoQuarto) agregacaoEnergiaFecharMedido();
    inicio = fim;
  }
}

//  Uma lacuna: dois ou mais registos em falta entre os postes. Dentro de um
//  quarto, vai toda para ele com o balanço direto; a atravessar quartos,
//  reparte-se pelo método do reconstrucao.md, com o arredondamento acumulado
//  para a soma bater ao Wh.
static void agregacaoEnergiaRepartirLacuna(int64_t desde, int64_t ate, int64_t importado,
                                           int64_t exportado) {
  MotorDaEnergia& motor = agregacaoEnergiaEmCurso.motor;
  motor.lacunas++;

  const int64_t primeiro = desde / AGREGACAO_ENERGIA_QUARTO_S;
  const int64_t ultimo   = (ate - 1) / AGREGACAO_ENERGIA_QUARTO_S;

  if (primeiro == ultimo) {
    int64_t consumo = 0, excedente = 0, cancelado = 0;
    agregacaoEnergiaBalanco(importado, exportado, consumo, excedente, cancelado);
    agregacaoEnergiaSomarPeca(primeiro, consumo, excedente, cancelado, ate - desde, false, false);
    return;
  }

  const bool    horaIncerta = (desde / AGREGACAO_ENERGIA_HORA_S) != ((ate - 1) / AGREGACAO_ENERGIA_HORA_S);
  const int64_t tempoTotal  = ate - desde;

  // --- primeira passagem: os pesos do perfil e as marcas ---
  bool    porPerfil      = (agregacaoEnergiaEstimacao == LACUNAS_PERFIL_DE_CONSUMO) &&
                           agregacaoEnergiaPerfilCalculado;
  double  pesoTotal[NUMERO_DE_CONTAS_DO_RESUMO] = {0.0, 0.0, 0.0};
  bool    periodoIncerto = false;
  int32_t primeiraData   = 0;
  int8_t  primeiroPeriodo = -2;

  uint16_t passos = 0;
  for (int64_t q = primeiro; q <= ultimo; q++) {
    const int64_t a      = (q * AGREGACAO_ENERGIA_QUARTO_S > desde) ? q * AGREGACAO_ENERGIA_QUARTO_S : desde;
    const int64_t bFim   = ((q + 1) * AGREGACAO_ENERGIA_QUARTO_S < ate) ? (q + 1) * AGREGACAO_ENERGIA_QUARTO_S : ate;
    const int64_t tempo  = bFim - a;
    const int64_t inicio = q * AGREGACAO_ENERGIA_QUARTO_S;

    HoraLegal     h       = {};
    const bool    temHora = relogioParaHoraLegal(inicio, h);
    const int32_t data    = temHora ? agregacaoEnergiaData((int32_t)h.ano, (int32_t)h.mes, (int32_t)h.dia) : 0;
    const int8_t  periodo = agregacaoEnergiaPeriodoNoCiclo(inicio);

    if (q == primeiro) {
      primeiraData    = data;
      primeiroPeriodo = periodo;
    } else if (data != primeiraData || periodo != primeiroPeriodo) {
      periodoIncerto = true;
    }

    if (porPerfil) {
      if (!temHora || h.hora >= AGREGACAO_ENERGIA_HORAS_DO_DIA || !agregacaoEnergiaPerfilValido[h.hora]) {
        porPerfil = false;
      } else {
        for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DO_RESUMO; c++) {
          pesoTotal[c] += agregacaoEnergiaPerfilTaxa[h.hora][c] * (double)tempo;
        }
      }
    }
    if (++passos >= AGREGACAO_ENERGIA_QUARTOS_ENTRE_PAUSAS) {
      passos = 0;
      vTaskDelay(1);
    }
  }

  if (porPerfil) motor.lacunasPorPerfil++;
  else           motor.lacunasPorPotenciaConstante++;

  // --- as três contas da lacuna ---
  int64_t valores[NUMERO_DE_CONTAS_DO_RESUMO] = {importado, 0, 0};
  if (agregacaoEnergiaComExportacao) {
    int64_t cancelado = 0;
    if (porPerfil) {
      const double cp = pesoTotal[RESUMO_CONSUMO];
      const double ep = pesoTotal[RESUMO_EXCEDENTE];
      const double xp = pesoTotal[RESUMO_CANCELADO];
      if (cp + xp > 0.0 && ep + xp > 0.0) {
        const double peloImportado = (double)importado * xp / (cp + xp);
        const double peloExportado = (double)exportado * xp / (ep + xp);
        cancelado = (int64_t)llround(peloImportado < peloExportado ? peloImportado : peloExportado);
      }
    }
    const int64_t menor = (importado < exportado) ? importado : exportado;
    if (cancelado > menor) cancelado = menor;
    if (cancelado < 0) cancelado = 0;
    valores[RESUMO_CONSUMO]   = importado - cancelado;
    valores[RESUMO_EXCEDENTE] = exportado - cancelado;
    valores[RESUMO_CANCELADO] = cancelado;
  }
  for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DO_RESUMO; c++) {
    if (valores[c] < 0) valores[c] = 0;
  }

  //  Cada conta pelo seu peso; sem peso, pelo tempo.
  bool peloTempo[NUMERO_DE_CONTAS_DO_RESUMO];
  for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DO_RESUMO; c++) {
    peloTempo[c] = !porPerfil || pesoTotal[c] <= 0.0;
  }

  // --- segunda passagem: a parte de cada quarto ---
  double  acumulado[NUMERO_DE_CONTAS_DO_RESUMO] = {0.0, 0.0, 0.0};
  int64_t dado[NUMERO_DE_CONTAS_DO_RESUMO]      = {0, 0, 0};

  passos = 0;
  for (int64_t q = primeiro; q <= ultimo; q++) {
    const int64_t a     = (q * AGREGACAO_ENERGIA_QUARTO_S > desde) ? q * AGREGACAO_ENERGIA_QUARTO_S : desde;
    const int64_t bFim  = ((q + 1) * AGREGACAO_ENERGIA_QUARTO_S < ate) ? (q + 1) * AGREGACAO_ENERGIA_QUARTO_S : ate;
    const int64_t tempo = bFim - a;

    HoraLegal h = {};
    bool temHora = false;
    if (porPerfil) temHora = relogioParaHoraLegal(q * AGREGACAO_ENERGIA_QUARTO_S, h);

    int64_t parte[NUMERO_DE_CONTAS_DO_RESUMO] = {0, 0, 0};
    for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DO_RESUMO; c++) {
      double peso = (double)tempo;
      double total = (double)tempoTotal;
      if (!peloTempo[c]) {
        peso  = (temHora && h.hora < AGREGACAO_ENERGIA_HORAS_DO_DIA)
                    ? agregacaoEnergiaPerfilTaxa[h.hora][c] * (double)tempo
                    : 0.0;
        total = pesoTotal[c];
      }
      acumulado[c] += peso;
      const int64_t ateAqui =
          (q == ultimo) ? valores[c] : (int64_t)llround((double)valores[c] * acumulado[c] / total);
      parte[c] = ateAqui - dado[c];
      dado[c]  = ateAqui;
    }

    agregacaoEnergiaSomarPeca(q, parte[RESUMO_CONSUMO], parte[RESUMO_EXCEDENTE],
                              parte[RESUMO_CANCELADO], tempo, horaIncerta, periodoIncerto);
    if (++passos >= AGREGACAO_ENERGIA_QUARTOS_ENTRE_PAUSAS) {
      passos = 0;
      vTaskDelay(1);
    }
  }
}

// ---------------------------------------------------------------------------
//  Os postes
// ---------------------------------------------------------------------------
//  As épocas vêm do regime: cada descida de um totalizador, vista leitura a
//  leitura, abre uma época nova. Dois postes de épocas diferentes são um
//  corte. Na reconstrução as épocas são todas zero, e o corte vê-se pelos
//  valores.

struct AgregacaoEnergiaPoste {
  bool     existe;
  int64_t  utc;
  int64_t  importada;     // A+, Wh
  int64_t  exportada;     // A−, Wh; 0 sem exportação
  uint32_t epocaDaImportada;
  uint32_t epocaDaExportada;
  int64_t  instanteEmMs;  // da leitura que o deu; 0 se veio de um ficheiro
};

static AgregacaoEnergiaPoste agregacaoEnergiaUltimoPoste = {};

//  Um salto que um totalizador não dá: descer, ou subir mais do que a
//  potência contratada vezes o fator consegue no tempo entre os dois postes.
//  Diz-se no log.
static bool agregacaoEnergiaSaltou(int64_t anterior, int64_t atual, int64_t segundos,
                                   uint8_t fatorEmDecimas, uint16_t codigoDoLog) {
  const int64_t salto      = atual - anterior;
  bool          descontinuo = (salto < 0);
  if (!descontinuo && agregacaoEnergiaPotenciaContratada > 0 && segundos > 0) {
    //  Em Wh: fator × potência × segundos / 3600, com o fator em décimas.
    //  Multiplica-se do outro lado para não perder o que a divisão deita fora.
    descontinuo = salto * AGREGACAO_ENERGIA_HORA_S * 10LL >
                  (int64_t)fatorEmDecimas * agregacaoEnergiaPotenciaContratada * segundos;
  }
  if (descontinuo) {
    agregacaoEnergiaEmCurso.descontinuidades++;
    registarLog(LOG_AVISO, codigoDoLog, agregacaoEnergiaParaInt32(salto));
  }
  return descontinuo;
}

//  Um registo em falta abre a lacuna, se ainda não estiver aberta, e o perfil
//  calcula-se aqui: é o do dia em que ela começa.
//
//  Antes do primeiro poste não há lacuna: conta-se à parte e não se abre nada.
static void agregacaoEnergiaRegistoEmFalta(int64_t utc) {
  MotorDaEnergia& motor = agregacaoEnergiaEmCurso.motor;
  if (!agregacaoEnergiaUltimoPoste.existe) {
    motor.registosSemPoste++;
    return;
  }
  motor.registosEmFalta++;
  if (motor.lacunaAberta || utc <= agregacaoEnergiaUltimoPoste.utc) {
    return;
  }
  motor.lacunaAberta   = true;
  motor.lacunaDesdeUtc = agregacaoEnergiaUltimoPoste.utc;
  if (agregacaoEnergiaEstimacao == LACUNAS_PERFIL_DE_CONSUMO) {
    agregacaoEnergiaCalcularPerfil(agregacaoEnergiaUltimoPoste.utc);
  }
}

static void agregacaoEnergiaReceberPoste(int64_t utc, int64_t importada, int64_t exportada,
                                         uint32_t epocaDaImportada, uint32_t epocaDaExportada,
                                         int64_t instanteEmMs) {
  MotorDaEnergia&        motor    = agregacaoEnergiaEmCurso.motor;
  AgregacaoEnergiaPoste& anterior = agregacaoEnergiaUltimoPoste;
  if (!agregacaoEnergiaComExportacao) {
    exportada        = 0;
    epocaDaExportada = 0;
  }

  AgregacaoEnergiaPoste novo = {};
  novo.existe           = true;
  novo.utc              = utc;
  novo.importada        = importada;
  novo.exportada        = exportada;
  novo.epocaDaImportada = epocaDaImportada;
  novo.epocaDaExportada = epocaDaExportada;
  novo.instanteEmMs     = instanteEmMs;

  //  Antes do primeiro poste não há dados: a energia de antes é desconhecida.
  if (!anterior.existe) {
    anterior             = novo;
    motor.ultimoPosteUtc = utc;
    motor.lacunaAberta   = false;
    return;
  }
  if (utc <= anterior.utc) return;

  const int64_t segundos = utc - anterior.utc;

  //  Com exportação, um corte de um dos dois é corte dos dois.
  bool corte = (epocaDaImportada != anterior.epocaDaImportada) ||
               (epocaDaExportada != anterior.epocaDaExportada);
  if (!corte) {
    const bool saltouA = agregacaoEnergiaSaltou(anterior.importada, importada, segundos,
                                                agregacaoEnergiaFatorDeImportacao,
                                                LOG_TOTALIZADOR_DESCONTINUO);
    const bool saltouB = agregacaoEnergiaComExportacao &&
                         agregacaoEnergiaSaltou(anterior.exportada, exportada, segundos,
                                                agregacaoEnergiaFatorDeExportacao,
                                                LOG_TOTALIZADOR_EXPORTADO_DESCONTINUO);
    corte = saltouA || saltouB;
  }

  if (corte) {
    agregacaoEnergiaFecharMedido();
    motor.cortes++;
  } else {
    const int64_t importado = importada - anterior.importada;
    const int64_t exportado = exportada - anterior.exportada;
    const int64_t emFalta   = agregacaoEnergiaRegistosEmFalta(anterior.utc, utc);

    if (emFalta <= AGREGACAO_ENERGIA_REGISTOS_A_INTERPOLAR) {
      if (emFalta > 0) motor.interpolacoes++;
      agregacaoEnergiaRepartirMedido(anterior.utc, utc, importado, exportado);
    } else {
      if (!agregacaoEnergiaPerfilCalculado &&
          agregacaoEnergiaEstimacao == LACUNAS_PERFIL_DE_CONSUMO) {
        agregacaoEnergiaCalcularPerfil(anterior.utc);
      }
      agregacaoEnergiaRepartirLacuna(anterior.utc, utc, importado, exportado);
    }

    //  A parte medida de um quarto que este intervalo já passou está fechada.
    if (agregacaoEnergiaMedidoQuarto >= 0 &&
        (agregacaoEnergiaMedidoQuarto + 1) * AGREGACAO_ENERGIA_QUARTO_S <= utc) {
      agregacaoEnergiaFecharMedido();
    }
  }

  anterior                        = novo;
  motor.ultimoPosteUtc            = utc;
  motor.lacunaAberta              = false;
  agregacaoEnergiaPerfilCalculado = false;
}

// ---------------------------------------------------------------------------
//  Os totalizadores em regime
// ---------------------------------------------------------------------------
//  Os dois limites de 5 min por decidir, o mais antigo primeiro. Para cada
//  totalizador — 0 o A+, 1 o A− —, a última leitura até ao limite e a primeira
//  depois.

static const uint8_t AGREGACAO_ENERGIA_IMPORTADA = 0;
static const uint8_t AGREGACAO_ENERGIA_EXPORTADA = 1;

struct AgregacaoEnergiaLeitura {
  bool     existe;
  int64_t  utc;
  int64_t  valor;          // Wh
  int64_t  instanteEmMs;
  uint32_t epoca;
};

struct AgregacaoEnergiaLimite {
  int64_t                 utc;           // 0 = lugar por usar
  AgregacaoEnergiaLeitura antes[2];
  AgregacaoEnergiaLeitura depois[2];
};

static AgregacaoEnergiaLimite  agregacaoEnergiaLimites[2];
static AgregacaoEnergiaLeitura agregacaoEnergiaUltimaLeitura[2];
static uint32_t                agregacaoEnergiaEpoca[2]           = {0, 0};
static int64_t                 agregacaoEnergiaUltimoInstante[2]  = {0, 0};

//  O último limite decidido sem valor. A primeira leitura fresca depois dele
//  fecha a lacuna.
static int64_t agregacaoEnergiaUltimaFaltaUtc = 0;

static const uint16_t AGREGACAO_ENERGIA_IDENTIFICADORES[2] = {GRANDEZA_ENERGIA_ATIVA_IMPORTADA,
                                                              GRANDEZA_ENERGIA_ATIVA_EXPORTADA};

//  O valor de um totalizador num limite, pela regra única: interpolado entre
//  a leitura antes e a depois, cada uma a menos da tolerância; só com uma,
//  essa; com épocas diferentes pelo meio, a mais próxima.
static bool agregacaoEnergiaValorNoLimite(uint8_t lugar, uint8_t t, int64_t& valor,
                                          uint32_t& epoca) {
  const AgregacaoEnergiaLimite&  l = agregacaoEnergiaLimites[lugar];
  const AgregacaoEnergiaLeitura& a = l.antes[t];
  const AgregacaoEnergiaLeitura& d = l.depois[t];

  const bool antesServe =
      a.existe && a.utc <= l.utc && (l.utc - a.utc) <= AGREGACAO_ENERGIA_TOLERANCIA_DO_LIMITE_S;
  const bool depoisServe =
      d.existe && d.utc > l.utc && (d.utc - l.utc) <= AGREGACAO_ENERGIA_TOLERANCIA_DO_LIMITE_S;

  if (antesServe && depoisServe) {
    if (a.epoca == d.epoca && d.utc > a.utc) {
      valor = a.valor + agregacaoEnergiaDividirArredondado((d.valor - a.valor) * (l.utc - a.utc),
                                                           d.utc - a.utc);
      epoca = a.epoca;
      return true;
    }
    const bool antesMaisPerto = (l.utc - a.utc) <= (d.utc - l.utc);
    valor = antesMaisPerto ? a.valor : d.valor;
    epoca = antesMaisPerto ? a.epoca : d.epoca;
    return true;
  }
  if (antesServe) { valor = a.valor; epoca = a.epoca; return true; }
  if (depoisServe) { valor = d.valor; epoca = d.epoca; return true; }
  return false;
}

//  Prepara um lugar novo para o limite utc, com a última leitura de cada
//  totalizador posta onde lhe cabe.
static void agregacaoEnergiaPrepararLimite(uint8_t lugar, int64_t utc) {
  AgregacaoEnergiaLimite& l = agregacaoEnergiaLimites[lugar];
  l     = AgregacaoEnergiaLimite();
  l.utc = utc;
  for (uint8_t t = 0; t < 2; t++) {
    const AgregacaoEnergiaLeitura& u = agregacaoEnergiaUltimaLeitura[t];
    if (!u.existe) continue;
    if (u.utc <= utc) l.antes[t] = u;
    else              l.depois[t] = u;
  }
}

//  Os primeiros limites, a seguir a um instante: o da leitura viva, ou do
//  último poste.
static void agregacaoEnergiaIniciarLimites(int64_t depoisDe) {
  const int64_t primeiro =
      depoisDe - depoisDe % AGREGACAO_ENERGIA_INTERVALO_S + AGREGACAO_ENERGIA_INTERVALO_S;
  agregacaoEnergiaPrepararLimite(0, primeiro);
  agregacaoEnergiaPrepararLimite(1, primeiro + AGREGACAO_ENERGIA_INTERVALO_S);
}

//  Um limite decidido: o registo do energia vai para o armazenamento, com o
//  que houver; e é poste se tiver os totalizadores todos, ou registo em falta.
static void agregacaoEnergiaLimiteDecidido(int64_t utc, bool temImportada, int64_t importada,
                                           uint32_t epocaDaImportada, bool temExportada,
                                           int64_t exportada, uint32_t epocaDaExportada) {
  if (temImportada || temExportada) {
    RegistoParaGravar registo = {};
    registo.utc     = utc;
    registo.familia = FAMILIA_ENERGIA;
    registo.tamanho = AGREGACAO_ENERGIA_TAMANHO_DO_REGISTO;
    agregacaoEnergiaEscrever32(registo.bytes, agregacaoEnergiaParaUint32(temImportada, importada));
    agregacaoEnergiaEscrever32(registo.bytes + 4,
                               agregacaoEnergiaParaUint32(temExportada, exportada));
    armazenamentoGravar(registo);
    agregacaoEnergiaEmCurso.ultimoRegisto = registo;
    agregacaoEnergiaEmCurso.registosMontados++;
  }

  if (temImportada && (!agregacaoEnergiaComExportacao || temExportada)) {
    agregacaoEnergiaReceberPoste(utc, importada, exportada, epocaDaImportada, epocaDaExportada,
                                 agregacaoEnergiaUltimaLeitura[AGREGACAO_ENERGIA_IMPORTADA].instanteEmMs);
  } else {
    agregacaoEnergiaRegistoEmFalta(utc);
    agregacaoEnergiaUltimaFaltaUtc = utc;
  }
}

//  Decide os limites que já se podem decidir: todos os totalizadores já
//  passaram o limite, ou o relógio já passou o fim do intervalo seguinte.
static void agregacaoEnergiaDecidirLimites(int64_t agora) {
  while (agregacaoEnergiaLimites[0].utc != 0) {
    const AgregacaoEnergiaLimite& l = agregacaoEnergiaLimites[0];

    bool todasPassaram = l.depois[AGREGACAO_ENERGIA_IMPORTADA].existe;
    if (agregacaoEnergiaComExportacao && !l.depois[AGREGACAO_ENERGIA_EXPORTADA].existe) {
      todasPassaram = false;
    }
    if (!todasPassaram && agora < l.utc + AGREGACAO_ENERGIA_INTERVALO_S) break;

    int64_t  importada = 0, exportada = 0;
    uint32_t epocaDaImportada = 0, epocaDaExportada = 0;
    const bool temImportada =
        agregacaoEnergiaValorNoLimite(0, AGREGACAO_ENERGIA_IMPORTADA, importada, epocaDaImportada);
    const bool temExportada =
        agregacaoEnergiaComExportacao &&
        agregacaoEnergiaValorNoLimite(0, AGREGACAO_ENERGIA_EXPORTADA, exportada, epocaDaExportada);

    const int64_t utc = l.utc;
    agregacaoEnergiaLimites[0] = agregacaoEnergiaLimites[1];
    agregacaoEnergiaPrepararLimite(1, agregacaoEnergiaLimites[0].utc + AGREGACAO_ENERGIA_INTERVALO_S);

    agregacaoEnergiaLimiteDecidido(utc, temImportada, importada, epocaDaImportada, temExportada,
                                   exportada, epocaDaExportada);
  }
}

//  Uma leitura nova de um totalizador. Uma descida, vista leitura a leitura,
//  abre uma época nova: os postes de um lado e do outro dela são um corte.
static void agregacaoEnergiaAmostrar(uint8_t t, int64_t utc, int64_t valor, int64_t instanteEmMs) {
  const AgregacaoEnergiaLeitura& anterior = agregacaoEnergiaUltimaLeitura[t];
  if (anterior.existe && valor < anterior.valor) {
    agregacaoEnergiaEpoca[t]++;
    agregacaoEnergiaEmCurso.descontinuidades++;
    registarLog(LOG_AVISO,
                (t == AGREGACAO_ENERGIA_IMPORTADA) ? LOG_TOTALIZADOR_DESCONTINUO
                                                   : LOG_TOTALIZADOR_EXPORTADO_DESCONTINUO,
                agregacaoEnergiaParaInt32(valor - anterior.valor));
  }

  AgregacaoEnergiaLeitura leitura = {};
  leitura.existe       = true;
  leitura.utc          = utc;
  leitura.valor        = valor;
  leitura.instanteEmMs = instanteEmMs;
  leitura.epoca        = agregacaoEnergiaEpoca[t];

  for (uint8_t i = 0; i < 2; i++) {
    AgregacaoEnergiaLimite& l = agregacaoEnergiaLimites[i];
    if (l.utc == 0) continue;
    if (utc <= l.utc) {
      l.antes[t] = leitura;                       // a mais recente até ao limite
    } else if (!l.depois[t].existe) {
      l.depois[t] = leitura;                      // a primeira depois dele
    }
  }
  agregacaoEnergiaUltimaLeitura[t] = leitura;
}

//  Uma leitura fresca de um totalizador: com valor, do arranque para cá ou
//  dentro da idade máxima, e com hora. Serve a espera e a leitura viva.
static bool agregacaoEnergiaLeituraFresca(uint8_t t, int64_t agora, int64_t& valor,
                                          int64_t& instanteEmMs, int64_t& utc) {
  if (!codecMundoObter(AGREGACAO_ENERGIA_IDENTIFICADORES[t], valor, instanteEmMs)) return false;
  if (instanteEmMs == 0) return false;
  utc = relogioUtcDe(instanteEmMs);
  if (utc == 0 || agora - utc > AGREGACAO_ENERGIA_IDADE_MAXIMA_DA_LEITURA_S) return false;
  return true;
}

static void agregacaoEnergiaRecolherLeituras(int64_t agora) {
  const uint8_t quantos = agregacaoEnergiaComExportacao ? 2 : 1;
  for (uint8_t t = 0; t < quantos; t++) {
    int64_t valor    = 0;
    int64_t instante = 0;
    if (!codecMundoObter(AGREGACAO_ENERGIA_IDENTIFICADORES[t], valor, instante)) continue;
    if (instante == 0 || instante == agregacaoEnergiaUltimoInstante[t]) continue;

    //  Um instante que anda para trás não é leitura nova.
    if (agregacaoEnergiaUltimoInstante[t] != 0 && instante < agregacaoEnergiaUltimoInstante[t]) continue;
    agregacaoEnergiaUltimoInstante[t] = instante;

    const int64_t utc = relogioUtcDe(instante);
    if (utc == 0) continue;
    if (agora - utc > AGREGACAO_ENERGIA_IDADE_MAXIMA_DA_LEITURA_S) {
      agregacaoEnergiaEmCurso.amostrasIgnoradas++;
      continue;
    }
    agregacaoEnergiaAmostrar(t, utc, valor, instante);
  }
}

//  Com a lacuna aberta, a primeira leitura fresca depois da falta é o poste
//  final: o provisório recomeça logo, sem esperar pelo limite seguinte.
static void agregacaoEnergiaFecharLacunaPelaLeitura() {
  if (!agregacaoEnergiaEmCurso.motor.lacunaAberta) return;

  const AgregacaoEnergiaLeitura& mais  = agregacaoEnergiaUltimaLeitura[AGREGACAO_ENERGIA_IMPORTADA];
  const AgregacaoEnergiaLeitura& menos = agregacaoEnergiaUltimaLeitura[AGREGACAO_ENERGIA_EXPORTADA];
  if (!mais.existe || mais.utc <= agregacaoEnergiaUltimaFaltaUtc) return;
  if (agregacaoEnergiaComExportacao &&
      (!menos.existe || menos.utc <= agregacaoEnergiaUltimaFaltaUtc)) {
    return;
  }

  const int64_t instante =
      (agregacaoEnergiaComExportacao && menos.instanteEmMs > mais.instanteEmMs) ? menos.instanteEmMs
                                                                                : mais.instanteEmMs;
  agregacaoEnergiaReceberPoste(mais.utc, mais.valor, agregacaoEnergiaComExportacao ? menos.valor : 0,
                               mais.epoca, agregacaoEnergiaComExportacao ? menos.epoca : 0, instante);
}

// ---------------------------------------------------------------------------
//  O provisório do quarto em vigor
// ---------------------------------------------------------------------------
//  A parte medida do quarto mais a última leitura fresca menos o último poste,
//  da mesma época. Com a lacuna aberta, só a parte medida: as leituras de
//  depois do poste ainda pertencem à lacuna.

static int64_t agregacaoEnergiaQuartoClassificado = -1;   // o quarto da classificação guardada

static void agregacaoEnergiaAtualizarProvisorio() {
  QuartoEmCurso&               q = agregacaoEnergiaEmCurso.quarto;
  const AgregacaoEnergiaPoste& u = agregacaoEnergiaUltimoPoste;
  q.temProvisorio = false;
  if (!u.existe) {
    q.inicioUtc = 0;
    return;
  }

  int64_t importado = agregacaoEnergiaMedidoImportado;
  int64_t exportado = agregacaoEnergiaMedidoExportado;
  int64_t segundos  = agregacaoEnergiaMedidoSegundos;
  int64_t instante  = u.instanteEmMs;
  const int64_t quarto = (agregacaoEnergiaMedidoQuarto >= 0) ? agregacaoEnergiaMedidoQuarto
                                                             : u.utc / AGREGACAO_ENERGIA_QUARTO_S;

  const AgregacaoEnergiaLeitura& mais  = agregacaoEnergiaUltimaLeitura[AGREGACAO_ENERGIA_IMPORTADA];
  const AgregacaoEnergiaLeitura& menos = agregacaoEnergiaUltimaLeitura[AGREGACAO_ENERGIA_EXPORTADA];
  const bool vivaServe =
      !agregacaoEnergiaEmCurso.motor.lacunaAberta && mais.existe && mais.utc > u.utc &&
      mais.epoca == u.epocaDaImportada &&
      (!agregacaoEnergiaComExportacao || (menos.existe && menos.epoca == u.epocaDaExportada));

  if (vivaServe) {
    importado += mais.valor - u.importada;
    if (agregacaoEnergiaComExportacao) exportado += menos.valor - u.exportada;
    segundos  += mais.utc - u.utc;
    instante   = mais.instanteEmMs;
    if (agregacaoEnergiaComExportacao && menos.instanteEmMs > instante) instante = menos.instanteEmMs;
  }
  if (segundos <= 0 || importado < 0 || exportado < 0) {
    q.inicioUtc = 0;
    return;
  }

  if (quarto != agregacaoEnergiaQuartoClassificado) {
    q.classificado = agregacaoEnergiaClassificar(quarto * AGREGACAO_ENERGIA_QUARTO_S,
                                                 q.periodoNoCicloDiario, q.periodoNoCicloSemanal);
    agregacaoEnergiaQuartoClassificado = quarto;
  }

  q.inicioUtc     = quarto * AGREGACAO_ENERGIA_QUARTO_S;
  q.importado     = importado;
  q.exportado     = exportado;
  q.segundos      = segundos;
  q.instanteEmMs  = instante;
  q.temProvisorio = true;
}

//  Um balde com o provisório somado, se o quarto em vigor for desse âmbito.
//  Devolve os segundos que o provisório acrescentou.
static int64_t agregacaoEnergiaComProvisorio(const BaldeDeConsumo& origem, bool provisorioConta,
                                             BaldeDeConsumo& destino) {
  destino = origem;
  const QuartoEmCurso& q = agregacaoEnergiaEmCurso.quarto;
  if (!provisorioConta || !q.temProvisorio) return 0;

  int64_t consumo = 0, excedente = 0, cancelado = 0;
  agregacaoEnergiaBalanco(q.importado, q.exportado, consumo, excedente, cancelado);
  agregacaoEnergiaSomarContas(destino, consumo, excedente, cancelado, q.classificado,
                              q.periodoNoCicloDiario, q.periodoNoCicloSemanal);
  if (destino.atualizadoEmMs == 0 || q.instanteEmMs > destino.atualizadoEmMs) {
    destino.atualizadoEmMs = q.instanteEmMs;
  }
  return q.segundos;
}

// ---------------------------------------------------------------------------
//  A média dos sete dias
// ---------------------------------------------------------------------------
//  Os sete dias legais completos antes de hoje, do anel, por conta e por
//  parte no ciclo do contador, e os segundos com energia conhecida. Refaz-se
//  só quando o dia muda ou entra energia num dia anterior a hoje.

static int64_t agregacaoEnergiaSomaDaMedia[NUMERO_DE_CONTAS_DO_RESUMO][NUMERO_DE_PARTES_DO_RESUMO];
static int64_t agregacaoEnergiaSegundosDaMedia = 0;

static void agregacaoEnergiaRefazerMedia(int64_t agora) {
  agregacaoEnergiaMediaPorRefazer = false;
  memset(agregacaoEnergiaSomaDaMedia, 0, sizeof(agregacaoEnergiaSomaDaMedia));
  agregacaoEnergiaSegundosDaMedia = 0;

  EstadoAgregacaoEnergia& a = agregacaoEnergiaEmCurso;

  //  As casas com energia no anel inteiro, para o diagnóstico.
  a.anelCasasComEnergia = 0;
  if (agregacaoEnergiaAnel != nullptr) {
    for (uint16_t i = 0; i < NUMERO_DE_CASAS_DO_ANEL; i++) {
      if (agregacaoEnergiaAnel[i].segundosConhecidos > 0) a.anelCasasComEnergia++;
    }
  }

  if (a.dataDeHoje == 0 || a.doDia.inicioUtc == 0) return;
  const int64_t inicio = agregacaoEnergiaMeiaNoite(
      agregacaoEnergiaDataMenosDias(a.dataDeHoje, AGREGACAO_ENERGIA_DIAS_DA_MEDIA), agora);
  const int64_t fim = a.doDia.inicioUtc;
  if (inicio == 0 || inicio >= fim) return;

  for (int64_t q = inicio / AGREGACAO_ENERGIA_QUARTO_S; q < fim / AGREGACAO_ENERGIA_QUARTO_S; q++) {
    const CasaDoAnel* casa = agregacaoEnergiaCasa(q);
    if (casa == nullptr || casa->segundosConhecidos == 0) continue;
    agregacaoEnergiaSegundosDaMedia += casa->segundosConhecidos;

    const int8_t periodo = agregacaoEnergiaPeriodoNoCiclo(q * AGREGACAO_ENERGIA_QUARTO_S);
    for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DO_RESUMO; c++) {
      const int64_t e = (int64_t)casa->energia[c];
      agregacaoEnergiaSomaDaMedia[c][PARTE_TOTAL] += e;
      if (periodo == (int8_t)INDICE_DO_VAZIO) {
        agregacaoEnergiaSomaDaMedia[c][PARTE_VAZIO] += e;
      } else if (periodo == (int8_t)INDICE_DA_CHEIA) {
        agregacaoEnergiaSomaDaMedia[c][PARTE_CHEIA]         += e;
        agregacaoEnergiaSomaDaMedia[c][PARTE_FORA_DE_VAZIO] += e;
      } else if (periodo == (int8_t)INDICE_DA_PONTA) {
        agregacaoEnergiaSomaDaMedia[c][PARTE_PONTA]         += e;
        agregacaoEnergiaSomaDaMedia[c][PARTE_FORA_DE_VAZIO] += e;
      }
    }
  }
}

// ---------------------------------------------------------------------------
//  O resumo — o que se mostra e o que as outras tarefas leem
// ---------------------------------------------------------------------------
//  Calcula-se em cada volta e publica-se com o resto do estado. Tudo no ciclo
//  do contador.

//  Uma parte de uma conta de um balde, num ciclo. O total leva o por
//  classificar; o fora de vazio é a cheia mais a ponta.
static int64_t agregacaoEnergiaParte(const BaldeDeConsumo& b, uint8_t ciclo, uint8_t conta,
                                     uint8_t parte) {
  const ConsumoDeUmCiclo& c              = b.porCiclo[ciclo];
  const int64_t*          v              = c.consumo;
  int64_t                 porClassificar = b.consumoPorClassificar;
  if (conta == RESUMO_EXCEDENTE) {
    v              = c.excedente;
    porClassificar = b.excedentePorClassificar;
  } else if (conta == RESUMO_CANCELADO) {
    v              = c.cancelado;
    porClassificar = b.canceladoPorClassificar;
  }

  switch (parte) {
    case PARTE_VAZIO:         return v[INDICE_DO_VAZIO];
    case PARTE_FORA_DE_VAZIO: return v[INDICE_DA_CHEIA] + v[INDICE_DA_PONTA];
    case PARTE_CHEIA:         return v[INDICE_DA_CHEIA];
    case PARTE_PONTA:         return v[INDICE_DA_PONTA];
    default:
      return v[INDICE_DO_VAZIO] + v[INDICE_DA_CHEIA] + v[INDICE_DA_PONTA] + porClassificar;
  }
}

//  Um âmbito do resumo a partir do balde já com o provisório, mais os
//  indicadores.
static void agregacaoEnergiaResumirAmbito(const BaldeDeConsumo& b, int64_t segundosConhecidos,
                                          int64_t agora, ResumoDeUmAmbito& r) {
  r = ResumoDeUmAmbito();
  if (b.inicioUtc == 0 || segundosConhecidos <= 0) return;

  const uint8_t ciclo = agregacaoEnergiaCicloDoContador;
  int64_t       total = 0;
  for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DO_RESUMO; c++) {
    for (uint8_t p = 0; p < NUMERO_DE_PARTES_DO_RESUMO; p++) {
      r.wh[c][p] = agregacaoEnergiaParte(b, ciclo, c, p);
    }
    total += r.wh[c][PARTE_TOTAL];
  }
  r.existe       = true;
  r.instanteEmMs = b.atualizadoEmMs;

  //  Em décimas de ponto percentual, arredondadas para baixo: 100,0 % só com
  //  tudo conhecido.
  const int64_t doAmbito = agora - b.inicioUtc;
  if (doAmbito > 0) {
    int64_t decimas = segundosConhecidos * 1000LL / doAmbito;
    if (decimas > 1000) decimas = 1000;
    r.temEnergiaConhecida = true;
    r.energiaConhecida    = (uint16_t)decimas;
  }
  if (total > 0) {
    int64_t decimas = (total - b.energiaPeriodoIncerto) * 1000LL / total;
    if (decimas < 0) decimas = 0;
    if (decimas > 1000) decimas = 1000;
    r.temPeriodoCerto = true;
    r.periodoCerto    = (uint16_t)decimas;
  }
}

static void agregacaoEnergiaAtualizarResumo(int64_t agora) {
  EstadoAgregacaoEnergia& a = agregacaoEnergiaEmCurso;
  ResumoDaAgregacao       r = {};

  const QuartoEmCurso& q          = a.quarto;
  const int32_t        dataDoQuarto = q.temProvisorio ? agregacaoEnergiaDataLegal(q.inicioUtc) : 0;
  const bool           noDia      = q.temProvisorio && dataDoQuarto == a.dataDeHoje;
  const bool           naFatura   = q.temProvisorio && dataDoQuarto != 0 &&
                                    agregacaoEnergiaInicioDaFatura(dataDoQuarto) == a.inicioDaFatura;

  //  Os segundos entre a última leitura fresca e agora contam como conhecidos:
  //  são o atraso normal das leituras, e a energia deles chega na leitura
  //  seguinte. Só com a lacuna fechada e até à tolerância do limite; para lá
  //  disso a Base está em falta, e a energia conhecida desce como deve.
  int64_t atraso = 0;
  const AgregacaoEnergiaLeitura& mais = agregacaoEnergiaUltimaLeitura[AGREGACAO_ENERGIA_IMPORTADA];
  if (q.temProvisorio && !a.motor.lacunaAberta && mais.existe) {
    atraso = agora - mais.utc;
    if (atraso < 0 || atraso > AGREGACAO_ENERGIA_TOLERANCIA_DO_LIMITE_S) atraso = 0;
  }

  BaldeDeConsumo copia = {};
  int64_t extra = agregacaoEnergiaComProvisorio(a.doDia, noDia, copia);
  if (noDia) extra += atraso;
  agregacaoEnergiaResumirAmbito(copia, copia.segundosConhecidos + extra, agora, r.hoje);

  extra = agregacaoEnergiaComProvisorio(a.daFatura, naFatura, copia);
  if (naFatura) extra += atraso;
  agregacaoEnergiaResumirAmbito(copia, copia.segundosConhecidos + extra, agora, r.mesFatura);

  r.segundosConhecidosDaMedia = agregacaoEnergiaSegundosDaMedia;
  if (agregacaoEnergiaSegundosDaMedia > 0) {
    for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DO_RESUMO; c++) {
      for (uint8_t p = 0; p < NUMERO_DE_PARTES_DO_RESUMO; p++) {
        r.media.wh[c][p] = agregacaoEnergiaDividirArredondado(
            agregacaoEnergiaSomaDaMedia[c][p] * AGREGACAO_ENERGIA_DIA_S,
            agregacaoEnergiaSegundosDaMedia);
      }
    }
    r.media.existe       = true;
    r.media.instanteEmMs = r.hoje.instanteEmMs;
  }

  int64_t segundos = 0;
  if (agregacaoEnergiaSegundosAteAoFimDaFatura(agora, segundos)) r.segundosAteAoFimDaFatura = segundos;

  //  A estimativa faz a conta com a soma e divide uma vez só, para
  //  arredondar uma vez só.
  if (agregacaoEnergiaSegundosDaMedia > 0 && r.segundosAteAoFimDaFatura > 0) {
    for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DO_RESUMO; c++) {
      for (uint8_t p = 0; p < NUMERO_DE_PARTES_DO_RESUMO; p++) {
        const int64_t jaFeito = r.mesFatura.existe ? r.mesFatura.wh[c][p] : 0;
        r.estimativa.wh[c][p] =
            jaFeito + agregacaoEnergiaDividirArredondado(
                          agregacaoEnergiaSomaDaMedia[c][p] * r.segundosAteAoFimDaFatura,
                          agregacaoEnergiaSegundosDaMedia);
      }
    }
    r.estimativa.existe       = true;
    r.estimativa.instanteEmMs = r.mesFatura.instanteEmMs;
  }

  a.resumo          = r;
  a.anelAteAoQuarto = (agregacaoEnergiaQuartoLimpo > 0) ? agregacaoEnergiaQuartoLimpo : 0;
}

// ---------------------------------------------------------------------------
//  Condições
// ---------------------------------------------------------------------------

//  A configuração publica-se uma vez por arranque: lê-se uma vez, e guarda-se
//  só o que interessa.
static void agregacaoEnergiaLerConfiguracao() {
  if (agregacaoEnergiaConfiguracaoLida) return;
  EstadoConfiguracao c = {};
  configuracaoLer(c);
  if (!c.estaPublicada) return;

  agregacaoEnergiaDiaDeFaturacao    = c.diaDeFaturacao;
  agregacaoEnergiaOpcao             = c.opcaoTarifaria;
  agregacaoEnergiaEstimacao         = c.estimacaoDeLacunas;
  agregacaoEnergiaFatorDeImportacao = c.limiteDoFatorDeImportacao;
  agregacaoEnergiaFatorDeExportacao = c.limiteDoFatorDeExportacao;
  agregacaoEnergiaConfiguracaoLida  = true;
}

//  Do que se está à espera, pela ordem em que se verifica.
static EsperaDaAgregacao agregacaoEnergiaAEsperaDe(const EstadoMundo& mundo, int64_t agora) {
  if (!agregacaoEnergiaConfiguracaoLida) return AGREGACAO_ESPERA_CONFIGURACAO;
  if (!mundo.estaApurado) return AGREGACAO_ESPERA_MUNDO;

  MontagemDaFlash montagem = MONTAGEM_POR_FAZER;
  {
    EstadoArmazenamento armazenamento = {};
    armazenamentoLer(armazenamento);
    montagem = armazenamento.montagem;
  }
  if (montagem == MONTAGEM_POR_FAZER) return AGREGACAO_ESPERA_ARMAZENAMENTO;

  EstadoTempo tempo = {};
  relogioLer(tempo);
  if (!tempo.existeHora || agora == 0) return AGREGACAO_ESPERA_HORA;

  EstadoErse erse = {};
  erseLer(erse);
  if (erse.situacao != ERSE_PRONTA) return AGREGACAO_ESPERA_ERSE;

  int64_t valor = 0, instante = 0, utc = 0;
  if (!agregacaoEnergiaLeituraFresca(AGREGACAO_ENERGIA_IMPORTADA, agora, valor, instante, utc)) {
    return AGREGACAO_ESPERA_LEITURAS;
  }
  if (mundo.temExportacao &&
      !agregacaoEnergiaLeituraFresca(AGREGACAO_ENERGIA_EXPORTADA, agora, valor, instante, utc)) {
    return AGREGACAO_ESPERA_LEITURAS;
  }
  return AGREGACAO_SEM_ESPERA;
}

//  Tudo a zero, com o que vem do mundo e da configuração, e os âmbitos de
//  agora.
static void agregacaoEnergiaPreparar(const EstadoMundo& mundo, int64_t agora) {
  agregacaoEnergiaEmCurso               = EstadoAgregacaoEnergia();
  agregacaoEnergiaEmCurso.fase          = AGREGACAO_A_RECONSTRUIR;
  agregacaoEnergiaEmCurso.espera        = AGREGACAO_SEM_ESPERA;
  agregacaoEnergiaEmCurso.opcao         = agregacaoEnergiaOpcao;
  agregacaoEnergiaEmCurso.ciclo         = mundo.ciclo;
  agregacaoEnergiaEmCurso.temExportacao = mundo.temExportacao;
  agregacaoEnergiaEmCurso.anelExiste    = (agregacaoEnergiaAnel != nullptr);

  agregacaoEnergiaComExportacao      = mundo.temExportacao;
  agregacaoEnergiaPotenciaContratada = (int64_t)mundo.potenciaContratadaEmVa;
  agregacaoEnergiaCicloDoContador    = agregacaoEnergiaIndiceDoCiclo(mundo.ciclo);

  agregacaoEnergiaUltimoPoste     = AgregacaoEnergiaPoste();
  agregacaoEnergiaMedidoQuarto    = -1;
  agregacaoEnergiaMedidoImportado = 0;
  agregacaoEnergiaMedidoExportado = 0;
  agregacaoEnergiaMedidoSegundos  = 0;
  agregacaoEnergiaPerfilCalculado = false;
  agregacaoEnergiaQuartoLimpo     = -1;
  agregacaoEnergiaQuartoClassificado = -1;
  agregacaoEnergiaMediaPorRefazer = true;

  for (uint8_t t = 0; t < 2; t++) {
    agregacaoEnergiaLimites[t]        = AgregacaoEnergiaLimite();
    agregacaoEnergiaUltimaLeitura[t]  = AgregacaoEnergiaLeitura();
    agregacaoEnergiaEpoca[t]          = 0;
    agregacaoEnergiaUltimoInstante[t] = 0;
  }
  agregacaoEnergiaUltimaFaltaUtc = 0;

  agregacaoEnergiaVirarAmbitos(agora);
}

// ---------------------------------------------------------------------------
//  A reconstrução
// ---------------------------------------------------------------------------
//  Lê os registos de energia por ordem e entrega-os como postes ou como
//  registos em falta; no fim, a leitura viva é o último poste. O método e a
//  janela estão no reconstrucao.md.

static uint8_t agregacaoEnergiaBloco[AGREGACAO_ENERGIA_REGISTOS_POR_BLOCO *
                                     AGREGACAO_ENERGIA_TAMANHO_DO_REGISTO];

//  A leitura viva, tirada no início da reconstrução.
static int64_t agregacaoEnergiaVivaUtc            = 0;
static int64_t agregacaoEnergiaVivaImportada      = 0;
static int64_t agregacaoEnergiaVivaExportada      = 0;
static int64_t agregacaoEnergiaVivaInstanteMais   = 0;
static int64_t agregacaoEnergiaVivaInstanteMenos  = 0;
static int64_t agregacaoEnergiaVivaUtcMenos       = 0;

//  Um registo é válido com o A+ e, com exportação, também o A−.
static bool agregacaoEnergiaRegistoValido(const uint8_t* registo, int64_t& importada,
                                          int64_t& exportada) {
  const uint32_t mais  = agregacaoEnergiaLer32(registo);
  const uint32_t menos = agregacaoEnergiaLer32(registo + 4);
  if (mais == AGREGACAO_ENERGIA_AUSENTE_32) return false;
  if (agregacaoEnergiaComExportacao && menos == AGREGACAO_ENERGIA_AUSENTE_32) return false;
  importada = (int64_t)mais;
  exportada = agregacaoEnergiaComExportacao ? (int64_t)menos : 0;
  return true;
}

//  O último registo válido até ao início da janela, procurado para trás até ao
//  início do mês UTC anterior ao dela. Zero se não houver.
static int64_t agregacaoEnergiaProcurarPrimeiroPoste(int64_t janelaUtc) {
  const int64_t limite = agregacaoEnergiaInicioDoMesUtcAnterior(janelaUtc);
  int64_t       fim    = janelaUtc - janelaUtc % AGREGACAO_ENERGIA_INTERVALO_S;

  while (fim >= limite) {
    int64_t desde = fim - (int64_t)(AGREGACAO_ENERGIA_REGISTOS_POR_BLOCO - 1) * AGREGACAO_ENERGIA_INTERVALO_S;
    if (desde < limite) desde = limite;
    const uint16_t quantos = (uint16_t)((fim - desde) / AGREGACAO_ENERGIA_INTERVALO_S + 1);

    uint16_t lidos = 0;
    if (!armazenamentoLerRegistos(FAMILIA_ENERGIA, desde, quantos, agregacaoEnergiaBloco,
                                  sizeof(agregacaoEnergiaBloco), lidos)) {
      agregacaoEnergiaEmCurso.reconstrucao.leituraFalhou = true;
      return 0;
    }
    for (int32_t i = (int32_t)lidos - 1; i >= 0; i--) {
      int64_t importada = 0, exportada = 0;
      if (agregacaoEnergiaRegistoValido(agregacaoEnergiaBloco + i * AGREGACAO_ENERGIA_TAMANHO_DO_REGISTO,
                                        importada, exportada)) {
        return desde + (int64_t)i * AGREGACAO_ENERGIA_INTERVALO_S;
      }
    }
    fim = desde - AGREGACAO_ENERGIA_INTERVALO_S;
    vTaskDelay(1);
  }
  return 0;
}

static void agregacaoEnergiaReconstruir(int64_t agora) {
  EstadoAgregacaoEnergia& a = agregacaoEnergiaEmCurso;
  ReconstrucaoDaEnergia&  r = a.reconstrucao;
  r.iniciadaEmMs = agoraEmMs();

  // --- a leitura viva ---
  int64_t utcMenos = 0;
  agregacaoEnergiaLeituraFresca(AGREGACAO_ENERGIA_IMPORTADA, agora, agregacaoEnergiaVivaImportada,
                                agregacaoEnergiaVivaInstanteMais, agregacaoEnergiaVivaUtc);
  if (agregacaoEnergiaComExportacao) {
    agregacaoEnergiaLeituraFresca(AGREGACAO_ENERGIA_EXPORTADA, agora, agregacaoEnergiaVivaExportada,
                                  agregacaoEnergiaVivaInstanteMenos, utcMenos);
  }
  agregacaoEnergiaVivaUtcMenos = utcMenos;

  // --- a janela e o primeiro poste ---
  const int64_t inicioDoAnel = agregacaoEnergiaMeiaNoite(
      agregacaoEnergiaDataMenosDias(a.dataDeHoje, AGREGACAO_ENERGIA_DIAS_DA_MEDIA), agora);
  const int64_t inicioDaFatura = a.daFatura.inicioUtc;
  r.inicioDaJanelaUtc = (inicioDoAnel != 0 && inicioDoAnel < inicioDaFatura) ? inicioDoAnel
                                                                             : inicioDaFatura;

  EstadoArmazenamento armazenamento = {};
  armazenamentoLer(armazenamento);
  r.semFlash = (armazenamento.montagem == MONTAGEM_FALHOU);

  if (!r.semFlash && r.inicioDaJanelaUtc > 0) {
    r.primeiroPosteUtc = agregacaoEnergiaProcurarPrimeiroPoste(r.inicioDaJanelaUtc);

    //  Com primeiro poste, começa-se sete dias legais antes dele, para haver
    //  perfil; sem ele, não há nada antes da janela, e começa-se nela.
    int64_t desde = r.inicioDaJanelaUtc;
    if (r.primeiroPosteUtc > 0) {
      const int64_t antes = agregacaoEnergiaMeiaNoite(
          agregacaoEnergiaDataMenosDias(agregacaoEnergiaDataLegal(r.primeiroPosteUtc),
                                        AGREGACAO_ENERGIA_DIAS_DO_PERFIL),
          r.primeiroPosteUtc);
      if (antes > 0) desde = antes;
    }
    desde -= desde % AGREGACAO_ENERGIA_INTERVALO_S;
    r.desdeUtc   = desde;
    r.lidoAteUtc = desde;

    registarLog(LOG_NOTA, LOG_RECONSTRUCAO_INICIADA,
                agregacaoEnergiaParaInt32((agora - desde + AGREGACAO_ENERGIA_DIA_S - 1) /
                                          AGREGACAO_ENERGIA_DIA_S));
    agregacaoEnergiaEstado.publicar(a);

    // --- os registos, por ordem ---
    int64_t utc = desde;
    for (;;) {
      uint16_t lidos = 0;
      if (!armazenamentoLerRegistos(FAMILIA_ENERGIA, utc, AGREGACAO_ENERGIA_REGISTOS_POR_BLOCO,
                                    agregacaoEnergiaBloco, sizeof(agregacaoEnergiaBloco), lidos)) {
        r.leituraFalhou = true;
        break;
      }
      if (lidos == 0) break;

      for (uint16_t i = 0; i < lidos; i++) {
        const int64_t instante = utc + (int64_t)i * AGREGACAO_ENERGIA_INTERVALO_S;
        int64_t       importada = 0, exportada = 0;
        if (agregacaoEnergiaRegistoValido(agregacaoEnergiaBloco + i * AGREGACAO_ENERGIA_TAMANHO_DO_REGISTO,
                                          importada, exportada)) {
          agregacaoEnergiaReceberPoste(instante, importada, exportada, 0, 0, 0);
        } else {
          agregacaoEnergiaRegistoEmFalta(instante);
        }
      }
      r.registosLidos += lidos;
      utc += (int64_t)lidos * AGREGACAO_ENERGIA_INTERVALO_S;
      r.lidoAteUtc = utc - AGREGACAO_ENERGIA_INTERVALO_S;

      agregacaoEnergiaEstado.publicar(a);
      vTaskDelay(1);
      if (lidos < AGREGACAO_ENERGIA_REGISTOS_POR_BLOCO) break;
    }
  } else {
    registarLog(LOG_NOTA, LOG_RECONSTRUCAO_INICIADA, 0);
  }

  // --- a leitura viva, o último poste ---
  //  Esperou-se por ela antes de começar; se entretanto deixou de ser fresca,
  //  a última lacuna fica aberta e o regime fecha-a com a primeira leitura.
  if (agregacaoEnergiaVivaUtc > 0 &&
      (!agregacaoEnergiaComExportacao || agregacaoEnergiaVivaUtcMenos > 0)) {
    agregacaoEnergiaReceberPoste(agregacaoEnergiaVivaUtc, agregacaoEnergiaVivaImportada,
                                 agregacaoEnergiaVivaExportada, 0, 0,
                                 agregacaoEnergiaVivaInstanteMais);
  } else {
    agregacaoEnergiaVivaUtc = 0;
  }

  agregacaoEnergiaLimparAte(agora / AGREGACAO_ENERGIA_QUARTO_S);
  r.concluidaEmMs = agoraEmMs();
  registarLog(LOG_NOTA, LOG_RECONSTRUCAO_CONCLUIDA, agregacaoEnergiaParaInt32((int64_t)r.registosLidos));

  //  Ainda não houve regime, portanto os contadores do motor são só os da
  //  reconstrução.
  registarLog(LOG_NOTA, LOG_RECONSTRUCAO_SEM_DADOS,
              agregacaoEnergiaParaInt32((int64_t)a.motor.registosSemPoste));
  registarLog(LOG_NOTA, LOG_RECONSTRUCAO_COM_LACUNAS,
              agregacaoEnergiaParaInt32((int64_t)a.motor.registosEmFalta));
}

//  O regime começa na leitura viva: é a primeira leitura de cada totalizador,
//  e os limites começam a seguir a ela.
static void agregacaoEnergiaEntrarEmRegime() {
  agregacaoEnergiaEmCurso.fase = AGREGACAO_EM_REGIME;

  //  Sem leitura viva, os limites começam no relógio, e a primeira leitura que
  //  chegar faz o resto.
  if (agregacaoEnergiaVivaUtc <= 0) {
    int64_t depoisDe = relogioAgora();
    if (agregacaoEnergiaUltimoPoste.existe && agregacaoEnergiaUltimoPoste.utc > depoisDe) {
      depoisDe = agregacaoEnergiaUltimoPoste.utc;
    }
    if (depoisDe > 0) agregacaoEnergiaIniciarLimites(depoisDe);
    return;
  }

  AgregacaoEnergiaLeitura mais = {};
  mais.existe       = true;
  mais.utc          = agregacaoEnergiaVivaUtc;
  mais.valor        = agregacaoEnergiaVivaImportada;
  mais.instanteEmMs = agregacaoEnergiaVivaInstanteMais;
  agregacaoEnergiaUltimaLeitura[AGREGACAO_ENERGIA_IMPORTADA]  = mais;
  agregacaoEnergiaUltimoInstante[AGREGACAO_ENERGIA_IMPORTADA] = agregacaoEnergiaVivaInstanteMais;

  if (agregacaoEnergiaComExportacao) {
    AgregacaoEnergiaLeitura menos = {};
    menos.existe       = true;
    menos.utc          = agregacaoEnergiaVivaUtcMenos;
    menos.valor        = agregacaoEnergiaVivaExportada;
    menos.instanteEmMs = agregacaoEnergiaVivaInstanteMenos;
    agregacaoEnergiaUltimaLeitura[AGREGACAO_ENERGIA_EXPORTADA]  = menos;
    agregacaoEnergiaUltimoInstante[AGREGACAO_ENERGIA_EXPORTADA] = agregacaoEnergiaVivaInstanteMenos;
  }

  int64_t depoisDe = agregacaoEnergiaVivaUtc;
  if (agregacaoEnergiaUltimoPoste.existe && agregacaoEnergiaUltimoPoste.utc > depoisDe) {
    depoisDe = agregacaoEnergiaUltimoPoste.utc;
  }
  agregacaoEnergiaIniciarLimites(depoisDe);
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void agregacaoEnergiaTarefa(void* /*parametro*/) {
  for (;;) {
    agregacaoEnergiaLerConfiguracao();

    EstadoMundo mundo = {};   // estaApurado falso até haver retrato
    mundoLer(mundo);

    //  O mundo despublicado em regime é sempre parar: vem aí um reinício.
    if (agregacaoEnergiaEmCurso.fase == AGREGACAO_EM_REGIME && !mundo.estaApurado) {
      agregacaoEnergiaEmCurso.fase = AGREGACAO_PARADA;
      agregacaoEnergiaEstado.publicar(agregacaoEnergiaEmCurso);
    }
    if (agregacaoEnergiaEmCurso.fase == AGREGACAO_PARADA) {
      vTaskDelay(pdMS_TO_TICKS(AGREGACAO_ENERGIA_CADENCIA_A_ESPERA_EM_MS));
      continue;
    }

    if (agregacaoEnergiaEmCurso.fase != AGREGACAO_EM_REGIME) {
      const int64_t           agora  = relogioAgora();
      const EsperaDaAgregacao espera = agregacaoEnergiaAEsperaDe(mundo, agora);
      if (espera != AGREGACAO_SEM_ESPERA) {
        agregacaoEnergiaEmCurso.fase   = AGREGACAO_A_ESPERA;
        agregacaoEnergiaEmCurso.espera = espera;
        agregacaoEnergiaEstado.publicar(agregacaoEnergiaEmCurso);
        vTaskDelay(pdMS_TO_TICKS(AGREGACAO_ENERGIA_CADENCIA_A_ESPERA_EM_MS));
        continue;
      }
      agregacaoEnergiaPreparar(mundo, agora);
      agregacaoEnergiaEstado.publicar(agregacaoEnergiaEmCurso);
      agregacaoEnergiaReconstruir(agora);
      agregacaoEnergiaEntrarEmRegime();
    }

    const int64_t agora = relogioAgora();
    if (agora != 0) {
      agregacaoEnergiaVirarAmbitos(agora);
      agregacaoEnergiaLimparAte(agora / AGREGACAO_ENERGIA_QUARTO_S);
      agregacaoEnergiaRecolherLeituras(agora);
      agregacaoEnergiaDecidirLimites(agora);
      agregacaoEnergiaFecharLacunaPelaLeitura();
      if (agregacaoEnergiaMediaPorRefazer) agregacaoEnergiaRefazerMedia(agora);
      agregacaoEnergiaAtualizarProvisorio();
      agregacaoEnergiaAtualizarResumo(agora);
    }

    agregacaoEnergiaEstado.publicar(agregacaoEnergiaEmCurso);
    vTaskDelay(pdMS_TO_TICKS(AGREGACAO_ENERGIA_CADENCIA_EM_MS));
  }
}

// ---------------------------------------------------------------------------
//  As grandezas — o que vai para a API e para o ecrã
// ---------------------------------------------------------------------------
//  As 45 energias pela ordem âmbito × conta × parte — o índice na tabela diz
//  as três —, os quatro indicadores, e o quarto. Os valores saem do resumo e
//  do estado.
//
//  EXISTEM POR OPÇÃO: no simples só o total; no bi o total, o vazio e o fora
//  de vazio; no tri as cinco partes. O excedente e o cancelado só existem com
//  exportação. As que não existem não se escrevem.

static constexpr DescritorDeCampo AGREGACAO_ENERGIA_CAMPOS[] = {
    {"hoje consumo",                           "Consumo de hoje",                                                MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"hoje consumo V",                         "Consumo de hoje — vazio",                                        MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"hoje consumo FV",                        "Consumo de hoje — fora de vazio",                                MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"hoje consumo C",                         "Consumo de hoje — cheia",                                        MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"hoje consumo P",                         "Consumo de hoje — ponta",                                        MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"hoje excedente",                         "Excedente de hoje",                                              MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"hoje excedente V",                       "Excedente de hoje — vazio",                                      MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"hoje excedente FV",                      "Excedente de hoje — fora de vazio",                              MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"hoje excedente C",                       "Excedente de hoje — cheia",                                      MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"hoje excedente P",                       "Excedente de hoje — ponta",                                      MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"hoje cancelado",                         "Cancelado pelo saldo hoje",                                      MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"hoje cancelado V",                       "Cancelado pelo saldo hoje — vazio",                              MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"hoje cancelado FV",                      "Cancelado pelo saldo hoje — fora de vazio",                      MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"hoje cancelado C",                       "Cancelado pelo saldo hoje — cheia",                              MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"hoje cancelado P",                       "Cancelado pelo saldo hoje — ponta",                              MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},

    {"mes fatura consumo",                     "Consumo do mês (fatura)",                                        MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura consumo V",                   "Consumo do mês (fatura) — vazio",                                MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura consumo FV",                  "Consumo do mês (fatura) — fora de vazio",                        MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura consumo C",                   "Consumo do mês (fatura) — cheia",                                MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura consumo P",                   "Consumo do mês (fatura) — ponta",                                MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura excedente",                   "Excedente do mês (fatura)",                                      MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura excedente V",                 "Excedente do mês (fatura) — vazio",                              MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura excedente FV",                "Excedente do mês (fatura) — fora de vazio",                      MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura excedente C",                 "Excedente do mês (fatura) — cheia",                              MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura excedente P",                 "Excedente do mês (fatura) — ponta",                              MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura cancelado",                   "Cancelado pelo saldo no mês (fatura)",                           MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura cancelado V",                 "Cancelado pelo saldo no mês (fatura) — vazio",                   MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura cancelado FV",                "Cancelado pelo saldo no mês (fatura) — fora de vazio",           MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura cancelado C",                 "Cancelado pelo saldo no mês (fatura) — cheia",                   MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura cancelado P",                 "Cancelado pelo saldo no mês (fatura) — ponta",                   MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},

    {"mes fatura estimativa consumo",          "Consumo estimado para o mês (fatura)",                           MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura estimativa consumo V",        "Consumo estimado para o mês (fatura) — vazio",                   MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura estimativa consumo FV",       "Consumo estimado para o mês (fatura) — fora de vazio",           MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura estimativa consumo C",        "Consumo estimado para o mês (fatura) — cheia",                   MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura estimativa consumo P",        "Consumo estimado para o mês (fatura) — ponta",                   MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura estimativa excedente",        "Excedente estimado para o mês (fatura)",                         MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura estimativa excedente V",      "Excedente estimado para o mês (fatura) — vazio",                 MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura estimativa excedente FV",     "Excedente estimado para o mês (fatura) — fora de vazio",         MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura estimativa excedente C",      "Excedente estimado para o mês (fatura) — cheia",                 MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura estimativa excedente P",      "Excedente estimado para o mês (fatura) — ponta",                 MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura estimativa cancelado",        "Cancelado pelo saldo, estimado para o mês (fatura)",             MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura estimativa cancelado V",      "Cancelado pelo saldo, estimado para o mês (fatura) — vazio",     MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura estimativa cancelado FV",     "Cancelado pelo saldo, estimado para o mês (fatura) — fora de vazio", MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura estimativa cancelado C",      "Cancelado pelo saldo, estimado para o mês (fatura) — cheia",     MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"mes fatura estimativa cancelado P",      "Cancelado pelo saldo, estimado para o mês (fatura) — ponta",     MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},

    {"hoje energia conhecida",                 "Energia conhecida hoje",                                         MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 1, "%"},
    {"hoje periodo certo",                     "Período certo hoje",                                             MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 1, "%"},
    {"mes fatura energia conhecida",           "Energia conhecida no mês (fatura)",                              MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 1, "%"},
    {"mes fatura periodo certo",               "Período certo no mês (fatura)",                                  MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 1, "%"},

    {"hoje saldo do quarto",                   "Saldo do quarto de hora",                                        MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, "kWh"},
    {"hoje quarto em curso",                   "Quarto de hora em curso",                                        MOSTRAR_NA_API_E_NO_ECRA, FORMA_TEXTO,  0, ""}};

static const uint8_t AGREGACAO_ENERGIA_NUMERO_DE_AMBITOS  = 3;
static const uint8_t AGREGACAO_ENERGIA_NUMERO_DE_ENERGIAS =
    AGREGACAO_ENERGIA_NUMERO_DE_AMBITOS * NUMERO_DE_CONTAS_DO_RESUMO * NUMERO_DE_PARTES_DO_RESUMO;
static const uint8_t AGREGACAO_ENERGIA_CAMPO_HOJE_CONHECIDA   = AGREGACAO_ENERGIA_NUMERO_DE_ENERGIAS;
static const uint8_t AGREGACAO_ENERGIA_CAMPO_HOJE_CERTO       = AGREGACAO_ENERGIA_NUMERO_DE_ENERGIAS + 1;
static const uint8_t AGREGACAO_ENERGIA_CAMPO_FATURA_CONHECIDA = AGREGACAO_ENERGIA_NUMERO_DE_ENERGIAS + 2;
static const uint8_t AGREGACAO_ENERGIA_CAMPO_FATURA_CERTO     = AGREGACAO_ENERGIA_NUMERO_DE_ENERGIAS + 3;
static const uint8_t AGREGACAO_ENERGIA_CAMPO_SALDO            = AGREGACAO_ENERGIA_NUMERO_DE_ENERGIAS + 4;
static const uint8_t AGREGACAO_ENERGIA_CAMPO_QUARTO           = AGREGACAO_ENERGIA_NUMERO_DE_ENERGIAS + 5;

static_assert(sizeof(AGREGACAO_ENERGIA_CAMPOS) / sizeof(AGREGACAO_ENERGIA_CAMPOS[0]) ==
                  AGREGACAO_ENERGIA_NUMERO_DE_ENERGIAS + 6,
              "a tabela das grandezas da agregacao_energia tem de ter as energias e mais seis");
static_assert(nomesCabem(AGREGACAO_ENERGIA_CAMPOS),
              "uma chave da agregacao_energia passa do LARGURA_DO_NOME (vocabulario.h)");

static bool agregacaoEnergiaParteExiste(uint8_t conta, uint8_t parte, const EstadoAgregacaoEnergia& a) {
  if (conta != RESUMO_CONSUMO && !a.temExportacao) return false;
  switch (a.opcao) {
    case OPCAO_TRI_HORARIA: return true;
    case OPCAO_BI_HORARIA:  return parte <= PARTE_FORA_DE_VAZIO;
    default:                return parte == PARTE_TOTAL;
  }
}

//  Os limites de um quarto em hora legal: "21:45-22:00". Vazio sem região.
static void agregacaoEnergiaTextoDoQuarto(int64_t inicioUtc, char* destino, size_t tamanho) {
  destino[0] = '\0';
  HoraLegal inicio = {}, fim = {};
  if (!relogioParaHoraLegal(inicioUtc, inicio)) return;
  if (!relogioParaHoraLegal(inicioUtc + AGREGACAO_ENERGIA_QUARTO_S, fim)) return;
  snprintf(destino, tamanho, "%02u:%02u-%02u:%02u", (unsigned)inicio.hora,
           (unsigned)inicio.minuto, (unsigned)fim.hora, (unsigned)fim.minuto);
}

static void agregacaoEnergiaMostrarGrandezas(Escritor& e, const EstadoAgregacaoEnergia& a) {
  const bool emRegime = (a.fase == AGREGACAO_EM_REGIME);
  const ResumoDeUmAmbito* const ambitos[AGREGACAO_ENERGIA_NUMERO_DE_AMBITOS] = {
      &a.resumo.hoje, &a.resumo.mesFatura, &a.resumo.estimativa};

  for (uint8_t i = 0; i < AGREGACAO_ENERGIA_NUMERO_DE_ENERGIAS; i++) {
    const uint8_t porAmbito = NUMERO_DE_CONTAS_DO_RESUMO * NUMERO_DE_PARTES_DO_RESUMO;
    const uint8_t ambito    = i / porAmbito;
    const uint8_t conta     = (i % porAmbito) / NUMERO_DE_PARTES_DO_RESUMO;
    const uint8_t parte     = i % NUMERO_DE_PARTES_DO_RESUMO;
    if (!agregacaoEnergiaParteExiste(conta, parte, a)) continue;

    const ResumoDeUmAmbito& r      = *ambitos[ambito];
    const bool              existe = emRegime && r.existe;
    mostrarCampo(e, AGREGACAO_ENERGIA_CAMPOS[i], existe, existe ? r.wh[conta][parte] : 0, nullptr,
                 r.instanteEmMs);
  }

  const ResumoDeUmAmbito& h = a.resumo.hoje;
  const ResumoDeUmAmbito& f = a.resumo.mesFatura;
  mostrarCampo(e, AGREGACAO_ENERGIA_CAMPOS[AGREGACAO_ENERGIA_CAMPO_HOJE_CONHECIDA],
               emRegime && h.temEnergiaConhecida, h.energiaConhecida, nullptr, h.instanteEmMs);
  mostrarCampo(e, AGREGACAO_ENERGIA_CAMPOS[AGREGACAO_ENERGIA_CAMPO_HOJE_CERTO],
               emRegime && h.temPeriodoCerto, h.periodoCerto, nullptr, h.instanteEmMs);
  mostrarCampo(e, AGREGACAO_ENERGIA_CAMPOS[AGREGACAO_ENERGIA_CAMPO_FATURA_CONHECIDA],
               emRegime && f.temEnergiaConhecida, f.energiaConhecida, nullptr, f.instanteEmMs);
  mostrarCampo(e, AGREGACAO_ENERGIA_CAMPOS[AGREGACAO_ENERGIA_CAMPO_FATURA_CERTO],
               emRegime && f.temPeriodoCerto, f.periodoCerto, nullptr, f.instanteEmMs);

  const QuartoEmCurso& q = a.quarto;
  mostrarCampo(e, AGREGACAO_ENERGIA_CAMPOS[AGREGACAO_ENERGIA_CAMPO_SALDO], emRegime && q.temProvisorio,
               q.importado - q.exportado, nullptr, q.instanteEmMs);

  //  O quarto é texto, e não tem idade: é o de agora.
  char quarto[16] = "";
  if (emRegime && q.inicioUtc != 0) agregacaoEnergiaTextoDoQuarto(q.inicioUtc, quarto, sizeof(quarto));
  mostrarCampo(e, AGREGACAO_ENERGIA_CAMPOS[AGREGACAO_ENERGIA_CAMPO_QUARTO], quarto[0] != '\0',
               q.inicioUtc, quarto, 0);
}

// ---------------------------------------------------------------------------
//  Diagnóstico — o que esta tarefa mostra de si
// ---------------------------------------------------------------------------

static const char* agregacaoEnergiaNomeDaFase(FaseDaAgregacao f) {
  switch (f) {
    case AGREGACAO_A_ESPERA:      return "a espera";
    case AGREGACAO_A_RECONSTRUIR: return "a reconstruir";
    case AGREGACAO_EM_REGIME:     return "em regime";
    case AGREGACAO_PARADA:        return "parada (mundo despublicado)";
    default:                      return "por arrancar";
  }
}

static const char* agregacaoEnergiaNomeDaEspera(EsperaDaAgregacao e) {
  switch (e) {
    case AGREGACAO_ESPERA_CONFIGURACAO:  return "configuracao";
    case AGREGACAO_ESPERA_MUNDO:         return "mundo";
    case AGREGACAO_ESPERA_ARMAZENAMENTO: return "armazenamento";
    case AGREGACAO_ESPERA_HORA:          return "hora";
    case AGREGACAO_ESPERA_ERSE:          return "erse";
    case AGREGACAO_ESPERA_LEITURAS:      return "leituras dos totalizadores";
    default:                             return "nada";
  }
}

static void agregacaoEnergiaEscreverEnergia(Escritor& e, const char* nome, int64_t wh) {
  char texto[32];
  formatarValorEscalado(wh, 3, "kWh", texto, sizeof(texto));
  escreverTexto(e, nome, texto);
}

static void agregacaoEnergiaEscreverHora(Escritor& e, const char* nome, int64_t utc) {
  char texto[TAMANHO_DO_TEXTO_DA_GRANDEZA];
  if (utc != 0 && relogioFormatarIsoLegal(utc, texto, sizeof(texto))) {
    escreverTexto(e, nome, texto);
  } else {
    escreverAusente(e, nome);
  }
}

static void agregacaoEnergiaEscreverHa(Escritor& e, const char* nome, int64_t instanteEmMs) {
  if (instanteEmMs == 0) {
    escreverAusente(e, nome);
    return;
  }
  char texto[LARGURA_DA_DURACAO];
  formatarDuracao(agoraEmMs() - instanteEmMs, texto, sizeof(texto));
  escreverTexto(e, nome, texto);
}

//  O balde chega já com o provisório somado, quando o quarto em vigor é do
//  âmbito: o que se apresenta inclui sempre o passado e o atual.
static void agregacaoEnergiaEscreverBalde(Escritor& e, const char* nome, const BaldeDeConsumo& b,
                                          bool comProvisorio, bool comExportacao) {
  abrirObjeto(e, nome);
  agregacaoEnergiaEscreverHora(e, "desde", b.inicioUtc);
  escreverBooleano(e, "mais o quarto em vigor", comProvisorio);
  escreverInteiro(e, "segundos conhecidos", b.segundosConhecidos);
  agregacaoEnergiaEscreverEnergia(e, "com periodo ou dia incerto", b.energiaPeriodoIncerto);
  agregacaoEnergiaEscreverEnergia(e, "bruto", b.bruto);

  static const char* const CICLOS[]   = {"ciclo diario", "ciclo semanal"};
  static const char* const PERIODOS[] = {"vazio", "cheia", "ponta"};

  for (uint8_t c = 0; c < NUMERO_DE_CICLOS_HORARIOS; c++) {
    const ConsumoDeUmCiclo& k = b.porCiclo[c];
    abrirObjeto(e, CICLOS[c]);

    int64_t soma = b.consumoPorClassificar + b.canceladoPorClassificar;
    for (uint8_t p = 0; p < NUMERO_DE_PERIODOS_TRI; p++) {
      char rotulo[40];
      snprintf(rotulo, sizeof(rotulo), "consumo %s", PERIODOS[p]);
      agregacaoEnergiaEscreverEnergia(e, rotulo, k.consumo[p]);
      if (comExportacao) {
        snprintf(rotulo, sizeof(rotulo), "cancelado %s", PERIODOS[p]);
        agregacaoEnergiaEscreverEnergia(e, rotulo, k.cancelado[p]);
        snprintf(rotulo, sizeof(rotulo), "excedente %s", PERIODOS[p]);
        agregacaoEnergiaEscreverEnergia(e, rotulo, k.excedente[p]);
      }
      soma += k.consumo[p] + k.cancelado[p];
    }
    //  bruto = Σ consumo + Σ cancelado, por classificar incluído.
    escreverBooleano(e, "bruto confere", soma == b.bruto);
    fecharObjeto(e);
  }

  abrirObjeto(e, "por classificar");
  agregacaoEnergiaEscreverEnergia(e, "consumo", b.consumoPorClassificar);
  if (comExportacao) {
    agregacaoEnergiaEscreverEnergia(e, "cancelado", b.canceladoPorClassificar);
    agregacaoEnergiaEscreverEnergia(e, "excedente", b.excedentePorClassificar);
  }
  fecharObjeto(e);
  fecharObjeto(e);
}

//  Cada conta numa linha: o total e as partes.
static void agregacaoEnergiaEscreverConta(Escritor& e, const char* nome,
                                          const int64_t (&wh)[NUMERO_DE_PARTES_DO_RESUMO]) {
  char partes[NUMERO_DE_PARTES_DO_RESUMO][16];
  for (uint8_t p = 0; p < NUMERO_DE_PARTES_DO_RESUMO; p++) {
    formatarValorEscalado(wh[p], 3, "", partes[p], sizeof(partes[p]));
  }
  char linha[96];
  snprintf(linha, sizeof(linha), "%s  V %s  FV %s  C %s  P %s kWh", partes[PARTE_TOTAL],
           partes[PARTE_VAZIO], partes[PARTE_FORA_DE_VAZIO], partes[PARTE_CHEIA],
           partes[PARTE_PONTA]);
  escreverTexto(e, nome, linha);
}

static void agregacaoEnergiaEscreverContas(Escritor& e, const ResumoDeUmAmbito& r, bool comExportacao) {
  if (!r.existe) {
    escreverAusente(e, "consumo");
    if (comExportacao) {
      escreverAusente(e, "excedente");
      escreverAusente(e, "cancelado");
    }
    return;
  }
  agregacaoEnergiaEscreverConta(e, "consumo", r.wh[RESUMO_CONSUMO]);
  if (comExportacao) {
    agregacaoEnergiaEscreverConta(e, "excedente", r.wh[RESUMO_EXCEDENTE]);
    agregacaoEnergiaEscreverConta(e, "cancelado", r.wh[RESUMO_CANCELADO]);
  }
}

static void agregacaoEnergiaEscreverReconstrucao(Escritor& e, const ReconstrucaoDaEnergia& r) {
  abrirObjeto(e, "reconstrucao");
  if (r.iniciadaEmMs == 0) {
    escreverAusente(e, "iniciada ha");
    fecharObjeto(e);
    return;
  }
  agregacaoEnergiaEscreverHa(e, "iniciada ha", r.iniciadaEmMs);
  if (r.concluidaEmMs != 0) {
    char texto[LARGURA_DA_DURACAO];
    formatarDuracao(r.concluidaEmMs - r.iniciadaEmMs, texto, sizeof(texto));
    escreverTexto(e, "demorou", texto);
  } else {
    escreverAusente(e, "demorou");
  }
  escreverBooleano(e, "sem flash", r.semFlash);
  escreverBooleano(e, "leitura falhou", r.leituraFalhou);
  agregacaoEnergiaEscreverHora(e, "inicio da janela", r.inicioDaJanelaUtc);
  agregacaoEnergiaEscreverHora(e, "poste antes da janela", r.primeiroPosteUtc);
  agregacaoEnergiaEscreverHora(e, "lido desde", r.desdeUtc);
  agregacaoEnergiaEscreverHora(e, "lido ate", r.lidoAteUtc);
  escreverInteiro(e, "registos lidos", (int64_t)r.registosLidos);
  fecharObjeto(e);
}

static void agregacaoEnergiaEscreverMotor(Escritor& e, const MotorDaEnergia& m) {
  abrirObjeto(e, "postes");
  agregacaoEnergiaEscreverHora(e, "ultimo poste", m.ultimoPosteUtc);
  escreverBooleano(e, "lacuna aberta", m.lacunaAberta);
  if (m.lacunaAberta) agregacaoEnergiaEscreverHora(e, "lacuna desde", m.lacunaDesdeUtc);
  escreverInteiro(e, "registos sem poste", (int64_t)m.registosSemPoste);
  escreverInteiro(e, "registos em falta", (int64_t)m.registosEmFalta);
  escreverInteiro(e, "quartos medidos", (int64_t)m.quartosMedidos);
  escreverInteiro(e, "interpolacoes", (int64_t)m.interpolacoes);
  escreverInteiro(e, "lacunas repartidas", (int64_t)m.lacunas);
  escreverInteiro(e, "lacunas por perfil", (int64_t)m.lacunasPorPerfil);
  escreverInteiro(e, "lacunas por potencia constante", (int64_t)m.lacunasPorPotenciaConstante);
  escreverInteiro(e, "cortes", (int64_t)m.cortes);
  fecharObjeto(e);
}

//  A função de mostrar desta tarefa: primeiro as grandezas, que são o que vai
//  para a API e para o ecrã, e depois o diagnóstico, que só sai na consola.
void agregacaoEnergiaMostrar(Escritor& e) {
  diagnosticoDaTarefa(e, agregacaoEnergiaHandle, PILHA_DA_AGREGACAO_ENERGIA);

  EstadoAgregacaoEnergia a = {};   // fase por arrancar até a tarefa publicar
  agregacaoEnergiaLer(a);

  agregacaoEnergiaMostrarGrandezas(e, a);

  escreverTexto(e, "fase", agregacaoEnergiaNomeDaFase(a.fase));
  if (a.fase == AGREGACAO_A_ESPERA) {
    escreverTexto(e, "a espera de", agregacaoEnergiaNomeDaEspera(a.espera));
    return;
  }
  if (a.fase == AGREGACAO_POR_ARRANCAR) return;

  escreverTexto(e, "estimacao de lacunas",
                agregacaoEnergiaEstimacao == LACUNAS_POTENCIA_CONSTANTE ? "potencia constante"
                                                                        : "perfil de consumo");
  escreverInteiro(e, "amostras ignoradas", (int64_t)a.amostrasIgnoradas);
  escreverInteiro(e, "descontinuidades", (int64_t)a.descontinuidades);
  escreverInteiro(e, "registos montados", (int64_t)a.registosMontados);

  agregacaoEnergiaEscreverReconstrucao(e, a.reconstrucao);
  agregacaoEnergiaEscreverMotor(e, a.motor);

  // --- o quarto em vigor ---
  abrirObjeto(e, "quarto em vigor");
  const QuartoEmCurso& q = a.quarto;
  if (q.temProvisorio) {
    agregacaoEnergiaEscreverHora(e, "inicio", q.inicioUtc);
    escreverBooleano(e, "classificado", q.classificado);
    if (q.classificado) {
      escreverTexto(e, "ciclo diario", erseNomeDoPeriodo(q.periodoNoCicloDiario));
      escreverTexto(e, "ciclo semanal", erseNomeDoPeriodo(q.periodoNoCicloSemanal));
    }
    escreverInteiro(e, "segundos medidos", q.segundos);
    agregacaoEnergiaEscreverEnergia(e, "importado", q.importado);
    if (a.temExportacao) agregacaoEnergiaEscreverEnergia(e, "exportado", q.exportado);
    agregacaoEnergiaEscreverEnergia(e, "saldo", q.importado - q.exportado);
  } else {
    escreverAusente(e, "saldo");
  }
  fecharObjeto(e);

  // --- os baldes, com o passado e o atual ---
  //  Uma cópia só, reaproveitada para os dois: é a pilha de quem pergunta.
  const int32_t dataDoQuarto = q.temProvisorio ? agregacaoEnergiaDataLegal(q.inicioUtc) : 0;
  const bool    noDia        = q.temProvisorio && dataDoQuarto == a.dataDeHoje;
  const bool    naFatura     = q.temProvisorio && dataDoQuarto != 0 &&
                               agregacaoEnergiaInicioDaFatura(dataDoQuarto) == a.inicioDaFatura;

  BaldeDeConsumo copia = a.doDia;
  if (noDia) {
    int64_t consumo = 0, excedente = 0, cancelado = 0;
    agregacaoEnergiaBalanco(q.importado, q.exportado, consumo, excedente, cancelado);
    agregacaoEnergiaSomarContas(copia, consumo, excedente, cancelado, q.classificado,
                                q.periodoNoCicloDiario, q.periodoNoCicloSemanal);
  }
  agregacaoEnergiaEscreverBalde(e, "hoje", copia, noDia, a.temExportacao);

  copia = a.daFatura;
  if (naFatura) {
    int64_t consumo = 0, excedente = 0, cancelado = 0;
    agregacaoEnergiaBalanco(q.importado, q.exportado, consumo, excedente, cancelado);
    agregacaoEnergiaSomarContas(copia, consumo, excedente, cancelado, q.classificado,
                                q.periodoNoCicloDiario, q.periodoNoCicloSemanal);
  }
  agregacaoEnergiaEscreverBalde(e, "mes fatura", copia, naFatura, a.temExportacao);

  // --- a média e a estimativa ---
  abrirObjeto(e, "media diaria");
  escreverInteiro(e, "segundos conhecidos em 7 dias", a.resumo.segundosConhecidosDaMedia);
  agregacaoEnergiaEscreverContas(e, a.resumo.media, a.temExportacao);
  if (a.resumo.segundosAteAoFimDaFatura > 0) {
    char texto[LARGURA_DA_DURACAO];
    formatarDuracao(a.resumo.segundosAteAoFimDaFatura * 1000LL, texto, sizeof(texto));
    escreverTexto(e, "falta ate ao fim da fatura", texto);
  } else {
    escreverAusente(e, "falta ate ao fim da fatura");
  }
  fecharObjeto(e);

  // --- o anel ---
  abrirObjeto(e, "anel de quartos");
  escreverBooleano(e, "existe", a.anelExiste);
  if (a.anelExiste) {
    escreverInteiro(e, "casas", (int64_t)NUMERO_DE_CASAS_DO_ANEL);
    escreverInteiro(e, "casas com energia", (int64_t)a.anelCasasComEnergia);
    agregacaoEnergiaEscreverHora(e, "ate ao quarto", a.anelAteAoQuarto * AGREGACAO_ENERGIA_QUARTO_S);
  }
  fecharObjeto(e);

  // --- o último registo de energia, em hexadecimal ---
  const RegistoParaGravar& r = a.ultimoRegisto;
  if (r.utc == 0) {
    escreverAusente(e, "ultimo registo");
  } else {
    char hora[TAMANHO_DO_TEXTO_DA_GRANDEZA];
    if (!relogioFormatarIsoUtc(r.utc, hora, sizeof(hora))) hora[0] = '\0';
    char linha[64];
    size_t ocupado = (size_t)snprintf(linha, sizeof(linha), "%s ", hora);
    for (uint8_t i = 0; i < r.tamanho && ocupado + 3 < sizeof(linha); i++) {
      ocupado += (size_t)snprintf(linha + ocupado, sizeof(linha) - ocupado, "%02X", r.bytes[i]);
    }
    escreverTexto(e, "ultimo registo", linha);
  }
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  Puros: só o valor, sem estados nem trancas. Sem acentos: sai pela série.

static void agregacaoEnergiaTraduzirSalto(const char* totalizador, int32_t valor, char* destino,
                                          size_t tamanho) {
  const int64_t magnitude = (valor < 0) ? -(int64_t)valor : (int64_t)valor;
  const bool    noLimite  = (valor == INT32_MAX || valor == INT32_MIN);
  snprintf(destino, tamanho, "%s %s %s%lld Wh", totalizador, (valor < 0) ? "desceu" : "subiu",
           noLimite ? "mais de " : "", (long long)magnitude);
}

static void agregacaoEnergiaTraduzirImportada(int32_t valor, char* destino, size_t tamanho) {
  agregacaoEnergiaTraduzirSalto("A+", valor, destino, tamanho);
}

static void agregacaoEnergiaTraduzirExportada(int32_t valor, char* destino, size_t tamanho) {
  agregacaoEnergiaTraduzirSalto("A-", valor, destino, tamanho);
}

static void agregacaoEnergiaTraduzirIniciada(int32_t valor, char* destino, size_t tamanho) {
  if (valor == 0) snprintf(destino, tamanho, "sem ficheiros a ler");
  else            snprintf(destino, tamanho, "%ld dias a ler", (long)valor);
}

static void agregacaoEnergiaTraduzirConcluida(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%ld registos lidos", (long)valor);
}

//  As posições são de 5 min, e o tempo que fazem diz-se ao lado delas.
static void agregacaoEnergiaTraduzirPosicoes(int32_t valor, const char* oQueSao, const char* seNenhuma,
                                             char* destino, size_t tamanho) {
  if (valor <= 0) {
    snprintf(destino, tamanho, "%s", seNenhuma);
    return;
  }
  char texto[LARGURA_DA_DURACAO];
  formatarDuracao((int64_t)valor * AGREGACAO_ENERGIA_INTERVALO_S * 1000LL, texto, sizeof(texto));
  snprintf(destino, tamanho, "%ld %s, %s", (long)valor, oQueSao, texto);
}

static void agregacaoEnergiaTraduzirSemDados(int32_t valor, char* destino, size_t tamanho) {
  agregacaoEnergiaTraduzirPosicoes(valor, "antes do primeiro poste", "dados desde o inicio",
                                   destino, tamanho);
}

static void agregacaoEnergiaTraduzirComLacunas(int32_t valor, char* destino, size_t tamanho) {
  agregacaoEnergiaTraduzirPosicoes(valor, "em falta", "sem lacunas", destino, tamanho);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void agregacaoEnergiaCriar() {
  agregacaoEnergiaEstado.iniciar();

  //  O anel vive em PSRAM; sem PSRAM, tenta a interna, que são 24,7 KB. Sem
  //  nenhuma, a tarefa trabalha sem anel: sem média, sem estimativa e com as
  //  lacunas sempre por potência constante.
  const size_t bytesDoAnel = sizeof(CasaDoAnel) * NUMERO_DE_CASAS_DO_ANEL;
  agregacaoEnergiaAnel =
      (CasaDoAnel*)heap_caps_calloc(1, bytesDoAnel, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (agregacaoEnergiaAnel == nullptr) {
    agregacaoEnergiaAnel = (CasaDoAnel*)heap_caps_calloc(1, bytesDoAnel, MALLOC_CAP_8BIT);
  }

  logsRegistarTradutor(LOG_TOTALIZADOR_DESCONTINUO,           agregacaoEnergiaTraduzirImportada);
  logsRegistarTradutor(LOG_TOTALIZADOR_EXPORTADO_DESCONTINUO, agregacaoEnergiaTraduzirExportada);
  logsRegistarTradutor(LOG_RECONSTRUCAO_INICIADA,             agregacaoEnergiaTraduzirIniciada);
  logsRegistarTradutor(LOG_RECONSTRUCAO_CONCLUIDA,            agregacaoEnergiaTraduzirConcluida);
  logsRegistarTradutor(LOG_RECONSTRUCAO_SEM_DADOS,            agregacaoEnergiaTraduzirSemDados);
  logsRegistarTradutor(LOG_RECONSTRUCAO_COM_LACUNAS,          agregacaoEnergiaTraduzirComLacunas);

  xTaskCreatePinnedToCore(agregacaoEnergiaTarefa, "agregacao_energia", PILHA_DA_AGREGACAO_ENERGIA,
                          nullptr, PRIORIDADE_DA_AGREGACAO_ENERGIA, &agregacaoEnergiaHandle,
                          NUCLEO_DA_AGREGACAO_ENERGIA);
}
