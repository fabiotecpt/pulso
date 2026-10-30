// ============================================================================
//  relogio.ino — Hora do sistema
//
//  PAPEL
//    Nasce no arranque e não morre. Tem UMA fonte de hora — a leitura do
//    relógio do contador que o codec_mundo publica no estado_codec_mundo — e
//    estabelecer a hora e mantê-la são a mesma coisa, feita com a mesma
//    leitura. Não fala com a Base, e não há NTP.
//
//    É também quem faz TODAS as conversões de horas do produto: UTC para hora
//    legal, para qualquer instante, o UTC de um instante do sistema, e as
//    formas ISO de uma e de outra.
//
//    Mostra a hora legal e a hora UTC de agora, para a API e o ecrã.
//
//  ESCREVE   estado_tempo
//  LÊ        estado_codec_mundo (só a leitura do relógio, crua)
//            estado_configuracao (só a região, uma vez)
//
//  ---------------------------------------------------------------------------
//  A LEITURA CHEGA CRUA, E É AQUI QUE SE JULGA
//  ---------------------------------------------------------------------------
//  O codec_mundo parte os doze bytes e não confere nada. Aqui confere-se:
//    - as gamas do catálogo de comandos — um campo a 0xFF é "não especificado"
//      e recusa a leitura;
//    - o dia existe nesse mês, e o dia da semana do contador bate com a data;
//    - o byte de estado: 0xFF recusa, e os bits 0 (inválido) e 1 (duvidoso)
//      também.
//  Cada recusa sai no log com o campo e o valor que a provocou, só na
//  transição. Uma leitura recusada não mexe na hora e não a confirma.
//
//  ---------------------------------------------------------------------------
//  UTC DE PONTA A PONTA
//  ---------------------------------------------------------------------------
//  O contador dá a hora LEGAL mais o byte de estado. O UTC tira-se com o bit
//  de verão desse byte — é ele que desambigua a hora repetida de outubro — e
//  com o desvio da região:
//
//      continente e Madeira   UTC = legal - (verão ? 1 h : 0)
//      Açores                 UTC = legal + 1 h - (verão ? 1 h : 0)
//
//  Daí para a frente só há UTC. A hora legal que o produto mostra sai sempre
//  do UTC pela regra da mudança de hora, nunca do contador. Por isso, na
//  mudança de hora, o contador salta uma hora na hora legal e vira o bit ao
//  mesmo tempo, o UTC continua seguido, e aqui não se vê salto nenhum.
//
//  O campo do desvio vem 0x8000 (não especificado) e não se usa.
//
//  ---------------------------------------------------------------------------
//  A GUARDA DA MUDANÇA DE HORA
//  ---------------------------------------------------------------------------
//  Se o contador virar a hora legal e o bit em instantes diferentes — ou a
//  Base o ler a meio —, uma leitura sai com o UTC errado em uma hora. Sem
//  guarda, a hora "corrigia" uma hora e voltava atrás na leitura seguinte.
//
//  Por isso, havendo já hora, uma leitura cujo bit de verão não bata com a
//  regra para o UTC que ela própria dá NÃO acerta a hora nem a confirma, e
//  diz-se no log. Na primeira leitura não há com que comparar e confia-se no
//  bit.
//
//  ---------------------------------------------------------------------------
//  A MUDANÇA DE HORA FEITA PELO CONTADOR FICA NO LOG
//  ---------------------------------------------------------------------------
//  O UTC não salta, e por isso nada do que está acima a vê. Mas é o contador
//  que muda de período e carimba os seus próprios registos pela hora legal, e
//  saber QUANDO ele mudou — e se mudou no instante da regra — é o que permite
//  perceber depois qualquer coisa estranha à volta dessa hora.
//
//  Regista-se quando uma leitura ACEITE traz o bit de verão diferente do da
//  leitura aceite anterior. Como a guarda já recusou as que não batem com a
//  regra, a mudança só passa quando o contador a fez no sítio certo; uma
//  mudança fora dele aparece como "verao diverge da regra", e não como esta.
//  Sai como EVENTO, que se grava logo, com o desvio novo em minutos.
//
//  A primeira leitura de um arranque não tem anterior: um arranque já depois
//  da mudança não a regista, porque não a viu acontecer.
//
//  ---------------------------------------------------------------------------
//  A HORA MANTÉM-SE SEM LEITURAS
//  ---------------------------------------------------------------------------
//  Entre leituras, a hora anda pelo cristal do agoraEmMs(), que deriva menos
//  de um segundo por dia. Se as leituras pararem — a Base caiu, o contador
//  emudeceu, a leitura expirou —, a hora continua utilizável e só deixa de
//  estar confirmada. Não há limite: quem precisar de saber há quanto tempo
//  anda em roda livre lê-o no estado_tempo.
//
//  Não sobrevive a um reinício: o contador de tempo recomeça, e a hora volta
//  a esperar pela primeira leitura.
//
//  ---------------------------------------------------------------------------
//  QUANDO SE ACERTA
//  ---------------------------------------------------------------------------
//  Cada leitura aceite dá um UTC, que se compara com o que a hora em curso
//  previa para o mesmo instante. Os segundos do contador chegam truncados e o
//  pedido HTTP tem latência, portanto há sempre perto de um segundo de ruído.
//  Abaixo da banda morta, a hora fica onde está e só se renova a confirmação;
//  acima, acerta-se e diz-se no log quanto se corrigiu.
//
//  Sem a banda, a hora andava para trás um segundo a cada minuto, e dois
//  eventos seguidos podiam ficar com os UTC trocados.
//
//  ---------------------------------------------------------------------------
//  UM SALTO GRANDE REINICIA O PRODUTO
//  ---------------------------------------------------------------------------
//  A leitura é válida na mesma; o que um salto acima de 60 s diz é que a hora
//  interna do contador foi mudada. Isso não é ruído nem deriva do cristal, e o
//  que já foi carimbado e contado com a hora antiga não se corrige a quente.
//
//  Por isso não se acerta: regista-se o salto, mantém-se a hora antiga, sem
//  confirmação, e pede-se o reinício, deixando a mesma linha de log para o
//  arranque seguinte. Se ninguém anunciar o reinício, volta-se a pedir de 30
//  em 30 s. A partir daí não se trata mais leitura nenhuma.
//
//  No arranque seguinte a hora estabelece-se com a primeira leitura, que não
//  se compara com nada — não há como entrar num ciclo de reinícios.
//
//  CADÊNCIA
//    Um segundo. Cada passagem só copia a leitura do relógio e, se for nova,
//    trata-a — o contador relê o relógio de minuto a minuto.
// ============================================================================

