// ============================================================================
//  ecra.cpp — Apresentação local
//
//  PAPEL
//    Nasce no arranque e nunca acaba. Desenha o quadro inteiro num sprite na
//    PSRAM e envia-o ao painel, à cadência de ECRA_CADENCIA_MS. Lê o que há e
//    desenha o que dá: sem hora, a hora sai "--:--".
//
//  LÊ        a hora legal, pela relogio (relogioAgora, relogioParaHoraLegal)
//  ESCREVE   nada nos dados de ninguém
//
//  A MEMÓRIA
//    O sprite tem o tamanho do ecrã a 16 bits (112,5 KB no 240, 253 KB no
//    360), e vai para a PSRAM, pedido como tal: sem o setPsram, a LovyanGFX
//    pedia-o à RAM interna com DMA, e não cabe. Na interna ficam só a pilha e
//    os pequenos buffers com que a LovyanGFX passa o sprite ao DMA do SPI.
//
//  A FLASH PÁRA OS DOIS NÚCLEOS enquanto apaga um setor: o código desta
//  tarefa e o sprite ficam inacessíveis, e as partículas param uns
//  milissegundos. Não é encravar; vê-se na duracaoMaximaDoQuadroMs.
//
//  A PRIORIDADE É A MAIS BAIXA, no núcleo 1: o trabalho sobre os dados passa
//  à frente, e as partículas aos soluços dizem que o núcleo está ocupado.
//
//  O PAINEL NÃO SE LÊ: o módulo não tem MISO. A leitura pelo SDA é pendência
//  (arquitetura.md, 22.2.42).
// ============================================================================

#include "ecra.h"
#include "relogio.h"
#include "registo.h"
#include "logs.h"
#include "configuracao.h"

#include <LovyanGFX.hpp>
#include <esp_random.h>
#include <math.h>
#include <type_traits>

#define LISTA_DADOS     "ecra_dados.h"
#define ESTADO          EstadoEcra
#define NOME_DA_TAREFA  "ecra"
#define BLOCO_DA_TAREFA BLOCO_DO_ECRA
#include "gerar_tabela.h"

static TaskHandle_t ecraHandle = nullptr;

// ---------------------------------------------------------------------------
//  Constantes de comportamento
// ---------------------------------------------------------------------------

//  Perto de 30 quadros por segundo, como no power_gauge.
static const int64_t ECRA_CADENCIA_MS = 33LL;

//  A hora e o brilho não mudam a cada quadro: leem-se a esta cadência.
static const int64_t ECRA_LEITURA_DA_HORA_MS = 250LL;

//  Sem painel ou sem sprite, tenta-se de novo a esta cadência.
static const int64_t ECRA_NOVA_TENTATIVA_MS = 10000LL;

static const int64_t ECRA_UM_SEGUNDO_MS = 1000LL;

//  O desenho mede-se num ecrã de 240 e escala-se pelo raio: o mesmo código
//  serve o de 360.
static const float ECRA_RAIO_DE_REFERENCIA = 120.0f;

static const uint8_t ECRA_NUMERO_DE_PARTICULAS = 55;

// ---------------------------------------------------------------------------
//  O painel
// ---------------------------------------------------------------------------

using PainelDoEcra = std::conditional_t<MODELO_DO_ECRA == ECRA_GC9B72_360,
                                        lgfx::Panel_GC9B72, lgfx::Panel_GC9A01>;

class PainelLgfx : public lgfx::LGFX_Device {
  PainelDoEcra    painel;
  lgfx::Bus_SPI   barramento;
  lgfx::Light_PWM luz;

