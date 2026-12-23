// ============================================================================
//  sondagem_mundo.cpp — O retrato do contador
//
//  PAPEL
//    Pergunta ao contador, através da base, o que ele sabe sobre si próprio e
//    que o produto precisa de saber: o número de fases, se há exportação, a
//    potência contratada, o calendário e a versão do protocolo HAN. Insiste
//    até concluir, publica o retrato, e revê-o uma vez por dia.
//
//  LÊ DA REDE só o baseAlcancavel: sem Base alcançável não se pergunta nada,
//  não se conta falha e não se sobe a escada. A ausência da Base já a diz a
//  rede. Quando a Base volta a estar alcançável, a escada recomeça: as falhas
//  de antes eram contra uma Base que não estava lá.
//
//  A ÚNICA EXCEÇÃO AO CODEC_MUNDO DETER A DESCODIFICAÇÃO
//    Tem tramas e descodificação PRÓPRIAS, porque corre antes de haver mundo e
//    não pode usar uma tarefa que precisa de saber qual é. São cinco tramas, e
//    a alternativa era o codec depender de si próprio.
//
//  O RETRATO É TUDO OU NADA
//    Meio mundo publicado é pior do que nenhum. As sondas que correm bem ficam
//    guardadas e não se repetem, mas nada se publica antes de as cinco estarem
//    feitas. Uma revisão que falhe não apaga o retrato anterior.
//
//  O QUE É RESPOSTA E O QUE NÃO É
//    Só uma resposta do contador define o mundo; o silêncio não define nada,
//    e repete-se. Nas duas sondas pela recusa só a exceção 02 — o registo não
//    existe — é resposta. As outras exceções são o contador a dizer que não
//    pode responder agora, e repetem-se.
//
//  UM MUNDO QUE MUDA REINICIA O PRODUTO
//    Se a revisão der pelo contador diferente, o mundo NÃO muda em execução:
//    regista-se o que mudou, retira-se o retrato (o apurado a falso para quem
//    lê), pede-se o reinício, e a tarefa fica à espera do corte. Se o pedido
//    não for anunciado, volta a pedir-se de 30 em 30 s. No arranque seguinte o
//    mundo apura-se do princípio, sem comparação: não há ciclo de reinícios.
// ============================================================================

#include "sondagem_mundo.h"
#include "base.h"
#include "rede.h"
#include "modbus.h"
#include "registo.h"
#include "configuracao.h"
#include "sistema.h"
#include "logs.h"
#include "relogio.h"

#define LISTA_DADOS     "sondagem_mundo_dados.h"
#define ESTADO          EstadoSondagemMundo
#define NOME_DA_TAREFA  "sondagem_mundo"
#define BLOCO_DA_TAREFA BLOCO_DA_SONDAGEM_MUNDO
#include "gerar_tabela.h"

static TaskHandle_t sondagemHandle = nullptr;

// ---------------------------------------------------------------------------
//  Constantes de comportamento
// ---------------------------------------------------------------------------

static const int64_t SONDAGEM_ESPERA_INICIAL_MS   = 5000LL;
static const int64_t SONDAGEM_ESPERA_MAXIMA_MS    = 300000LL;   // teto: 5 min
static const int64_t SONDAGEM_ESPERA_PELA_BASE_MS = 8000LL;     // por trama

static const int64_t SONDAGEM_CADENCIA_A_SONDAR_MS = 200LL;
static const int64_t SONDAGEM_CADENCIA_PARADA_MS   = 1000LL;
static const int64_t SONDAGEM_PASSO_DA_COLHEITA_MS = 10LL;

//  O minuto da revisão diária. Só a hora é parâmetro: o 7 tira-a das
//  fronteiras dos quartos de hora e das tarifas, que um minuto escolhido à mão
//  podia apanhar.
static const uint8_t SONDAGEM_MINUTO_DA_REVISAO = 7;

//  Sem hora fidedigna, a revisão faz-se de 24 em 24 horas, desde o retrato.
static const int64_t SONDAGEM_REVISAO_SEM_HORA_MS = 24LL * 3600LL * 1000LL;

//  Com o reinício pedido e ainda ninguém a anunciá-lo, de quanto em quanto
//  tempo se volta a pedir.
static const int64_t SONDAGEM_INSISTENCIA_DO_REINICIO_MS = 30000LL;

// ---------------------------------------------------------------------------
//  As tramas próprias da sondagem
// ---------------------------------------------------------------------------
//  O hexadecimal está escrito à mão COM O CRC JÁ CALCULADO: são cinco tramas
//  fixas, conferidas contra o contador na bancada.
//
//  As duas últimas são perguntas cuja RECUSA é a resposta: um registo por
//  fase e um registo de exportação que não existem devolvem a exceção 02, e é
//  assim que se sabe que o contador é monofásico e que não exporta.

static const uint8_t SONDAGEM_ENDERECO_DO_CONTADOR = 0x01;
static const uint8_t SONDAGEM_FUNCAO_DE_LEITURA    = 0x04;