#include "tipos.h"

static TaskHandle_t relogioHandle = nullptr;

static const int64_t RELOGIO_CADENCIA_MS = 1000LL;

//  A BANDA MORTA: abaixo disto, uma diferença entre a leitura e a hora em curso
//  é ruído e não se corrige. Cinco segundos dão folga ao truncamento do
//  segundo, à latência do pedido e a atrasos de processamento. Pode descer se
//  se vir na bancada que o ruído é menor — é este número e mais nenhum.
static const int64_t RELOGIO_BANDA_MORTA_MS = 5000LL;

//  Acima disto o salto não se acerta: pede-se o reinício. Entre a banda morta e
//  este limite acerta-se como sempre.
static const int64_t RELOGIO_SALTO_QUE_REINICIA_MS = 60000LL;

//  Com o reinício pedido e ainda ninguém a anunciá-lo, de quanto em quanto
//  tempo se volta a pedir. Cobre um pedido perdido com a fila cheia.
static const int64_t RELOGIO_INSISTENCIA_DO_REINICIO_MS = 30000LL;

static const int64_t RELOGIO_SEGUNDOS_POR_DIA  = 86400LL;
static const int64_t RELOGIO_SEGUNDOS_POR_HORA = 3600LL;

//  O teto do valor de um log, que é int32_t. Um salto maior sai cortado aqui,
//  e continua a dizer que foi enorme.
static const int64_t RELOGIO_TETO_DO_LOG = 2147483647LL;

// ---------------------------------------------------------------------------
//  O estado que esta tarefa escreve
// ---------------------------------------------------------------------------

static Estado<EstadoTempo> relogioEstado;

void relogioLer(EstadoTempo& destino) { relogioEstado.ler(destino); }

static void relogioPublicar(const EstadoTempo& novo) { relogioEstado.publicar(novo); }

// ---------------------------------------------------------------------------
//  Privado
// ---------------------------------------------------------------------------

//  A cópia de trabalho do estado. Só esta tarefa a escreve, e publica-se
//  inteira no fim de cada passagem.
static EstadoTempo relogioAtual = {};

//  A região, lida da configuração uma vez: a configuração publica-se uma vez
//  por arranque e uma mudança de região pede reinício. Fica num byte, com 0xFF
//  a dizer "ainda não se sabe", porque é lida por quem chama a
//  relogioParaHoraLegal, noutras tarefas, e um byte lê-se de uma vez.
static const uint8_t RELOGIO_REGIAO_POR_SABER = 0xFF;
static uint8_t       relogioRegiao            = RELOGIO_REGIAO_POR_SABER;

//  A última leitura tratada, para cada uma ser julgada uma vez só, e o
//  veredicto dela.
static bool    relogioTemLeituraTratada = false;
static int64_t relogioInstanteTratado   = 0;
static bool    relogioUltimaAceite      = false;

//  Memória dos logs, que só saem nas transições.
static bool    relogioHaCampoInvalido   = false;
static int32_t relogioUltimoInvalido    = 0;
static bool    relogioVeraoDivergia     = false;
static bool    relogioJaEsteveConfirmada = false;
static int64_t relogioPerdeuConfirmacaoEm = 0;

//  O bit de verão da última leitura aceite, para dar pela mudança de hora do
//  contador. Falso o "tem" até à primeira leitura aceite do arranque.
static bool    relogioTemVeraoAceite    = false;
static bool    relogioVeraoAceite       = false;

//  Para o diagnóstico, que os lê de outra tarefa: 32 bits leem-se de uma vez.
static uint32_t relogioAceites            = 0;
static uint32_t relogioRecusadas          = 0;
static bool     relogioHouveCorrecao      = false;
static int32_t  relogioUltimaCorrecaoMs   = 0;

