// ============================================================================
//  relogio.cpp — A hora do produto
//
//  PAPEL
//    Nasce no arranque e não morre. Tem UMA fonte de hora — o relógio do
//    contador, que o codec_mundo publica cru — e estabelecer a hora e
//    mantê-la são a mesma coisa, feita com a mesma leitura.
//
//  A LEITURA CHEGA CRUA, E É AQUI QUE SE PARTE E SE JULGA
//    O codec_mundo valida a trama e entrega os doze bytes. Aqui confere-se:
//      - as gamas do catálogo de comandos: um campo a 0xFF é "não
//        especificado", e recusa a leitura;
//      - o dia existe nesse mês, e o dia da semana do contador bate com a
//        data;
//      - o byte de estado: 0xFF recusa, e os bits 0 (inválido) e 1
//        (duvidoso) também.
//    Cada recusa diz-se no log, só na transição, e fica no motivoDaRecusa.
//    Uma leitura recusada não mexe na hora e não a confirma.
//
//  UTC DE PONTA A PONTA
//    O contador dá a hora LEGAL e o byte de estado. O UTC tira-se com o bit de
//    verão desse byte — é ele que desambigua a hora repetida de outubro — e
//    com o desvio da região:
//        continente e Madeira   UTC = legal − (verão ? 1 h : 0)
//        Açores                 UTC = legal + 1 h − (verão ? 1 h : 0)
//    Daí para a frente só há UTC. A hora legal que o produto mostra sai sempre
//    do UTC pela regra da UE, nunca do contador: na mudança de hora o contador
//    salta uma hora e vira o bit ao mesmo tempo, e o UTC segue sem salto.
//
//  A GUARDA DA MUDANÇA DE HORA
//    Se o contador virar a hora e o bit em instantes diferentes — ou a Base o
//    ler a meio —, uma leitura sai com o UTC errado em uma hora. Por isso,
//    havendo já hora, uma leitura cujo bit de verão não bata com a regra para
//    o UTC que ela própria dá é recusada. Na primeira leitura não há com que
//    comparar, e confia-se no bit.
//
//  A MUDANÇA DE HORA FEITA PELO CONTADOR FICA NO LOG
//    Quando uma leitura ACEITE traz o bit de verão diferente do da anterior.
//    Como a guarda já recusou as que não batem com a regra, só passa a
//    mudança feita no sítio certo. A primeira leitura de um arranque não tem
//    anterior: um arranque já depois da mudança não a regista.
//
//  A HORA MANTÉM-SE SEM LEITURAS
//    Entre leituras anda pelo cristal do agoraEmMs(), que deriva menos de um
//    segundo por dia. Se as leituras pararem, a hora continua utilizável e só
//    deixa de estar confirmada. Não sobrevive a um reinício.
//
//  QUANDO SE ACERTA
//    Cada leitura aceite dá um UTC, que se compara com o que a hora em curso
//    previa para o mesmo instante. Os segundos chegam truncados e o pedido
//    tem latência: abaixo da banda morta é ruído, e só se renova a
//    confirmação; acima, acerta-se e diz-se no log. Sem a banda, a hora
//    andava para trás um segundo a cada minuto.
//
//  UM SALTO GRANDE REINICIA O PRODUTO
//    Acima do saltoQueReiniciaMs, a hora interna do contador foi mudada. O que
//    já foi carimbado com a hora antiga não se corrige a quente: fica a hora
//    antiga, sem confirmação, pede-se o reinício e não se trata mais leitura
//    nenhuma. No arranque seguinte a primeira leitura não se compara com
//    nada, e por isso não há ciclo de reinícios.
//
//  CADÊNCIA
//    Um segundo. Cada passagem copia a leitura do relógio e, se for nova,
//    julga-a; o contador relê o relógio de minuto a minuto.
// ============================================================================

#include "relogio.h"
#include "codec_mundo.h"
#include "registo.h"
#include "configuracao.h"
#include "sistema.h"
#include "logs.h"
#include "valores.h"

#define LISTA_DADOS     "relogio_dados.h"
#define ESTADO          EstadoRelogio
#define NOME_DA_TAREFA  "relogio"
#define BLOCO_DA_TAREFA BLOCO_DO_RELOGIO
#include "gerar_tabela.h"

static TaskHandle_t relogioHandle = nullptr;

static const int64_t RELOGIO_CADENCIA_MS = 1000LL;

//  Com o reinício pedido e ainda ninguém a anunciá-lo, de quanto em quanto
//  tempo se volta a pedir. Cobre um pedido perdido.
static const int64_t RELOGIO_INSISTENCIA_DO_REINICIO_MS = 30000LL;

static const int64_t RELOGIO_SEGUNDOS_POR_DIA  = 86400LL;
static const int64_t RELOGIO_SEGUNDOS_POR_HORA = 3600LL;