enum IndiceDaSonda : uint8_t {
  SONDA_STATUS     = 0,
  SONDA_CALENDARIO = 1,
  SONDA_POTENCIA   = 2,
  SONDA_TRIFASICO  = 3,
  SONDA_EXPORTACAO = 4,
  SONDAGEM_NUMERO_DE_SONDAS
};

struct SondagemTrama {
  uint16_t    registo;
  const char* hexadecimal;       // trama completa, com CRC
  uint8_t     bytesEsperados;    // 0 = a resposta boa é a exceção
  bool        excecaoEResposta;  // a exceção 02 é informação, não avaria
  const char* nome;
};

static const SondagemTrama SONDAGEM_TRAMAS[SONDAGEM_NUMERO_DE_SONDAS] = {
    {REGISTO_STATUS_CONTROL,             "010400090001e1c8", 2, false, "status control"},
    {REGISTO_CALENDARIO_ATIVO,           "0104000a000111c8", 6, false, "calendário ativo"},
    {REGISTO_POTENCIA_CONTRATADA,        "01040012000191cf", 4, false, "potência contratada"},
    {REGISTO_ENERGIA_ATIVA_IMPORTADA_L1, "0104001c0001f00c", 0, true,  "+A L1"},
    {REGISTO_ENERGIA_ATIVA_EXPORTADA,    "01040017000181ce", 0, true,  "-A"}};

// ---------------------------------------------------------------------------
//  O estado
// ---------------------------------------------------------------------------
//  Os parâmetros, carregados no arranque, o retrato publicado e a situação.
//  Monta-se aqui e publica-se de uma vez. Só esta tarefa lhe toca.
static EstadoSondagemMundo sondagemTrabalho;

void sondagemMundoLer(EstadoSondagemMundo& destino) { estadoDaTarefa.ler(destino); }

void sondagemMundoConsultar(void (*funcao)(const EstadoSondagemMundo& estado, void* contexto),
                            void* contexto) {
  estadoDaTarefa.consultar([&](const EstadoSondagemMundo& estado) { funcao(estado, contexto); });
}

// ---------------------------------------------------------------------------
//  A passagem em curso
// ---------------------------------------------------------------------------
//  Uma "passagem" é uma tentativa de tirar o retrato completo. O que já correu
//  bem fica guardado no retrato em curso e não se repete.

struct RetratoDoContador {
  NumeroDeFases fases;
  bool          exportacao;
  uint32_t      potencia;
  uint8_t       status[2];
  char          calendario[7];
};

static RetratoDoContador sondagemEmCurso;
static bool              sondagemFeita[SONDAGEM_NUMERO_DE_SONDAS];
static bool              sondagemPassagemAberta = false;
static bool              sondagemEUmaRevisao    = false;

static int64_t sondagemProximaTentativa  = 0;
static int64_t sondagemEsperaAtual       = SONDAGEM_ESPERA_INICIAL_MS;
static bool    sondagemJaAvisouQueFalhou = false;
static bool    sondagemBaseEstavaAlcancavel = false;

//  Zero = sem revisão marcada. Presa à hora quando foi marcada pela hora
//  legal; solta, quando foi de 24 em 24 horas por não haver hora.
static int64_t sondagemProximaRevisao     = 0;
static bool    sondagemRevisaoPresaAHora  = false;

static bool    sondagemReinicioPedido            = false;
static int64_t sondagemProximoPedidoDeReinicioEm = 0;

static int64_t sondagemCadencia = SONDAGEM_CADENCIA_PARADA_MS;

// ---------------------------------------------------------------------------
//  Publicar
// ---------------------------------------------------------------------------

static uint8_t sondagemContarEmFalta() {
  uint8_t emFalta = 0;
  for (uint8_t i = 0; i < SONDAGEM_NUMERO_DE_SONDAS; i++) {
    if (!sondagemFeita[i]) emFalta++;
  }
  return emFalta;
}

//  Publica-se também a meio de uma passagem, a cada sonda: uma sonda pode
//  esperar pela Base vários segundos, e o estado não pode ficar com a idade
//  de uma tarefa encravada.
static void sondagemPublicar() {
  EstadoSondagemMundo& d = sondagemTrabalho;

  if (sondagemPassagemAberta) {
    d.sondasEmFalta.definir(sondagemContarEmFalta());
    d.proximaTentativaEmMs.definir(sondagemProximaTentativa);
  } else {
    d.sondasEmFalta.semValor();
    d.proximaTentativaEmMs.semValor();
  }

  if (sondagemProximaRevisao != 0) d.proximaRevisaoEmMs.definir(sondagemProximaRevisao);
  else                             d.proximaRevisaoEmMs.semValor();

  d.pilhaMinimaLivre.definir(pilhaMinimaLivreDestaTarefa());
  d.pilhaTotal.definir(PILHA_DA_SONDAGEM_MUNDO);
  d.cadenciaMs.definir(sondagemCadencia);
  d.estadoAtualizadoEmMs.definir(agoraEmMs());

  estadoDaTarefa.publicar(d);
}

