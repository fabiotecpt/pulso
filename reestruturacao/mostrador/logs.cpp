// ============================================================================
//  logs.cpp — O registo de eventos
//
//  PAPEL
//    A primeira a nascer, e a única que não pode esperar por condição nenhuma:
//    as falhas do arranque têm de ter para onde ir.
//
//  AS TRÊS PEÇAS
//
//    tarefas ──► FILA ──► tarefa logs ──► ANEL ──► gravação ──► FICHEIROS
//                64       (carimba a      128                    16 × 16 KB
//                         hora, funde)
//
//    A FILA é a sala de espera: quem regista entrega e continua, sem esperar
//    por ninguém. Cheia, a mensagem perde-se e conta-se, e no fim da rajada
//    regista-se quantas se perderam.
//    O ANEL guarda as últimas entradas, já carimbadas e fundidas: é o que
//    ainda não foi para a flash, e é de onde se grava.
//    OS FICHEIROS são o histórico, com várias sessões; não se perdem quando
//    falta a energia.
//
//  NÃO ESCREVE NA SÉRIE. Quem quer ver pede, pela logsPercorrer: a porta série
//  não se enche sem se pedir, e a consola nunca apanha uma linha de log a cair
//  no meio de uma tabela.
//
//  LÊ
//    a relogio, pela relogioUtcDe, para carimbar com o UTC quando já o houver;
//    o armazenamento, só até a montagem da flash estar decidida;
//    o sistema, pelo vaiReiniciar(), para gravar antes de o produto cair.
//
//  O FUNDIR. Uma mensagem igual à última entrada — o mesmo código, valor e
//  nível —, a menos de dez minutos dela, funde-se nela: a entrada diz quantas
//  vezes foi e quando foi a última. SÓ ENQUANTO A ÚLTIMA NÃO ESTIVER GRAVADA:
//  um ficheiro só cresce, e uma entrada lá dentro não se corrige. Depois de
//  gravada, a repetição começa uma entrada nova, e as duas linhas são verdade.
//
//  A GRAVAÇÃO. O que gasta a flash é cada fecho, e não os bytes que ele leva;
//  por isso grava-se aos lotes, de uma vez. A FALHA e o EVENTO gravam logo,
//  levando atrás tudo o que estava pendente — é nessas linhas de antes que
//  costuma estar a explicação. O resto grava-se de trinta em trinta minutos,
//  mais cedo se o anel estiver a encher, e antes de o produto reiniciar.
//
//  OS FICHEIROS são "/logs-NNNNNN.bin", pelas funções de ficheiro do
//  armazenamento, que é o dono da flash; o conteúdo e a rotação são daqui.
//  RODAM SÓ POR TAMANHO: dezasseis de dezasseis quilobytes, e quando nasce o
//  décimo sétimo sai o mais antigo. Não rodam por dia, porque sem hora não há
//  dia; nem por sessão, porque num ciclo de reinícios a rotação deitava fora a
//  sessão onde tudo começou. A sessão vai dentro de cada registo.
//
//  A SESSÃO é o número do arranque, contado nos próprios ficheiros: a do último
//  registo gravado, mais um. Sobrevive à falta de energia, que é o que o
//  contador de arranques da memória RTC não faz.
//
//  O FORMATO, big-endian, à mão — nunca o memcpy da estrutura, que tem
//  enchimento e depende do compilador:
//
//    cabeçalho, 16 B   assinatura "LG" 2 · versão do formato 1 · tamanho do
//                      registo 1 · número do ficheiro 4 · reserva 8 a zero
//    registo, 32 B     millis 8 · utc 8 · valor 4 · código 2 · repetições 2 ·
//                      nível 1 · sessão 4 · reserva 3 a zero
//
//  Um ficheiro cujo cabeçalho não bata — só um de outro formato — não se lê
//  nem se toca; a rotação leva-o.
//
//  CADÊNCIA. Dorme na fila: uma mensagem acorda a tarefa no instante em que
//  chega. Com a fila vazia, acorda de segundo a segundo para ver se é altura
//  de gravar.
// ============================================================================

#include <esp_heap_caps.h>

#include "logs.h"
#include "armazenamento.h"
#include "registo.h"
#include "relogio.h"
#include "sistema.h"
#include "valores.h"
#include "rotas.h"

#define LISTA_DADOS     "logs_dados.h"
#define ESTADO          EstadoLogs
#define NOME_DA_TAREFA  "logs"
#define BLOCO_DA_TAREFA BLOCO_DOS_LOGS
#include "gerar_tabela.h"

static TaskHandle_t logsHandle = nullptr;

//  O que causa descartes não é a tarefa ser lenta: é uma rajada trazer mais
//  mensagens do que os lugares antes de a tarefa ser escalonada. São 2 KB.
static const uint8_t  LOGS_LUGARES_DA_FILA = 64;

//  Quantas entradas o anel guarda: 4 KB, na RAM interna.
static const uint16_t LOGS_TAMANHO_DO_ANEL = 128;

//  Quanto tempo pode passar entre duas ocorrências iguais para ainda serem a
//  mesma coisa. Dez minutos, porque uma religação de rede que insista de minuto
//  a minuto tem de se fundir numa entrada só; e não mais, para uma entrada
//  não juntar o que aconteceu de manhã com o que aconteceu à noite.
static const int64_t  LOGS_JANELA_DE_FUSAO_MS = 10LL * 60LL * 1000LL;

//  A espera máxima na fila vazia: é também de quanto em quanto tempo se vê se
//  é altura de gravar, e se publica o estado.
static const int64_t  LOGS_CADENCIA_MS = 1000LL;

// --- a gravação --------------------------------------------------------------

//  A cadência normal: no máximo 48 fechos por dia, além dos imediatos.
static const int64_t  LOGS_INTERVALO_NORMAL_MS = 30LL * 60LL * 1000LL;

//  Com três quartos do anel por gravar, grava-se já: só uma gravação falhada
//  deixa entradas saírem do anel antes de chegarem à flash.
static const uint16_t LOGS_POR_GRAVAR_PARA_ADIANTAR = LOGS_TAMANHO_DO_ANEL * 3 / 4;

//  O mínimo entre duas gravações imediatas. Nenhum caso real chega lá; só
//  trava uma avalanche de FALHAs diferentes umas das outras.
static const int64_t  LOGS_INTERVALO_MINIMO_IMEDIATO_MS = 1000LL;

//  Uma FALHA costuma vir no meio de uma rajada, e as linhas que vêm logo a
//  seguir também interessam. Grava-se quando a fila esvazia, ou ao fim disto.
static const int64_t  LOGS_ESPERA_PELA_RAJADA_MS = 1000LL;

// --- os ficheiros --------------------------------------------------------------

//  Dezasseis de dezasseis quilobytes: 256 KB ao todo, cerca de oito mil
//  entradas. Cada rotação perde um dezasseis avos do histórico.
static const uint16_t LOGS_REGISTOS_POR_FICHEIRO = 512;
static const uint8_t  LOGS_NUMERO_DE_FICHEIROS   = 16;

static const uint8_t  LOGS_TAMANHO_DO_REGISTO    = 32;
static const uint8_t  LOGS_TAMANHO_DO_CABECALHO  = 16;
static const uint16_t LOGS_ASSINATURA            = 0x4C47;   // "LG"

//  A 2: o formato do projeto antigo era a 1, com uma marca de atualização que
//  este já não tem. Um ficheiro desses não se lê, e a rotação leva-o.
static const uint8_t  LOGS_VERSAO_DO_FORMATO     = 2;

//  "/logs-000001.bin" são dezasseis caracteres.
static const uint8_t  LOGS_TAMANHO_DO_NOME       = 24;

//  Quantos registos se leem de cada vez, de trás para a frente, ao percorrer o
//  histórico. Vivem na pilha de quem pede: 512 B.
static const uint8_t  LOGS_REGISTOS_POR_LEITURA  = 16;