//  O salto que pediu o reinício. Lidos também pelo diagnóstico, noutra tarefa:
//  um bool e um int32_t leem-se de uma vez. O salto escreve-se antes da
//  bandeira. O prazo da insistência é só desta tarefa.
static volatile bool relogioReinicioPedido            = false;
static int32_t       relogioSaltoQueReinicia          = 0;
static int64_t       relogioProximoPedidoDeReinicioEm = 0;

// ---------------------------------------------------------------------------
//  Aritmética de calendário
// ---------------------------------------------------------------------------
//  Proléptica gregoriana, com dias contados desde 1970-01-01, e válida também
//  para negativos. São as contas de Howard Hinnant ("chrono-compatible
//  low-level date algorithms"), sem tabelas e sem a biblioteca do sistema: o
//  gmtime_r não sabe de regiões, e a conta de volta (data para dias) não tem
//  equivalente portátil.

//  Divisão e resto que arredondam para baixo também nos negativos — a do C
//  arredonda para zero, e um instante antes de 1970 ou antes do carimbo
//  ficava com o segundo errado.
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

//  0 = domingo .. 6 = sábado, como o tm_wday. O 1 de janeiro de 1970 foi uma
//  quinta-feira.
static uint8_t relogioDiaDaSemana(int64_t dias) {
  return (uint8_t)relogioRestoPorDefeito(dias + 4, 7);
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
  const int64_t dia31 = relogioDiasDesdeEpoca(ano, mes, 31);
  const int64_t domingo = dia31 - relogioDiaDaSemana(dia31);
  return domingo * RELOGIO_SEGUNDOS_POR_DIA + RELOGIO_SEGUNDOS_POR_HORA;
}

//  A regra da UE, sem tabelas anuais: verão do último domingo de março ao
//  último domingo de outubro, sempre às 01:00 UTC. É o mesmo instante UTC em
//  todo o território, ilhas incluídas; o que muda entre regiões é o desvio.
static bool relogioEstaEmHorarioDeVerao(int64_t utc) {
  int64_t ano = 0;
  uint8_t mes = 0, dia = 0;
  relogioDataDosDias(relogioDividirPorDefeito(utc, RELOGIO_SEGUNDOS_POR_DIA), ano, mes, dia);
  return utc >= relogioUltimoDomingoAUmaUtc(ano, 3) &&
         utc <  relogioUltimoDomingoAUmaUtc(ano, 10);
}

//  O desvio de inverno da região, em segundos. Continente e Madeira estão a
//  UTC+0, os Açores a UTC-1. O verão soma uma hora a todos.
static int64_t relogioDesvioDaRegiao(uint8_t regiao) {
  return (regiao == REGIAO_ACORES) ? -RELOGIO_SEGUNDOS_POR_HORA : 0;
}

//  O desvio da hora legal em relação ao UTC, em minutos, com sinal: o da região
//  mais a hora de verão. É o valor do "hora legal mudou".
static int32_t relogioDesvioEmMinutos(uint8_t regiao, bool verao) {
  return (int32_t)((relogioDesvioDaRegiao(regiao) +
                    (verao ? RELOGIO_SEGUNDOS_POR_HORA : 0)) / 60LL);
}

static const char* relogioNomeDaRegiao(uint8_t regiao) {
  switch (regiao) {
    case REGIAO_CONTINENTE: return "continente";
    case REGIAO_MADEIRA:    return "madeira";
    case REGIAO_ACORES:     return "acores";
    default:                return nullptr;
  }
}

// ---------------------------------------------------------------------------
//  Conversões — para quem chama, de qualquer tarefa
// ---------------------------------------------------------------------------

//  O UTC de um instante do sistema, em segundos. Zero sem hora, ou para o
//  instante zero, que é "sem valor" em todo o produto.
//
//  O instante pode ser negativo — uma leitura do contador anterior ao arranque
//  — e pode ser anterior ao carimbo. A divisão por defeito dá o segundo certo
//  nos dois casos.
int64_t relogioUtcDe(int64_t instanteEmMs) {
  if (instanteEmMs == 0) return 0;
  EstadoTempo tempo = {};   // existeHora falso até esta tarefa publicar
  relogioEstado.ler(tempo);
  if (!tempo.existeHora || tempo.utc == 0) return 0;
  return tempo.utc +
         relogioDividirPorDefeito(instanteEmMs - tempo.millisDoCarimbo, 1000LL);
}

//  O UTC de agora. Zero sem hora — quem grava tem de tratar o zero como "sem
//  hora válida", porque posição errada é pior do que registo em falta.
int64_t relogioAgora() { return relogioUtcDe(agoraEmMs()); }