 public:
  PainelLgfx() {
    {
      auto cfg        = barramento.config();
      cfg.spi_host    = SPI2_HOST;
      cfg.spi_mode    = 0;
      cfg.freq_write  = FREQUENCIA_DO_SPI_DO_ECRA;
      cfg.freq_read   = 6000000;
      cfg.spi_3wire   = false;
      cfg.use_lock    = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk    = PINO_DO_ECRA_SCLK;
      cfg.pin_mosi    = PINO_DO_ECRA_MOSI;
      cfg.pin_miso    = -1;
      cfg.pin_dc      = PINO_DO_ECRA_DC;
      barramento.config(cfg);
      painel.setBus(&barramento);
    }
    {
      auto cfg         = painel.config();
      cfg.pin_cs       = PINO_DO_ECRA_CS;
      cfg.pin_rst      = PINO_DO_ECRA_RST;
      cfg.pin_busy     = -1;
      cfg.panel_width  = LARGURA_DO_ECRA;
      cfg.panel_height = LARGURA_DO_ECRA;
      cfg.readable     = false;
      cfg.invert       = true;
      cfg.rgb_order    = false;
      cfg.dlen_16bit   = false;
      cfg.bus_shared   = false;
      painel.config(cfg);
    }
    {
      auto cfg        = luz.config();
      cfg.pin_bl      = PINO_DO_ECRA_LUZ;
      cfg.invert      = false;
      cfg.freq        = 44100;
      cfg.pwm_channel = 0;
      luz.config(cfg);
      painel.setLight(&luz);
    }
    setPanel(&painel);
  }
};

static PainelLgfx  ecraPainel;
static LGFX_Sprite ecraSprite(&ecraPainel);

// ---------------------------------------------------------------------------
//  O estado
// ---------------------------------------------------------------------------
//  Monta-se aqui e publica-se em cada quadro. Só esta tarefa lhe toca.
static EstadoEcra ecraTrabalho;

void ecraLer(EstadoEcra& destino) { estadoDaTarefa.ler(destino); }

void ecraConsultar(void (*funcao)(const EstadoEcra& estado, void* contexto), void* contexto) {
  estadoDaTarefa.consultar([&](const EstadoEcra& estado) { funcao(estado, contexto); });
}

// ---------------------------------------------------------------------------
//  O desenho
// ---------------------------------------------------------------------------

struct Particula {
  float angulo;        // rad
  float raioBase;      // em pixels de referência (240)
  float tamanho;       // idem
  float velocidade;    // rad por quadro, com sinal
  float fase;          // rad
  float opacidade;     // 0..1
};

static Particula ecraParticulas[ECRA_NUMERO_DE_PARTICULAS];
static float     ecraTempoDaAnimacao = 0.0f;

//  O que se desenha, lido à ECRA_LEITURA_DA_HORA_MS.
static bool    ecraTemHora = false;
static uint8_t ecraHora    = 0;
static uint8_t ecraMinuto  = 0;

static float ecraAleatorio(float minimo, float maximo) {
  return minimo + (maximo - minimo) * ((float)(esp_random() & 0xFFFF) / 65535.0f);
}

static void ecraIniciarParticulas() {
  for (uint8_t i = 0; i < ECRA_NUMERO_DE_PARTICULAS; i++) {
    Particula& p = ecraParticulas[i];
    p.angulo     = ecraAleatorio(0.0f, 2.0f * (float)M_PI);
    p.raioBase   = ecraAleatorio(80.0f, 104.0f);
    p.tamanho    = ecraAleatorio(1.0f, 3.0f);
    const float v = ecraAleatorio(0.003f, 0.007f);
    p.velocidade = (esp_random() & 1) ? v : -v;
    p.fase       = ecraAleatorio(0.0f, 2.0f * (float)M_PI);
    p.opacidade  = ecraAleatorio(0.5f, 1.0f);
  }
}

//  Uma cor de destaque, esbatida para o preto pela opacidade.
static uint16_t ecraCorEsbatida(uint8_t r, uint8_t g, uint8_t b, float opacidade) {
  if (opacidade < 0.0f) opacidade = 0.0f;
  if (opacidade > 1.0f) opacidade = 1.0f;
  return lgfx::color565((uint8_t)(r * opacidade), (uint8_t)(g * opacidade),
                        (uint8_t)(b * opacidade));
}