static_assert(LOGS_TAMANHO_DO_REGISTO == 32, "o registo dos logs tem 32 B");
static_assert(LOGS_TAMANHO_DO_CABECALHO <= LOGS_TAMANHO_DO_REGISTO,
              "o cabeçalho tem de caber por cima de um registo já escrito");

// ---------------------------------------------------------------------------
//  Privado
// ---------------------------------------------------------------------------

static QueueHandle_t     logsFila   = nullptr;
static SemaphoreHandle_t logsTranca = nullptr;

//  UM LUGAR POR CÓDIGO COM NOME, na posição do nome dele na
//  NOMES_DOS_CODIGOS_DE_LOG: o tamanho é o da tabela dos nomes, dado pelo
//  compilador, e nunca falta lugar. Os códigos vão até aos milhares, um bloco
//  de cem por tarefa, e por isso não se indexa pelo código. Escreve-se só no
//  setup(), antes de alguém pedir uma lista.
static TradutorDeValorDeLog logsTradutores[NUMERO_DE_NOMES_DE_CODIGOS_DE_LOG];

//  Somado na tarefa de quem regista, com a fila cheia: atómico, porque duas
//  tarefas a descartar ao mesmo tempo perdiam contagem.
static uint32_t logsDescartadas         = 0;
static uint32_t logsDescartesJaAvisados = 0;   // só da tarefa

// --- o anel e o que o liga aos ficheiros ----------------------------------------
//  Escrito pela tarefa, lido por quem percorre o histórico: passa todo pela
//  logsTranca, e lê-se junto, num retrato só.
//
//  As entradas contam-se pelo total desde o arranque: a entrada k vive em
//  logsAnel[k % LOGS_TAMANHO_DO_ANEL] enquanto o total não passar dela mais de
//  LOGS_TAMANHO_DO_ANEL. As abaixo de logsGravadas já estão nos ficheiros; as
//  abaixo de logsCongeladas estão gravadas ou a meio de se gravar, e já não se
//  fundem.
static MensagemDeLog logsAnel[LOGS_TAMANHO_DO_ANEL];
static uint32_t      logsTotal           = 0;
static uint32_t      logsGravadas        = 0;
static uint32_t      logsCongeladas      = 0;
static uint32_t      logsSessao          = 0;   // 0 = ainda não se sabe
static uint32_t      logsFicheiroAtual   = 0;   // 0 = nenhum
static uint16_t      logsRegistosNoAtual = 0;
static uint32_t      logsMenorFicheiro   = 0;   // 0 = nenhum

//  Escritos só pela tarefa. Lidos de fora sem tranca: são bool, e só passam
//  de falso a verdadeiro uma vez.
static volatile bool logsFlashDecidida = false;
static volatile bool logsComFlash      = false;

//  Só da tarefa.
static bool    logsGravacaoImediataPedida = false;
static int64_t logsPedidoImediatoEmMs     = 0;
static int64_t logsUltimaTentativaEmMs    = 0;
static int64_t logsProximaGravacaoEmMs    = 0;
static bool    logsUltimaGravacaoFalhou   = false;

//  O cabeçalho do ficheiro em curso não bateu: o lote seguinte abre outro.
static bool    logsMudarDeFicheiro        = false;

//  O lote: o cabeçalho e o anel inteiro. Em PSRAM.
static uint8_t*     logsLote = nullptr;
static const size_t LOGS_TAMANHO_DO_LOTE =
    LOGS_TAMANHO_DO_CABECALHO + (size_t)LOGS_TAMANHO_DO_ANEL * LOGS_TAMANHO_DO_REGISTO;

// ---------------------------------------------------------------------------
//  O estado
// ---------------------------------------------------------------------------
//  Monta-se aqui e publica-se inteiro em cada passagem. Só esta tarefa lhe
//  toca, a não ser no logsIniciar(), antes de ela existir.
static EstadoLogs logsTrabalho;

void logsLer(EstadoLogs& destino) { estadoDaTarefa.ler(destino); }

void logsConsultar(void (*funcao)(const EstadoLogs& estado, void* contexto), void* contexto) {
  estadoDaTarefa.consultar([&](const EstadoLogs& estado) { funcao(estado, contexto); });
}

// ---------------------------------------------------------------------------
//  Entregar — corre na tarefa de quem regista
// ---------------------------------------------------------------------------

void registarLog(NivelDeLog nivel, uint16_t codigo, int32_t valor) {
  if (logsFila == nullptr) return;

  MensagemDeLog mensagem;
  mensagem.millisDoEvento = agoraEmMs();
  mensagem.utcDoEvento    = 0;   // carimba-o a tarefa
  mensagem.valor          = valor;
  mensagem.sessao         = 0;   // idem, quando a souber
  mensagem.codigo         = codigo;
  mensagem.repeticoes     = 0;
  mensagem.nivel          = nivel;

  if (xQueueSend(logsFila, &mensagem, 0) != pdTRUE) {
    __atomic_fetch_add(&logsDescartadas, 1u, __ATOMIC_RELAXED);
  }
}

// ---------------------------------------------------------------------------
//  Tradutores e nomes
// ---------------------------------------------------------------------------

static TradutorDeValorDeLog logsTradutorDe(uint16_t codigo) {
  const int16_t posicao = posicaoDoNomeDoCodigoDeLog(codigo);
  return (posicao >= 0) ? logsTradutores[posicao] : nullptr;
}

bool logsRegistarTradutor(uint16_t codigo, TradutorDeValorDeLog tradutor) {
  const int16_t posicao = posicaoDoNomeDoCodigoDeLog(codigo);
  if (tradutor == nullptr || posicao < 0 || logsTradutores[posicao] != nullptr) {
    registarLog(LOG_AVISO, LOG_TRADUTOR_RECUSADO, (int32_t)codigo);
    return false;
  }
  logsTradutores[posicao] = tradutor;
  return true;
}

static const char* logsNomeDoNivel(NivelDeLog nivel) {
  switch (nivel) {
    case LOG_DETALHE: return "DETALHE";
    case LOG_NOTA:    return "NOTA";
    case LOG_AVISO:   return "AVISO";
    case LOG_FALHA:   return "FALHA";
    case LOG_EVENTO:  return "EVENTO";
  }
  return "?";
}

static const char* logsNomeDoCodigo(uint16_t codigo) {
  const int16_t posicao = posicaoDoNomeDoCodigoDeLog(codigo);
  return (posicao >= 0) ? NOMES_DOS_CODIGOS_DE_LOG[posicao].nome : "";
}

// ---------------------------------------------------------------------------
//  Formatar
// ---------------------------------------------------------------------------

//  A tradução sai sempre com a primeira letra em maiúscula, seja qual for o
//  tradutor: a regra vive aqui, num sítio só. Cobre as minúsculas ASCII e as
//  acentuadas do português em UTF-8 (à, á, â, ã, ç, é, ê, í, ó, ô, õ, ú).
static void logsMaiusculaInicial(char* texto) {
  unsigned char* u = reinterpret_cast<unsigned char*>(texto);
  if (u[0] >= 'a' && u[0] <= 'z') {
    u[0] = (unsigned char)(u[0] - ('a' - 'A'));
  } else if (u[0] == 0xC3 && u[1] >= 0xA0 && u[1] <= 0xBE && u[1] != 0xB7) {
    u[1] = (unsigned char)(u[1] - 0x20);
  }
}