//  UTC para hora legal, para QUALQUER instante, passado ou presente — não só o
//  "agora". É o que a erse usa para classificar uma medição pelo
//  instante em que foi feita, e o que a reconstrução vai usar para quartos de
//  há meses. Por isso não depende da bandeira de verão que o contador manda,
//  que só vale para o instante lido: sai da regra e do desvio da região.
//
//  Devolve falso enquanto não souber converter — UTC a zero, ou região ainda
//  por saber —, e quem chama trata isso como "sem hora legal". Nunca inventa.
//
//  Corre na tarefa de quem chama e não espera por nada: só lê a região, que é
//  um byte.
bool relogioParaHoraLegal(int64_t utc, HoraLegal& destino) {
  destino = HoraLegal{};
  if (utc <= 0) return false;

  const uint8_t regiao = relogioRegiao;
  if (regiao == RELOGIO_REGIAO_POR_SABER) return false;

  const bool    verao = relogioEstaEmHorarioDeVerao(utc);
  const int64_t legal = utc + relogioDesvioDaRegiao(regiao) +
                        (verao ? RELOGIO_SEGUNDOS_POR_HORA : 0);

  const int64_t dias     = relogioDividirPorDefeito(legal, RELOGIO_SEGUNDOS_POR_DIA);
  const int64_t segundos = legal - dias * RELOGIO_SEGUNDOS_POR_DIA;

  int64_t ano = 0;
  relogioDataDosDias(dias, ano, destino.mes, destino.dia);
  destino.ano         = (uint16_t)ano;
  destino.diaDaSemana = relogioDiaDaSemana(dias);
  destino.hora        = (uint8_t)(segundos / RELOGIO_SEGUNDOS_POR_HORA);
  destino.minuto      = (uint8_t)((segundos / 60LL) % 60LL);
  destino.segundo     = (uint8_t)(segundos % 60LL);
  destino.eVerao      = verao;
  return true;
}

//  As formas ISO 8601, a que qualquer programa lê sem ambiguidade. Devolvem
//  falso, e deixam o destino vazio, quando não há o que escrever.
//
//    UTC     "2026-10-10T18:27:03Z"
//    legal   "2026-10-10T19:27:03+01:00" — o desvio é o que desambigua a hora
//            repetida de outubro: uma hora depois da 01:30 de verão vem outra
//            01:30, esta com "+00:00".
bool relogioFormatarIsoUtc(int64_t utc, char* destino, size_t tamanho) {
  if (destino == nullptr || tamanho == 0) return false;
  destino[0] = '\0';
  if (utc <= 0) return false;

  const int64_t dias     = relogioDividirPorDefeito(utc, RELOGIO_SEGUNDOS_POR_DIA);
  const int64_t segundos = utc - dias * RELOGIO_SEGUNDOS_POR_DIA;
  int64_t ano = 0;
  uint8_t mes = 0, dia = 0;
  relogioDataDosDias(dias, ano, mes, dia);
  snprintf(destino, tamanho, "%04lld-%02u-%02uT%02u:%02u:%02uZ", (long long)ano,
           (unsigned)mes, (unsigned)dia,
           (unsigned)(segundos / RELOGIO_SEGUNDOS_POR_HORA),
           (unsigned)((segundos / 60LL) % 60LL), (unsigned)(segundos % 60LL));
  return true;
}

bool relogioFormatarIsoLegal(int64_t utc, char* destino, size_t tamanho) {
  if (destino == nullptr || tamanho == 0) return false;
  destino[0] = '\0';

  HoraLegal legal = {};
  if (!relogioParaHoraLegal(utc, legal)) return false;

  //  O desvio é o da região mais a hora de verão — o mesmo que a conversão
  //  acabou de aplicar.
  const int64_t desvio = relogioDesvioDaRegiao(relogioRegiao) +
                         (legal.eVerao ? RELOGIO_SEGUNDOS_POR_HORA : 0);
  const int64_t magnitude = (desvio < 0) ? -desvio : desvio;

  snprintf(destino, tamanho, "%04u-%02u-%02uT%02u:%02u:%02u%c%02u:%02u",
           (unsigned)legal.ano, (unsigned)legal.mes, (unsigned)legal.dia,
           (unsigned)legal.hora, (unsigned)legal.minuto, (unsigned)legal.segundo,
           (desvio < 0) ? '-' : '+',
           (unsigned)(magnitude / RELOGIO_SEGUNDOS_POR_HORA),
           (unsigned)((magnitude / 60LL) % 60LL));
  return true;
}

// ---------------------------------------------------------------------------
//  Funções internas — a leitura do contador
// ---------------------------------------------------------------------------

//  O valor do log de um campo recusado: deslocamento na trama × 100000 + valor
//  cru. A razão dos 100000, e não dos 1000 das tramas, está no vocabulario.h.
static int32_t relogioValorDoCampo(uint8_t deslocamento, uint16_t cru) {
  return (int32_t)deslocamento * 100000 + (int32_t)cru;
}

