// ============================================================================
//  ota.cpp — A tarefa ota
//
//  Verifica o manifesto uma vez por dia, descarrega a versão nova para a
//  partição inativa, instala-a na hora marcada ou por ordem, e confirma-a
//  depois do arranque. Recebe também o firmware carregado à mão pela rota
//  /api/carregar. As regras e o porquê: documentação da ota, 17.
//
//  QUEM ESCREVE O QUÊ: só esta tarefa publica o estado, mexe no ota.json e
//  muda a partição de arranque. O carregamento corre na tarefa do servidor
//  (httpd), e entrega-lhe o resultado pelo que é partilhado, debaixo de um
//  spinlock.
// ============================================================================

#include "ota.h"

#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <esp_app_format.h>
#include <esp_image_format.h>
#include <esp_mac.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <mbedtls/sha256.h>

#include "agregacao_eletrica.h"
#include "armazenamento.h"
#include "codec_mundo.h"
#include "configuracao.h"
#include "consola.h"
#include "ligacao_local.h"
#include "logs.h"
#include "rede.h"
#include "registo.h"
#include "relogio.h"
#include "rotas.h"
#include "sistema.h"
#include "sondagem_mundo.h"

#define LISTA_DADOS     "ota_dados.h"
#define ESTADO          EstadoOta
#define NOME_DA_TAREFA  "ota"
#define BLOCO_DA_TAREFA BLOCO_DA_OTA
#include "gerar_tabela.h"

static TaskHandle_t otaHandle = nullptr;
static EstadoOta    otaTrabalho;

//  A espera: até ao próximo acontecimento, com um teto; curta enquanto há
//  bytes a passar ou uma imagem por confirmar.
static const int64_t  OTA_ESPERA_MAXIMA_MS            = 60LL * 1000LL;
static const int64_t  OTA_ESPERA_A_CONFIRMAR_MS       = 10LL * 1000LL;
static const int64_t  OTA_ESPERA_COM_BYTES_MS         = 1000LL;
static const int64_t  OTA_SEGUNDOS_POR_DIA            = 86400LL;
static const int64_t  OTA_ESPERA_ENTRE_TENTATIVAS_S   = 15LL * 60LL;
static const uint8_t  OTA_TENTATIVAS_POR_DIA          = 4;
static const uint8_t  OTA_FALHAS_ATE_DESISTIR         = 3;
static const int64_t  OTA_CONFIRMACAO_MAXIMA_MS       = 45LL * 60LL * 1000LL;
static const uint32_t OTA_RESPOSTAS_DA_BASE_MINIMAS   = 10;
static const int64_t  OTA_FOLGA_DAS_TAREFAS_MS        = 10LL * 1000LL;
static const uint16_t OTA_LIMITE_HTTP_MS              = 15000;
static const int64_t  OTA_DESCARGA_PARADA_MS          = 20LL * 1000LL;
static const size_t   OTA_TAMANHO_DO_PEDACO           = 4096;
static const size_t   OTA_TAMANHO_MAXIMO_DO_MANIFESTO = 2048;
static const size_t   OTA_TAMANHO_DA_VERSAO           = 24;

// ============================================================================
//  A marca do firmware
// ============================================================================
//  O descritor da imagem (esp_app_desc_t) leva a versão das bibliotecas do
//  Arduino, e não a nossa. Por isso cada firmware leva esta marca, com a
//  versão: é por ela que se sabe que uma imagem é do Mostrador, e de que
//  versão. Quem procura usa o próprio
//  OTA_MARCA.inicio, para o padrão só existir uma vez na imagem.
struct MarcaDoFirmware {
  char inicio[16];
  char versao[OTA_TAMANHO_DA_VERSAO];
};

extern "C" const MarcaDoFirmware OTA_MARCA __attribute__((used)) = {"\x7f" "MOSTRADOR-FW" "\x01",
                                                                    VERSAO_DO_FIRMWARE};

//  Procura a marca num fluxo de bytes, aos pedaços, sem guardar a imagem.
class ProcuradorDaMarca {
 public:
  void alimentar(const uint8_t* bytes, size_t quantos) {
    const size_t padrao = strlen(OTA_MARCA.inicio);
    for (size_t i = 0; i < quantos && !completa; i++) {
      const char c = (char)bytes[i];
      if (saltar > 0) {
        saltar--;
      } else if (achou) {
        if (c == '\0' || n == sizeof(versao) - 1) {
          versao[n] = '\0';
          completa  = true;
        } else {
          versao[n++] = c;
        }
      } else if (c == OTA_MARCA.inicio[casados]) {
        if (++casados == padrao) {
          achou  = true;
          saltar = sizeof(OTA_MARCA.inicio) - padrao;
        }
      } else {
        casados = (c == OTA_MARCA.inicio[0]) ? 1 : 0;
      }
    }
  }
  bool        encontrou() const { return completa && versao[0] != '\0'; }
  const char* versaoEncontrada() const { return versao; }

 private:
  size_t casados = 0;
  size_t saltar  = 0;
  size_t n       = 0;
  bool   achou   = false;
  bool   completa = false;
  char   versao[OTA_TAMANHO_DA_VERSAO] = {};
};

// ============================================================================
//  As versões
// ============================================================================

//  "a.b.c" em números; falso se não for só algarismos e pontos.
static bool otaPartesDaVersao(const char* texto, uint32_t partes[4]) {
  memset(partes, 0, 4 * sizeof(uint32_t));
  if (texto == nullptr || texto[0] < '0' || texto[0] > '9') return false;
  uint8_t i = 0;
  for (const char* c = texto; *c != '\0'; c++) {
    if (*c == '.') {
      if (++i >= 4 || c[1] < '0' || c[1] > '9') return false;
    } else if (*c >= '0' && *c <= '9') {
      partes[i] = partes[i] * 10 + (uint32_t)(*c - '0');
      if (partes[i] > 1000000) return false;
    } else {
      return false;
    }
  }
  return true;
}

//  > 0 se a for mais recente do que b. Uma versão ilegível nunca é mais
//  recente.
static int otaCompararVersoes(const char* a, const char* b) {
  uint32_t pa[4];
  uint32_t pb[4];
  if (!otaPartesDaVersao(a, pa)) return -1;
  if (!otaPartesDaVersao(b, pb)) return 1;
  for (uint8_t i = 0; i < 4; i++) {
    if (pa[i] != pb[i]) return (pa[i] > pb[i]) ? 1 : -1;
  }
  return 0;
}

//  Para os logs: a × 10000 + b × 100 + c, cada parte cortada ao que cabe.
static int32_t otaCodificarVersao(const char* texto) {
  uint32_t p[4];
  if (!otaPartesDaVersao(texto, p)) return 0;
  return (int32_t)((p[0] > 99999 ? 99999 : p[0]) * 10000 + (p[1] > 99 ? 99 : p[1]) * 100 +
                   (p[2] > 99 ? 99 : p[2]));
}

// ============================================================================
//  O ota.json
// ============================================================================
//  A versão a instalar (escrita antes de mudar de partição), a que falhou e
//  quantas vezes, e a origem da imagem de cada partição, com a versão dela,
//  escrita ao instalar: uma gravação por cabo troca a versão, e a origem
//  deixa de valer.
struct OrigemDeParticao {
  char           particao[17];
  char           versao[OTA_TAMANHO_DA_VERSAO];
  OrigemDaImagem origem;
};

static const uint8_t OTA_PARTICOES_DE_APLICACAO = 2;

struct RegistoDaOta {
  char             pendente[OTA_TAMANHO_DA_VERSAO];
  char             particaoPendente[17];
  OrigemDeParticao origens[OTA_PARTICOES_DE_APLICACAO];
  char             recusada[OTA_TAMANHO_DA_VERSAO];
  uint8_t          falhas;
};

static RegistoDaOta otaRegisto = {};

static const char* otaTextoDaOrigem(OrigemDaImagem origem) {
  const Opcao* o = opcaoDoValor(&LISTA_DE_OrigemDaImagem, (int32_t)origem);
  return (o != nullptr) ? o->texto : "cabo";
}

static OrigemDaImagem otaOrigemDoTexto(const char* texto) {
  const Opcao* o = (texto != nullptr) ? opcaoDoTexto(&LISTA_DE_OrigemDaImagem, texto) : nullptr;
  return (o != nullptr) ? (OrigemDaImagem)o->valor : ORIGEM_POR_CABO;
}

static void otaCopiarTexto(char* destino, size_t tamanho, const char* origem) {
  snprintf(destino, tamanho, "%s", (origem != nullptr) ? origem : "");
}