static void ecraDesenharQuadro() {
  const int32_t centro = LARGURA_DO_ECRA / 2;
  const float   escala = (float)centro / ECRA_RAIO_DE_REFERENCIA;

  ecraSprite.fillSprite(TFT_BLACK);

  //  O anel exterior, discreto: é onde vão viver os arcos dos ecrãs de dados.
  const int32_t raioDoAnel = (int32_t)(112.0f * escala);
  const int32_t meiaEspessura = (int32_t)(2.0f * escala);
  ecraSprite.fillArc(centro, centro, raioDoAnel + meiaEspessura, raioDoAnel - meiaEspessura, 0,
                     360, lgfx::color565(40, 40, 40));

  //  As partículas: andam sempre, e é isso que diz que a tarefa está viva.
  for (uint8_t i = 0; i < ECRA_NUMERO_DE_PARTICULAS; i++) {
    Particula& p = ecraParticulas[i];
    p.angulo += p.velocidade;
    const float oscilacao = sinf(ecraTempoDaAnimacao * 0.8f + p.fase) * 4.0f;
    const float raio      = (p.raioBase + oscilacao) * escala;
    const float brilho    = 0.45f + 0.55f * sinf(ecraTempoDaAnimacao * 1.5f + p.fase);
    const float opacidade = p.opacidade * brilho;
    if (opacidade < 0.06f) continue;
    const int32_t x = (int32_t)(centro + cosf(p.angulo) * raio);
    const int32_t y = (int32_t)(centro + sinf(p.angulo) * raio);
    int32_t tamanho = (int32_t)(p.tamanho * escala + 0.5f);
    if (tamanho < 1) tamanho = 1;
    ecraSprite.fillCircle(x, y, tamanho, ecraCorEsbatida(0, 200, 180, opacidade));
  }

  //  A hora legal, ao centro.
  char texto[6];
  if (ecraTemHora) snprintf(texto, sizeof(texto), "%02u:%02u", ecraHora, ecraMinuto);
  else             snprintf(texto, sizeof(texto), "--:--");
  ecraSprite.setTextDatum(textdatum_t::middle_center);
  ecraSprite.setFont(&fonts::FreeSansBold24pt7b);
  ecraSprite.setTextSize(escala);
  ecraSprite.setTextColor(lgfx::color565(235, 235, 235));
  ecraSprite.drawString(texto, centro, centro);

  ecraSprite.pushSprite(0, 0);
  ecraTempoDaAnimacao += 0.016f;
}

// ---------------------------------------------------------------------------
//  O brilho e a hora
// ---------------------------------------------------------------------------

//  Inclusive nas duas pontas; um início maior do que o fim atravessa a
//  meia-noite.
static bool ecraHoraNaJanela(uint8_t hora, uint8_t inicio, uint8_t fim) {
  if (inicio <= fim) return hora >= inicio && hora <= fim;
  return hora >= inicio || hora <= fim;
}

static int16_t ecraBrilhoAplicado = -1;   // -1 = nenhum ainda

static void ecraLerHoraEBrilho(EstadoEcra& d) {
  int64_t   utc   = 0;
  HoraLegal legal = {};
  ecraTemHora = relogioAgora(utc) && relogioParaHoraLegal(utc, legal);
  if (ecraTemHora) {
    ecraHora   = legal.hora;
    ecraMinuto = legal.minuto;
  }

  if (!d.brilhoReduzidoDeNoite.valor) {
    d.brilhoReduzidoEmVigor.definir(false);
  } else if (ecraTemHora) {
    d.brilhoReduzidoEmVigor.definir(ecraHoraNaJanela(ecraHora,
                                                     d.horaDeInicioDoBrilhoReduzido.valor,
                                                     d.horaDeFimDoBrilhoReduzido.valor));
  } else {
    d.brilhoReduzidoEmVigor.semValor();
  }

  const bool    reduzido   = d.brilhoReduzidoEmVigor.valorJaExisteFuncao() &&
                             d.brilhoReduzidoEmVigor.valor;
  const uint8_t percentagem = reduzido ? d.brilhoReduzido.valor : d.brilhoDoEcra.valor;
  const int16_t brilho      = (int16_t)((uint32_t)percentagem * 255u / 100u);
  if (brilho != ecraBrilhoAplicado) {
    ecraPainel.setBrightness((uint8_t)brilho);
    ecraBrilhoAplicado = brilho;
  }
}

// ---------------------------------------------------------------------------
//  O arranque do painel
// ---------------------------------------------------------------------------