void logsFormatarMensagem(const MensagemDeLog& mensagem, char* tempos, size_t tamanhoDosTempos,
                          char* texto, size_t tamanhoDoTexto) {
  //  A hora legal do evento, com o desvio; sem região, a UTC com o "Z", e sem
  //  hora, em branco. Completa-se com espaços até LARGURA_DA_HORA_LEGAL, para
  //  as colunas ficarem alinhadas. Não leva milissegundos: o UTC é em segundos,
  //  e os milissegundos verdadeiros estão na duração.
  if (tempos != nullptr && tamanhoDosTempos > 0) {
    char hora[TAMANHO_DA_HORA_ISO] = "";
    if (mensagem.utcDoEvento != 0 &&
        !relogioFormatarIsoLegal(mensagem.utcDoEvento, hora, sizeof(hora))) {
      relogioFormatarIsoUtc(mensagem.utcDoEvento, hora, sizeof(hora));
    }
    char duracao[LARGURA_DA_DURACAO];
    formatarDuracao(mensagem.millisDoEvento, duracao, sizeof(duracao));
    snprintf(tempos, tamanhoDosTempos, "[%-*s] [%s]", (int)LARGURA_DA_HORA_LEGAL, hora, duracao);
  }

  if (texto == nullptr || tamanhoDoTexto == 0) return;

  char traducao[96] = "";
  const TradutorDeValorDeLog tradutor = logsTradutorDe(mensagem.codigo);
  if (tradutor != nullptr) tradutor(mensagem.valor, traducao, sizeof(traducao));
  logsMaiusculaInicial(traducao);

  char repeticoes[16] = "";
  if (mensagem.repeticoes > 0) {
    snprintf(repeticoes, sizeof(repeticoes), " (×%u)", (unsigned)mensagem.repeticoes + 1u);
  }

  //  Com tradução, sai só a tradução: o valor cru repetia o mesmo que ela diz.
  //  Sem tradutor, ou com a tradução vazia, sai o valor cru; e um código sem
  //  tradutor com o valor a zero é um código sem valor, e sai só o nome.
  if (traducao[0] != '\0') {
    snprintf(texto, tamanhoDoTexto, "%-7s %4u %s — %s%s", logsNomeDoNivel(mensagem.nivel),
             (unsigned)mensagem.codigo, logsNomeDoCodigo(mensagem.codigo), traducao, repeticoes);
  } else if (tradutor == nullptr && mensagem.valor == 0) {
    snprintf(texto, tamanhoDoTexto, "%-7s %4u %s%s", logsNomeDoNivel(mensagem.nivel),
             (unsigned)mensagem.codigo, logsNomeDoCodigo(mensagem.codigo), repeticoes);
  } else {
    snprintf(texto, tamanhoDoTexto, "%-7s %4u %s: %ld%s", logsNomeDoNivel(mensagem.nivel),
             (unsigned)mensagem.codigo, logsNomeDoCodigo(mensagem.codigo), (long)mensagem.valor,
             repeticoes);
  }
}

// ---------------------------------------------------------------------------
//  O anel
// ---------------------------------------------------------------------------

//  O UTC do momento em que o evento ACONTECEU, e não daquele em que a tarefa o
//  tirou da fila. Sem hora fica a zero PARA SEMPRE: quando a hora chegar não
//  se volta atrás a carimbar o que já lá está, porque não havia hora.
static void logsCarimbar(MensagemDeLog& mensagem) {
  int64_t utc = 0;
  if (!relogioUtcDe(mensagem.millisDoEvento, utc) || utc <= 0) utc = 0;
  mensagem.utcDoEvento = utc;
}

//  Guarda no anel, fundindo a repetição. É o ÚNICO sítio que escreve no anel,
//  e corre sempre na tarefa logs.
//
//  A fusão é entre mensagens SEGUIDAS, à maneira do syslog: se entre duas
//  iguais entrar uma diferente, nasce entrada nova.
//
//  Uma FALHA ou um EVENTO pedem gravação imediata — mas só como entrada NOVA.
//  Uma repetição fundida não pede: uma FALHA a repetir-se de segundo a
//  segundo fazia um fecho por segundo.
static void logsGuardar(const MensagemDeLog& mensagem) {
  xSemaphoreTake(logsTranca, portMAX_DELAY);

  if (logsTotal > 0 && logsTotal - 1 >= logsCongeladas) {
    MensagemDeLog& ultima = logsAnel[(logsTotal - 1) % LOGS_TAMANHO_DO_ANEL];
    //  Entram por ordem de chegada: a última é sempre mais antiga.
    const int64_t decorrido = mensagem.millisDoEvento - ultima.millisDoEvento;
    if (ultima.codigo == mensagem.codigo && ultima.valor == mensagem.valor &&
        ultima.nivel == mensagem.nivel && decorrido <= LOGS_JANELA_DE_FUSAO_MS &&
        ultima.repeticoes < 0xFFFF) {
      ultima.repeticoes++;
      ultima.millisDoEvento = mensagem.millisDoEvento;
      ultima.utcDoEvento    = mensagem.utcDoEvento;
      xSemaphoreGive(logsTranca);
      return;
    }
  }

  MensagemDeLog& nova = logsAnel[logsTotal % LOGS_TAMANHO_DO_ANEL];
  nova        = mensagem;
  nova.sessao = logsSessao;
  logsTotal++;

  xSemaphoreGive(logsTranca);

  if ((mensagem.nivel == LOG_FALHA || mensagem.nivel == LOG_EVENTO) &&
      !logsGravacaoImediataPedida) {
    logsGravacaoImediataPedida = true;
    logsPedidoImediatoEmMs     = agoraEmMs();
  }
}

//  Uma rajada que encha a fila deixa um buraco no anel, e quem olha para a
//  lista não tem como saber que ele existe. Escreve-se então a própria falta:
//  uma entrada a dizer quantas se perderam, no sítio onde se perderam.
//
//  Vai DIRETA ao anel, e não pela fila — a fila é precisamente o que estava
//  cheio. Corre quando a fila esvazia, ou seja, no fim da rajada.
static void logsAvisarDescartes() {
  const uint32_t descartadas = __atomic_load_n(&logsDescartadas, __ATOMIC_RELAXED);
  if (descartadas == logsDescartesJaAvisados) return;

  MensagemDeLog aviso;
  aviso.millisDoEvento = agoraEmMs();
  aviso.utcDoEvento    = 0;
  aviso.valor          = (int32_t)(descartadas - logsDescartesJaAvisados);
  aviso.sessao         = 0;
  aviso.codigo         = LOG_MENSAGENS_DESCARTADAS;
  aviso.repeticoes     = 0;
  aviso.nivel          = LOG_AVISO;
  logsCarimbar(aviso);

  logsDescartesJaAvisados = descartadas;
  logsGuardar(aviso);
}

// ---------------------------------------------------------------------------
//  Os ficheiros — nomes e formato
// ---------------------------------------------------------------------------

static void logsNomeDoFicheiro(char* destino, size_t capacidade, uint32_t numero) {
  snprintf(destino, capacidade, "/%s-%06lu.bin", PREFIXO_LOGS, (unsigned long)numero);
}

static void logsEscreverBigEndian(uint8_t* destino, uint64_t valor, uint8_t bytes) {
  for (uint8_t i = 0; i < bytes; i++) destino[i] = (uint8_t)(valor >> (8 * (bytes - 1 - i)));
}

static uint64_t logsLerBigEndian(const uint8_t* origem, uint8_t bytes) {
  uint64_t valor = 0;
  for (uint8_t i = 0; i < bytes; i++) valor = (valor << 8) | origem[i];
  return valor;
}

static void logsMontarCabecalho(uint8_t* destino, uint32_t numero) {
  memset(destino, 0, LOGS_TAMANHO_DO_CABECALHO);   // a reserva vai a zero
  logsEscreverBigEndian(destino, LOGS_ASSINATURA, 2);
  destino[2] = LOGS_VERSAO_DO_FORMATO;
  destino[3] = LOGS_TAMANHO_DO_REGISTO;
  logsEscreverBigEndian(destino + 4, numero, 4);
}

//  Confere-se tudo menos a reserva: um firmware futuro pode escrever lá.
static bool logsCabecalhoBate(const uint8_t* lido, uint32_t numero) {
  uint8_t esperado[LOGS_TAMANHO_DO_CABECALHO];
  logsMontarCabecalho(esperado, numero);
  return memcmp(lido, esperado, 8) == 0;
}

static void logsSerializar(const MensagemDeLog& m, uint8_t* destino) {
  logsEscreverBigEndian(destino +  0, (uint64_t)m.millisDoEvento, 8);
  logsEscreverBigEndian(destino +  8, (uint64_t)m.utcDoEvento, 8);
  logsEscreverBigEndian(destino + 16, (uint32_t)m.valor, 4);
  logsEscreverBigEndian(destino + 20, m.codigo, 2);
  logsEscreverBigEndian(destino + 22, m.repeticoes, 2);
  destino[24] = (uint8_t)m.nivel;
  logsEscreverBigEndian(destino + 25, m.sessao, 4);
  destino[29] = 0;
  destino[30] = 0;
  destino[31] = 0;
}