static void otaLerRegisto() {
  otaRegisto = {};
  uint8_t bytes[512];
  size_t  lidos = 0;
  if (!armazenamentoLerFicheiro(FICHEIRO_DA_OTA, bytes, sizeof(bytes), lidos)) return;
  JsonDocument doc;
  if (deserializeJson(doc, bytes, lidos) != DeserializationError::Ok) return;
  otaCopiarTexto(otaRegisto.pendente, sizeof(otaRegisto.pendente), doc["pendente"] | "");
  otaCopiarTexto(otaRegisto.particaoPendente, sizeof(otaRegisto.particaoPendente),
                 doc["particaoPendente"] | "");
  JsonArrayConst origens = doc["origens"];
  uint8_t        i       = 0;
  for (JsonObjectConst o : origens) {
    if (i >= OTA_PARTICOES_DE_APLICACAO) break;
    OrigemDeParticao& destino = otaRegisto.origens[i++];
    otaCopiarTexto(destino.particao, sizeof(destino.particao), o["particao"] | "");
    otaCopiarTexto(destino.versao, sizeof(destino.versao), o["versao"] | "");
    destino.origem = otaOrigemDoTexto(o["origem"] | "");
  }
  otaCopiarTexto(otaRegisto.recusada, sizeof(otaRegisto.recusada), doc["recusada"] | "");
  otaRegisto.falhas = (uint8_t)(doc["falhas"] | 0);
}

static void otaGravarRegisto() {
  JsonDocument doc;
  doc["pendente"]         = otaRegisto.pendente;
  doc["particaoPendente"] = otaRegisto.particaoPendente;
  JsonArray origens       = doc["origens"].to<JsonArray>();
  for (const OrigemDeParticao& o : otaRegisto.origens) {
    if (o.particao[0] == '\0') continue;
    JsonObject entrada  = origens.add<JsonObject>();
    entrada["particao"] = o.particao;
    entrada["versao"]   = o.versao;
    entrada["origem"]   = otaTextoDaOrigem(o.origem);
  }
  doc["recusada"]         = otaRegisto.recusada;
  doc["falhas"]           = otaRegisto.falhas;
  char         texto[512];
  const size_t n = serializeJson(doc, texto, sizeof(texto));
  armazenamentoGravarFicheiro(FICHEIRO_DA_OTA, (const uint8_t*)texto, n);
}

// ============================================================================
//  O que se partilha com o servidor e a consola
// ============================================================================

struct PartilhadoDaOta {
  bool     ocupada;               // uma descarga ou um carregamento em curso
  bool     aConfirmar;            // a imagem em execução ainda por confirmar
  bool     temCandidata;          // há versão nova na partição inativa
  char     versaoCandidata[OTA_TAMANHO_DA_VERSAO];
  bool     pedidoDeInstalar;
  bool     pedidoDeVerificar;
  bool     carregadaPorInstalar;  // um carregamento acabou bem
  char     versaoCarregada[OTA_TAMANHO_DA_VERSAO];
  bool     aReceber;
  bool     temBytes;
  uint32_t bytesGravados;
  bool     temResultadoDoCarregamento;
  ResultadoDaOta resultadoDoCarregamento;
};

static PartilhadoDaOta otaPartilhado = {};
static portMUX_TYPE    otaTranca     = portMUX_INITIALIZER_UNLOCKED;

static bool otaOcupar() {
  bool conseguiu = false;
  portENTER_CRITICAL(&otaTranca);
  if (!otaPartilhado.ocupada) {
    otaPartilhado.ocupada = true;
    conseguiu             = true;
  }
  portEXIT_CRITICAL(&otaTranca);
  return conseguiu;
}

static void otaLibertar() {
  portENTER_CRITICAL(&otaTranca);
  otaPartilhado.ocupada  = false;
  otaPartilhado.aReceber = false;
  portEXIT_CRITICAL(&otaTranca);
}

static void otaContarBytes(uint32_t gravados) {
  portENTER_CRITICAL(&otaTranca);
  otaPartilhado.temBytes      = true;
  otaPartilhado.bytesGravados = gravados;
  portEXIT_CRITICAL(&otaTranca);
}

// ============================================================================
//  A gravação de uma imagem na partição inativa
// ============================================================================
//  A mesma para a descarga e para o carregamento: confere o cabeçalho no
//  primeiro pedaço, antes de apagar o que quer que seja, escreve aos pedaços,
//  calcula o SHA-256 e procura a marca pelo caminho.
class GravadorDeImagem {
 public:
  ResultadoDaOta comecar(size_t tamanho) {
    destino  = esp_ota_get_next_update_partition(nullptr);
    esperado = tamanho;
    if (destino == nullptr) return OTA_ESCRITA_FALHOU;
    if (tamanho == 0 || tamanho > destino->size) return OTA_IMAGEM_NAO_CABE;
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_starts(&sha, 0);
    shaIniciado = true;
    return OTA_SEM_NOVIDADE;
  }

  //  Falso numa falha, que fica no falha().
  bool escrever(const uint8_t* bytes, size_t quantos) {
    if (resultado != OTA_SEM_NOVIDADE) return false;
    if (gravados + quantos > esperado) return falhar(OTA_IMAGEM_NAO_CABE);
    mbedtls_sha256_update(&sha, bytes, quantos);
    marca.alimentar(bytes, quantos);
    if (!aberto) {
      //  O cabeçalho: 24 B, mais 8 do segmento, mais o descritor da aplicação.
      const size_t falta = sizeof(cabeca) - naCabeca;
      const size_t parte = (quantos < falta) ? quantos : falta;
      memcpy(cabeca + naCabeca, bytes, parte);
      naCabeca += parte;
      bytes += parte;
      quantos -= parte;
      if (naCabeca < sizeof(cabeca) && gravados + naCabeca < esperado) return true;
      if (!cabecaValida()) return falhar(OTA_IMAGEM_INVALIDA);
      if (esp_ota_begin(destino, OTA_WITH_SEQUENTIAL_WRITES, &pega) != ESP_OK) return falhar(OTA_ESCRITA_FALHOU);
      aberto = true;
      if (esp_ota_write(pega, cabeca, naCabeca) != ESP_OK) return falhar(OTA_ESCRITA_FALHOU);
      gravados += naCabeca;
    }
    if (quantos > 0) {
      if (esp_ota_write(pega, bytes, quantos) != ESP_OK) return falhar(OTA_ESCRITA_FALHOU);
      gravados += quantos;
    }
    otaContarBytes((uint32_t)gravados);
    return true;
  }

  //  Fecha e confere: o tamanho, o SHA-256 (se vier), a marca e a versão (se
  //  vier), e a imagem pelo esp_ota_end. A versão da marca fica em versao.
  ResultadoDaOta concluir(const uint8_t* shaEsperado, const char* versaoEsperada, char* versao,
                          size_t tamanhoDaVersao) {
    if (resultado != OTA_SEM_NOVIDADE) return resultado;
    if (gravados != esperado) return recusar(OTA_DESCARGA_CORTADA);
    uint8_t calculado[32];
    mbedtls_sha256_finish(&sha, calculado);
    if (shaEsperado != nullptr && memcmp(calculado, shaEsperado, 32) != 0) return recusar(OTA_SHA_ERRADO);
    if (!marca.encontrou()) return recusar(OTA_IMAGEM_INVALIDA);
    if (versaoEsperada != nullptr && strcmp(marca.versaoEncontrada(), versaoEsperada) != 0) {
      return recusar(OTA_VERSAO_DIFERENTE);
    }
    const esp_err_t fim = esp_ota_end(pega);
    aberto = false;
    if (fim != ESP_OK) return recusar(OTA_IMAGEM_INVALIDA);
    snprintf(versao, tamanhoDaVersao, "%s", marca.versaoEncontrada());
    return OTA_VERSAO_NOVA;
  }

  ~GravadorDeImagem() {
    if (aberto) esp_ota_abort(pega);
    if (shaIniciado) mbedtls_sha256_free(&sha);
  }

  ResultadoDaOta falha() const { return resultado; }
  size_t         jaGravados() const { return gravados; }

 private:
  bool falhar(ResultadoDaOta r) {
    resultado = r;
    return false;
  }
  ResultadoDaOta recusar(ResultadoDaOta r) {
    resultado = r;
    return r;
  }