// ---------------------------------------------------------------------------
//  Há para onde perguntar?
// ---------------------------------------------------------------------------

static void sondagemCopiarAlcancavel(const EstadoRede& rede, void* contexto) {
  *static_cast<bool*>(contexto) = rede.baseAlcancavel.valorJaExisteFuncao() && rede.baseAlcancavel.valor;
}

static bool sondagemBaseAlcancavel() {
  bool alcancavel = false;
  redeConsultar(sondagemCopiarAlcancavel, &alcancavel);
  return alcancavel;
}

// ---------------------------------------------------------------------------
//  Conversa com a Base
// ---------------------------------------------------------------------------

//  Injeta uma trama no contador, através da Base, e devolve-a já validada.
//
//  POSSE DO CAMINHO: esta rota monta-se em execução. O buffer é local a ESTA
//  função, e esta função só sai depois de colher ou libertar, que é a regra
//  que o PedidoHttp impõe.
//
//  O baseRespondeu separa duas coisas que saem as duas como TRAMA_SEM_TEXTO:
//  a Base a não responder — caixa cheia, prazo esgotado, código que não é
//  200, JSON que não se lê — e o contador a não responder à Base, que é o
//  "rx" a null. Só a segunda é um facto sobre o contador; a primeira já a
//  registam a rede e a base.
static ResultadoDaTrama sondagemPerguntarAoContador(const char* hexadecimal, TramaModbus& trama,
                                                    bool& baseRespondeu) {
  baseRespondeu = false;

  char caminho[64];
  snprintf(caminho, sizeof(caminho), "%s%s", ROTA_DA_BASE_COMANDO_COM_CRC, hexadecimal);

  PedidoHttp pedido;
  pedido.metodo         = METODO_GET;
  pedido.caminho        = caminho;
  pedido.corpo          = nullptr;
  pedido.tamanhoDoCorpo = 0;
  pedido.limiteEmMs     = 0;   // o da base

  trama.resultado = TRAMA_SEM_TEXTO;

  const Bilhete bilhete = basePedir(pedido);
  if (bilhete == BILHETE_RECUSADO) return TRAMA_SEM_TEXTO;

  RespostaHttp  resposta = {};
  bool          chegou   = false;
  const int64_t comecou  = agoraEmMs();

  while ((agoraEmMs() - comecou) < SONDAGEM_ESPERA_PELA_BASE_MS) {
    if (baseColher(bilhete, resposta)) {
      chegou = true;
      break;
    }
    vTaskDelay(pdMS_TO_TICKS(SONDAGEM_PASSO_DA_COLHEITA_MS));
  }

  if (!chegou) {
    //  Desistir é libertar: a base pode ainda estar a trabalhar o pedido, e o
    //  lugar só se larga quando ela responder.
    baseLibertar(bilhete);
    return TRAMA_SEM_TEXTO;
  }

  ResultadoDaTrama resultado = TRAMA_SEM_TEXTO;

  //  O corpo tem a forma {"tx":"...","rx":"...","error":null}. Interessa o
  //  "rx", e interessa distinguir texto de null: null é o contador calado.
  if (resposta.codigo == 200 && resposta.corpo != nullptr) {
    JsonDocument documento;
    if (deserializeJson(documento, resposta.corpo, resposta.tamanho) == DeserializationError::Ok) {
      baseRespondeu = true;
      const char* recebido =
          documento["rx"].is<const char*>() ? documento["rx"].as<const char*>() : nullptr;
      resultado = modbusValidarTrama(recebido, SONDAGEM_ENDERECO_DO_CONTADOR,
                                     SONDAGEM_FUNCAO_DE_LEITURA, trama);
    }
  }

  //  O corpo vive na PSRAM da base e o lugar fica ocupado até aqui. Ler
  //  primeiro, libertar depois.
  baseLibertar(bilhete);
  return resultado;
}

// ---------------------------------------------------------------------------
//  Interpretação
// ---------------------------------------------------------------------------

static bool sondagemExcecaoEResposta(uint8_t indice, const TramaModbus& trama) {
  return SONDAGEM_TRAMAS[indice].excecaoEResposta &&
         trama.codigoDeExcecao == MODBUS_EXCECAO_ENDERECO_ILEGAL;
}