static void logsDesserializar(const uint8_t* origem, MensagemDeLog& m) {
  m.millisDoEvento = (int64_t)logsLerBigEndian(origem + 0, 8);
  m.utcDoEvento    = (int64_t)logsLerBigEndian(origem + 8, 8);
  m.valor          = (int32_t)(uint32_t)logsLerBigEndian(origem + 16, 4);
  m.codigo         = (uint16_t)logsLerBigEndian(origem + 20, 2);
  m.repeticoes     = (uint16_t)logsLerBigEndian(origem + 22, 2);
  m.nivel          = (NivelDeLog)origem[24];
  m.sessao         = (uint32_t)logsLerBigEndian(origem + 25, 4);
}

//  O cabeçalho de um ficheiro, e quantos registos inteiros ele tem. Falso se
//  não existir, não se ler, ou o cabeçalho não bater.
static bool logsLerCabecalho(uint32_t numero, uint32_t& registos) {
  registos = 0;
  char nome[LOGS_TAMANHO_DO_NOME];
  logsNomeDoFicheiro(nome, sizeof(nome), numero);

  uint8_t  cabecalho[LOGS_TAMANHO_DO_CABECALHO];
  size_t   lidos   = 0;
  uint32_t tamanho = 0;
  if (!armazenamentoLerPedaco(nome, 0, cabecalho, sizeof(cabecalho), lidos, tamanho)) return false;
  if (lidos != LOGS_TAMANHO_DO_CABECALHO || !logsCabecalhoBate(cabecalho, numero)) return false;

  registos = (tamanho - LOGS_TAMANHO_DO_CABECALHO) / LOGS_TAMANHO_DO_REGISTO;
  return true;
}

//  A sessão do último registo de um ficheiro. Falso se ele não tiver nenhum.
static bool logsUltimaSessaoDe(uint32_t numero, uint32_t& sessao) {
  uint32_t registos = 0;
  if (!logsLerCabecalho(numero, registos) || registos == 0) return false;

  char nome[LOGS_TAMANHO_DO_NOME];
  logsNomeDoFicheiro(nome, sizeof(nome), numero);

  uint8_t  registo[LOGS_TAMANHO_DO_REGISTO];
  size_t   lidos   = 0;
  uint32_t tamanho = 0;
  const uint32_t posicao = LOGS_TAMANHO_DO_CABECALHO + (registos - 1) * LOGS_TAMANHO_DO_REGISTO;
  if (!armazenamentoLerPedaco(nome, posicao, registo, sizeof(registo), lidos, tamanho) ||
      lidos != sizeof(registo)) {
    return false;
  }
  sessao = (uint32_t)logsLerBigEndian(registo + 25, 4);
  return true;
}

// ---------------------------------------------------------------------------
//  Os ficheiros — a montagem
// ---------------------------------------------------------------------------
//  Corre uma vez, quando o armazenamento diz que a flash montou. Acha o
//  ficheiro em curso, conta a sessão, e dá a sessão às entradas que o anel já
//  tinha juntado desde o arranque.
//
//  O ficheiro em curso é o de número maior. Se o cabeçalho dele não bater, não
//  se lhe acrescenta nada: o primeiro lote abre outro.
static void logsPrepararFicheiros() {
  uint32_t menor   = 0;
  uint32_t maior   = 0;
  uint16_t quantos = 0;
  const bool procurou = armazenamentoProcurarNumerados(PREFIXO_LOGS, menor, maior, quantos);

  uint32_t atual           = 0;
  uint16_t registosNoAtual = 0;
  uint32_t sessaoAnterior  = 0;
  bool     mudar           = false;

  if (procurou && quantos > 0) {
    atual = maior;
    uint32_t registos = 0;
    if (logsLerCabecalho(maior, registos)) {
      registosNoAtual = (registos > LOGS_REGISTOS_POR_FICHEIRO) ? LOGS_REGISTOS_POR_FICHEIRO
                                                                : (uint16_t)registos;
    } else {
      mudar = true;
    }

    //  Do mais recente para trás, até achar um com registos. Mais do que os
    //  ficheiros que podem existir não se procura.
    uint32_t numero = maior;
    for (uint8_t tentativa = 0; tentativa < LOGS_NUMERO_DE_FICHEIROS * 2; tentativa++) {
      if (logsUltimaSessaoDe(numero, sessaoAnterior)) break;
      if (numero <= menor || numero == 0) break;
      numero--;
    }
  }

  uint32_t sessao = sessaoAnterior + 1;
  if (sessao == 0) sessao = 1;   // zero é "não se sabe"

  xSemaphoreTake(logsTranca, portMAX_DELAY);
  logsSessao          = sessao;
  logsFicheiroAtual   = atual;
  logsRegistosNoAtual = registosNoAtual;
  logsMenorFicheiro   = (quantos > 0) ? menor : 0;

  //  As que chegaram antes da montagem não sabiam a sessão: é esta.
  const uint32_t desde =
      (logsTotal > LOGS_TAMANHO_DO_ANEL) ? logsTotal - LOGS_TAMANHO_DO_ANEL : 0;
  for (uint32_t k = desde; k < logsTotal; k++) {
    MensagemDeLog& m = logsAnel[k % LOGS_TAMANHO_DO_ANEL];
    if (m.sessao == 0) m.sessao = sessao;
  }
  xSemaphoreGive(logsTranca);

  logsMudarDeFicheiro = mudar;
  logsComFlash        = true;
}

//  Enquanto a montagem não estiver decidida, pergunta-se ao armazenamento.
//  Depois disto não se volta a perguntar.
static void logsVigiarAFlash() {
  if (logsFlashDecidida || !armazenamentoMontagemDecidida()) return;

  if (armazenamentoMontagem() != MONTAGEM_FALHOU) {
    logsPrepararFicheiros();

    //  O que se juntou desde o arranque grava-se logo: é o arranque, e é o
    //  que mais interessa se o produto voltar a cair daqui a pouco.
    const int64_t agora        = agoraEmMs();
    logsGravacaoImediataPedida = true;
    logsPedidoImediatoEmMs     = agora;
    logsProximaGravacaoEmMs    = agora + LOGS_INTERVALO_NORMAL_MS;
  }
  logsFlashDecidida = true;
}

// ---------------------------------------------------------------------------
//  Os ficheiros — a gravação
// ---------------------------------------------------------------------------

//  Apaga os mais antigos até ficarem só LOGS_NUMERO_DE_FICHEIROS, contando com
//  o que acabou de nascer. Só esta tarefa apaga, e só aqui.
static void logsRodar(uint32_t numeroNovo) {
  xSemaphoreTake(logsTranca, portMAX_DELAY);
  if (logsMenorFicheiro == 0) logsMenorFicheiro = numeroNovo;
  uint32_t menor = logsMenorFicheiro;
  xSemaphoreGive(logsTranca);

  while (numeroNovo - menor + 1 > LOGS_NUMERO_DE_FICHEIROS) {
    char nome[LOGS_TAMANHO_DO_NOME];
    logsNomeDoFicheiro(nome, sizeof(nome), menor);
    if (armazenamentoApagarFicheiro(nome)) {
      registarLog(LOG_NOTA, LOG_FICHEIRO_DE_LOGS_APAGADO, (int32_t)menor);
    }
    menor++;
    xSemaphoreTake(logsTranca, portMAX_DELAY);
    logsMenorFicheiro = menor;
    xSemaphoreGive(logsTranca);
  }
}