  bool cabecaValida() const {
    if (naCabeca < sizeof(cabeca)) return false;
    esp_image_header_t cabecalho;
    memcpy(&cabecalho, cabeca, sizeof(cabecalho));
    if (cabecalho.magic != ESP_IMAGE_HEADER_MAGIC) return false;
    if (cabecalho.chip_id != ESP_CHIP_ID_ESP32S3) return false;
    esp_app_desc_t descritor;
    memcpy(&descritor, cabeca + sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t),
           sizeof(descritor));
    return descritor.magic_word == ESP_APP_DESC_MAGIC_WORD;
  }

  const esp_partition_t*  destino = nullptr;
  esp_ota_handle_t        pega    = 0;
  size_t                  esperado = 0;
  size_t                  gravados = 0;
  bool                    aberto   = false;
  bool                    shaIniciado = false;
  mbedtls_sha256_context  sha;
  ProcuradorDaMarca       marca;
  uint8_t                 cabeca[sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) +
                                 sizeof(esp_app_desc_t)];
  size_t                  naCabeca  = 0;
  ResultadoDaOta          resultado = OTA_SEM_NOVIDADE;
};

// ============================================================================
//  As partições
// ============================================================================

static EstadoDaImagem otaEstadoDe(const esp_partition_t* particao) {
  esp_ota_img_states_t estado;
  if (particao == nullptr || esp_ota_get_state_partition(particao, &estado) != ESP_OK) {
    return IMAGEM_SEM_ESTADO;
  }
  switch (estado) {
    case ESP_OTA_IMG_NEW:            return IMAGEM_NOVA;
    case ESP_OTA_IMG_PENDING_VERIFY: return IMAGEM_POR_CONFIRMAR;
    case ESP_OTA_IMG_VALID:          return IMAGEM_VALIDA;
    case ESP_OTA_IMG_INVALID:        return IMAGEM_INVALIDA;
    case ESP_OTA_IMG_ABORTED:        return IMAGEM_ABORTADA;
    default:                         return IMAGEM_SEM_ESTADO;
  }
}

//  A versão de uma imagem já gravada: valida-a e procura a marca. Falso se a
//  imagem não for válida ou não for do Mostrador.
static bool otaVersaoDaParticao(const esp_partition_t* particao, char* versao, size_t tamanho,
                                uint32_t& tamanhoDaImagem) {
  versao[0]       = '\0';
  tamanhoDaImagem = 0;
  if (particao == nullptr) return false;
  const esp_partition_pos_t posicao = {particao->address, particao->size};
  esp_image_metadata_t      dados;
  if (esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &posicao, &dados) != ESP_OK) return false;
  tamanhoDaImagem = dados.image_len;

  uint8_t* pedaco = (uint8_t*)heap_caps_malloc(OTA_TAMANHO_DO_PEDACO, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (pedaco == nullptr) return false;
  ProcuradorDaMarca marca;
  for (uint32_t lido = 0; lido < tamanhoDaImagem && !marca.encontrou(); lido += OTA_TAMANHO_DO_PEDACO) {
    const uint32_t n = (tamanhoDaImagem - lido < OTA_TAMANHO_DO_PEDACO) ? tamanhoDaImagem - lido
                                                                        : OTA_TAMANHO_DO_PEDACO;
    if (esp_partition_read(particao, lido, pedaco, n) != ESP_OK) break;
    marca.alimentar(pedaco, n);
  }
  free(pedaco);
  if (!marca.encontrou()) return false;
  snprintf(versao, tamanho, "%s", marca.versaoEncontrada());
  return true;
}

// ============================================================================
//  A situação da tarefa
// ============================================================================

static bool    otaAConfirmar        = false;
static bool    otaTemCandidata      = false;   // na partição inativa, pronta a instalar
static bool    otaCandidataRetida   = false;   // é a que falhou: espera pelo manifesto do dia
static char    otaVersaoCandidata[OTA_TAMANHO_DA_VERSAO] = {};
static uint32_t otaTamanhoCandidata = 0;
static int64_t otaProximaUtc        = 0;       // 0 = por calcular
static uint8_t otaTentativasDeHoje  = 0;
static int64_t otaSegundoDoDia      = 0;
static ResultadoDaOta otaUltimoResultado = OTA_SEM_NOVIDADE;
static int64_t otaEsperaMs         = OTA_ESPERA_COM_BYTES_MS;

//  O reinício anunciado com a imagem por confirmar: a ota já decidiu.
static volatile bool otaReinicioDecidido = false;

static void otaAcordar() {
  if (otaHandle != nullptr) xTaskNotifyGive(otaHandle);
}

static void otaPublicar() {
  EstadoOta& d = otaTrabalho;
  PartilhadoDaOta p;
  portENTER_CRITICAL(&otaTranca);
  otaPartilhado.aConfirmar   = otaAConfirmar;
  otaPartilhado.temCandidata = otaTemCandidata;
  memcpy(otaPartilhado.versaoCandidata, otaVersaoCandidata, sizeof(otaVersaoCandidata));
  p = otaPartilhado;
  portEXIT_CRITICAL(&otaTranca);

  if (p.aReceber) d.situacaoDaOta.definir(OTA_A_RECEBER);
  if (p.temBytes) d.bytesGravados.definir(p.bytesGravados);
  else            d.bytesGravados.semValor();

  d.pilhaMinimaLivre.definir(pilhaMinimaLivreDestaTarefa());
  d.cadenciaMs.definir(otaEsperaMs);
  d.estadoAtualizadoEmMs.definir(agoraEmMs());
  estadoDaTarefa.publicar(d);
}

static void otaMostrarCandidata() {
  EstadoOta& d = otaTrabalho;
  if (otaTemCandidata) {
    d.versaoDisponivel.definir(otaVersaoCandidata);
    d.tamanhoDaVersaoDisponivel.definir(otaTamanhoCandidata);
  } else {
    d.versaoDisponivel.semValor();
    d.tamanhoDaVersaoDisponivel.semValor();
    d.instalacaoMarcadaParaEmMs.semValor();
  }
}

static void otaMostrarRegisto() {
  EstadoOta& d = otaTrabalho;
  if (otaRegisto.recusada[0] != '\0') {
    d.versaoQueFalhou.definir(otaRegisto.recusada);
    d.falhasDaVersao.definir(otaRegisto.falhas);
  } else {
    d.versaoQueFalhou.semValor();
    d.falhasDaVersao.semValor();
  }
}

//  A origem anotada no ota.json para esta partição e esta versão; sem
//  registo dela, foi gravada por cabo.
static OrigemDaImagem otaOrigemRegistada(const char* particao, const char* versao) {
  for (const OrigemDeParticao& o : otaRegisto.origens) {
    if (strcmp(o.particao, particao) == 0 && strcmp(o.versao, versao) == 0) return o.origem;
  }
  return ORIGEM_POR_CABO;
}

//  Anota a origem da imagem que acabou de chegar à outra partição: na
//  entrada dessa partição, ou, sem ela, na que não é da partição em
//  execução. Não grava: quem chama grava o ota.json.
static void otaAnotarOrigem(const esp_partition_t* outra, const char* versao, OrigemDaImagem origem) {
  const esp_partition_t* emExecucao = esp_ota_get_running_partition();
  OrigemDeParticao*      entrada    = nullptr;
  for (OrigemDeParticao& o : otaRegisto.origens) {
    if (strcmp(o.particao, outra->label) == 0) entrada = &o;
  }
  for (OrigemDeParticao& o : otaRegisto.origens) {
    if (entrada == nullptr && (emExecucao == nullptr || strcmp(o.particao, emExecucao->label) != 0)) {
      entrada = &o;
    }
  }
  if (entrada == nullptr) entrada = &otaRegisto.origens[0];
  otaCopiarTexto(entrada->particao, sizeof(entrada->particao), outra->label);
  otaCopiarTexto(entrada->versao, sizeof(entrada->versao), versao);
  entrada->origem = origem;
}

//  A outra partição: a versão que lá está, de onde veio, e se é candidata a
//  instalar.
static void otaOlharParaAOutraParticao() {
  EstadoOta&             d     = otaTrabalho;
  const esp_partition_t* outra = esp_ota_get_next_update_partition(nullptr);
  if (outra != nullptr) d.espacoParaImagem.definir((uint32_t)outra->size);

  char     versao[OTA_TAMANHO_DA_VERSAO];
  uint32_t tamanho = 0;
  if (!otaVersaoDaParticao(outra, versao, sizeof(versao), tamanho)) {
    d.versaoNaOutraParticao.semValor();
    d.estadoDaOutraParticao.definir(IMAGEM_VAZIA);
    d.origemDaOutraParticao.semValor();
    return;
  }
  d.versaoNaOutraParticao.definir(versao);
  d.estadoDaOutraParticao.definir(otaEstadoDe(outra));
  d.origemDaOutraParticao.definir(otaOrigemRegistada(outra->label, versao));

  //  A imagem em execução por confirmar tem a anterior na outra partição: é
  //  para onde se volta, e nunca se instala.
  if (otaAConfirmar || otaCompararVersoes(versao, VERSAO_DO_FIRMWARE) <= 0) return;
  snprintf(otaVersaoCandidata, sizeof(otaVersaoCandidata), "%s", versao);
  otaTamanhoCandidata = tamanho;
  if (strcmp(versao, otaRegisto.recusada) == 0) {
    otaCandidataRetida = (otaRegisto.falhas < OTA_FALHAS_ATE_DESISTIR);
  } else {
    otaTemCandidata = true;
  }
}