//  Verdadeiro quando a sonda deu resultado utilizável. Não regista nada: o que
//  falhou e porquê diz-se na passagem.
static bool sondagemAplicar(uint8_t indice, ResultadoDaTrama resultado, const TramaModbus& trama,
                            RetratoDoContador& destino) {
  const SondagemTrama& sonda = SONDAGEM_TRAMAS[indice];

  if (resultado == TRAMA_EXCECAO) {
    if (!sondagemExcecaoEResposta(indice, trama)) return false;
    if (indice == SONDA_TRIFASICO)  destino.fases      = FASES_MONOFASICO;
    if (indice == SONDA_EXPORTACAO) destino.exportacao = false;
    return true;
  }

  if (resultado != TRAMA_VALIDA) return false;

  //  Uma trama boa com o comprimento errado é o contador a dizer outra coisa
  //  qualquer. Não se adivinha: descarta-se e tenta-se outra vez.
  if (sonda.bytesEsperados != 0 && trama.numeroDeBytes != sonda.bytesEsperados) return false;

  switch (indice) {
    case SONDA_STATUS:
      destino.status[0] = trama.dados[0];
      destino.status[1] = trama.dados[1];
      break;
    case SONDA_CALENDARIO:
      memcpy(destino.calendario, trama.dados, 6);
      destino.calendario[6] = '\0';
      break;
    case SONDA_POTENCIA:
      destino.potencia = ((uint32_t)trama.dados[0] << 24) | ((uint32_t)trama.dados[1] << 16) |
                         ((uint32_t)trama.dados[2] << 8) | ((uint32_t)trama.dados[3]);
      break;
    case SONDA_TRIFASICO:  destino.fases      = FASES_TRIFASICO; break;
    case SONDA_EXPORTACAO: destino.exportacao = true;            break;
    default:               return false;
  }
  return true;
}

//  Os bits 5:4 do primeiro octeto, com o 5 como mais significativo.
static uint8_t sondagemVersaoHan(const RetratoDoContador& r) {
  return (uint8_t)((r.status[0] >> 4) & 0x03);
}

//  O calendário publica-se cru, e o ciclo e o número de períodos tiram-se
//  dele. O que vem lido sem erro mas fora do esperado fica desconhecido, e o
//  cru continua lá para se ver.
static void sondagemPublicarRetrato(const RetratoDoContador& r, int64_t agora) {
  EstadoSondagemMundo& d = sondagemTrabalho;

  d.mundoApurado.definir(true);
  d.numeroDeFases.definir(r.fases);
  d.temExportacao.definir(r.exportacao);
  d.potenciaContratada.definir(r.potencia);
  d.calendarioAtivo.definir(r.calendario);
  d.versaoHan.definir(sondagemVersaoHan(r));
  d.statusControl.definir((uint16_t)(((uint16_t)r.status[0] << 8) | r.status[1]));
  d.apuradoEmMs.definir(agora);

  if (r.calendario[0] == 'C' && r.calendario[1] == 'D')      d.cicloHorario.definir(CICLO_DIARIO);
  else if (r.calendario[0] == 'C' && r.calendario[1] == 'S') d.cicloHorario.definir(CICLO_SEMANAL);
  else                                                       d.cicloHorario.definir(CICLO_DESCONHECIDO);

  switch (r.calendario[2]) {
    case '1': d.numeroDePeriodos.definir(PERIODOS_SIMPLES);      break;
    case '2': d.numeroDePeriodos.definir(PERIODOS_BI_HORARIO);   break;
    case '3': d.numeroDePeriodos.definir(PERIODOS_TRI_HORARIO);  break;
    default:  d.numeroDePeriodos.definir(PERIODOS_DESCONHECIDO); break;
  }
}

//  Retirar o retrato: o apurado a falso, e o resto sem valor, como antes do
//  primeiro apuramento.
static void sondagemRetirarRetrato() {
  EstadoSondagemMundo& d = sondagemTrabalho;
  d.mundoApurado.definir(false);
  d.numeroDeFases.semValor();
  d.temExportacao.semValor();
  d.potenciaContratada.semValor();
  d.calendarioAtivo.semValor();
  d.cicloHorario.semValor();
  d.numeroDePeriodos.semValor();
  d.versaoHan.semValor();
  d.statusControl.semValor();
  d.apuradoEmMs.semValor();
}

// ---------------------------------------------------------------------------
//  O que mudou
// ---------------------------------------------------------------------------
//  Um bit por dado do retrato que conta como mudança de mundo, com o nome do
//  dado. O ciclo e o número de períodos tiram-se do calendário, e o status
//  control conta só pela versão HAN: os outros bits são estado do contador.

static const char* const SONDAGEM_NOMES_DAS_MUDANCAS[] = {
    "numeroDeFases", "temExportacao", "potenciaContratada", "versaoHan", "calendarioAtivo"};

static const uint8_t SONDAGEM_NUMERO_DE_MUDANCAS =
    sizeof(SONDAGEM_NOMES_DAS_MUDANCAS) / sizeof(SONDAGEM_NOMES_DAS_MUDANCAS[0]);

static int32_t sondagemDiferencas(const EstadoSondagemMundo& publicado,
                                  const RetratoDoContador& novo) {
  int32_t mascara = 0;
  if (publicado.numeroDeFases.valor != novo.fases)          mascara |= 1;
  if (publicado.temExportacao.valor != novo.exportacao)     mascara |= 2;
  if (publicado.potenciaContratada.valor != novo.potencia)  mascara |= 4;
  if (publicado.versaoHan.valor != sondagemVersaoHan(novo)) mascara |= 8;
  if (strcmp(publicado.calendarioAtivo.valor, novo.calendario) != 0) mascara |= 16;
  return mascara;
}