//  Um lote: tudo o que o anel tem a mais do que os ficheiros. Falso se a
//  gravação falhou; o que não se gravou fica pendente.
//
//  O RETRATO E A GRAVAÇÃO ANDAM JUNTOS. Depois de cada acrescento, o ficheiro
//  em curso, os registos dele e o ponto até onde o anel está gravado mudam
//  juntos, sob a tranca. Quem percorre o histórico lê os ficheiros até ao
//  retrato que tirou e o resto do anel: nunca vê uma entrada duas vezes nem
//  nenhuma.
//
//  UM LOTE SÃO UMA OU DUAS OPERAÇÕES: uma por ficheiro, se ele encher a meio.
//  Cada uma é uma abertura, uma escrita e um fecho, e o LittleFS só dá os
//  bytes como do ficheiro no fecho: um corte ou uma falha deixam o ficheiro
//  como estava.
//
//  O CABEÇALHO DE UM FICHEIRO NOVO vai no mesmo acrescento que os primeiros
//  registos dele, escrito no lote mesmo antes deles: no lugar reservado à
//  frente do lote, ou no fim de um registo que já foi para o ficheiro
//  anterior, e que portanto já não faz falta.
static bool logsGravarPendentes(EstadoLogs& d) {
  if (!logsComFlash || logsLote == nullptr) return true;

  uint8_t* registos = logsLote + LOGS_TAMANHO_DO_CABECALHO;

  xSemaphoreTake(logsTranca, portMAX_DELAY);
  const uint32_t total    = logsTotal;
  uint32_t       desde    = logsGravadas;
  uint32_t       perdidas = 0;
  if (total - desde > LOGS_TAMANHO_DO_ANEL) {
    //  Saíram do anel antes de chegarem aqui.
    perdidas     = total - desde - LOGS_TAMANHO_DO_ANEL;
    desde        = total - LOGS_TAMANHO_DO_ANEL;
    logsGravadas = desde;
  }
  const uint16_t n = (uint16_t)(total - desde);
  for (uint32_t k = desde; k < total; k++) {
    logsSerializar(logsAnel[k % LOGS_TAMANHO_DO_ANEL],
                   registos + (size_t)(k - desde) * LOGS_TAMANHO_DO_REGISTO);
  }
  //  A partir daqui estas já não se fundem: estão no lote.
  logsCongeladas = total;
  uint32_t numeroAtual = logsFicheiroAtual;
  uint16_t noAtual     = logsRegistosNoAtual;
  xSemaphoreGive(logsTranca);

  if (perdidas > 0) {
    d.entradasNaoGravadas.definir(d.entradasNaoGravadas.valor + perdidas);
    registarLog(LOG_AVISO, LOG_LOGS_NAO_GRAVADOS, (int32_t)perdidas);
  }
  if (n == 0) return true;

  uint16_t escritos = 0;
  while (escritos < n) {
    const bool criar =
        (numeroAtual == 0 || noAtual >= LOGS_REGISTOS_POR_FICHEIRO || logsMudarDeFicheiro);
    const uint32_t numero  = criar ? numeroAtual + 1 : numeroAtual;
    const uint16_t cabem   = criar ? LOGS_REGISTOS_POR_FICHEIRO
                                   : (uint16_t)(LOGS_REGISTOS_POR_FICHEIRO - noAtual);
    const uint16_t quantos = ((uint16_t)(n - escritos) < cabem) ? (uint16_t)(n - escritos) : cabem;

    uint8_t* inicio  = registos + (size_t)escritos * LOGS_TAMANHO_DO_REGISTO;
    size_t   tamanho = (size_t)quantos * LOGS_TAMANHO_DO_REGISTO;

    char nome[LOGS_TAMANHO_DO_NOME];
    logsNomeDoFicheiro(nome, sizeof(nome), numero);

    if (criar) {
      //  Um ficheiro com este número que tenha sobrado — de outro formato, ou
      //  de uma flash mexida à mão — vai fora antes: acrescentar-lhe um
      //  cabeçalho a meio estragava-o.
      armazenamentoApagarFicheiro(nome);
      inicio  -= LOGS_TAMANHO_DO_CABECALHO;
      tamanho += LOGS_TAMANHO_DO_CABECALHO;
      logsMontarCabecalho(inicio, numero);
    }

    if (!armazenamentoAcrescentarAoFicheiro(nome, inicio, tamanho)) {
      xSemaphoreTake(logsTranca, portMAX_DELAY);
      logsCongeladas = logsGravadas;   // as que não foram voltam a poder fundir-se
      xSemaphoreGive(logsTranca);
      d.gravacoesFalhadas.definir(d.gravacoesFalhadas.valor + 1);
      registarLog(LOG_AVISO, LOG_GRAVACAO_DOS_LOGS_FALHOU, (int32_t)numero);
      return false;
    }

    if (criar) {
      numeroAtual         = numero;
      noAtual             = 0;
      logsMudarDeFicheiro = false;
    }
    noAtual  = (uint16_t)(noAtual + quantos);
    escritos = (uint16_t)(escritos + quantos);

    xSemaphoreTake(logsTranca, portMAX_DELAY);
    logsFicheiroAtual   = numeroAtual;
    logsRegistosNoAtual = noAtual;
    logsGravadas        = desde + escritos;
    xSemaphoreGive(logsTranca);

    if (criar) {
      registarLog(LOG_NOTA, LOG_FICHEIRO_DE_LOGS_CRIADO, (int32_t)numero);
      logsRodar(numero);
    }
  }

  d.gravacoesFeitas.definir(d.gravacoesFeitas.valor + 1);
  d.ultimaGravacaoEmMs.definir(agoraEmMs());
  return true;
}

//  Quantas o anel tem que os ficheiros ainda não têm.
static uint32_t logsPorGravar() {
  xSemaphoreTake(logsTranca, portMAX_DELAY);
  const uint32_t porGravar = logsTotal - logsGravadas;
  xSemaphoreGive(logsTranca);
  return porGravar;
}

//  Decide se é altura de gravar, e grava. Corre a cada volta da tarefa.
//
//  Imediato — uma FALHA ou um EVENTO, o reinício anunciado, ou o anel a
//  encher — quando a rajada acabou ou ao fim de um segundo, e nunca a menos
//  de um segundo do imediato anterior. Normal, de trinta em trinta minutos.
//
//  Uma gravação falhada não se repete já a seguir, a gastar a flash a falhar:
//  espera pelo próximo imediato ou pela cadência normal.
static void logsTalvezGravar(EstadoLogs& d) {
  if (!logsComFlash) return;

  const uint32_t porGravar = logsPorGravar();
  if (porGravar == 0) {
    logsGravacaoImediataPedida = false;
    return;
  }

  const int64_t agora    = agoraEmMs();
  const bool    imediato = logsGravacaoImediataPedida || vaiReiniciar() ||
                        porGravar >= LOGS_POR_GRAVAR_PARA_ADIANTAR;
  bool devido = false;
  if (imediato) {
    const bool rajadaAcabou = (uxQueueMessagesWaiting(logsFila) == 0) ||
                              (agora - logsPedidoImediatoEmMs) >= LOGS_ESPERA_PELA_RAJADA_MS;
    devido = rajadaAcabou &&
             (logsUltimaTentativaEmMs == 0 ||
              (agora - logsUltimaTentativaEmMs) >= LOGS_INTERVALO_MINIMO_IMEDIATO_MS);
  }
  if (!devido && agora >= logsProximaGravacaoEmMs) devido = true;
  if (!devido) return;

  logsUltimaGravacaoFalhou   = !logsGravarPendentes(d);
  logsUltimaTentativaEmMs    = agora;
  logsGravacaoImediataPedida = false;
  logsProximaGravacaoEmMs    = agora + LOGS_INTERVALO_NORMAL_MS;
}

// ---------------------------------------------------------------------------
//  Já salvou — o que o sistema pergunta antes de reiniciar
// ---------------------------------------------------------------------------
//  Enquanto a montagem não estiver decidida diz-se que não. No arranque isso
//  dura um instante; se o armazenamento nunca a decidisse, o reinício sairia
//  pela espera máxima, e o "Reinício forçado" diria que houve problema.
bool logsJaSalvou() {
  if (logsTranca == nullptr) return true;
  if (!logsFlashDecidida) return false;
  if (!logsComFlash) return true;
  if (uxQueueMessagesWaiting(logsFila) > 0) return false;
  return logsPorGravar() == 0;
}