// ============================================================================
//  O arranque: a imagem em execução, e o que o ota.json diz dela
// ============================================================================

static void otaColherOArranque() {
  EstadoOta&             d          = otaTrabalho;
  const esp_partition_t* emExecucao = esp_ota_get_running_partition();
  const char*            rotulo     = (emExecucao != nullptr) ? emExecucao->label : "?";
  d.particaoEmExecucao.definir(rotulo);
  const EstadoDaImagem estado = otaEstadoDe(emExecucao);
  d.estadoDaImagem.definir(estado);
  otaAConfirmar = (estado == IMAGEM_POR_CONFIRMAR);

  bool mudou = false;
  if (otaRegisto.pendente[0] != '\0') {
    if (strcmp(otaRegisto.pendente, VERSAO_DO_FIRMWARE) == 0 &&
        strcmp(otaRegisto.particaoPendente, rotulo) == 0) {
      //  Arrancou na versão instalada, e na partição dela (as duas podem ter a
      //  mesma versão).
      if (!otaAConfirmar) otaRegisto.pendente[0] = '\0';
    } else {
      //  Voltou à anterior: a versão nova falhou a confirmação.
      if (strcmp(otaRegisto.recusada, otaRegisto.pendente) == 0) {
        if (otaRegisto.falhas < 255) otaRegisto.falhas++;
      } else {
        otaCopiarTexto(otaRegisto.recusada, sizeof(otaRegisto.recusada), otaRegisto.pendente);
        otaRegisto.falhas = 1;
      }
      const int32_t versao = otaCodificarVersao(otaRegisto.pendente);
      registarLog(LOG_AVISO, LOG_OTA_REVERTIDA, versao);
      if (otaRegisto.falhas >= OTA_FALHAS_ATE_DESISTIR) registarLog(LOG_AVISO, LOG_OTA_VERSAO_RECUSADA, versao);
      otaRegisto.pendente[0] = '\0';
    }
    mudou = true;
  }
  if (mudou) otaGravarRegisto();

  //  Sem estado no gestor de arranque é uma gravação por cabo, que apaga o
  //  otadata.
  //  Sem estado, a imagem em execução foi gravada por cabo: uma entrada antiga
  //  desta partição com a mesma versão (um carregamento de um ensaio, por
  //  exemplo) corrige-se, para não se mostrar a origem errada mais tarde, na
  //  outra partição. Só se grava se mudar.
  if (estado == IMAGEM_SEM_ESTADO) {
    for (OrigemDeParticao& o : otaRegisto.origens) {
      if (strcmp(o.particao, rotulo) == 0 && strcmp(o.versao, VERSAO_DO_FIRMWARE) == 0 &&
          o.origem != ORIGEM_POR_CABO) {
        o.origem = ORIGEM_POR_CABO;
        otaGravarRegisto();
      }
    }
  }
  d.origemDaImagem.definir(estado == IMAGEM_SEM_ESTADO ? ORIGEM_POR_CABO
                                                       : otaOrigemRegistada(rotulo, VERSAO_DO_FIRMWARE));
  if (otaAConfirmar) d.confirmacaoAteEmMs.definir(OTA_CONFIRMACAO_MAXIMA_MS);
  otaMostrarRegisto();
}

// ============================================================================
//  A confirmação
// ============================================================================

//  As primeiras gravações válidas, lidas do que o armazenamento e a
//  agregacao_eletrica já publicam. Os registos gravados ficam sem valor até
//  ao primeiro deste arranque, e o enchimento a 0xFF não lhes toca.
struct GravacoesDoArranque {
  bool    poste;           // um poste de energia (7023)
  int64_t minutoMono;      // o último minuto elétrico gravado (7029), ou -1
  int64_t minutoTri;       // o mesmo, no trifásico (7032), ou -1
};

static void otaCopiarGravacoes(const EstadoArmazenamento& e, void* contexto) {
  GravacoesDoArranque& g = *static_cast<GravacoesDoArranque*>(contexto);
  g.poste      = e.ultimoRegistoDeEnergiaEmUtc.valorJaExisteFuncao();
  g.minutoMono = e.ultimoRegistoDeMonoEletricoEmUtc.valorJaExisteFuncao() ? e.ultimoRegistoDeMonoEletricoEmUtc.valor : -1;
  g.minutoTri  = e.ultimoRegistoDeTriEletricoEmUtc.valorJaExisteFuncao() ? e.ultimoRegistoDeTriEletricoEmUtc.valor : -1;
}

//  O último minuto fechado neste arranque, se teve valor (as médias só se
//  publicam ao vivo, nunca pela reconstrução); -1 sem ele.
static void otaCopiarMinutoComValor(const EstadoAgregacaoEletrica& e, void* contexto) {
  const bool comValor = e.ultimoMinutoTensaoL1.valorJaExisteFuncao() || e.ultimoMinutoAparente.valorJaExisteFuncao();
  *static_cast<int64_t*>(contexto) =
      (comValor && e.ultimoMinutoFechadoInicioEmUtc.valorJaExisteFuncao()) ? e.ultimoMinutoFechadoInicioEmUtc.valor : -1;
}

//  Um poste de energia gravado, e um minuto elétrico com valor gravado: o
//  minuto gravado tem de ser o mesmo que teve valor, e não um anterior a 0xFF
//  ainda à frente na fila.
static bool otaPrimeirasGravacoes() {
  GravacoesDoArranque g = {false, -1, -1};
  armazenamentoConsultar(otaCopiarGravacoes, &g);
  if (!g.poste) return false;
  int64_t minuto = -1;
  agregacaoEletricaConsultar(otaCopiarMinutoComValor, &minuto);
  return minuto >= 0 && (minuto == g.minutoMono || minuto == g.minutoTri);
}

struct LeituraDaBase {
  uint32_t respondidos;
  bool     temCodigo;
  int32_t  codigo;
  bool     silencioConhecido;
  bool     emSilencio;
  bool     temEnergia;
  int64_t  nascimentoDaEnergia;
};

static void otaCopiarCodec(const EstadoCodecMundo& e, void* contexto) {
  LeituraDaBase& l      = *static_cast<LeituraDaBase*>(contexto);
  l.respondidos         = e.pedidosDeDadosRespondidos.valor;
  l.temCodigo           = e.ultimoCodigoDosDados.valorJaExisteFuncao();
  l.codigo              = e.ultimoCodigoDosDados.valor;
  l.silencioConhecido   = e.contadorEmSilencio.valorJaExisteFuncao();
  l.emSilencio          = e.contadorEmSilencio.valor;
  l.temEnergia          = e.energiaImportada.valorJaExisteFuncao();
  l.nascimentoDaEnergia = e.energiaImportada.nascimento;
}

static void otaCopiarHora(const EstadoRelogio& e, void* contexto) {
  *static_cast<bool*>(contexto) = e.situacaoDaHora.valorJaExisteFuncao() &&
                                  (e.situacaoDaHora.valor == HORA_CONFIRMADA ||
                                   e.situacaoDaHora.valor == HORA_SEM_CONFIRMACAO);
}

static void otaCopiarServidor(const EstadoLigacaoLocal& e, void* contexto) {
  *static_cast<bool*>(contexto) = e.situacaoDoServidor.valor == SERVIDOR_NO_AR;
}

static void otaCopiarMundo(const EstadoSondagemMundo& e, void* contexto) {
  *static_cast<bool*>(contexto) = e.mundoApurado.valorJaExisteFuncao() && e.mundoApurado.valor;
}

//  Um dado inteiro de uma tarefa, pelo nome, a partir do registo.
static bool otaLerInteiroDaTarefa(const RegistoDeTarefa& tarefa, const char* nome, int64_t& valor) {
  const LinhaDado* linha = registoLinhaPorNome(tarefa, nome);
  LeituraDeDado    leitura;
  if (linha == nullptr || !registoLerDado(linha->numero, leitura) || !leitura.valorJaExiste) return false;
  valor = 0;
  memcpy(&valor, leitura.valor, (linha->tamanho < sizeof(valor)) ? linha->tamanho : sizeof(valor));
  return true;
}