//  Os nomes da máscara, separados por vírgulas. Puro: serve também o tradutor.
static void sondagemEscreverMudancas(int32_t mascara, char* destino, size_t tamanho) {
  if (tamanho == 0) return;
  destino[0]     = '\0';
  size_t ocupado = 0;
  for (uint8_t bit = 0; bit < SONDAGEM_NUMERO_DE_MUDANCAS; bit++) {
    if ((mascara & (1L << bit)) == 0) continue;
    const int escritos = snprintf(destino + ocupado, tamanho - ocupado, "%s%s",
                                  ocupado == 0 ? "" : ", ", SONDAGEM_NOMES_DAS_MUDANCAS[bit]);
    if (escritos <= 0 || (size_t)escritos >= tamanho - ocupado) return;
    ocupado += (size_t)escritos;
  }
}

// ---------------------------------------------------------------------------
//  O que se regista de uma sonda que falhou
// ---------------------------------------------------------------------------
//  Só nas TRANSIÇÕES, por sonda: a passagem repete-se com recuo, e uma sonda
//  a falhar sempre da mesma maneira dava uma linha a cada tentativa. A
//  memória limpa-se em cada passagem nova, e quando a sonda dá resultado. O
//  silêncio de todas as sondas perguntadas sai numa linha só, com valor 0.

static uint16_t sondagemCodigoDaFalha(uint8_t indice, ResultadoDaTrama resultado,
                                      const TramaModbus& trama, int32_t& detalhe) {
  const SondagemTrama& sonda = SONDAGEM_TRAMAS[indice];
  detalhe                    = 0;

  switch (resultado) {
    case TRAMA_SEM_TEXTO:    return LOG_SONDA_EM_SILENCIO;
    case TRAMA_CRC_INVALIDO: return LOG_SONDA_CRC_ERRADO;
    case TRAMA_EXCECAO:
      if (sondagemExcecaoEResposta(indice, trama)) return 0;
      detalhe = (int32_t)trama.codigoDeExcecao;
      return LOG_SONDA_EXCECAO_MODBUS;
    case TRAMA_VALIDA:
      if (sonda.bytesEsperados != 0 && trama.numeroDeBytes != sonda.bytesEsperados) {
        detalhe = (int32_t)trama.numeroDeBytes;
        return LOG_SONDA_COMPRIMENTO_ERRADO;
      }
      return 0;
    default:
      detalhe = (int32_t)resultado;
      return LOG_SONDA_MAL_FORMADA;
  }
}

static uint16_t sondagemCodigoAnterior[SONDAGEM_NUMERO_DE_SONDAS];
static int32_t  sondagemDetalheAnterior[SONDAGEM_NUMERO_DE_SONDAS];
static bool     sondagemTodasEmSilencio = false;

static void sondagemEsquecerFalhas() {
  for (uint8_t i = 0; i < SONDAGEM_NUMERO_DE_SONDAS; i++) {
    sondagemCodigoAnterior[i]  = 0;
    sondagemDetalheAnterior[i] = 0;
  }
  sondagemTodasEmSilencio = false;
}

// ---------------------------------------------------------------------------
//  A passagem
// ---------------------------------------------------------------------------

static void sondagemRecomecarEscada() {
  sondagemEsperaAtual      = SONDAGEM_ESPERA_INICIAL_MS;
  sondagemProximaTentativa = agoraEmMs();
}

static void sondagemAbrirPassagem(bool eRevisao) {
  sondagemEmCurso = RetratoDoContador();
  for (uint8_t i = 0; i < SONDAGEM_NUMERO_DE_SONDAS; i++) sondagemFeita[i] = false;
  sondagemEsquecerFalhas();

  sondagemPassagemAberta    = true;
  sondagemEUmaRevisao       = eRevisao;
  sondagemJaAvisouQueFalhou = false;
  sondagemRecomecarEscada();
}