//  Verdadeiro se a leitura serve. Se não servir, diz no valorDoLog o primeiro
//  campo que falhou, pela ordem da trama — o primeiro é o que tem de se
//  perceber primeiro.
//
//  Os centésimos não se usam, mas conferem-se na mesma: um valor fora de 0..99
//  que não seja o "não especificado" é sinal de bytes trocados.
static bool relogioLeituraServe(const LeituraDoRelogio& r, int32_t& valorDoLog) {
  if (r.ano < 2000 || r.ano > 2099) {
    valorDoLog = relogioValorDoCampo(0, r.ano);
    return false;
  }
  if (r.mes < 1 || r.mes > 12) {
    valorDoLog = relogioValorDoCampo(2, r.mes);
    return false;
  }
  if (r.dia < 1 || r.dia > relogioDiasDoMes(r.ano, r.mes)) {
    valorDoLog = relogioValorDoCampo(3, r.dia);
    return false;
  }
  if (r.diaDaSemana < 1 || r.diaDaSemana > 7) {
    valorDoLog = relogioValorDoCampo(4, r.diaDaSemana);
    return false;
  }
  if (r.hora > 23) {
    valorDoLog = relogioValorDoCampo(5, r.hora);
    return false;
  }
  if (r.minuto > 59) {
    valorDoLog = relogioValorDoCampo(6, r.minuto);
    return false;
  }
  if (r.segundo > 59) {
    valorDoLog = relogioValorDoCampo(7, r.segundo);
    return false;
  }
  if (r.centesimos > 99 && r.centesimos != 0xFF) {
    valorDoLog = relogioValorDoCampo(8, r.centesimos);
    return false;
  }

  //  O 0xFF tem de se ver antes dos bits, porque também os tem todos ligados.
  if (r.estadoCru == 0xFF || (r.estadoCru & 0x03) != 0) {
    valorDoLog = relogioValorDoCampo(11, r.estadoCru);
    return false;
  }

  //  O dia da semana do contador é 1 = segunda .. 7 = domingo; o calculado é
  //  0 = domingo .. 6 = sábado.
  const uint8_t calculado = relogioDiaDaSemana(relogioDiasDesdeEpoca(r.ano, r.mes, r.dia));
  const uint8_t esperado  = (calculado == 0) ? 7 : calculado;
  if (r.diaDaSemana != esperado) {
    valorDoLog = relogioValorDoCampo(4, r.diaDaSemana);
    return false;
  }
  return true;
}

//  O UTC da leitura, em segundos, pelo bit de verão do contador e pela região.
static int64_t relogioUtcDaLeitura(const LeituraDoRelogio& r, bool verao, uint8_t regiao) {
  const int64_t legal = relogioDiasDesdeEpoca(r.ano, r.mes, r.dia) * RELOGIO_SEGUNDOS_POR_DIA +
                        (int64_t)r.hora * RELOGIO_SEGUNDOS_POR_HORA +
                        (int64_t)r.minuto * 60LL + (int64_t)r.segundo;
  return legal - relogioDesvioDaRegiao(regiao) - (verao ? RELOGIO_SEGUNDOS_POR_HORA : 0);
}

//  Pede o reinício por salto da hora, com a linha do salto para o arranque
//  seguinte, e marca quando se volta a pedir se ninguém o anunciar.
static void relogioPedirReinicio() {
  pedirReinicioComLog(REINICIO_POR_HORA, LOG_HORA_SALTOU, relogioSaltoQueReinicia);
  relogioProximoPedidoDeReinicioEm = agoraEmMs() + RELOGIO_INSISTENCIA_DO_REINICIO_MS;
}