//  Cada tarefa registada atualizou o estado dentro de três cadências.
static bool otaTarefasVivas() {
  const int64_t agora = agoraEmMs();
  for (uint8_t i = 0; i < registoQuantas(); i++) {
    const RegistoDeTarefa* tarefa = registoPorIndice(i);
    if (tarefa == nullptr || tarefa->bloco == BLOCO_DA_OTA) continue;
    int64_t atualizado = 0;
    int64_t cadencia   = 0;
    if (!otaLerInteiroDaTarefa(*tarefa, "estadoAtualizadoEmMs", atualizado)) return false;
    otaLerInteiroDaTarefa(*tarefa, "cadenciaMs", cadencia);
    if (agora - atualizado > 3 * cadencia + OTA_FOLGA_DAS_TAREFAS_MS) return false;
  }
  return true;
}

//  O primeiro critério em falta, ou -1 com todos cumpridos. Uma regra só:
//  a imagem só se confirma com todos, também num reinício anunciado.
static int32_t otaCriterioEmFalta() {
  if (!otaPrimeirasGravacoes()) return CRITERIO_PRIMEIRAS_GRAVACOES;

  bool hora = false;
  relogioConsultar(otaCopiarHora, &hora);
  if (!hora) return CRITERIO_HORA;

  const MontagemDaFlash montagem = armazenamentoMontagem();
  if (montagem != MONTAGEM_FEITA && montagem != MONTAGEM_FEITA_DEPOIS_DE_FORMATAR) return CRITERIO_FLASH;

  bool servidor = false;
  ligacaoLocalConsultar(otaCopiarServidor, &servidor);
  if (!servidor) return CRITERIO_SERVIDOR;

  bool mundo = false;
  sondagemMundoConsultar(otaCopiarMundo, &mundo);
  if (!mundo) return CRITERIO_MUNDO;

  LeituraDaBase base = {};
  codecMundoConsultar(otaCopiarCodec, &base);
  if (base.respondidos < OTA_RESPOSTAS_DA_BASE_MINIMAS || !base.temCodigo || base.codigo != 200 ||
      !base.silencioConhecido || base.emSilencio || !base.temEnergia || base.nascimentoDaEnergia <= 0) {
    return CRITERIO_BASE;
  }

  if (!otaTarefasVivas()) return CRITERIO_TAREFAS;
  return -1;
}

static void otaConfirmar() {
  EstadoOta& d = otaTrabalho;
  //  Um reinício anunciado por outro: confirma-se já, se o resto estiver
  //  cumprido; senão diz-se que a versão nova vai voltar atrás.
  const bool    reinicio = vaiReiniciar() && !otaReinicioDecidido;
  const int32_t falta    = otaCriterioEmFalta();
  if (reinicio && falta >= 0) {
    d.criterioEmFalta.definir((CriterioDaConfirmacao)falta);
    d.situacaoDaOta.definir(OTA_A_REVERTER);
    registarLog(LOG_AVISO, LOG_OTA_REINICIO_ANTES_DA_CONFIRMACAO, falta);
    otaReinicioDecidido = true;
    return;
  }
  if (falta < 0) {
    if (esp_ota_mark_app_valid_cancel_rollback() != ESP_OK) return;
    otaAConfirmar       = false;
    otaReinicioDecidido = true;
    d.estadoDaImagem.definir(IMAGEM_VALIDA);
    d.imagemConfirmadaEmMs.definir(agoraEmMs());
    d.confirmacaoAteEmMs.semValor();
    d.criterioEmFalta.semValor();
    d.situacaoDaOta.definir(OTA_PARADA);
    registarLog(LOG_NOTA, LOG_OTA_CONFIRMADA, otaCodificarVersao(VERSAO_DO_FIRMWARE));
    otaRegisto.pendente[0] = '\0';
    //  A versão que tinha falhado provou que funciona neste produto: as
    //  falhas dela apagam-se.
    if (strcmp(otaRegisto.recusada, VERSAO_DO_FIRMWARE) == 0) {
      otaRegisto.recusada[0] = '\0';
      otaRegisto.falhas      = 0;
      otaMostrarRegisto();
    }
    otaGravarRegisto();
    otaOlharParaAOutraParticao();
    otaMostrarCandidata();
    return;
  }
  d.criterioEmFalta.definir((CriterioDaConfirmacao)falta);
  d.situacaoDaOta.definir(OTA_A_CONFIRMAR);

  //  O prazo esgotou: volta-se à anterior, pelo reinício do sistema, que deixa
  //  as outras tarefas salvarem. No arranque seguinte conta-se a falha. A
  //  imagem em execução marca-se inválida, e a anterior arranca no estado que
  //  tinha: escolhê-la com o esp_ota_set_boot_partition fazia dela uma imagem
  //  nova, por confirmar, e podia saltar-se de partição em partição.
  if (!vaiReiniciar() && agoraEmMs() >= OTA_CONFIRMACAO_MAXIMA_MS) {
    if (esp_ota_mark_app_invalid_rollback() == ESP_OK) {
      d.situacaoDaOta.definir(OTA_A_REVERTER);
      otaReinicioDecidido = true;
      pedirReinicioComLog(REINICIO_POR_OTA, LOG_OTA_NAO_CONFIRMADA, falta);
    }
  }
}

//  O Arduino confirma sozinho a imagem no arranque, a não ser que isto diga
//  que sim: a confirmação é da ota (otaConfirmar).
extern "C" bool verifyRollbackLater() { return true; }

bool otaJaSalvou() {
  bool aConfirmar = false;
  portENTER_CRITICAL(&otaTranca);
  aConfirmar = otaPartilhado.aConfirmar;
  portEXIT_CRITICAL(&otaTranca);
  if (!aConfirmar || otaReinicioDecidido) return true;
  otaAcordar();
  return false;
}

// ============================================================================
//  A instalação
// ============================================================================

static void otaInstalar(const char* versao, OrigemDaImagem origem) {
  EstadoOta&             d     = otaTrabalho;
  const esp_partition_t* outra = esp_ota_get_next_update_partition(nullptr);
  if (outra == nullptr || esp_ota_set_boot_partition(outra) != ESP_OK) {
    otaUltimoResultado = OTA_ESCRITA_FALHOU;
    d.resultadoDaUltimaVerificacao.definir(OTA_ESCRITA_FALHOU);
    return;
  }
  otaCopiarTexto(otaRegisto.pendente, sizeof(otaRegisto.pendente), versao);
  otaCopiarTexto(otaRegisto.particaoPendente, sizeof(otaRegisto.particaoPendente), outra->label);
  otaAnotarOrigem(outra, versao, origem);
  otaGravarRegisto();
  d.situacaoDaOta.definir(OTA_A_REINICIAR);
  pedirReinicioComLog(REINICIO_POR_OTA, LOG_OTA_A_INSTALAR, otaCodificarVersao(versao));
}

//  A hora da instalação marcada: agora, se já se está nessa hora legal.
static bool otaInstalacaoMarcada(int64_t agoraUtc, int64_t& marcadaUtc) {
  if (!relogioUtcDoProximoInicioDaHora(agoraUtc - 3600LL, otaTrabalho.horaDaInstalacao.valor, marcadaUtc)) {
    return false;
  }
  if (marcadaUtc + 3600LL <= agoraUtc) {
    return relogioUtcDoProximoInicioDaHora(agoraUtc, otaTrabalho.horaDaInstalacao.valor, marcadaUtc);
  }
  return true;
}

// ============================================================================
//  A verificação e a descarga
// ============================================================================