// ---------------------------------------------------------------------------
//  Percorrer o histórico — corre na tarefa de quem pede
// ---------------------------------------------------------------------------
//  O retrato tira-se de uma vez, sob a tranca; daí para a frente cada entrada
//  do anel lê-se com a tranca por um instante, e os ficheiros pelas funções
//  do armazenamento. Uma entrada que o anel entretanto deitou fora, ou um
//  ficheiro que a rotação entretanto apagou, terminam ou saltam a leitura
//  nesse ponto, sem erro.
uint16_t logsPercorrer(const FiltroDeLogs& filtro, VisitanteDeLog visitante, void* contexto) {
  if (visitante == nullptr || filtro.quantos == 0 || logsTranca == nullptr) return 0;

  // --- o retrato ------------------------------------------------------------
  xSemaphoreTake(logsTranca, portMAX_DELAY);
  const uint32_t total       = logsTotal;
  const uint32_t gravadas    = logsGravadas;
  const uint32_t atual       = logsFicheiroAtual;
  const uint16_t noAtual     = logsRegistosNoAtual;
  uint32_t       menor       = logsMenorFicheiro;
  const uint32_t sessaoAtual = logsSessao;
  xSemaphoreGive(logsTranca);
  const bool comFlash = logsComFlash;

  //  A sessão pedida, em número. As sessões só crescem, e o percurso vai do
  //  mais recente para trás: as mais novas do que ela saltam-se, e a primeira
  //  mais velha acaba o percurso.
  const bool porSessao = filtro.sessoesParaTras != TODAS_AS_SESSOES;
  if (porSessao && (filtro.sessoesParaTras < 0 || (uint32_t)filtro.sessoesParaTras > sessaoAtual)) {
    return 0;
  }
  const uint32_t sessao = porSessao ? sessaoAtual - (uint32_t)filtro.sessoesParaTras : 0;

  uint16_t saltadas  = 0;
  uint16_t entregues = 0;

  //  Falso para parar.
  auto oferecer = [&](const MensagemDeLog& m) -> bool {
    if (porSessao && m.sessao > sessao) return true;
    if (porSessao && m.sessao < sessao) return false;
    if (m.nivel < filtro.nivelMinimo) return true;
    if (saltadas < filtro.saltar) {
      saltadas++;
      return true;
    }
    if (!visitante(contexto, m)) return false;
    entregues++;
    return entregues < filtro.quantos;
  };

  // --- o anel ---------------------------------------------------------------
  //  Da mais recente até onde os ficheiros começam, ou até onde o anel chega.
  const uint32_t noAnel = (total > LOGS_TAMANHO_DO_ANEL) ? total - LOGS_TAMANHO_DO_ANEL : 0;
  const uint32_t limite = (comFlash && gravadas > noAnel) ? gravadas : noAnel;

  for (uint32_t k = total; k > limite; k--) {
    MensagemDeLog m;
    bool          leu = false;
    xSemaphoreTake(logsTranca, portMAX_DELAY);
    if (logsTotal - (k - 1) <= LOGS_TAMANHO_DO_ANEL) {
      m   = logsAnel[(k - 1) % LOGS_TAMANHO_DO_ANEL];
      leu = true;
    }
    xSemaphoreGive(logsTranca);
    if (!leu || !oferecer(m)) return entregues;
  }

  if (!comFlash || atual == 0) return entregues;

  // --- os ficheiros -----------------------------------------------------------
  uint8_t bloco[LOGS_REGISTOS_POR_LEITURA * LOGS_TAMANHO_DO_REGISTO];
  if (menor == 0) menor = atual;

  for (uint32_t numero = atual; numero >= menor && numero > 0; numero--) {
    uint32_t disponiveis = 0;
    if (logsLerCabecalho(numero, disponiveis)) {
      uint32_t registos = disponiveis;
      if (numero == atual && registos > noAtual) registos = noAtual;

      char nome[LOGS_TAMANHO_DO_NOME];
      logsNomeDoFicheiro(nome, sizeof(nome), numero);

      uint32_t i = registos;
      while (i > 0) {
        const uint32_t pedaco = (i < LOGS_REGISTOS_POR_LEITURA) ? i : LOGS_REGISTOS_POR_LEITURA;
        const uint32_t inicio = i - pedaco;
        size_t   lidos   = 0;
        uint32_t tamanho = 0;
        const bool leu = armazenamentoLerPedaco(
            nome, LOGS_TAMANHO_DO_CABECALHO + inicio * LOGS_TAMANHO_DO_REGISTO, bloco,
            (size_t)pedaco * LOGS_TAMANHO_DO_REGISTO, lidos, tamanho);
        if (!leu || lidos != (size_t)pedaco * LOGS_TAMANHO_DO_REGISTO) break;

        for (uint32_t j = pedaco; j > 0; j--) {
          MensagemDeLog m;
          logsDesserializar(bloco + (size_t)(j - 1) * LOGS_TAMANHO_DO_REGISTO, m);
          if (!oferecer(m)) return entregues;
        }
        i = inicio;
      }
    }
    if (numero == menor) break;
  }
  return entregues;
}

// ---------------------------------------------------------------------------
//  Uma passagem
// ---------------------------------------------------------------------------