//  Corre as sondas que ainda faltam, uma vez cada. Devolve quantas continuam
//  em falta.
//
//  O log faz-se no fim, com as sondas todas vistas: só aí se sabe se o
//  silêncio foi de todas. Contam só as que a Base respondeu: uma Base calada
//  não diz nada sobre o contador.
static uint8_t sondagemCorrerEmFalta() {
  uint8_t  respondidas = 0;
  uint8_t  emSilencio  = 0;
  uint16_t codigo[SONDAGEM_NUMERO_DE_SONDAS]  = {};
  int32_t  detalhe[SONDAGEM_NUMERO_DE_SONDAS] = {};

  for (uint8_t i = 0; i < SONDAGEM_NUMERO_DE_SONDAS; i++) {
    if (sondagemFeita[i]) continue;

    TramaModbus            trama;
    bool                   baseRespondeu = false;
    const ResultadoDaTrama resultado =
        sondagemPerguntarAoContador(SONDAGEM_TRAMAS[i].hexadecimal, trama, baseRespondeu);

    if (sondagemAplicar(i, resultado, trama, sondagemEmCurso)) {
      sondagemFeita[i]           = true;
      sondagemCodigoAnterior[i]  = 0;
      sondagemDetalheAnterior[i] = 0;
    } else if (baseRespondeu) {
      codigo[i] = sondagemCodigoDaFalha(i, resultado, trama, detalhe[i]);
      if (codigo[i] == LOG_SONDA_EM_SILENCIO) emSilencio++;
    }
    if (baseRespondeu) respondidas++;

    sondagemPublicar();
  }

  if (respondidas > 0 && emSilencio == respondidas) {
    if (!sondagemTodasEmSilencio) {
      registarLog(LOG_AVISO, LOG_SONDA_EM_SILENCIO, 0);
      sondagemTodasEmSilencio = true;
    }
    return sondagemContarEmFalta();
  }

  //  O silêncio geral acabou: as sondas que continuam caladas passam a ser
  //  ditas uma a uma, porque já não é o canal todo.
  if (respondidas > 0 && sondagemTodasEmSilencio) {
    sondagemTodasEmSilencio = false;
    for (uint8_t i = 0; i < SONDAGEM_NUMERO_DE_SONDAS; i++) {
      if (sondagemCodigoAnterior[i] == LOG_SONDA_EM_SILENCIO) sondagemCodigoAnterior[i] = 0;
    }
  }

  for (uint8_t i = 0; i < SONDAGEM_NUMERO_DE_SONDAS; i++) {
    if (codigo[i] == 0) continue;
    if (codigo[i] == sondagemCodigoAnterior[i] && detalhe[i] == sondagemDetalheAnterior[i]) continue;
    registarLog(LOG_AVISO, codigo[i], (int32_t)SONDAGEM_TRAMAS[i].registo * 1000 + detalhe[i]);
    sondagemCodigoAnterior[i]  = codigo[i];
    sondagemDetalheAnterior[i] = detalhe[i];
  }
  return sondagemContarEmFalta();
}

static uint16_t sondagemPrimeiroRegistoEmFalta() {
  for (uint8_t i = 0; i < SONDAGEM_NUMERO_DE_SONDAS; i++) {
    if (!sondagemFeita[i]) return SONDAGEM_TRAMAS[i].registo;
  }
  return 0;
}

//  O UTC da próxima revisão: a primeira horaDaRevisao:SONDAGEM_MINUTO_DA_REVISAO
//  em hora legal depois do utc dado. Os desvios das três regiões são horas
//  inteiras, e por isso o minuto legal é o minuto UTC: basta ir ao próximo
//  minuto certo e andar de hora em hora até a hora legal bater. Numa mudança
//  de hora o dia tem 23 ou 25 horas, e 26 passos chegam sempre.
static bool sondagemUtcDaProximaRevisao(int64_t utc, int64_t& alvo) {
  const int64_t minutoAlvo = (int64_t)SONDAGEM_MINUTO_DA_REVISAO * 60LL;
  int64_t       candidato  = utc + 1;
  int64_t       dentro     = candidato % 3600LL;
  if (dentro < 0) dentro += 3600LL;
  candidato += ((minutoAlvo - dentro) % 3600LL + 3600LL) % 3600LL;

  for (uint8_t passo = 0; passo < 26; passo++, candidato += 3600LL) {
    HoraLegal legal = {};
    if (!relogioParaHoraLegal(candidato, legal)) return false;
    if (legal.hora == sondagemTrabalho.horaDaRevisao.valor) {
      alvo = candidato;
      return true;
    }
  }
  return false;
}

//  A próxima revisão. Com hora, à horaDaRevisao em hora legal, ao minuto
//  SONDAGEM_MINUTO_DA_REVISAO; sem hora fidedigna, daqui a 24 horas, e assim
//  que a hora aparecer a agenda prende-se à hora certa (no ciclo da tarefa).
static void sondagemAgendarRevisao() {
  const int64_t agora = agoraEmMs();
  int64_t       utc   = 0;
  int64_t       alvo  = 0;
  if (relogioUtcDe(agora, utc) && sondagemUtcDaProximaRevisao(utc, alvo)) {
    sondagemProximaRevisao    = agora + (alvo - utc) * 1000LL;
    sondagemRevisaoPresaAHora = true;
    return;
  }
  sondagemProximaRevisao    = agora + SONDAGEM_REVISAO_SEM_HORA_MS;
  sondagemRevisaoPresaAHora = false;
}

static bool sondagemHaHora() {
  int64_t utc = 0;
  return relogioAgora(utc);
}

static void sondagemPedirReinicio() {
  pedirReinicio(REINICIO_POR_MUNDO);
  sondagemProximoPedidoDeReinicioEm = agoraEmMs() + SONDAGEM_INSISTENCIA_DO_REINICIO_MS;
}