//  Julga uma leitura nova e, se servir, estabelece ou acerta a hora. Devolve
//  se a leitura confirma a hora: falso se foi recusada, e falso também se
//  trouxe um salto que pede reinício — aí a leitura é boa, mas a hora que fica
//  é a antiga, e essa não está confirmada.
//
//  A HORA FICA ANCORADA NUM SEGUNDO INTEIRO PERTO DE AGORA: o utc da leitura
//  mais os segundos inteiros da idade dela, carimbado com o instante desse
//  segundo. O par fica exato, e o carimbo é um instante do sistema mesmo
//  quando a leitura é anterior ao arranque.
static bool relogioTratarLeitura(const LeituraDoRelogio& r) {
  int32_t valorDoLog = 0;
  if (!relogioLeituraServe(r, valorDoLog)) {
    if (!relogioHaCampoInvalido || valorDoLog != relogioUltimoInvalido) {
      registarLog(LOG_AVISO, LOG_CAMPO_DO_RELOGIO_INVALIDO, valorDoLog);
    }
    relogioHaCampoInvalido = true;
    relogioUltimoInvalido  = valorDoLog;
    relogioRecusadas++;
    return false;
  }
  relogioHaCampoInvalido = false;

  const bool    veraoDoContador = (r.estadoCru & 0x80) != 0;
  const int64_t utcDaLeitura    = relogioUtcDaLeitura(r, veraoDoContador, relogioRegiao);

  //  A guarda da mudança de hora. Na primeira leitura não há com que comparar.
  if (relogioAtual.existeHora &&
      veraoDoContador != relogioEstaEmHorarioDeVerao(utcDaLeitura)) {
    if (!relogioVeraoDivergia) {
      registarLog(LOG_AVISO, LOG_VERAO_DIVERGE_DA_REGRA, veraoDoContador ? 1 : 0);
    }
    relogioVeraoDivergia = true;
    relogioRecusadas++;
    return false;
  }
  relogioVeraoDivergia = false;

  const int64_t segundosDeIdade =
      relogioDividirPorDefeito(agoraEmMs() - r.instanteEmMs, 1000LL);
  const int64_t utcAncora     = utcDaLeitura + segundosDeIdade;
  const int64_t carimboAncora = r.instanteEmMs + segundosDeIdade * 1000LL;

  if (!relogioAtual.existeHora) {
    relogioAtual.utc             = utcAncora;
    relogioAtual.millisDoCarimbo = carimboAncora;
    relogioAtual.existeHora      = true;
    //  int32_t por ser o valor de um log: cabe até 2038, ver o vocabulario.h.
    registarLog(LOG_NOTA, LOG_HORA_ESTABELECIDA, (int32_t)utcAncora);
  } else {
    //  Em milissegundos: o UTC que a leitura diz, contra o que a hora em curso
    //  previa para o mesmo instante. Positivo é o contador adiantado.
    const int64_t previstoMs = relogioAtual.utc * 1000LL +
                               (r.instanteEmMs - relogioAtual.millisDoCarimbo);
    const int64_t erroMs = utcDaLeitura * 1000LL - previstoMs;

    int64_t paraOLog = erroMs;
    if (paraOLog >  RELOGIO_TETO_DO_LOG) paraOLog =  RELOGIO_TETO_DO_LOG;
    if (paraOLog < -RELOGIO_TETO_DO_LOG) paraOLog = -RELOGIO_TETO_DO_LOG;

    //  A hora interna do contador foi mudada: fica a antiga e pede-se o
    //  reinício.
    if (erroMs > RELOGIO_SALTO_QUE_REINICIA_MS || erroMs < -RELOGIO_SALTO_QUE_REINICIA_MS) {
      registarLog(LOG_AVISO, LOG_HORA_SALTOU, (int32_t)paraOLog);
      relogioAceites++;
      relogioSaltoQueReinicia = (int32_t)paraOLog;
      relogioReinicioPedido   = true;   // depois do salto
      relogioPedirReinicio();
      return false;
    }

    if (erroMs > RELOGIO_BANDA_MORTA_MS || erroMs < -RELOGIO_BANDA_MORTA_MS) {
      relogioAtual.utc            = utcAncora;
      relogioAtual.millisDoCarimbo = carimboAncora;
      relogioHouveCorrecao         = true;
      relogioUltimaCorrecaoMs      = (int32_t)paraOLog;
      registarLog(LOG_AVISO, LOG_HORA_SALTOU, (int32_t)paraOLog);
    }
  }

  //  A mudança de hora do contador: o bit de verão virou desde a última
  //  leitura aceite. Só depois de a leitura estar aceite, para uma leitura
  //  recusada ou um salto não contarem como mudança.
  if (relogioTemVeraoAceite && veraoDoContador != relogioVeraoAceite) {
    registarLog(LOG_EVENTO, LOG_HORA_LEGAL_MUDOU,
                relogioDesvioEmMinutos(relogioRegiao, veraoDoContador));
  }
  relogioTemVeraoAceite = true;
  relogioVeraoAceite    = veraoDoContador;

  relogioAtual.millisDaUltimaSincronizacao = r.instanteEmMs;
  relogioAceites++;
  return true;
}

//  A região, enquanto não se souber. A configuração pode publicar depois de
//  esta tarefa nascer, e sem região não se converte nada.
static void relogioAprenderRegiao() {
  if (relogioRegiao != RELOGIO_REGIAO_POR_SABER) return;

  EstadoConfiguracao configuracao = {};   // estaPublicada falso até publicar
  configuracaoLer(configuracao);
  if (!configuracao.estaPublicada) return;
  relogioRegiao = (uint8_t)configuracao.regiao;
}