//  O teto do valor de um log, que é int32_t. Um salto maior sai cortado aqui,
//  e continua a dizer que foi enorme.
static const int64_t RELOGIO_TETO_DO_LOG = 2147483647LL;

//  O valor do log de uma recusa: motivo × 100000 + o valor cru. Cabe o ano
//  cru inteiro (até 65535).
static const int32_t RELOGIO_FATOR_DO_MOTIVO = 100000;

// ---------------------------------------------------------------------------
//  O estado
// ---------------------------------------------------------------------------
//  Monta-se aqui e publica-se inteiro no fim de cada passagem. Só esta tarefa
//  lhe toca. A banda morta e o salto que reinicia são os valores iniciais das
//  linhas: o número está escrito lá, e só lá.
static EstadoRelogio relogioTrabalho;

void relogioLer(EstadoRelogio& destino) { estadoDaTarefa.ler(destino); }

void relogioConsultar(void (*funcao)(const EstadoRelogio& estado, void* contexto),
                      void* contexto) {
  estadoDaTarefa.consultar([&](const EstadoRelogio& estado) { funcao(estado, contexto); });
}

//  A última leitura julgada, para cada uma ser julgada uma vez só, e o
//  veredicto dela.
static bool    relogioTemLeituraJulgada = false;
static int64_t relogioInstanteJulgado   = 0;
static bool    relogioUltimaAceite      = false;

//  Memória dos logs, que só saem nas transições.
static int32_t relogioUltimaRecusaDita     = 0;   // 0 = nenhuma
static bool    relogioConfirmada           = false;
static bool    relogioJaEsteveConfirmada   = false;
static int64_t relogioPerdeuConfirmacaoEm  = 0;

//  O "hora estabelecida" diz-se depois de publicar, para a própria linha já
//  sair com a hora que anuncia.
static bool    relogioEstabelecidaPorDizer = false;

static bool    relogioReinicioPedido            = false;
static int64_t relogioProximoPedidoDeReinicioEm = 0;

// ---------------------------------------------------------------------------
//  Aritmética de calendário
// ---------------------------------------------------------------------------
//  Proléptica gregoriana, com dias contados desde 1970-01-01, e válida também
//  para negativos. São as contas de Howard Hinnant ("chrono-compatible
//  low-level date algorithms"), sem tabelas e sem a biblioteca do sistema: o
//  gmtime_r não sabe de regiões, e a conta de volta não tem equivalente
//  portátil.