//  O mundo mudou: retira-se o retrato, diz-se o que mudou e pede-se o
//  reinício. A partir daqui a tarefa só espera pelo corte. A revisão não se
//  agenda: não há próxima.
static void sondagemMundoMudou(int32_t mascara) {
  char mudancas[sizeof(sondagemTrabalho.mudancasEntreMundos.valor)];
  sondagemEscreverMudancas(mascara, mudancas, sizeof(mudancas));

  sondagemRetirarRetrato();
  sondagemTrabalho.mudancasEntreMundos.definir(mudancas);
  sondagemTrabalho.situacaoDaSondagem.definir(MUNDO_MUDOU);

  sondagemPassagemAberta = false;
  sondagemProximaRevisao = 0;
  sondagemReinicioPedido = true;

  pedirReinicioComLog(REINICIO_POR_MUNDO, LOG_MUNDO_MUDOU, mascara);
  sondagemProximoPedidoDeReinicioEm = agoraEmMs() + SONDAGEM_INSISTENCIA_DO_REINICIO_MS;
}

static void sondagemFecharPassagem() {
  //  Numa revisão, qualquer diferença reinicia o produto. Igual, publica-se
  //  por cima do anterior: os valores são os mesmos e só o instante é novo.
  if (sondagemEUmaRevisao && sondagemTrabalho.mundoApurado.valor) {
    const int32_t mudou = sondagemDiferencas(sondagemTrabalho, sondagemEmCurso);
    if (mudou != 0) {
      sondagemMundoMudou(mudou);
      return;
    }
  } else {
    registarLog(LOG_NOTA, LOG_MUNDO_APURADO, (int32_t)sondagemEmCurso.potencia);
  }

  sondagemPublicarRetrato(sondagemEmCurso, agoraEmMs());
  sondagemPassagemAberta = false;
  sondagemAgendarRevisao();
}