//  Uma passagem: lê a leitura do relógio, julga-a se for nova, e decide se a
//  hora está confirmada. Sem região não se julga nada — a leitura fica para a
//  passagem seguinte, porque o UTC depende dela.
//
//  Com o reinício pedido por salto não se julga leitura nenhuma: a hora antiga
//  segue pelo cristal, sem confirmação, até ao corte.
static void relogioPassagem() {
  if (relogioReinicioPedido && !vaiReiniciar() &&
      agoraEmMs() >= relogioProximoPedidoDeReinicioEm) {
    relogioPedirReinicio();
  }

  LeituraDoRelogio leitura = {};
  const bool temLeitura = !relogioReinicioPedido && codecMundoObterRelogio(leitura);

  bool confirmada = false;
  if (temLeitura) {
    if (relogioTemLeituraTratada && leitura.instanteEmMs == relogioInstanteTratado) {
      confirmada = relogioUltimaAceite;
    } else if (relogioRegiao != RELOGIO_REGIAO_POR_SABER) {
      relogioTemLeituraTratada = true;
      relogioInstanteTratado   = leitura.instanteEmMs;
      relogioUltimaAceite      = relogioTratarLeitura(leitura);
      confirmada               = relogioUltimaAceite;
    }
  }

  //  As transições da confirmação. A primeira de todas não se diz: é o
  //  "hora estabelecida" que a conta.
  const int64_t agora = agoraEmMs();
  if (confirmada && !relogioAtual.estaConfirmada) {
    if (relogioJaEsteveConfirmada) {
      registarLog(LOG_NOTA, LOG_HORA_CONFIRMADA,
                  (int32_t)((agora - relogioPerdeuConfirmacaoEm) / 1000LL));
    }
    relogioJaEsteveConfirmada = true;
  } else if (!confirmada && relogioAtual.estaConfirmada) {
    registarLog(LOG_AVISO, LOG_HORA_SEM_CONFIRMACAO, 0);
    relogioPerdeuConfirmacaoEm = agora;
  }
  relogioAtual.estaConfirmada = confirmada;

  relogioPublicar(relogioAtual);
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void relogioTarefa(void* /*parametro*/) {
  for (;;) {
    relogioAprenderRegiao();
    relogioPassagem();
    vTaskDelay(pdMS_TO_TICKS(RELOGIO_CADENCIA_MS));
  }
}

// ---------------------------------------------------------------------------
//  Diagnóstico — o que esta tarefa mostra de si
// ---------------------------------------------------------------------------

//  Um UTC em texto, pelas contas desta tarefa: "2026-10-08 10:38:29 UTC".
static void relogioFormatarUtc(int64_t utc, char* destino, size_t tamanho) {
  const int64_t dias     = relogioDividirPorDefeito(utc, RELOGIO_SEGUNDOS_POR_DIA);
  const int64_t segundos = utc - dias * RELOGIO_SEGUNDOS_POR_DIA;
  int64_t ano = 0;
  uint8_t mes = 0, dia = 0;
  relogioDataDosDias(dias, ano, mes, dia);
  snprintf(destino, tamanho, "%04lld-%02u-%02u %02u:%02u:%02u UTC", (long long)ano,
           (unsigned)mes, (unsigned)dia,
           (unsigned)(segundos / RELOGIO_SEGUNDOS_POR_HORA),
           (unsigned)((segundos / 60LL) % 60LL), (unsigned)(segundos % 60LL));
}

static const char* relogioNomeDoDia(uint8_t diaDaSemana) {
  static const char* const NOMES[7] = {"dom", "seg", "ter", "qua", "qui", "sex", "sab"};
  return (diaDaSemana < 7) ? NOMES[diaDaSemana] : "?";
}

//  A hora de agora, para a API e o ecrã, na forma ISO: a legal com o desvio.
//  Sem hora, as duas ficam vazias; sem região, só a legal. Não têm idade: são
//  a hora deste instante.
static constexpr DescritorDeCampo RELOGIO_CAMPOS[] = {
    {"hora legal", "Hora legal", MOSTRAR_NA_API_E_NO_ECRA, FORMA_TEXTO, 0, ""},
    {"hora utc",   "Hora UTC",   MOSTRAR_NA_API_E_NO_ECRA, FORMA_TEXTO, 0, ""}};

static_assert(nomesCabem(RELOGIO_CAMPOS),
              "uma chave do relogio passa do LARGURA_DO_NOME (vocabulario.h)");

void relogioMostrar(Escritor& e) {
  diagnosticoDaTarefa(e, relogioHandle, PILHA_DO_RELOGIO);

  const int64_t agora = relogioAgora();
  char legal[TAMANHO_DO_TEXTO_DA_GRANDEZA];
  char utc[TAMANHO_DO_TEXTO_DA_GRANDEZA];
  mostrarCampo(e, RELOGIO_CAMPOS[0], relogioFormatarIsoLegal(agora, legal, sizeof(legal)),
               agora, legal, 0);
  mostrarCampo(e, RELOGIO_CAMPOS[1], relogioFormatarIsoUtc(agora, utc, sizeof(utc)), agora,
               utc, 0);

  EstadoTempo t = {};
  relogioLer(t);
  escreverBooleano(e, "existe hora", t.existeHora);
  escreverBooleano(e, "confirmada", t.estaConfirmada);

  const char* regiao = relogioNomeDaRegiao(relogioRegiao);
  if (regiao != nullptr) escreverTexto(e, "regiao", regiao);
  else                   escreverAusente(e, "regiao");

  //  O dia da semana e se é verão, que a forma ISO não diz.
  HoraLegal agoraLegal = {};
  if (agora != 0 && relogioParaHoraLegal(agora, agoraLegal)) {
    char texto[24];
    snprintf(texto, sizeof(texto), "%s, %s", relogioNomeDoDia(agoraLegal.diaDaSemana),
             agoraLegal.eVerao ? "verao" : "inverno");
    escreverTexto(e, "dia e epoca", texto);
  } else {
    escreverAusente(e, "dia e epoca");
  }
  if (agora != 0) escreverInteiro(e, "utc (s)", agora);
  else            escreverAusente(e, "utc (s)");

  if (t.millisDaUltimaSincronizacao != 0) {
    char idade[LARGURA_DA_DURACAO];
    formatarDuracao(agoraEmMs() - t.millisDaUltimaSincronizacao, idade, sizeof(idade));
    escreverTexto(e, "ultima sincronizacao ha", idade);
  } else {
    escreverAusente(e, "ultima sincronizacao ha");
  }

  //  Lidos de outra tarefa: 32 bits, ou um bool, leem-se de uma vez.
  escreverInteiro(e, "leituras aceites", (int64_t)relogioAceites);
  escreverInteiro(e, "leituras recusadas", (int64_t)relogioRecusadas);
  if (relogioHaCampoInvalido) {
    escreverInteiro(e, "ultimo campo recusado", (int64_t)relogioUltimoInvalido);
  } else {
    escreverAusente(e, "ultimo campo recusado");
  }
  escreverBooleano(e, "verao diverge da regra", relogioVeraoDivergia);
  if (relogioHouveCorrecao) {
    escreverInteiro(e, "ultima correcao (ms)", (int64_t)relogioUltimaCorrecaoMs);
  } else {
    escreverAusente(e, "ultima correcao (ms)");
  }
  escreverInteiro(e, "banda morta (ms)", RELOGIO_BANDA_MORTA_MS);
  escreverInteiro(e, "salto que reinicia (ms)", RELOGIO_SALTO_QUE_REINICIA_MS);

  //  O salto pediu o reinício: a hora é a antiga e o produto vai reiniciar. Um
  //  "falso" que dure mais de 30 s é o pedido a perder-se.
  if (relogioReinicioPedido) {
    escreverInteiro(e, "salto que pediu reinicio (ms)", (int64_t)relogioSaltoQueReinicia);
    escreverBooleano(e, "reinicio anunciado", vaiReiniciar());
  }
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  O texto que a logs mostra ao lado do valor cru. Registam-se no criar, mais
//  abaixo. São puros: só o valor, sem estados nem trancas, porque correm na
//  tarefa de quem pede a lista. Sem acentos, que isto sai pela série.

//  O UTC chega como int32_t, por ser o valor de um log. Lê-se SEM SINAL: o
//  corte do int64_t para int32_t guarda os 32 bits de baixo, e lidos assim dão
//  a data certa até 2106 — muito para lá dos 2038 em que o valor passa a
//  negativo.
static void relogioTraduzirUtc(int32_t valor, char* destino, size_t tamanho) {
  relogioFormatarUtc((int64_t)(uint32_t)valor, destino, tamanho);
}

//  Positivo é o contador adiantado em relação ao que se previa.
static void relogioTraduzirSalto(int32_t valor, char* destino, size_t tamanho) {
  char duracao[LARGURA_DA_DURACAO];
  formatarDuracao((int64_t)valor, duracao, sizeof(duracao));
  snprintf(destino, tamanho, "contador %s %s", valor >= 0 ? "adiantado" : "atrasado",
           duracao);
}

static void relogioTraduzirSemConfirmacao(int32_t valor, char* destino, size_t tamanho) {
  char duracao[LARGURA_DA_DURACAO];
  formatarDuracao((int64_t)valor * 1000LL, duracao, sizeof(duracao));
  snprintf(destino, tamanho, "sem confirmacao durante %s", duracao);
}

//  Os nomes dos campos pelo deslocamento na trama dos doze bytes.
static const char* relogioNomeDoCampo(uint8_t deslocamento) {
  switch (deslocamento) {
    case 0:  return "ano";
    case 2:  return "mes";
    case 3:  return "dia";
    case 4:  return "dia da semana";
    case 5:  return "hora";
    case 6:  return "minuto";
    case 7:  return "segundo";
    case 8:  return "centesimos";
    case 9:  return "desvio";
    case 11: return "estado";
    default: return "?";
  }
}

//  deslocamento × 100000 + cru: "500255" é a hora a chegar como 0xFF.
static void relogioTraduzirCampo(int32_t valor, char* destino, size_t tamanho) {
  const uint8_t deslocamento = (uint8_t)(valor / 100000);
  const long    cru          = (long)(valor % 100000);
  snprintf(destino, tamanho, "%s (@%u) = %ld (0x%lX)", relogioNomeDoCampo(deslocamento),
           (unsigned)deslocamento, cru, (unsigned long)cru);
}

static void relogioTraduzirVerao(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "o contador diz %s", valor != 0 ? "verao" : "inverno");
}

//  O desvio novo em minutos, com sinal: 60 sai "passou a UTC+01:00". Verão ou
//  inverno não se diz, porque o mesmo desvio é verão numa região e inverno
//  noutra — os Açores no verão estão a UTC+00:00, como o continente no inverno.
static void relogioTraduzirHoraLegal(int32_t valor, char* destino, size_t tamanho) {
  const long magnitude = (valor < 0) ? -(long)valor : (long)valor;
  snprintf(destino, tamanho, "passou a UTC%c%02ld:%02ld", (valor < 0) ? '-' : '+',
           magnitude / 60L, magnitude % 60L);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void relogioCriar() {
  relogioEstado.iniciar();

  logsRegistarTradutor(LOG_HORA_ESTABELECIDA,         relogioTraduzirUtc);
  logsRegistarTradutor(LOG_HORA_SALTOU,               relogioTraduzirSalto);
  logsRegistarTradutor(LOG_HORA_CONFIRMADA,           relogioTraduzirSemConfirmacao);
  logsRegistarTradutor(LOG_CAMPO_DO_RELOGIO_INVALIDO, relogioTraduzirCampo);
  logsRegistarTradutor(LOG_VERAO_DIVERGE_DA_REGRA,    relogioTraduzirVerao);
  logsRegistarTradutor(LOG_HORA_LEGAL_MUDOU,          relogioTraduzirHoraLegal);

  xTaskCreatePinnedToCore(relogioTarefa, "relogio", PILHA_DO_RELOGIO, nullptr,
                          PRIORIDADE_DO_RELOGIO, &relogioHandle, NUCLEO_DO_RELOGIO);
}