static void logsPublicar(EstadoLogs& d) {
  const int64_t agora = agoraEmMs();

  xSemaphoreTake(logsTranca, portMAX_DELAY);
  const uint32_t total    = logsTotal;
  const uint32_t gravadas = logsGravadas;
  const uint32_t sessao   = logsSessao;
  const uint32_t atual    = logsFicheiroAtual;
  const uint16_t noAtual  = logsRegistosNoAtual;
  const uint32_t menor    = logsMenorFicheiro;
  xSemaphoreGive(logsTranca);

  if (!logsFlashDecidida)            d.situacaoDosLogs.definir(LOGS_A_ESPERA_DA_FLASH);
  else if (!logsComFlash)            d.situacaoDosLogs.definir(LOGS_SO_NO_ANEL);
  else if (logsUltimaGravacaoFalhou) d.situacaoDosLogs.definir(LOGS_GRAVACAO_FALHOU);
  else                               d.situacaoDosLogs.definir(LOGS_A_GRAVAR);

  if (logsComFlash) {
    d.sessaoAtual.definir(sessao);
    d.entradasPorGravar.definir(total - gravadas);
    d.proximaGravacaoEmMs.definir(logsProximaGravacaoEmMs);
  }
  if (atual != 0) {
    d.ficheiroEmCurso.definir(atual);
    d.registosNoFicheiroEmCurso.definir(noAtual);
  }
  if (menor != 0) d.ficheiroMaisAntigo.definir(menor);
  else            d.ficheiroMaisAntigo.semValor();

  d.entradasDesdeOArranque.definir(total);
  d.entradasNoAnel.definir((uint16_t)(total < LOGS_TAMANHO_DO_ANEL ? total : LOGS_TAMANHO_DO_ANEL));
  d.jaSalvou.definir(logsJaSalvou());
  d.mensagensDescartadas.definir(__atomic_load_n(&logsDescartadas, __ATOMIC_RELAXED));

  d.pilhaMinimaLivre.definir(pilhaMinimaLivreDestaTarefa());
  d.pilhaTotal.definir(PILHA_DOS_LOGS);
  d.cadenciaMs.definir(LOGS_CADENCIA_MS);
  d.estadoAtualizadoEmMs.definir(agora);

  estadoDaTarefa.publicar(d);
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void logsTarefa(void* /*parametro*/) {
  EstadoLogs& d = logsTrabalho;

  for (;;) {
    //  Dorme na fila. Com mensagens à espera, drena-as de seguida — mas não
    //  mais do que a fila leva de uma vez, para uma torrente não impedir a
    //  gravação de correr.
    MensagemDeLog mensagem;
    if (xQueueReceive(logsFila, &mensagem, pdMS_TO_TICKS(LOGS_CADENCIA_MS)) == pdTRUE) {
      uint8_t drenadas = 0;
      do {
        logsCarimbar(mensagem);
        logsGuardar(mensagem);
      } while (++drenadas < LOGS_LUGARES_DA_FILA && xQueueReceive(logsFila, &mensagem, 0) == pdTRUE);
    }

    if (uxQueueMessagesWaiting(logsFila) == 0) logsAvisarDescartes();
    logsVigiarAFlash();
    logsTalvezGravar(d);
    logsPublicar(d);
  }
}

// ---------------------------------------------------------------------------
//  Tradutores dos códigos desta tarefa
// ---------------------------------------------------------------------------
//  Puros: só o valor e a tabela dos nomes, em flash.

static void logsTraduzirFicheiro(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s-%06lu.bin", PREFIXO_LOGS, (unsigned long)(uint32_t)valor);
}

static void logsTraduzirNaoGravados(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%ld entradas saíram do anel antes de chegarem à flash", (long)valor);
}

static void logsTraduzirDescartadas(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%ld perdidas com a fila cheia", (long)valor);
}

static void logsTraduzirTradutorRecusado(int32_t valor, char* destino, size_t tamanho) {
  const char* nome = logsNomeDoCodigo((uint16_t)valor);
  if (nome[0] != '\0') snprintf(destino, tamanho, "código %ld (%s)", (long)valor, nome);
  else                 snprintf(destino, tamanho, "código %ld, sem nome", (long)valor);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
//  Os argumentos de um pedido, iguais em todos os canais
// ---------------------------------------------------------------------------

#define LOGS_EM_TEXTO_(x) #x
#define LOGS_EM_TEXTO(x)  LOGS_EM_TEXTO_(x)

bool logsFiltroDosArgumentos(bool semArgumentos, const char* sessao, const char* nivel, const char* quantos,
                             const char* saltar, FiltroDeLogs& filtro, char* erro, size_t tamanhoDoErro) {
  filtro = FiltroDeLogs();
  long numeroDaSessao = semArgumentos ? 0 : TODAS_AS_SESSOES;   // sem argumentos, a atual
  long numero         = MAXIMO_DE_LOGS_POR_PEDIDO;
  long aSaltar        = 0;

  if (saltar != nullptr) aSaltar = atol(saltar);
  if (quantos != nullptr) numero = atol(quantos);
  if (sessao != nullptr) {
    numeroDaSessao = atol(sessao);
    if (numeroDaSessao < 0 || numeroDaSessao > 0xFFFF) {
      snprintf(erro, tamanhoDoErro, "sessao: 0 (a atual) a 65535 (veio «%.32s»)", sessao);
      return false;
    }
  }
  if (nivel != nullptr) {
    if      (strcmp(nivel, "detalhe") == 0) filtro.nivelMinimo = LOG_DETALHE;
    else if (strcmp(nivel, "nota")    == 0) filtro.nivelMinimo = LOG_NOTA;
    else if (strcmp(nivel, "aviso")   == 0) filtro.nivelMinimo = LOG_AVISO;
    else if (strcmp(nivel, "falha")   == 0) filtro.nivelMinimo = LOG_FALHA;
    else if (strcmp(nivel, "evento")  == 0) filtro.nivelMinimo = LOG_EVENTO;
    else {
      snprintf(erro, tamanhoDoErro, "nivel: detalhe|nota|aviso|falha|evento (veio «%.32s»)", nivel);
      return false;
    }
  }
  if (aSaltar < 0 || aSaltar > 0xFFFF) {
    snprintf(erro, tamanhoDoErro, "saltar: 0 a 65535 (veio «%.32s»)", saltar);
    return false;
  }
  if (numero < 1 || numero > MAXIMO_DE_LOGS_POR_PEDIDO) {
    snprintf(erro, tamanhoDoErro, "quantos: 1 a " LOGS_EM_TEXTO(MAXIMO_DE_LOGS_POR_PEDIDO) " (veio «%.32s»)", quantos);
    return false;
  }
  filtro.saltar          = (uint16_t)aSaltar;
  filtro.quantos         = (uint16_t)numero;
  filtro.sessoesParaTras = (int32_t)numeroDaSessao;
  return true;
}

// ---------------------------------------------------------------------------
//  A rota
// ---------------------------------------------------------------------------
//  Os mesmos filtros da consola. Em JSON, cada entrada com os campos dela e a
//  tradução; com formato=texto, um logs.txt com as linhas da consola, pronto
//  a abrir em qualquer editor.

struct EntregaDosLogs {
  RespostaDaRota* resposta;
  EscritorJson*   json;      // nullptr no texto
};

static const char* logsTextoDoNivel(NivelDeLog nivel) {
  switch (nivel) {
    case LOG_DETALHE: return "detalhe";
    case LOG_NOTA:    return "nota";
    case LOG_AVISO:   return "aviso";
    case LOG_FALHA:   return "falha";
    case LOG_EVENTO:  return "evento";
  }
  return "?";
}

static bool logsEntregarNaRota(void* contexto, const MensagemDeLog& mensagem) {
  EntregaDosLogs* entrega = static_cast<EntregaDosLogs*>(contexto);
  if (entrega->resposta->interrompida()) return false;

  if (entrega->json == nullptr) {
    char tempos[TAMANHO_DOS_TEMPOS_DO_LOG];
    char texto[TAMANHO_DO_TEXTO_DO_LOG];
    logsFormatarMensagem(mensagem, tempos, sizeof(tempos), texto, sizeof(texto));
    entrega->resposta->escreverTexto(tempos);
    entrega->resposta->escrever(" ", 1);
    entrega->resposta->escreverTexto(texto);
    entrega->resposta->escrever("\n", 1);
    return true;
  }

  EscritorJson& json = *entrega->json;
  json.abrirObjeto();
  json.inteiro("instanteEmMs", mensagem.millisDoEvento);
  if (mensagem.utcDoEvento != 0) {
    json.inteiro("utc", mensagem.utcDoEvento);
    char iso[TAMANHO_DA_HORA_ISO] = "";
    if (!relogioFormatarIsoLegal(mensagem.utcDoEvento, iso, sizeof(iso))) {
      relogioFormatarIsoUtc(mensagem.utcDoEvento, iso, sizeof(iso));
    }
    json.texto("iso", iso);
  } else {
    json.nulo("utc");
    json.nulo("iso");
  }
  json.texto("nivel", logsTextoDoNivel(mensagem.nivel));
  json.inteiro("codigo", mensagem.codigo);
  json.texto("nome", logsNomeDoCodigo(mensagem.codigo));
  json.inteiro("valor", mensagem.valor);

  char                       traducao[96] = "";
  const TradutorDeValorDeLog tradutor     = logsTradutorDe(mensagem.codigo);
  if (tradutor != nullptr) tradutor(mensagem.valor, traducao, sizeof(traducao));
  logsMaiusculaInicial(traducao);
  if (traducao[0] != '\0') json.texto("traducao", traducao);
  else                     json.nulo("traducao");

  json.inteiro("ocorrencias", (int64_t)mensagem.repeticoes + 1);
  json.inteiro("sessao", mensagem.sessao);
  json.fecharObjeto();
  return true;
}

static const ArgumentoDaRota LOGS_ARGUMENTOS_DA_ROTA[] = {
    {"sessao", "0, 1, ...", "uma sessão: 0 é a atual, 1 a anterior; sem filtros nenhuns, a atual"},
    {"nivel", "detalhe|nota|aviso|falha|evento", "esse nível e os mais graves"},
    {"quantos", "1 a " LOGS_EM_TEXTO(MAXIMO_DE_LOGS_POR_PEDIDO), "quantas entradas"},
    {"saltar", "N", "salta as N mais recentes; com o quantos, vê-se às páginas"},
    {"formato", "json|texto", "json (por omissão), ou as linhas da consola, para ler no browser"}};

static void logsRota(const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  const char* formato = pedido.parametro("formato");
  const bool  emTexto = (formato != nullptr && strcmp(formato, "texto") == 0);
  if (formato != nullptr && !emTexto && strcmp(formato, "json") != 0) {
    resposta.erroDoArgumento("formato", formato, "json|texto");
    return;
  }

  //  O formato não conta como filtro: sem filtros, a sessão atual.
  const bool semFiltros = pedido.parametro("sessao") == nullptr && pedido.parametro("nivel") == nullptr &&
                          pedido.parametro("quantos") == nullptr && pedido.parametro("saltar") == nullptr;
  FiltroDeLogs filtro;
  char         erro[64];
  if (!logsFiltroDosArgumentos(semFiltros, pedido.parametro("sessao"), pedido.parametro("nivel"),
                               pedido.parametro("quantos"), pedido.parametro("saltar"), filtro, erro,
                               sizeof(erro))) {
    resposta.erro(400, erro);
    return;
  }

  EntregaDosLogs entrega = {&resposta, nullptr};
  if (emTexto) {
    resposta.comecar(200, "text/plain; charset=utf-8", -1, nullptr);
    if (logsPercorrer(filtro, logsEntregarNaRota, &entrega) == 0) resposta.escreverTexto("sem entradas\n");
    return;
  }

  EscritorJson json(resposta);
  entrega.json = &json;
  json.abrirObjeto();
  json.abrirLista("logs");
  logsPercorrer(filtro, logsEntregarNaRota, &entrega);
  json.fecharLista();
  json.fecharObjeto();
}

// ---------------------------------------------------------------------------
//  Um ficheiro dos logs em texto, para o /api/descarregar
// ---------------------------------------------------------------------------
//  Os registos do ficheiro, do mais antigo para o mais recente, como se
//  guardaram, cada um numa linha da consola. Duas passagens: a primeira só
//  conta os bytes do texto, e a segunda envia-o com esse Content-Length, para
//  quem descarrega ver o progresso, sem guardar o texto inteiro em memória. Os
//  registos contam-se no cabeçalho, uma vez: o que se acrescentar entretanto
//  fica de fora, como no descarregamento cru.

static const uint16_t LOGS_REGISTOS_POR_PEDACO = 64;

static bool logsPassagemEmTexto(const char* nome, uint32_t registos, uint8_t* pedaco, RespostaDaRota* resposta,
                                uint32_t& bytes) {
  bytes = 0;
  for (uint32_t k = 0; k < registos; k += LOGS_REGISTOS_POR_PEDACO) {
    const uint32_t n       = (registos - k < LOGS_REGISTOS_POR_PEDACO) ? registos - k : LOGS_REGISTOS_POR_PEDACO;
    size_t         lidos   = 0;
    uint32_t       tamanho = 0;
    if (!armazenamentoLerPedaco(nome, LOGS_TAMANHO_DO_CABECALHO + k * LOGS_TAMANHO_DO_REGISTO, pedaco,
                                (size_t)n * LOGS_TAMANHO_DO_REGISTO, lidos, tamanho) ||
        lidos != (size_t)n * LOGS_TAMANHO_DO_REGISTO) {
      return false;
    }
    for (uint32_t i = 0; i < n; i++) {
      MensagemDeLog mensagem;
      logsDesserializar(pedaco + (size_t)i * LOGS_TAMANHO_DO_REGISTO, mensagem);
      char tempos[TAMANHO_DOS_TEMPOS_DO_LOG];
      char texto[TAMANHO_DO_TEXTO_DO_LOG];
      logsFormatarMensagem(mensagem, tempos, sizeof(tempos), texto, sizeof(texto));
      char linha[TAMANHO_DOS_TEMPOS_DO_LOG + TAMANHO_DO_TEXTO_DO_LOG + 3];
      const int escritos = snprintf(linha, sizeof(linha), "%s %s\n", tempos, texto);
      if (escritos <= 0) continue;
      const size_t m = ((size_t)escritos < sizeof(linha)) ? (size_t)escritos : sizeof(linha) - 1;
      bytes += (uint32_t)m;
      if (resposta != nullptr) resposta->escrever(linha, m);
    }
    if (resposta != nullptr && resposta->interrompida()) return false;
  }
  return true;
}

void logsDescarregarEmTexto(const char* nome, RespostaDaRota& resposta) {
  unsigned long numero = 0;
  char          prefixo[24];
  snprintf(prefixo, sizeof(prefixo), "/%s-%%06lu.bin", PREFIXO_LOGS);
  if (sscanf(nome, prefixo, &numero) != 1) {
    resposta.erro(400, "o texto só existe para os ficheiros dos logs, logs-NNNNNN.bin");
    return;
  }
  uint32_t registos = 0;
  if (!logsLerCabecalho((uint32_t)numero, registos)) {
    resposta.erro(404, "ficheiro inexistente, ou com o cabeçalho de outro formato");
    return;
  }
  uint8_t* pedaco = (uint8_t*)heap_caps_malloc((size_t)LOGS_REGISTOS_POR_PEDACO * LOGS_TAMANHO_DO_REGISTO,
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (pedaco == nullptr) {
    resposta.erro(503, "sem memória para o pedaço");
    return;
  }

  uint32_t bytes = 0;
  if (!logsPassagemEmTexto(nome, registos, pedaco, nullptr, bytes)) {
    resposta.erro(500, "a leitura do ficheiro falhou");
  } else {
    char texto[32];
    snprintf(texto, sizeof(texto), "%s-%06lu.txt", PREFIXO_LOGS, numero);
    resposta.comecar(200, "text/plain; charset=utf-8", (int64_t)bytes, texto);
    uint32_t enviados = 0;
    if (!logsPassagemEmTexto(nome, registos, pedaco, &resposta, enviados)) resposta.interromper();
  }
  heap_caps_free(pedaco);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void logsIniciar() {
  //  A fila e a tranca antes de tudo: a partir daqui já se pode registar.
  logsTranca = xSemaphoreCreateMutex();
  logsFila   = xQueueCreate(LOGS_LUGARES_DA_FILA, sizeof(MensagemDeLog));

  estadoDaTarefa.iniciar();
  REGISTO_DA_TAREFA.aplicarIniciais(&logsTrabalho);

  if (!registoRegistar(REGISTO_DA_TAREFA)) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_REGISTADA, (int32_t)BLOCO_DOS_LOGS);
  }

  LOGS_REGISTAR_TRADUTOR(LOG_FICHEIRO_DE_LOGS_CRIADO,  logsTraduzirFicheiro);
  LOGS_REGISTAR_TRADUTOR(LOG_FICHEIRO_DE_LOGS_APAGADO, logsTraduzirFicheiro);
  LOGS_REGISTAR_TRADUTOR(LOG_GRAVACAO_DOS_LOGS_FALHOU, logsTraduzirFicheiro);
  LOGS_REGISTAR_TRADUTOR(LOG_LOGS_NAO_GRAVADOS,        logsTraduzirNaoGravados);
  LOGS_REGISTAR_TRADUTOR(LOG_MENSAGENS_DESCARTADAS,    logsTraduzirDescartadas);
  LOGS_REGISTAR_TRADUTOR(LOG_TRADUTOR_RECUSADO,        logsTraduzirTradutorRecusado);

  //  Pelo túnel também: é o que deixa perceber a distância o que se passa.
  rotasRegistar(ROTA_LOGS, METODO_DA_ROTA_GET, ORIGEM_LOCAL | ORIGEM_REMOTA, false, logsRota,
                "o registo de eventos, do mais recente para trás", LOGS_ARGUMENTOS_DA_ROTA);

  //  O lote vive na PSRAM; sem PSRAM, vai para a interna.
  logsLote = (uint8_t*)heap_caps_malloc(LOGS_TAMANHO_DO_LOTE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (logsLote == nullptr) logsLote = (uint8_t*)malloc(LOGS_TAMANHO_DO_LOTE);

  estadoDaTarefa.publicar(logsTrabalho);

  if (xTaskCreatePinnedToCore(logsTarefa, "logs", PILHA_DOS_LOGS, nullptr, PRIORIDADE_DOS_LOGS,
                              &logsHandle, NUCLEO_DOS_LOGS) != pdPASS) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_CRIADA, (int32_t)BLOCO_DOS_LOGS);
  }
}