//  Uma volta da passagem, com a Base alcançável.
static void sondagemTentar() {
  if (agoraEmMs() < sondagemProximaTentativa) return;

  if (sondagemCorrerEmFalta() == 0) {
    sondagemFecharPassagem();
    return;
  }

  if (!sondagemJaAvisouQueFalhou) {
    registarLog(LOG_AVISO, LOG_MUNDO_NAO_APURADO, (int32_t)sondagemPrimeiroRegistoEmFalta());
    sondagemJaAvisouQueFalhou = true;
  }

  //  Recuo com teto. Sem ele, um contador calado punha isto a martelar de
  //  cinco em cinco segundos durante horas.
  sondagemProximaTentativa = agoraEmMs() + sondagemEsperaAtual;
  sondagemEsperaAtual *= 2;
  if (sondagemEsperaAtual > SONDAGEM_ESPERA_MAXIMA_MS) sondagemEsperaAtual = SONDAGEM_ESPERA_MAXIMA_MS;
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void sondagemTarefa(void* /*parametro*/) {
  //  Os parâmetros gravados, por cima dos valores iniciais.
  configuracaoCarregar(REGISTO_DA_TAREFA, &sondagemTrabalho);

  sondagemAbrirPassagem(false);

  for (;;) {
    EstadoSondagemMundo& d = sondagemTrabalho;
    sondagemCadencia       = SONDAGEM_CADENCIA_PARADA_MS;

    //  A hora da revisão gravada sem reiniciar: a revisão marcada passa para
    //  a hora nova. Uma passagem aberta agenda a seguinte quando fecha.
    if (configuracaoAplicarNovos(REGISTO_DA_TAREFA, &sondagemTrabalho) && !sondagemPassagemAberta &&
        !sondagemReinicioPedido && sondagemProximaRevisao != 0) {
      sondagemAgendarRevisao();
    }

    if (sondagemReinicioPedido) {
      //  O mundo mudou e o reinício está pedido: não se pergunta mais nada.
      //  Só se volta a pedir se ninguém o tiver anunciado.
      if (!vaiReiniciar() && agoraEmMs() >= sondagemProximoPedidoDeReinicioEm) {
        sondagemPedirReinicio();
      }
    } else if (sondagemPassagemAberta) {
      if (!sondagemBaseAlcancavel()) {
        d.situacaoDaSondagem.definir(MUNDO_A_ESPERA_DA_BASE);
        sondagemBaseEstavaAlcancavel = false;
      } else {
        if (!sondagemBaseEstavaAlcancavel) {
          sondagemRecomecarEscada();
          sondagemBaseEstavaAlcancavel = true;
        }
        d.situacaoDaSondagem.definir(sondagemEUmaRevisao ? MUNDO_A_REVER : MUNDO_A_SONDAR);
        sondagemCadencia = SONDAGEM_CADENCIA_A_SONDAR_MS;
        sondagemTentar();
        if (!sondagemPassagemAberta && !sondagemReinicioPedido) d.situacaoDaSondagem.definir(MUNDO_APURADO);
      }
    } else {
      d.situacaoDaSondagem.definir(MUNDO_APURADO);
      //  Marcada sem hora, e a hora chegou: prende-se à hora certa.
      if (sondagemProximaRevisao != 0 && !sondagemRevisaoPresaAHora && sondagemHaHora()) {
        sondagemAgendarRevisao();
      }
      if (sondagemProximaRevisao != 0 && agoraEmMs() >= sondagemProximaRevisao) {
        sondagemAbrirPassagem(true);
      }
    }

    sondagemPublicar();
    vTaskDelay(pdMS_TO_TICKS(sondagemCadencia));
  }
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  São puros: só o valor, sem estados nem trancas, porque correm na tarefa de
//  quem pede a lista.

//  O registo, com o nome que a tabela das sondas lhe dá.
static void sondagemEscreverRegisto(int32_t registo, char* destino, size_t tamanho) {
  for (uint8_t i = 0; i < SONDAGEM_NUMERO_DE_SONDAS; i++) {
    if ((int32_t)SONDAGEM_TRAMAS[i].registo != registo) continue;
    snprintf(destino, tamanho, "0x%04lX %s", (unsigned long)registo, SONDAGEM_TRAMAS[i].nome);
    return;
  }
  snprintf(destino, tamanho, "0x%04lX", (unsigned long)registo);
}

static void sondagemTraduzirPotencia(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%lu VA contratados", (unsigned long)(uint32_t)valor);
}

static void sondagemTraduzirRegisto(int32_t valor, char* destino, size_t tamanho) {
  sondagemEscreverRegisto(valor, destino, tamanho);
}

static void sondagemTraduzirMudancas(int32_t valor, char* destino, size_t tamanho) {
  sondagemEscreverMudancas(valor, destino, tamanho);
}

//  Registo × 1000. No silêncio, o zero é todas as sondas.
static void sondagemTraduzirSonda(int32_t valor, char* destino, size_t tamanho) {
  if (valor == 0) {
    snprintf(destino, tamanho, "todas as sondas");
    return;
  }
  sondagemEscreverRegisto(valor / 1000, destino, tamanho);
}

static void sondagemTraduzirComprimento(int32_t valor, char* destino, size_t tamanho) {
  char registo[40];
  sondagemEscreverRegisto(valor / 1000, registo, sizeof(registo));
  snprintf(destino, tamanho, "%s, %ld B", registo, (long)(valor % 1000));
}

static void sondagemTraduzirMalFormada(int32_t valor, char* destino, size_t tamanho) {
  char registo[40];
  sondagemEscreverRegisto(valor / 1000, registo, sizeof(registo));
  snprintf(destino, tamanho, "%s, %s", registo, modbusNomeDoResultado(valor % 1000));
}

static void sondagemTraduzirExcecao(int32_t valor, char* destino, size_t tamanho) {
  char registo[40];
  sondagemEscreverRegisto(valor / 1000, registo, sizeof(registo));
  snprintf(destino, tamanho, "%s, %02ld %s", registo, (long)(valor % 1000),
           modbusNomeDaExcecao(valor % 1000));
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void sondagemMundoIniciar() {
  estadoDaTarefa.iniciar();
  REGISTO_DA_TAREFA.aplicarIniciais(&sondagemTrabalho);

  if (!registoRegistar(REGISTO_DA_TAREFA)) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_REGISTADA, (int32_t)BLOCO_DA_SONDAGEM_MUNDO);
  }

  LOGS_REGISTAR_TRADUTOR(LOG_MUNDO_APURADO,            sondagemTraduzirPotencia);
  LOGS_REGISTAR_TRADUTOR(LOG_MUNDO_NAO_APURADO,        sondagemTraduzirRegisto);
  LOGS_REGISTAR_TRADUTOR(LOG_MUNDO_MUDOU,              sondagemTraduzirMudancas);
  LOGS_REGISTAR_TRADUTOR(LOG_SONDA_EM_SILENCIO,        sondagemTraduzirSonda);
  LOGS_REGISTAR_TRADUTOR(LOG_SONDA_CRC_ERRADO,         sondagemTraduzirSonda);
  LOGS_REGISTAR_TRADUTOR(LOG_SONDA_COMPRIMENTO_ERRADO, sondagemTraduzirComprimento);
  LOGS_REGISTAR_TRADUTOR(LOG_SONDA_MAL_FORMADA,        sondagemTraduzirMalFormada);
  LOGS_REGISTAR_TRADUTOR(LOG_SONDA_EXCECAO_MODBUS,     sondagemTraduzirExcecao);

  if (xTaskCreatePinnedToCore(sondagemTarefa, "sondagem_mundo", PILHA_DA_SONDAGEM_MUNDO, nullptr,
                              PRIORIDADE_DA_SONDAGEM_MUNDO, &sondagemHandle,
                              NUCLEO_DA_SONDAGEM_MUNDO) != pdPASS) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_CRIADA, (int32_t)BLOCO_DA_SONDAGEM_MUNDO);
  }
}