//  Falso sem painel ou sem sprite; a tarefa tenta de novo mais tarde.
static bool ecraIniciarPainel() {
  if (!ecraPainel.init()) return false;
  ecraPainel.setRotation(0);
  ecraPainel.setBrightness(0);   // às escuras até ao primeiro quadro
  ecraPainel.fillScreen(TFT_BLACK);
  ecraBrilhoAplicado = 0;

  if (ecraSprite.getBuffer() == nullptr) {
    ecraSprite.setPsram(true);
    ecraSprite.setColorDepth(16);
    if (ecraSprite.createSprite(LARGURA_DO_ECRA, LARGURA_DO_ECRA) == nullptr) return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void ecraPublicar(EstadoEcra& d, int64_t agora) {
  d.pilhaMinimaLivre.definir(pilhaMinimaLivreDestaTarefa());
  d.pilhaTotal.definir(PILHA_DO_ECRA);
  d.estadoAtualizadoEmMs.definir(agora);
  estadoDaTarefa.publicar(d);
}

static void ecraTarefa(void* /*parametro*/) {
  //  Os parâmetros gravados, por cima dos de fábrica. Não mudam até ao
  //  reinício: uma gravação reinicia o produto.
  configuracaoCarregar(REGISTO_DA_TAREFA, &ecraTrabalho);
  EstadoEcra& d = ecraTrabalho;

  ecraIniciarParticulas();

  while (!ecraIniciarPainel()) {
    d.cadenciaMs.definir(ECRA_NOVA_TENTATIVA_MS);
    ecraPublicar(d, agoraEmMs());
    vTaskDelay(pdMS_TO_TICKS(ECRA_NOVA_TENTATIVA_MS));
  }

  d.cadenciaMs.definir(ECRA_CADENCIA_MS);

  int64_t    ultimaLeituraDaHora = -ECRA_LEITURA_DA_HORA_MS;
  int64_t    inicioDoSegundo     = agoraEmMs();
  uint16_t   quadrosNoSegundo    = 0;
  TickType_t ultimoAcordar       = xTaskGetTickCount();

  for (;;) {
    const int64_t inicio = agoraEmMs();

    if (inicio - ultimaLeituraDaHora >= ECRA_LEITURA_DA_HORA_MS) {
      ecraLerHoraEBrilho(d);
      ultimaLeituraDaHora = inicio;
    }

    ecraDesenharQuadro();

    const int64_t fim     = agoraEmMs();
    const int64_t duracao = fim - inicio;
    d.duracaoDoUltimoQuadroMs.definir(duracao);
    if (!d.duracaoMaximaDoQuadroMs.valorJaExisteFuncao() ||
        duracao > d.duracaoMaximaDoQuadroMs.valor) {
      d.duracaoMaximaDoQuadroMs.definir(duracao);
    }
    d.quadrosDesenhados.definir(d.quadrosDesenhados.valor + 1);
    quadrosNoSegundo++;
    if (fim - inicioDoSegundo >= ECRA_UM_SEGUNDO_MS) {
      d.quadrosNoUltimoSegundo.definir(quadrosNoSegundo);
      quadrosNoSegundo = 0;
      inicioDoSegundo  = fim;
    }

    if (!d.painelIniciado.valor) {
      //  Só depois do primeiro quadro: até lá, o painel tem o lixo do arranque.
      d.painelIniciado.definir(true);
      registarLog(LOG_NOTA, LOG_ECRA_INICIADO, (int32_t)LARGURA_DO_ECRA);
    }

    ecraPublicar(d, fim);

    //  Uma pausa de um tick, pelo menos, mesmo com um quadro atrasado: as
    //  tarefas da mesma prioridade no núcleo 1 também correm.
    if (xTaskDelayUntil(&ultimoAcordar, pdMS_TO_TICKS(ECRA_CADENCIA_MS)) == pdFALSE) {
      vTaskDelay(1);
      ultimoAcordar = xTaskGetTickCount();
    }
  }
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------

static void ecraTraduzirIniciado(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%ld×%ld", (long)valor, (long)valor);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void ecraIniciar() {
  estadoDaTarefa.iniciar();
  REGISTO_DA_TAREFA.aplicarIniciais(&ecraTrabalho);

  if (!registoRegistar(REGISTO_DA_TAREFA)) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_REGISTADA, (int32_t)BLOCO_DO_ECRA);
  }

  LOGS_REGISTAR_TRADUTOR(LOG_ECRA_INICIADO, ecraTraduzirIniciado);

  if (xTaskCreatePinnedToCore(ecraTarefa, "ecra", PILHA_DO_ECRA, nullptr, PRIORIDADE_DO_ECRA,
                              &ecraHandle, NUCLEO_DO_ECRA) != pdPASS) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_CRIADA, (int32_t)BLOCO_DO_ECRA);
  }
}