extern const uint8_t otaCertificadosInicio[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t otaCertificadosFim[] asm("_binary_x509_crt_bundle_end");

static void otaPrepararCliente(NetworkClientSecure& cliente, HTTPClient& http) {
  cliente.setCACertBundle(otaCertificadosInicio, (size_t)(otaCertificadosFim - otaCertificadosInicio));
  http.setTimeout(OTA_LIMITE_HTTP_MS);
  http.setConnectTimeout(OTA_LIMITE_HTTP_MS);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setUserAgent("Mostrador/" VERSAO_DO_FIRMWARE);
}

static bool otaHexParaBytes(const char* hex, uint8_t* destino, size_t bytes) {
  if (hex == nullptr || strlen(hex) != bytes * 2) return false;
  for (size_t i = 0; i < bytes; i++) {
    uint8_t v = 0;
    for (uint8_t k = 0; k < 2; k++) {
      const char c = hex[i * 2 + k];
      v <<= 4;
      if (c >= '0' && c <= '9')      v |= (uint8_t)(c - '0');
      else if (c >= 'a' && c <= 'f') v |= (uint8_t)(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') v |= (uint8_t)(c - 'A' + 10);
      else return false;
    }
    destino[i] = v;
  }
  return true;
}

struct Manifesto {
  char    versao[OTA_TAMANHO_DA_VERSAO];
  char    endereco[256];
  uint8_t sha[32];
};

static ResultadoDaOta otaLerManifesto(Manifesto& m, int32_t& codigo) {
  NetworkClientSecure cliente;
  HTTPClient          http;
  otaPrepararCliente(cliente, http);
  if (!http.begin(cliente, otaTrabalho.enderecoDasAtualizacoes.valor)) return OTA_ERRO_NA_LIGACAO;
  codigo = http.GET();
  if (codigo != 200) {
    http.end();
    return (codigo < 0) ? OTA_ERRO_NA_LIGACAO : OTA_ERRO_HTTP;
  }
  const int tamanho = http.getSize();
  if (tamanho > (int)OTA_TAMANHO_MAXIMO_DO_MANIFESTO) {
    http.end();
    return OTA_MANIFESTO_ILEGIVEL;
  }
  JsonDocument doc;
  const DeserializationError erro = deserializeJson(doc, http.getString());
  http.end();
  if (erro != DeserializationError::Ok) return OTA_MANIFESTO_ILEGIVEL;

  const char* versao   = doc["version"] | "";
  const char* endereco = doc["url"] | "";
  uint32_t    partes[4];
  if (!otaPartesDaVersao(versao, partes) || strlen(versao) >= sizeof(m.versao) ||
      strncmp(endereco, "https://", 8) != 0 || strlen(endereco) >= sizeof(m.endereco) ||
      !otaHexParaBytes(doc["sha256"] | "", m.sha, sizeof(m.sha))) {
    return OTA_MANIFESTO_ILEGIVEL;
  }
  snprintf(m.versao, sizeof(m.versao), "%s", versao);
  snprintf(m.endereco, sizeof(m.endereco), "%s", endereco);
  return OTA_SEM_NOVIDADE;
}

static ResultadoDaOta otaDescarregar(const Manifesto& m, int32_t& codigo) {
  uint8_t* pedaco = (uint8_t*)heap_caps_malloc(OTA_TAMANHO_DO_PEDACO, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (pedaco == nullptr) return OTA_SEM_MEMORIA;

  NetworkClientSecure cliente;
  HTTPClient          http;
  otaPrepararCliente(cliente, http);
  ResultadoDaOta resultado = OTA_ERRO_NA_LIGACAO;
  if (http.begin(cliente, m.endereco)) {
    codigo = http.GET();
    if (codigo != 200) {
      resultado = (codigo < 0) ? OTA_ERRO_NA_LIGACAO : OTA_ERRO_HTTP;
    } else {
      const int        tamanho = http.getSize();
      GravadorDeImagem gravador;
      resultado = (tamanho > 0) ? gravador.comecar((size_t)tamanho) : OTA_IMAGEM_NAO_CABE;
      NetworkClient*   fluxo        = http.getStreamPtr();
      int64_t          ultimoPedaco = agoraEmMs();
      int64_t          ultimaPublicacao = 0;
      while (resultado == OTA_SEM_NOVIDADE && gravador.jaGravados() < (size_t)tamanho) {
        const int disponiveis = fluxo->available();
        if (disponiveis > 0) {
          const size_t falta = (size_t)tamanho - gravador.jaGravados();
          size_t       n     = (size_t)disponiveis;
          if (n > OTA_TAMANHO_DO_PEDACO) n = OTA_TAMANHO_DO_PEDACO;
          if (n > falta) n = falta;
          const int lidos = fluxo->readBytes(pedaco, n);
          if (lidos > 0) {
            ultimoPedaco = agoraEmMs();
            if (!gravador.escrever(pedaco, (size_t)lidos)) resultado = gravador.falha();
          }
        } else if (!fluxo->connected() || agoraEmMs() - ultimoPedaco > OTA_DESCARGA_PARADA_MS) {
          resultado = OTA_DESCARGA_CORTADA;
        } else {
          vTaskDelay(pdMS_TO_TICKS(10));
        }
        if (agoraEmMs() - ultimaPublicacao >= OTA_ESPERA_COM_BYTES_MS) {
          otaEsperaMs      = OTA_ESPERA_COM_BYTES_MS;
          ultimaPublicacao = agoraEmMs();
          otaPublicar();
        }
      }
      if (resultado == OTA_SEM_NOVIDADE) {
        char versao[OTA_TAMANHO_DA_VERSAO];
        resultado = gravador.concluir(m.sha, m.versao, versao, sizeof(versao));
        if (resultado == OTA_VERSAO_NOVA) otaTamanhoCandidata = (uint32_t)tamanho;
      }
    }
    http.end();
  }
  free(pedaco);
  return resultado;
}

//  As falhas que podem passar sozinhas tentam-se outra vez daqui a 15 min.
static bool otaFalhaPassageira(ResultadoDaOta r) {
  return r == OTA_SEM_REDE || r == OTA_SEM_HORA || r == OTA_ERRO_NA_LIGACAO || r == OTA_ERRO_HTTP ||
         r == OTA_DESCARGA_CORTADA || r == OTA_SEM_MEMORIA || r == OTA_OCUPADA;
}

static void otaCopiarSta(const EstadoRede& e, void* contexto) {
  *static_cast<bool*>(contexto) = e.situacaoDaSta.valor == STA_LIGADA;
}

static ResultadoDaOta otaVerificarAgora(int32_t& codigo) {
  bool sta = false;
  redeConsultar(otaCopiarSta, &sta);
  if (!sta) return OTA_SEM_REDE;

  EstadoOta& d = otaTrabalho;
  d.situacaoDaOta.definir(OTA_A_VERIFICAR);
  otaPublicar();

  Manifesto            m;
  const ResultadoDaOta lido = otaLerManifesto(m, codigo);
  if (lido != OTA_SEM_NOVIDADE) return lido;

  if (otaCompararVersoes(m.versao, VERSAO_DO_FIRMWARE) <= 0) {
    //  Uma versão retirada do manifesto deixa de se instalar.
    otaTemCandidata    = false;
    otaCandidataRetida = false;
    return OTA_SEM_NOVIDADE;
  }
  if (strcmp(m.versao, otaRegisto.recusada) == 0 && otaRegisto.falhas >= OTA_FALHAS_ATE_DESISTIR) {
    otaTemCandidata = false;
    return OTA_VERSAO_RECUSADA;
  }
  //  Já está na partição inativa: não se descarrega outra vez.
  if ((otaTemCandidata || otaCandidataRetida) && strcmp(m.versao, otaVersaoCandidata) == 0) {
    otaTemCandidata    = true;
    otaCandidataRetida = false;
    return OTA_VERSAO_NOVA;
  }

  if (!otaOcupar()) return OTA_OCUPADA;
  otaTemCandidata    = false;
  otaCandidataRetida = false;
  otaMostrarCandidata();
  d.situacaoDaOta.definir(OTA_A_DESCARREGAR);
  otaPublicar();
  const ResultadoDaOta descarga = otaDescarregar(m, codigo);
  otaLibertar();
  if (descarga == OTA_VERSAO_NOVA) {
    //  A outra partição mudou: a versão, o estado e a origem dela mostram-se
    //  já. A candidata é a descarregada, mesmo que tenha falhado antes.
    const esp_partition_t* outra = esp_ota_get_next_update_partition(nullptr);
    if (outra != nullptr) {
      otaAnotarOrigem(outra, m.versao, ORIGEM_PELA_INTERNET);
      otaGravarRegisto();
    }
    otaOlharParaAOutraParticao();
    snprintf(otaVersaoCandidata, sizeof(otaVersaoCandidata), "%s", m.versao);
    otaTemCandidata    = true;
    otaCandidataRetida = false;
    registarLog(LOG_NOTA, LOG_OTA_DESCARREGADA, otaCodificarVersao(m.versao));
  }
  return descarga;
}

static void otaVerificar(int64_t agoraUtc) {
  EstadoOta& d      = otaTrabalho;
  int32_t    codigo = 0;
  const ResultadoDaOta r = otaVerificarAgora(codigo);

  otaUltimoResultado = r;
  d.ultimaVerificacaoEmMs.definir(agoraEmMs());
  d.resultadoDaUltimaVerificacao.definir(r);
  if (codigo != 0) d.codigoDaUltimaVerificacao.definir(codigo);
  else             d.codigoDaUltimaVerificacao.semValor();
  d.situacaoDaOta.definir(OTA_PARADA);
  registarLog(otaFalhaPassageira(r) ? LOG_AVISO : LOG_NOTA, LOG_OTA_VERIFICADA, (int32_t)r);
  portENTER_CRITICAL(&otaTranca);
  otaPartilhado.temBytes = false;
  portEXIT_CRITICAL(&otaTranca);

  //  A próxima: daqui a 15 min numa falha passageira, até quatro vezes; senão
  //  no segundo do dia seguinte.
  if (otaFalhaPassageira(r) && ++otaTentativasDeHoje < OTA_TENTATIVAS_POR_DIA) {
    otaProximaUtc = agoraUtc + OTA_ESPERA_ENTRE_TENTATIVAS_S;
  } else {
    otaTentativasDeHoje = 0;
    otaProximaUtc       = 0;
  }
  otaMostrarCandidata();
}

//  O primeiro UTC depois de agora no segundo do dia deste produto.
static int64_t otaProximoSegundoDoDia(int64_t agoraUtc) {
  int64_t utc = agoraUtc - (agoraUtc % OTA_SEGUNDOS_POR_DIA) + otaSegundoDoDia;
  if (utc <= agoraUtc) utc += OTA_SEGUNDOS_POR_DIA;
  return utc;
}

// ============================================================================
//  O carregamento (na tarefa do servidor)
// ============================================================================

static bool otaNomeDeFirmware(const char* nome) {
  if (nome == nullptr) return false;
  const size_t n = strlen(nome);
  return strncmp(nome, "firmware", 8) == 0 && n > 12 && strcmp(nome + n - 4, ".bin") == 0;
}

static void otaRotaCarregar(const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  const char* nome = pedido.parametro("nome");
  if (!otaNomeDeFirmware(nome)) {
    resposta.erroDoArgumento("nome", nome, "firmware….bin (os outros ficheiros ainda não se aceitam)");
    return;
  }
  bool aConfirmar = false;
  portENTER_CRITICAL(&otaTranca);
  aConfirmar = otaPartilhado.aConfirmar;
  portEXIT_CRITICAL(&otaTranca);
  if (aConfirmar) {
    resposta.erro(409, "a versão em execução ainda está por confirmar");
    return;
  }
  const esp_partition_t* outra = esp_ota_get_next_update_partition(nullptr);
  if (outra == nullptr || pedido.tamanhoDoCorpo == 0 || pedido.tamanhoDoCorpo > outra->size) {
    resposta.erro(413, "o firmware não cabe na partição");
    return;
  }
  uint8_t* pedaco = (uint8_t*)heap_caps_malloc(OTA_TAMANHO_DO_PEDACO, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (pedaco == nullptr) {
    resposta.erro(503, "sem memória");
    return;
  }
  if (!otaOcupar()) {
    free(pedaco);
    resposta.erro(409, "já há uma atualização em curso");
    return;
  }
  portENTER_CRITICAL(&otaTranca);
  otaPartilhado.aReceber = true;
  portEXIT_CRITICAL(&otaTranca);
  otaAcordar();

  ResultadoDaOta resultado = OTA_SEM_NOVIDADE;
  char           versao[OTA_TAMANHO_DA_VERSAO] = {};
  {
    GravadorDeImagem gravador;
    resultado = gravador.comecar(pedido.tamanhoDoCorpo);
    while (resultado == OTA_SEM_NOVIDADE && gravador.jaGravados() < pedido.tamanhoDoCorpo) {
      const size_t falta = pedido.tamanhoDoCorpo - gravador.jaGravados();
      const int    lidos = pedido.lerCorpo(pedido.contextoDoCorpo, pedaco,
                                           falta < OTA_TAMANHO_DO_PEDACO ? falta : OTA_TAMANHO_DO_PEDACO);
      if (lidos <= 0) resultado = OTA_DESCARGA_CORTADA;
      else if (!gravador.escrever(pedaco, (size_t)lidos)) resultado = gravador.falha();
    }
    if (resultado == OTA_SEM_NOVIDADE) resultado = gravador.concluir(nullptr, nullptr, versao, sizeof(versao));
  }
  free(pedaco);

  portENTER_CRITICAL(&otaTranca);
  otaPartilhado.temResultadoDoCarregamento = true;
  otaPartilhado.resultadoDoCarregamento    = resultado;
  if (resultado == OTA_VERSAO_NOVA) {
    otaPartilhado.carregadaPorInstalar = true;
    memcpy(otaPartilhado.versaoCarregada, versao, sizeof(versao));
  }
  portEXIT_CRITICAL(&otaTranca);
  otaLibertar();
  otaAcordar();

  if (resultado != OTA_VERSAO_NOVA) {
    const Opcao* o = opcaoDoValor(&LISTA_DE_ResultadoDaOta, (int32_t)resultado);
    resposta.erro(resultado == OTA_IMAGEM_NAO_CABE ? 413 : (resultado == OTA_DESCARGA_CORTADA ? 400 : 422),
                  o != nullptr ? o->rotulo : "recusado");
    return;
  }
  //  Responde-se primeiro: a instalação e o reinício são da tarefa, dentro de
  //  um segundo, e a espera mínima do sistema dá tempo à resposta de sair.
  EscritorJson json(resposta);
  json.abrirObjeto();
  json.texto("versao", versao);
  json.inteiro("bytes", (int64_t)pedido.tamanhoDoCorpo);
  json.texto("nota", "a instalar e a reiniciar");
  json.fecharObjeto();
}

static const ArgumentoDaRota OTA_ARGUMENTOS_DE_CARREGAR[] = {
    {"nome", "firmware….bin", "o nome do ficheiro; o corpo é o ficheiro"}};

//  Instalar já a versão descarregada (com a instalação automática desligada).
static void otaRotaInstalar(const PedidoDaRota& /*pedido*/, RespostaDaRota& resposta) {
  char versao[OTA_TAMANHO_DA_VERSAO] = {};
  bool tem                            = false;
  portENTER_CRITICAL(&otaTranca);
  tem = otaPartilhado.temCandidata && !otaPartilhado.ocupada;
  if (tem) {
    otaPartilhado.pedidoDeInstalar = true;
    memcpy(versao, otaPartilhado.versaoCandidata, sizeof(versao));
  }
  portEXIT_CRITICAL(&otaTranca);
  if (!tem) {
    resposta.erro(409, "não há versão descarregada para instalar");
    return;
  }
  otaAcordar();
  EscritorJson json(resposta);
  json.abrirObjeto();
  json.texto("versao", versao);
  json.texto("nota", "a instalar e a reiniciar");
  json.fecharObjeto();
}

// ============================================================================
//  O comando da consola
// ============================================================================

static void otaComando(char** argumentos, uint8_t quantos) {
  const char* acao = (quantos > 0) ? argumentos[0] : "";
  const bool  instalar  = strcmp(acao, "instalar") == 0;
  const bool  verificar = strcmp(acao, "verificar") == 0;
  if (!instalar && !verificar) {
    Serial.println(F("erro: ota verificar|instalar"));
    return;
  }
  bool    aceite = true;
  portENTER_CRITICAL(&otaTranca);
  if (instalar) {
    aceite = otaPartilhado.temCandidata && !otaPartilhado.ocupada;
    if (aceite) otaPartilhado.pedidoDeInstalar = true;
  } else {
    aceite = !otaPartilhado.ocupada && !otaPartilhado.aConfirmar;
    if (aceite) otaPartilhado.pedidoDeVerificar = true;
  }
  portEXIT_CRITICAL(&otaTranca);
  if (!aceite) {
    Serial.println(instalar ? F("erro: não há versão descarregada para instalar")
                            : F("erro: há uma atualização em curso, ou a versão está por confirmar"));
    return;
  }
  otaAcordar();
  Serial.println(instalar ? F("a instalar: o produto reinicia daqui a pouco")
                          : F("a verificar: o resultado sai no estados ota e nos logs"));
}

// ============================================================================
//  O corpo
// ============================================================================

static void otaTarefa(void* /*parametro*/) {
  EstadoOta& d = otaTrabalho;
  configuracaoCarregar(REGISTO_DA_TAREFA, &otaTrabalho);
  armazenamentoEsperarMontagem();
  otaLerRegisto();
  otaColherOArranque();
  otaOlharParaAOutraParticao();
  otaMostrarCandidata();

  uint8_t mac[6] = {};
  esp_efuse_mac_get_default(mac);
  uint32_t resumo = 2166136261u;   // FNV-1a
  for (uint8_t i = 0; i < 6; i++) resumo = (resumo ^ mac[i]) * 16777619u;
  otaSegundoDoDia = (int64_t)(resumo % (uint32_t)OTA_SEGUNDOS_POR_DIA);
  d.horaUtcDaVerificacaoMs.definir(otaSegundoDoDia * 1000LL);

  for (;;) {
    //  Os parâmetros gravados sem reiniciar; a gravação acorda a tarefa, que
    //  dorme até ao próximo acontecimento. Sem a verificação automática, a
    //  próxima esquece-se: ao voltar a ligar, conta-se de novo.
    if (configuracaoAplicarNovos(REGISTO_DA_TAREFA, &otaTrabalho, true) && !d.verificacaoAutomatica.valor) {
      otaProximaUtc = 0;
    }

    //  O que veio do servidor e da consola.
    PartilhadoDaOta p;
    portENTER_CRITICAL(&otaTranca);
    p                                       = otaPartilhado;
    otaPartilhado.pedidoDeInstalar          = false;
    otaPartilhado.pedidoDeVerificar         = false;
    otaPartilhado.carregadaPorInstalar      = false;
    otaPartilhado.temResultadoDoCarregamento = false;
    portEXIT_CRITICAL(&otaTranca);

    if (p.temResultadoDoCarregamento) {
      otaUltimoResultado = p.resultadoDoCarregamento;
      if (p.resultadoDoCarregamento == OTA_VERSAO_NOVA) {
        registarLog(LOG_NOTA, LOG_OTA_CARREGADA, otaCodificarVersao(p.versaoCarregada));
      } else {
        registarLog(LOG_AVISO, LOG_OTA_CARREGAMENTO_RECUSADO, (int32_t)p.resultadoDoCarregamento);
        //  A partição inativa pode ter ficado a meio: a candidata deixa de valer.
        otaTemCandidata    = false;
        otaCandidataRetida = false;
        otaOlharParaAOutraParticao();
        otaMostrarCandidata();
      }
      if (!p.ocupada) d.situacaoDaOta.definir(OTA_PARADA);
    }

    int64_t    agoraUtc = 0;
    const bool temHora  = relogioAgora(agoraUtc);

    if (p.carregadaPorInstalar) {
      otaInstalar(p.versaoCarregada, ORIGEM_CARREGADA);
    } else if (otaAConfirmar) {
      otaConfirmar();
    } else if (!vaiReiniciar() && !p.ocupada) {
      //  A verificação: no segundo do dia, ou por ordem.
      const bool automatica = d.verificacaoAutomatica.valor;
      if (automatica && temHora && otaProximaUtc == 0) otaProximaUtc = otaProximoSegundoDoDia(agoraUtc);
      if (p.pedidoDeVerificar || (automatica && temHora && agoraUtc >= otaProximaUtc)) {
        otaVerificar(agoraUtc);
        if (temHora) relogioAgora(agoraUtc);
        if (automatica && otaProximaUtc == 0) otaProximaUtc = otaProximoSegundoDoDia(agoraUtc);
      }
      int64_t instante = 0;
      if (automatica && temHora && relogioInstanteDe(otaProximaUtc, instante)) {
        d.proximaVerificacaoEmMs.definir(instante);
      } else {
        d.proximaVerificacaoEmMs.semValor();
      }

      //  A instalação: por ordem, ou na hora marcada.
      if (otaTemCandidata) {
        int64_t    marcada = 0;
        const bool marca   = automatica && d.instalacaoAutomatica.valor && temHora &&
                           otaInstalacaoMarcada(agoraUtc, marcada);
        if (marca && relogioInstanteDe(marcada, instante)) d.instalacaoMarcadaParaEmMs.definir(instante);
        else                                                d.instalacaoMarcadaParaEmMs.semValor();
        d.situacaoDaOta.definir(marca ? OTA_A_ESPERA_DA_HORA : OTA_A_ESPERA_DE_ORDEM);
        if (p.pedidoDeInstalar || (marca && agoraUtc >= marcada)) {
          otaInstalar(otaVersaoCandidata, ORIGEM_PELA_INTERNET);
        }
      } else if (d.situacaoDaOta.valor != OTA_A_REINICIAR) {
        d.situacaoDaOta.definir(OTA_PARADA);
      }
    }

    //  A espera até ao próximo acontecimento; uma ordem acorda a tarefa antes.
    int64_t espera = OTA_ESPERA_MAXIMA_MS;
    if (p.ocupada || p.aReceber) {
      espera = OTA_ESPERA_COM_BYTES_MS;
    } else if (otaAConfirmar) {
      espera = OTA_ESPERA_A_CONFIRMAR_MS;
    } else if (temHora) {
      int64_t proximo = (d.verificacaoAutomatica.valor && otaProximaUtc > 0) ? otaProximaUtc : 0;
      int64_t marcada = 0;
      if (otaTemCandidata && d.verificacaoAutomatica.valor && d.instalacaoAutomatica.valor &&
          otaInstalacaoMarcada(agoraUtc, marcada) && (proximo == 0 || marcada < proximo)) {
        proximo = marcada;
      }
      if (proximo > 0) {
        const int64_t ate = (proximo - agoraUtc) * 1000LL;
        if (ate < espera) espera = (ate < OTA_ESPERA_COM_BYTES_MS) ? OTA_ESPERA_COM_BYTES_MS : ate;
      }
    }
    otaEsperaMs = espera;
    otaPublicar();
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(espera));
  }
}

// ---------------------------------------------------------------------------
//  Leitura
// ---------------------------------------------------------------------------

void otaLer(EstadoOta& destino) { estadoDaTarefa.ler(destino); }

void otaConsultar(void (*funcao)(const EstadoOta& estado, void* contexto), void* contexto) {
  estadoDaTarefa.consultar([&](const EstadoOta& estado) { funcao(estado, contexto); });
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  São puros: só o valor e as listas em flash.

static void otaTraduzirVersao(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%ld.%ld.%ld", (long)(valor / 10000), (long)((valor / 100) % 100),
           (long)(valor % 100));
}

static void otaTraduzirResultado(int32_t valor, char* destino, size_t tamanho) {
  const Opcao* o = opcaoDoValor(&LISTA_DE_ResultadoDaOta, valor);
  snprintf(destino, tamanho, "%s", o != nullptr ? o->rotulo : "?");
}

static void otaTraduzirCriterio(int32_t valor, char* destino, size_t tamanho) {
  const Opcao* o = opcaoDoValor(&LISTA_DE_CriterioDaConfirmacao, valor);
  snprintf(destino, tamanho, "%s", o != nullptr ? o->rotulo : "?");
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void otaIniciar() {
  estadoDaTarefa.iniciar();
  REGISTO_DA_TAREFA.aplicarIniciais(&otaTrabalho);

  if (!registoRegistar(REGISTO_DA_TAREFA)) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_REGISTADA, (int32_t)BLOCO_DA_OTA);
  }

  LOGS_REGISTAR_TRADUTOR(LOG_OTA_VERIFICADA,            otaTraduzirResultado);
  LOGS_REGISTAR_TRADUTOR(LOG_OTA_DESCARREGADA,          otaTraduzirVersao);
  LOGS_REGISTAR_TRADUTOR(LOG_OTA_A_INSTALAR,            otaTraduzirVersao);
  LOGS_REGISTAR_TRADUTOR(LOG_OTA_CONFIRMADA,            otaTraduzirVersao);
  LOGS_REGISTAR_TRADUTOR(LOG_OTA_REVERTIDA,             otaTraduzirVersao);
  LOGS_REGISTAR_TRADUTOR(LOG_OTA_NAO_CONFIRMADA,        otaTraduzirCriterio);
  LOGS_REGISTAR_TRADUTOR(LOG_OTA_REINICIO_ANTES_DA_CONFIRMACAO, otaTraduzirCriterio);
  LOGS_REGISTAR_TRADUTOR(LOG_OTA_VERSAO_RECUSADA,       otaTraduzirVersao);
  LOGS_REGISTAR_TRADUTOR(LOG_OTA_CARREGADA,             otaTraduzirVersao);
  LOGS_REGISTAR_TRADUTOR(LOG_OTA_CARREGAMENTO_RECUSADO, otaTraduzirResultado);

  //  Só em desenvolvimento enquanto o firmware não for assinado
  //  (documentação da ota, 17).
  rotasRegistar(ROTA_CARREGAR, METODO_DA_ROTA_POST, ORIGEM_LOCAL, true, otaRotaCarregar,
                "carrega um ficheiro para o produto; por agora só o firmware, que se instala logo",
                OTA_ARGUMENTOS_DE_CARREGAR);
  rotasRegistar(ROTA_OTA_INSTALAR, METODO_DA_ROTA_POST, ORIGEM_LOCAL, false, otaRotaInstalar,
                "instala já a versão descarregada, e reinicia");
  consolaRegistarComando("ota", otaComando,
                         "as atualizações do firmware\n"
                         "ota verificar                     procura já a versão nova, e descarrega-a\n"
                         "ota instalar                      instala já a versão descarregada");

  estadoDaTarefa.publicar(otaTrabalho);

  if (xTaskCreatePinnedToCore(otaTarefa, "ota", PILHA_DA_OTA, nullptr, PRIORIDADE_DA_OTA, &otaHandle,
                              NUCLEO_DA_OTA) != pdPASS) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_CRIADA, (int32_t)BLOCO_DA_OTA);
  }
}