//  Divisão e resto que arredondam para baixo também nos negativos — a do C
//  arredonda para zero, e um instante antes do acerto ficava com o segundo
//  errado.
static int64_t relogioDividirPorDefeito(int64_t a, int64_t b) {
  const int64_t q = a / b;
  return ((a % b) != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}

static int64_t relogioRestoPorDefeito(int64_t a, int64_t b) {
  return a - relogioDividirPorDefeito(a, b) * b;
}

static int64_t relogioDiasDesdeEpoca(int64_t ano, int64_t mes, int64_t dia) {
  ano -= (mes <= 2) ? 1 : 0;
  const int64_t era = relogioDividirPorDefeito(ano, 400);
  const int64_t ade = ano - era * 400;                                  // 0..399
  const int64_t dda = (153 * (mes + (mes > 2 ? -3 : 9)) + 2) / 5 + dia - 1;
  const int64_t dde = ade * 365 + ade / 4 - ade / 100 + dda;            // 0..146096
  return era * 146097 + dde - 719468;
}

static void relogioDataDosDias(int64_t dias, int64_t& ano, uint8_t& mes, uint8_t& dia) {
  dias += 719468;
  const int64_t era = relogioDividirPorDefeito(dias, 146097);
  const int64_t dde = dias - era * 146097;                              // 0..146096
  const int64_t ade = (dde - dde / 1460 + dde / 36524 - dde / 146096) / 365;
  const int64_t dda = dde - (365 * ade + ade / 4 - ade / 100);
  const int64_t mp  = (5 * dda + 2) / 153;
  dia = (uint8_t)(dda - (153 * mp + 2) / 5 + 1);
  mes = (uint8_t)(mp < 10 ? mp + 3 : mp - 9);
  ano = ade + era * 400 + (mes <= 2 ? 1 : 0);
}

//  1 = segunda .. 7 = domingo, como o contador. O 1 de janeiro de 1970 foi uma
//  quinta-feira.
static uint8_t relogioDiaDaSemana(int64_t dias) {
  return (uint8_t)(relogioRestoPorDefeito(dias + 3, 7) + 1);
}

static uint8_t relogioDiasDoMes(int64_t ano, uint8_t mes) {
  static const uint8_t DIAS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (mes < 1 || mes > 12) return 0;
  if (mes != 2) return DIAS[mes - 1];
  const bool bissexto = (ano % 4 == 0 && ano % 100 != 0) || (ano % 400 == 0);
  return bissexto ? 29 : 28;
}

// ---------------------------------------------------------------------------
//  A regra da mudança de hora e o desvio da região
// ---------------------------------------------------------------------------

//  O último domingo de um mês de 31 dias, às 01:00 UTC.
static int64_t relogioUltimoDomingoAUmaUtc(int64_t ano, uint8_t mes) {
  const int64_t dia31   = relogioDiasDesdeEpoca(ano, mes, 31);
  const int64_t domingo = dia31 - (relogioDiaDaSemana(dia31) % 7);
  return domingo * RELOGIO_SEGUNDOS_POR_DIA + RELOGIO_SEGUNDOS_POR_HORA;
}

//  A regra da UE, sem tabelas anuais: verão do último domingo de março ao
//  último domingo de outubro, sempre às 01:00 UTC. É o mesmo instante UTC em
//  todo o território, ilhas incluídas; o que muda entre regiões é o desvio.
static bool relogioEstaEmHorarioDeVerao(int64_t utc) {
  int64_t ano = 0;
  uint8_t mes = 0, dia = 0;
  relogioDataDosDias(relogioDividirPorDefeito(utc, RELOGIO_SEGUNDOS_POR_DIA), ano, mes, dia);
  return utc >= relogioUltimoDomingoAUmaUtc(ano, 3) && utc < relogioUltimoDomingoAUmaUtc(ano, 10);
}

//  O desvio de inverno da região, em segundos. Continente e Madeira estão a
//  UTC+0, os Açores a UTC−1. O verão soma uma hora a todos.
static int64_t relogioDesvioDaRegiao(Regiao regiao) {
  return (regiao == REGIAO_ACORES) ? -RELOGIO_SEGUNDOS_POR_HORA : 0;
}

static int64_t relogioDesvioEmSegundos(Regiao regiao, bool verao) {
  return relogioDesvioDaRegiao(regiao) + (verao ? RELOGIO_SEGUNDOS_POR_HORA : 0);
}

// ---------------------------------------------------------------------------
//  As conversões — para quem chama, de qualquer tarefa
// ---------------------------------------------------------------------------

//  O que as conversões precisam do estado, copiado debaixo da tranca.
struct AcertoERegiao {
  bool    temAcerto;
  int64_t utc;
  int64_t emMs;
  bool    temRegiao;
  Regiao  regiao;
};

static void relogioCopiarAcerto(const EstadoRelogio& estado, void* contexto) {
  AcertoERegiao* c = static_cast<AcertoERegiao*>(contexto);
  c->temAcerto = estado.acertoEmUtc.valorJaExisteFuncao() && estado.relogioInternoNoAcertoEmMs.valorJaExisteFuncao();
  c->utc       = estado.acertoEmUtc.valor;
  c->emMs      = estado.relogioInternoNoAcertoEmMs.valor;
  c->temRegiao = estado.regiao.valorJaExisteFuncao();
  c->regiao    = estado.regiao.valor;
}

static AcertoERegiao relogioAcertoPublicado() {
  AcertoERegiao c = {};
  relogioConsultar(relogioCopiarAcerto, &c);
  return c;
}

static bool relogioUtcPeloAcerto(int64_t utcDoAcerto, int64_t acertadoEmMs, int64_t instanteEmMs,
                                 int64_t& utc) {
  utc = utcDoAcerto + relogioDividirPorDefeito(instanteEmMs - acertadoEmMs, 1000LL);
  return true;
}

bool relogioUtcDe(int64_t instanteEmMs, int64_t& utc) {
  utc = 0;
  const AcertoERegiao c = relogioAcertoPublicado();
  if (!c.temAcerto) return false;
  return relogioUtcPeloAcerto(c.utc, c.emMs, instanteEmMs, utc);
}

bool relogioAgora(int64_t& utc) { return relogioUtcDe(agoraEmMs(), utc); }

bool relogioInstanteDe(int64_t utc, int64_t& instanteEmMs) {
  instanteEmMs = 0;
  const AcertoERegiao c = relogioAcertoPublicado();
  if (!c.temAcerto) return false;
  instanteEmMs = c.emMs + (utc - c.utc) * 1000LL;
  return true;
}

static void relogioDecompor(int64_t utc, Regiao regiao, HoraLegal& destino) {
  const bool    verao  = relogioEstaEmHorarioDeVerao(utc);
  const int64_t desvio = relogioDesvioEmSegundos(regiao, verao);
  const int64_t legal  = utc + desvio;

  const int64_t dias     = relogioDividirPorDefeito(legal, RELOGIO_SEGUNDOS_POR_DIA);
  const int64_t segundos = legal - dias * RELOGIO_SEGUNDOS_POR_DIA;

  int64_t ano = 0;
  relogioDataDosDias(dias, ano, destino.mes, destino.dia);
  destino.ano             = (uint16_t)ano;
  destino.diaDaSemana     = relogioDiaDaSemana(dias);
  destino.hora            = (uint8_t)(segundos / RELOGIO_SEGUNDOS_POR_HORA);
  destino.minuto          = (uint8_t)((segundos / 60LL) % 60LL);
  destino.segundo         = (uint8_t)(segundos % 60LL);
  destino.eVerao          = verao;
  destino.desvioEmMinutos = (int16_t)(desvio / 60LL);
}

bool relogioParaHoraLegal(int64_t utc, HoraLegal& destino) {
  destino = HoraLegal{};
  const AcertoERegiao c = relogioAcertoPublicado();
  if (!c.temRegiao) return false;
  relogioDecompor(utc, c.regiao, destino);
  return true;
}

bool relogioUtcDoProximoInicioDaHora(int64_t depoisDeUtc, uint8_t horaLegal, int64_t& utc) {
  utc = 0;
  HoraLegal agora;
  if (horaLegal > 23 || !relogioParaHoraLegal(depoisDeUtc, agora)) return false;
  //  A meia-noite legal de hoje, com o desvio de agora; cada candidato
  //  corrige-se pelo desvio que tem, para os dias de 23 h e de 25 h.
  const int64_t meiaNoite = depoisDeUtc - ((int64_t)agora.hora * RELOGIO_SEGUNDOS_POR_HORA +
                                           (int64_t)agora.minuto * 60LL + (int64_t)agora.segundo);
  for (int64_t dia = 0; dia < 3; dia++) {
    int64_t candidato = meiaNoite + dia * 86400LL + (int64_t)horaLegal * RELOGIO_SEGUNDOS_POR_HORA;
    HoraLegal legal;
    relogioParaHoraLegal(candidato, legal);
    candidato -= (int64_t)(legal.desvioEmMinutos - agora.desvioEmMinutos) * 60LL;
    if (candidato > depoisDeUtc) {
      utc = candidato;
      return true;
    }
  }
  return false;
}

bool relogioFormatarIsoUtc(int64_t utc, char* destino, size_t tamanho) {
  if (destino == nullptr || tamanho == 0) return false;
  const int64_t dias     = relogioDividirPorDefeito(utc, RELOGIO_SEGUNDOS_POR_DIA);
  const int64_t segundos = utc - dias * RELOGIO_SEGUNDOS_POR_DIA;
  int64_t ano = 0;
  uint8_t mes = 0, dia = 0;
  relogioDataDosDias(dias, ano, mes, dia);
  snprintf(destino, tamanho, "%04lld-%02u-%02uT%02u:%02u:%02uZ", (long long)ano, (unsigned)mes,
           (unsigned)dia, (unsigned)(segundos / RELOGIO_SEGUNDOS_POR_HORA),
           (unsigned)((segundos / 60LL) % 60LL), (unsigned)(segundos % 60LL));
  return true;
}

bool relogioFormatarIsoLegal(int64_t utc, char* destino, size_t tamanho) {
  if (destino == nullptr || tamanho == 0) return false;
  destino[0] = '\0';

  HoraLegal legal = {};
  if (!relogioParaHoraLegal(utc, legal)) return false;

  const int32_t magnitude = (legal.desvioEmMinutos < 0) ? -legal.desvioEmMinutos
                                                        : legal.desvioEmMinutos;
  snprintf(destino, tamanho, "%04u-%02u-%02uT%02u:%02u:%02u%c%02u:%02u", (unsigned)legal.ano,
           (unsigned)legal.mes, (unsigned)legal.dia, (unsigned)legal.hora,
           (unsigned)legal.minuto, (unsigned)legal.segundo,
           (legal.desvioEmMinutos < 0) ? '-' : '+', (unsigned)(magnitude / 60),
           (unsigned)(magnitude % 60));
  return true;
}

bool relogioFormatarInstanteIso(int64_t instanteEmMs, char* destino, size_t tamanho) {
  if (destino == nullptr || tamanho == 0) return false;
  destino[0] = '\0';
  int64_t utc = 0;
  if (!relogioUtcDe(instanteEmMs, utc)) return false;
  if (relogioFormatarIsoLegal(utc, destino, tamanho)) return true;
  return relogioFormatarIsoUtc(utc, destino, tamanho);
}

// ---------------------------------------------------------------------------
//  A leitura do relógio do contador
// ---------------------------------------------------------------------------

//  Os doze bytes, partidos. Deslocamentos na trama: 0–1 ano, 2 mês, 3 dia,
//  4 dia da semana, 5 hora, 6 minuto, 7 segundo, 8 centésimos, 9–10 desvio,
//  11 estado. O desvio vem 0x8000 (não especificado) e não se usa.
struct LeituraDoRelogio {
  int64_t  instanteEmMs;   // PODE SER NEGATIVO
  uint16_t ano;
  uint8_t  mes;
  uint8_t  dia;
  uint8_t  diaDaSemana;    // 1 = segunda .. 7 = domingo
  uint8_t  hora;           // hora LEGAL
  uint8_t  minuto;
  uint8_t  segundo;
  uint8_t  centesimos;
  uint8_t  estado;         // bit 7 verão, bit 0 inválido, bit 1 duvidoso
};

//  O dado relogio do codec_mundo, copiado debaixo da tranca dele.
struct CopiaDoRelogio {
  bool    tem;
  int64_t instante;
  uint8_t bytes[12];
};

static void relogioCopiarDoCodec(const EstadoCodecMundo& estado, void* contexto) {
  CopiaDoRelogio* c = static_cast<CopiaDoRelogio*>(contexto);
  c->tem = estado.relogioDoContadorCru.valorJaExisteFuncao();
  if (!c->tem) return;
  c->instante = estado.relogioDoContadorCru.nascimento;
  memcpy(c->bytes, estado.relogioDoContadorCru.valor, sizeof(c->bytes));
}

static_assert(sizeof(CopiaDoRelogio::bytes) == sizeof(decltype(EstadoCodecMundo::relogioDoContadorCru)::Tipo),
              "o dado relogio do codec_mundo não tem os doze bytes");

static bool relogioObterLeitura(LeituraDoRelogio& r) {
  CopiaDoRelogio c = {};
  codecMundoConsultar(relogioCopiarDoCodec, &c);
  if (!c.tem) return false;

  const uint8_t* b = c.bytes;
  r.instanteEmMs = c.instante;
  r.ano          = (uint16_t)(((uint16_t)b[0] << 8) | b[1]);
  r.mes          = b[2];
  r.dia          = b[3];
  r.diaDaSemana  = b[4];
  r.hora         = b[5];
  r.minuto       = b[6];
  r.segundo      = b[7];
  r.centesimos   = b[8];
  r.estado       = b[11];
  return true;
}

//  Verdadeiro se a leitura serve. Se não, diz o primeiro motivo pela ordem da
//  trama — o primeiro é o que tem de se perceber primeiro — e o valor cru.
//
//  Os centésimos não se usam, mas conferem-se na mesma: um valor fora de 0..99
//  que não seja o "não especificado" é sinal de bytes trocados.
static bool relogioLeituraServe(const LeituraDoRelogio& r, MotivoDaRecusa& motivo,
                                uint16_t& cru) {
  if (r.ano < 2000 || r.ano > 2099) {
    motivo = RECUSADA_PELO_ANO;
    cru    = r.ano;
    return false;
  }
  if (r.mes < 1 || r.mes > 12) {
    motivo = RECUSADA_PELO_MES;
    cru    = r.mes;
    return false;
  }
  if (r.dia < 1 || r.dia > relogioDiasDoMes(r.ano, r.mes)) {
    motivo = RECUSADA_PELO_DIA;
    cru    = r.dia;
    return false;
  }
  if (r.diaDaSemana < 1 || r.diaDaSemana > 7) {
    motivo = RECUSADA_PELO_DIA_DA_SEMANA;
    cru    = r.diaDaSemana;
    return false;
  }
  if (r.hora > 23) {
    motivo = RECUSADA_PELA_HORA;
    cru    = r.hora;
    return false;
  }
  if (r.minuto > 59) {
    motivo = RECUSADA_PELO_MINUTO;
    cru    = r.minuto;
    return false;
  }
  if (r.segundo > 59) {
    motivo = RECUSADA_PELO_SEGUNDO;
    cru    = r.segundo;
    return false;
  }
  if (r.centesimos > 99 && r.centesimos != 0xFF) {
    motivo = RECUSADA_PELOS_CENTESIMOS;
    cru    = r.centesimos;
    return false;
  }
  //  O 0xFF tem de se ver antes dos bits, porque também os tem todos ligados.
  if (r.estado == 0xFF || (r.estado & 0x03) != 0) {
    motivo = RECUSADA_PELO_ESTADO;
    cru    = r.estado;
    return false;
  }
  if (r.diaDaSemana != relogioDiaDaSemana(relogioDiasDesdeEpoca(r.ano, r.mes, r.dia))) {
    motivo = RECUSADA_PELA_SEMANA;
    cru    = r.diaDaSemana;
    return false;
  }
  return true;
}

//  O UTC da leitura, em segundos, pelo bit de verão do contador e pela região.
static int64_t relogioUtcDaLeitura(const LeituraDoRelogio& r, bool verao, Regiao regiao) {
  const int64_t legal = relogioDiasDesdeEpoca(r.ano, r.mes, r.dia) * RELOGIO_SEGUNDOS_POR_DIA +
                        (int64_t)r.hora * RELOGIO_SEGUNDOS_POR_HORA + (int64_t)r.minuto * 60LL +
                        (int64_t)r.segundo;
  return legal - relogioDesvioEmSegundos(regiao, verao);
}

static int32_t relogioParaOLog(int64_t valor) {
  if (valor > RELOGIO_TETO_DO_LOG) return (int32_t)RELOGIO_TETO_DO_LOG;
  if (valor < -RELOGIO_TETO_DO_LOG) return (int32_t)-RELOGIO_TETO_DO_LOG;
  return (int32_t)valor;
}

//  Pede o reinício por salto da hora, com a linha do salto, e marca quando se
//  volta a pedir se ninguém o anunciar.
static void relogioPedirReinicio() {
  pedirReinicioComLog(REINICIO_POR_HORA, LOG_HORA_SALTOU,
                      relogioParaOLog(relogioTrabalho.saltoQuePediuReinicioMs.valor));
  relogioProximoPedidoDeReinicioEm = agoraEmMs() + RELOGIO_INSISTENCIA_DO_REINICIO_MS;
}

//  Uma recusa: conta, fica no estado e diz-se no log se for nova.
static void relogioRecusar(MotivoDaRecusa motivo, uint16_t cru, uint16_t codigo,
                           int32_t valorDoLog) {
  EstadoRelogio& d = relogioTrabalho;
  d.motivoDaRecusa.definir(motivo);
  d.valorRecusado.definir(cru);
  d.leiturasDoRelogioRecusadas.definir(d.leiturasDoRelogioRecusadas.valor + 1);

  const int32_t estaRecusa = (int32_t)motivo * RELOGIO_FATOR_DO_MOTIVO + (int32_t)cru;
  if (estaRecusa != relogioUltimaRecusaDita) registarLog(LOG_AVISO, codigo, valorDoLog);
  relogioUltimaRecusaDita = estaRecusa;
}

//  Julga uma leitura nova e, se servir, estabelece ou acerta a hora. Devolve
//  se a leitura confirma a hora: falso se foi recusada, e falso também se
//  trouxe um salto que pede reinício — aí a leitura é boa, mas a hora que
//  fica é a antiga, e essa não está confirmada.
//
//  A HORA FICA ACERTADA NUM SEGUNDO INTEIRO PERTO DE AGORA: o UTC da leitura
//  mais os segundos inteiros da idade dela, com o instante desse segundo. O
//  par fica exato, e o acertadoEmMs é um instante de agora mesmo quando a
//  leitura é anterior ao arranque.
static bool relogioJulgarLeitura(const LeituraDoRelogio& r) {
  EstadoRelogio& d = relogioTrabalho;
  const Regiao regiao = d.regiao.valor;

  MotivoDaRecusa motivo = RECUSADA_PELO_ANO;
  uint16_t       cru    = 0;
  if (!relogioLeituraServe(r, motivo, cru)) {
    relogioRecusar(motivo, cru, LOG_LEITURA_DO_RELOGIO_RECUSADA,
                   (int32_t)motivo * RELOGIO_FATOR_DO_MOTIVO + (int32_t)cru);
    return false;
  }

  const bool    veraoDoContador = (r.estado & 0x80) != 0;
  const int64_t utcDaLeitura    = relogioUtcDaLeitura(r, veraoDoContador, regiao);

  //  A guarda da mudança de hora. Na primeira leitura não há com que comparar.
  if (d.acertoEmUtc.valorJaExisteFuncao() && veraoDoContador != relogioEstaEmHorarioDeVerao(utcDaLeitura)) {
    relogioRecusar(RECUSADA_PELO_VERAO, r.estado, LOG_VERAO_DIVERGE_DA_REGRA,
                   veraoDoContador ? 1 : 0);
    return false;
  }
  d.motivoDaRecusa.semValor();
  d.valorRecusado.semValor();
  relogioUltimaRecusaDita = 0;

  const int64_t segundosDeIdade = relogioDividirPorDefeito(agoraEmMs() - r.instanteEmMs, 1000LL);
  const int64_t utcAcerto       = utcDaLeitura + segundosDeIdade;
  const int64_t emMsAcerto      = r.instanteEmMs + segundosDeIdade * 1000LL;

  if (!d.acertoEmUtc.valorJaExisteFuncao()) {
    d.acertoEmUtc.definir(utcAcerto);
    d.relogioInternoNoAcertoEmMs.definir(emMsAcerto);
    relogioEstabelecidaPorDizer = true;
  } else {
    //  Em milissegundos: o UTC que a leitura diz, contra o que a hora em curso
    //  previa para o mesmo instante. Positivo é o contador adiantado.
    const int64_t previstoMs =
        d.acertoEmUtc.valor * 1000LL + (r.instanteEmMs - d.relogioInternoNoAcertoEmMs.valor);
    const int64_t erroMs = utcDaLeitura * 1000LL - previstoMs;

    //  A hora interna do contador foi mudada: fica a antiga e pede-se o
    //  reinício.
    if (erroMs > d.saltoQueReiniciaMs.valor || erroMs < -d.saltoQueReiniciaMs.valor) {
      d.leiturasDoRelogioAceites.definir(d.leiturasDoRelogioAceites.valor + 1);
      d.saltoQuePediuReinicioMs.definir(erroMs);
      relogioReinicioPedido = true;
      relogioPedirReinicio();
      return false;
    }

    if (erroMs > d.bandaMortaMs.valor || erroMs < -d.bandaMortaMs.valor) {
      d.acertoEmUtc.definir(utcAcerto);
      d.relogioInternoNoAcertoEmMs.definir(emMsAcerto);
      d.ultimaCorrecaoMs.definir(erroMs);
      registarLog(LOG_AVISO, LOG_HORA_CORRIGIDA, relogioParaOLog(erroMs));
    }
  }

  //  A mudança de hora do contador: o bit de verão virou desde a última
  //  leitura aceite. Só depois de a leitura estar aceite, para uma recusa ou
  //  um salto não contarem como mudança.
  const HorarioLegal horario = veraoDoContador ? HORARIO_DE_VERAO : HORARIO_DE_INVERNO;
  if (d.horarioDoContador.valorJaExisteFuncao() && d.horarioDoContador.valor != horario) {
    registarLog(LOG_EVENTO, LOG_HORA_LEGAL_MUDOU,
                (int32_t)(relogioDesvioEmSegundos(regiao, veraoDoContador) / 60LL));
  }
  d.horarioDoContador.definir(horario);
  d.ultimaLeituraAceiteEmMs.definir(r.instanteEmMs);
  d.leiturasDoRelogioAceites.definir(d.leiturasDoRelogioAceites.valor + 1);
  return true;
}

//  Uma passagem: lê a leitura do relógio, julga-a se for nova, decide se a
//  hora está confirmada e publica. Com o reinício pedido por salto não se
//  julga leitura nenhuma: a hora antiga segue pelo cristal até ao corte.
static void relogioPassagem() {
  EstadoRelogio& d = relogioTrabalho;

  if (relogioReinicioPedido && !vaiReiniciar() &&
      agoraEmMs() >= relogioProximoPedidoDeReinicioEm) {
    relogioPedirReinicio();
  }

  LeituraDoRelogio leitura    = {};
  const bool       temLeitura = !relogioReinicioPedido && relogioObterLeitura(leitura);

  bool confirmada = false;
  if (temLeitura) {
    if (relogioTemLeituraJulgada && leitura.instanteEmMs == relogioInstanteJulgado) {
      confirmada = relogioUltimaAceite;
    } else {
      relogioTemLeituraJulgada = true;
      relogioInstanteJulgado   = leitura.instanteEmMs;
      relogioUltimaAceite      = relogioJulgarLeitura(leitura);
      confirmada               = relogioUltimaAceite;
    }
  }

  //  As transições da confirmação. A primeira de todas não se diz: é o "hora
  //  estabelecida" que a conta.
  const int64_t agora = agoraEmMs();
  if (confirmada && !relogioConfirmada) {
    if (relogioJaEsteveConfirmada) {
      registarLog(LOG_NOTA, LOG_HORA_CONFIRMADA,
                  relogioParaOLog((agora - relogioPerdeuConfirmacaoEm) / 1000LL));
    }
    relogioJaEsteveConfirmada = true;
  } else if (!confirmada && relogioConfirmada) {
    registarLog(LOG_AVISO, LOG_HORA_SEM_CONFIRMACAO, 0);
    relogioPerdeuConfirmacaoEm = agora;
  }
  relogioConfirmada = confirmada;

  if (relogioReinicioPedido)          d.situacaoDaHora.definir(HORA_SALTOU);
  else if (!d.acertoEmUtc.valorJaExisteFuncao()) d.situacaoDaHora.definir(HORA_A_ESPERA);
  else if (confirmada)                d.situacaoDaHora.definir(HORA_CONFIRMADA);
  else                                d.situacaoDaHora.definir(HORA_SEM_CONFIRMACAO);

  //  A hora legal de agora, pelas contas do próprio trabalho.
  if (d.acertoEmUtc.valorJaExisteFuncao()) {
    int64_t utc = 0;
    relogioUtcPeloAcerto(d.acertoEmUtc.valor, d.relogioInternoNoAcertoEmMs.valor, agora, utc);
    HoraLegal legal = {};
    relogioDecompor(utc, d.regiao.valor, legal);
    d.horaDaPublicacaoEmUtc.definir(utc);
    d.desvioDaHoraLegal.definir(legal.desvioEmMinutos);
    d.diaDaSemana.definir((DiaDaSemana)legal.diaDaSemana);
  } else {
    d.horaDaPublicacaoEmUtc.semValor();
    d.desvioDaHoraLegal.semValor();
    d.diaDaSemana.semValor();
  }

  d.pilhaMinimaLivre.definir(pilhaMinimaLivreDestaTarefa());
  d.pilhaTotal.definir(PILHA_DO_RELOGIO);
  d.cadenciaMs.definir(RELOGIO_CADENCIA_MS);
  d.estadoAtualizadoEmMs.definir(agora);

  estadoDaTarefa.publicar(d);

  //  int32_t por ser o valor de um log; o tradutor lê-o sem sinal, e assim dá
  //  a data certa até 2106.
  if (relogioEstabelecidaPorDizer) {
    registarLog(LOG_NOTA, LOG_HORA_ESTABELECIDA, (int32_t)d.acertoEmUtc.valor);
    relogioEstabelecidaPorDizer = false;
  }
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void relogioTarefa(void* /*parametro*/) {
  //  A região, gravada, por cima do valor inicial. Sem ela não se converte
  //  nada, e por isso vem antes da primeira passagem.
  configuracaoCarregar(REGISTO_DA_TAREFA, &relogioTrabalho);

  for (;;) {
    relogioPassagem();
    vTaskDelay(pdMS_TO_TICKS(RELOGIO_CADENCIA_MS));
  }
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  São puros: só o valor, sem estados nem trancas, porque correm na tarefa de
//  quem pede a lista.

//  O UTC chega como int32_t, por ser o valor de um log. Lê-se SEM SINAL: o
//  corte do int64_t guarda os 32 bits de baixo, e lidos assim dão a data certa
//  até 2106.
static void relogioTraduzirUtc(int32_t valor, char* destino, size_t tamanho) {
  relogioFormatarIsoUtc((int64_t)(uint32_t)valor, destino, tamanho);
}

//  Positivo é o contador adiantado em relação ao que se previa.
static void relogioTraduzirDiferenca(int32_t valor, char* destino, size_t tamanho) {
  char duracao[LARGURA_DA_DURACAO];
  formatarDuracao((int64_t)valor, duracao, sizeof(duracao));
  snprintf(destino, tamanho, "contador %s %s", valor >= 0 ? "adiantado" : "atrasado", duracao);
}

static void relogioTraduzirSemConfirmacao(int32_t valor, char* destino, size_t tamanho) {
  char duracao[LARGURA_DA_DURACAO];
  formatarDuracao((int64_t)valor * 1000LL, duracao, sizeof(duracao));
  snprintf(destino, tamanho, "sem confirmação durante %s", duracao);
}

//  motivo × 100000 + cru: "500255" é a hora a chegar como 0xFF.
static void relogioTraduzirRecusa(int32_t valor, char* destino, size_t tamanho) {
  const int32_t motivo = valor / RELOGIO_FATOR_DO_MOTIVO;
  const long    cru    = (long)(valor % RELOGIO_FATOR_DO_MOTIVO);
  const Opcao*  opcao  = opcaoDoValor(&LISTA_DE_MotivoDaRecusa, motivo);
  snprintf(destino, tamanho, "%s: %ld (0x%lX)", (opcao != nullptr) ? opcao->rotulo : "?", cru,
           (unsigned long)cru);
}

static void relogioTraduzirVerao(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "o contador diz %s", valor != 0 ? "verão" : "inverno");
}

//  O desvio novo em minutos, com sinal: 60 sai "passou a UTC+01:00". Verão ou
//  inverno não se diz, porque o mesmo desvio é verão numa região e inverno
//  noutra.
static void relogioTraduzirHoraLegal(int32_t valor, char* destino, size_t tamanho) {
  const long magnitude = (valor < 0) ? -(long)valor : (long)valor;
  snprintf(destino, tamanho, "passou a UTC%c%02ld:%02ld", (valor < 0) ? '-' : '+',
           magnitude / 60L, magnitude % 60L);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void relogioIniciar() {
  estadoDaTarefa.iniciar();
  REGISTO_DA_TAREFA.aplicarIniciais(&relogioTrabalho);

  if (!registoRegistar(REGISTO_DA_TAREFA)) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_REGISTADA, (int32_t)BLOCO_DO_RELOGIO);
  }

  LOGS_REGISTAR_TRADUTOR(LOG_HORA_ESTABELECIDA,           relogioTraduzirUtc);
  LOGS_REGISTAR_TRADUTOR(LOG_HORA_CORRIGIDA,              relogioTraduzirDiferenca);
  LOGS_REGISTAR_TRADUTOR(LOG_HORA_SALTOU,                 relogioTraduzirDiferenca);
  LOGS_REGISTAR_TRADUTOR(LOG_HORA_CONFIRMADA,             relogioTraduzirSemConfirmacao);
  LOGS_REGISTAR_TRADUTOR(LOG_LEITURA_DO_RELOGIO_RECUSADA, relogioTraduzirRecusa);
  LOGS_REGISTAR_TRADUTOR(LOG_VERAO_DIVERGE_DA_REGRA,      relogioTraduzirVerao);
  LOGS_REGISTAR_TRADUTOR(LOG_HORA_LEGAL_MUDOU,            relogioTraduzirHoraLegal);

  if (xTaskCreatePinnedToCore(relogioTarefa, "relogio", PILHA_DO_RELOGIO, nullptr,
                              PRIORIDADE_DO_RELOGIO, &relogioHandle, NUCLEO_DO_RELOGIO) != pdPASS) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_CRIADA, (int32_t)BLOCO_DO_RELOGIO);
  }
}
