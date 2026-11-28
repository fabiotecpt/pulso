// ============================================================================
//  ecra.cpp — Apresentação local
//
//  PAPEL
//    Nasce no arranque e nunca acaba. Desenha num sprite na PSRAM e envia ao
//    painel só o que mudou, à cadência de ECRA_CADENCIA_MS. Lê o que há e
//    desenha o que dá: sem hora, a hora sai "--:--".
//
//  LÊ        a hora legal, pela relogio (relogioAgora, relogioParaHoraLegal)
//  ESCREVE   nada nos dados de ninguém
//
//  A MEMÓRIA
//    O sprite tem o tamanho do ecrã a 16 bits (112,5 KB no 240, 253 KB no
//    360), e vai para a PSRAM, pedido como tal: sem o setPsram, a LovyanGFX
//    pedia-o à RAM interna com DMA, e não cabe. Guarda o que o painel mostra:
//    em cada quadro só se redesenha e envia o que mudou.
//
//  A FLASH PÁRA OS DOIS NÚCLEOS enquanto apaga um setor: o código desta
//  tarefa e o sprite ficam inacessíveis, e as partículas param uns
//  milissegundos. Não é encravar; vê-se no intervaloMaximoEntreQuadrosMs, e
//  não na duração do quadro, que conta só o tempo em que a tarefa correu.
//
//  A PRIORIDADE É A MAIS BAIXA, no núcleo 1: o trabalho sobre os dados passa
//  à frente, e as partículas aos soluços dizem que o núcleo está ocupado.
//
//  O PAINEL LÊ-SE de 5 em 5 s, pelo SDO ou, sem ele, pelo próprio SDA: o
//  identificador, o estado, a orientação e o formato do pixel. Um painel
//  desconfigurado, ou que volta depois de não responder, inicia-se de novo,
//  sem reiniciar o produto.
// ============================================================================

#include "ecra.h"
#include "relogio.h"
#include "registo.h"
#include "logs.h"
#include "configuracao.h"
#include "rotas.h"
#include "consola.h"
#include "letra_da_hora.h"

#include <LovyanGFX.hpp>
#include <esp_random.h>
#include <math.h>
#include <type_traits>
#include <atomic>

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

//  O fundo branco e a hora quase preta.
static const uint8_t ECRA_FUNDO_R = 255, ECRA_FUNDO_G = 255, ECRA_FUNDO_B = 255;
static const uint8_t ECRA_HORA_R  = 20,  ECRA_HORA_G  = 20,  ECRA_HORA_B  = 20;

//  A vigilância do painel, a esta cadência: a leitura do identificador e do
//  estado, pelo SDA, ou, num painel que não deixa ler, os impulsos do TE.
static const int64_t ECRA_LEITURA_DO_PAINEL_MS = 5000LL;
//  Num painel que não deixa ler, a configuração reenvia-se a esta cadência:
//  um painel desconfigurado (rodado, com as cores trocadas) fica assim até
//  ao envio seguinte.
static const int64_t ECRA_REENVIO_DA_CONFIGURACAO_MS = 60000LL;
static const uint8_t COMANDO_DO_MODO_NORMAL    = 0x13;
static const uint8_t COMANDO_DO_ECRA_LIGADO    = 0x29;
static const uint8_t COMANDO_DO_IDENTIFICADOR  = 0x04;
static const uint8_t COMANDO_DO_ESTADO         = 0x0A;
static const uint8_t COMANDO_DA_ORIENTACAO     = 0x0B;
static const uint8_t COMANDO_DO_FORMATO_DO_PIXEL = 0x0C;

//  Sem painel ou sem sprite, tenta-se de novo a esta cadência.
static const int64_t ECRA_NOVA_TENTATIVA_MS = 10000LL;

static const int64_t ECRA_UM_SEGUNDO_MS = 1000LL;

//  O desenho mede-se num ecrã de 240 e escala-se pelo raio: o mesmo código
//  serve o de 360.
static const float ECRA_RAIO_DE_REFERENCIA = 120.0f;

static const uint8_t ECRA_NUMERO_DE_PARTICULAS = 55;

//  A letra da hora, no tamanho exato do painel: o Nunito Bold com
//  anti-aliasing, gerado por ferramentas/letra_da_hora.
static const uint8_t* const ECRA_LETRA_DA_HORA =
    (MODELO_DO_ECRA == ECRA_GC9B72_360) ? LETRA_DA_HORA_360 : LETRA_DA_HORA_240;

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
      cfg.freq_read   = 1000000;
      cfg.spi_3wire   = (PINO_DO_ECRA_MISO < 0);    // sem SDO, lê-se pelo SDA
      cfg.use_lock    = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk    = PINO_DO_ECRA_SCLK;
      cfg.pin_mosi    = PINO_DO_ECRA_MOSI;
      cfg.pin_miso    = PINO_DO_ECRA_MISO;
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
      cfg.readable     = true;
      //  O GC9A01 mostra as cores trocadas de fábrica e precisa da inversão; o
      //  GC9B72 já as mostra certas.
      cfg.invert       = (MODELO_DO_ECRA == ECRA_GC9A01_240);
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

  //  Um comando de leitura, com os bits de espera da ficha dele: a LovyanGFX
  //  usa um só valor para todos (1, o do identificador), mas o estado (0x0A)
  //  não tem nenhum, e com 1 perdia o bit de cima.
  uint32_t lerComando(uint8_t comando, uint8_t bytes, uint8_t bitsDeEspera) {
    auto          cfg   = painel.config();
    const uint8_t antes = cfg.dummy_read_bits;
    cfg.dummy_read_bits = bitsDeEspera;
    painel.config(cfg);
    const uint32_t lido = painel.readCommand(comando, 0, bytes);
    cfg.dummy_read_bits = antes;
    painel.config(cfg);
    return lido;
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
  uint8_t vermelho, verde, azul;   // a cor, sorteada ao nascer
  bool    apagada;                 // no fundo do ciclo: volta a nascer com outra cor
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

//  Uma cor viva ao acaso: a matiz em toda a volta, saturada de 50 a 100 %, e
//  sempre com o brilho todo. É para ver como o painel mostra as cores.
static void ecraCorAleatoria(Particula& p) {
  const float matiz     = ecraAleatorio(0.0f, 6.0f);
  const float saturacao = ecraAleatorio(0.5f, 1.0f);
  const int   setor     = (int)matiz % 6;
  const float f         = matiz - (float)(int)matiz;
  const float a         = 1.0f - saturacao;
  const float b         = 1.0f - saturacao * f;
  const float c         = 1.0f - saturacao * (1.0f - f);
  float r = 1.0f, g = 1.0f, z = 1.0f;
  switch (setor) {
    case 0:  r = 1.0f; g = c;    z = a;    break;
    case 1:  r = b;    g = 1.0f; z = a;    break;
    case 2:  r = a;    g = 1.0f; z = c;    break;
    case 3:  r = a;    g = b;    z = 1.0f; break;
    case 4:  r = c;    g = a;    z = 1.0f; break;
    default: r = 1.0f; g = a;    z = b;    break;
  }
  p.vermelho = (uint8_t)(r * 255.0f);
  p.verde    = (uint8_t)(g * 255.0f);
  p.azul     = (uint8_t)(z * 255.0f);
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
    ecraCorAleatoria(p);
  }
}

//  Uma cor de destaque, esbatida para o fundo pela opacidade.
static uint8_t ecraMistura(uint8_t cor, uint8_t fundo, float opacidade) {
  return (uint8_t)(fundo + ((float)cor - (float)fundo) * opacidade);
}

static uint16_t ecraCorEsbatida(uint8_t r, uint8_t g, uint8_t b, float opacidade) {
  if (opacidade < 0.0f) opacidade = 0.0f;
  if (opacidade > 1.0f) opacidade = 1.0f;
  return lgfx::color565(ecraMistura(r, ECRA_FUNDO_R, opacidade),
                        ecraMistura(g, ECRA_FUNDO_G, opacidade),
                        ecraMistura(b, ECRA_FUNDO_B, opacidade));
}

//  Um retângulo do ecrã, com largura 0 quando não há nada.
struct ZonaDoEcra {
  int16_t x, y, largura, altura;
};

static bool ecraZonasCruzam(const ZonaDoEcra& a, const ZonaDoEcra& b) {
  if (a.largura <= 0 || b.largura <= 0) return false;
  return a.x < b.x + b.largura && b.x < a.x + a.largura &&
         a.y < b.y + b.altura && b.y < a.y + a.altura;
}

static ZonaDoEcra ecraUniao(const ZonaDoEcra& a, const ZonaDoEcra& b) {
  if (a.largura <= 0) return b;
  if (b.largura <= 0) return a;
  const int16_t x0 = a.x < b.x ? a.x : b.x;
  const int16_t y0 = a.y < b.y ? a.y : b.y;
  const int16_t x1 = (a.x + a.largura > b.x + b.largura) ? a.x + a.largura : b.x + b.largura;
  const int16_t y1 = (a.y + a.altura > b.y + b.altura) ? a.y + a.altura : b.y + b.altura;
  return {x0, y0, (int16_t)(x1 - x0), (int16_t)(y1 - y0)};
}

//  O sprite guarda o que o painel mostra, e só se apaga, redesenha e envia o
//  que mudou: onde cada partícula estava e onde está, e a hora quando muda
//  (ou quando uma partícula lhe passa por cima). O quadro inteiro só depois
//  de iniciar o painel.
static ZonaDoEcra ecraZonaDaParticula[ECRA_NUMERO_DE_PARTICULAS] = {};
static ZonaDoEcra ecraZonaDaHora      = {};
static char       ecraHoraNoPainel[6] = "";
static bool       ecraQuadroInteiro   = true;

static void ecraEnviarZona(const ZonaDoEcra& zona) {
  if (zona.largura <= 0) return;
  ecraPainel.setClipRect(zona.x, zona.y, zona.largura, zona.altura);
  ecraPainel.pushImage(0, 0, LARGURA_DO_ECRA, LARGURA_DO_ECRA,
                       (const lgfx::swap565_t*)ecraSprite.getBuffer());
}

static void ecraDesenharQuadro() {
  const int32_t  centro = LARGURA_DO_ECRA / 2;
  const float    escala = (float)centro / ECRA_RAIO_DE_REFERENCIA;
  const uint16_t fundo  = lgfx::color565(ECRA_FUNDO_R, ECRA_FUNDO_G, ECRA_FUNDO_B);

  //  A hora legal, em texto, para saber se mudou.
  char hora[6];
  if (ecraTemHora) snprintf(hora, sizeof(hora), "%02u:%02u", ecraHora, ecraMinuto);
  else             snprintf(hora, sizeof(hora), "--:--");

  if (ecraZonaDaHora.largura == 0) {
    const int16_t largura = (int16_t)(ecraSprite.textWidth("00:00") + 4);
    const int16_t altura  = (int16_t)(ecraSprite.fontHeight() + 4);
    ecraZonaDaHora = {(int16_t)(centro - largura / 2), (int16_t)(centro - altura / 2), largura,
                      altura};
  }

  //  As partículas: andam sempre, e é isso que diz que a tarefa está viva.
  //  Primeiro onde vão estar; o desenho vem depois de apagar tudo o que
  //  estava, para uma partícula não apagar outra que lhe passe perto.
  //  Estáticas, e não na pilha (quase 900 B): só esta tarefa desenha.
  static ZonaDoEcra nova[ECRA_NUMERO_DE_PARTICULAS];
  static int16_t    px[ECRA_NUMERO_DE_PARTICULAS], py[ECRA_NUMERO_DE_PARTICULAS];
  static int16_t    pt[ECRA_NUMERO_DE_PARTICULAS];
  static uint16_t   pcor[ECRA_NUMERO_DE_PARTICULAS];
  for (uint8_t i = 0; i < ECRA_NUMERO_DE_PARTICULAS; i++) {
    Particula& p = ecraParticulas[i];
    p.angulo += p.velocidade;
    nova[i] = {0, 0, 0, 0};
    const float oscilacao = sinf(ecraTempoDaAnimacao * 0.8f + p.fase) * 4.0f;
    const float raio      = (p.raioBase + oscilacao) * escala;
    const float brilho    = 0.45f + 0.55f * sinf(ecraTempoDaAnimacao * 1.5f + p.fase);
    const float opacidade = p.opacidade * brilho;
    if (opacidade < 0.06f) {
      p.apagada = true;
      continue;
    }
    if (p.apagada) {
      ecraCorAleatoria(p);
      p.apagada = false;
    }
    px[i] = (int16_t)(centro + cosf(p.angulo) * raio);
    py[i] = (int16_t)(centro + sinf(p.angulo) * raio);
    int16_t tamanho = (int16_t)(p.tamanho * escala + 0.5f);
    if (tamanho < 1) tamanho = 1;
    pt[i]   = tamanho;
    pcor[i] = ecraCorEsbatida(p.vermelho, p.verde, p.azul, opacidade);
    nova[i] = {(int16_t)(px[i] - tamanho - 1), (int16_t)(py[i] - tamanho - 1),
               (int16_t)(2 * tamanho + 3), (int16_t)(2 * tamanho + 3)};
  }

  //  Apagar o que estava.
  bool horaPorDesenhar = ecraQuadroInteiro || strcmp(hora, ecraHoraNoPainel) != 0;
  if (ecraQuadroInteiro) {
    ecraSprite.fillSprite(fundo);
  } else {
    for (uint8_t i = 0; i < ECRA_NUMERO_DE_PARTICULAS; i++) {
      const ZonaDoEcra& z = ecraZonaDaParticula[i];
      if (z.largura > 0) ecraSprite.fillRect(z.x, z.y, z.largura, z.altura, fundo);
      if (ecraZonasCruzam(z, ecraZonaDaHora) || ecraZonasCruzam(nova[i], ecraZonaDaHora)) {
        horaPorDesenhar = true;
      }
    }
  }

  //  A hora, ao centro.
  if (horaPorDesenhar) {
    const ZonaDoEcra& z = ecraZonaDaHora;
    ecraSprite.fillRect(z.x, z.y, z.largura, z.altura, fundo);
    ecraSprite.setTextColor(lgfx::color565(ECRA_HORA_R, ECRA_HORA_G, ECRA_HORA_B));
    ecraSprite.setTextDatum(textdatum_t::middle_center);
    ecraSprite.drawString(hora, centro, centro);
    strcpy(ecraHoraNoPainel, hora);
  }

  //  As partículas por cima.
  for (uint8_t i = 0; i < ECRA_NUMERO_DE_PARTICULAS; i++) {
    if (nova[i].largura > 0) ecraSprite.fillCircle(px[i], py[i], pt[i], pcor[i]);
  }

  //  O envio: o quadro inteiro, ou só as zonas que mudaram.
  ecraPainel.startWrite();
  if (ecraQuadroInteiro) {
    ecraEnviarZona({0, 0, (int16_t)LARGURA_DO_ECRA, (int16_t)LARGURA_DO_ECRA});
  } else {
    for (uint8_t i = 0; i < ECRA_NUMERO_DE_PARTICULAS; i++) {
      ecraEnviarZona(ecraUniao(ecraZonaDaParticula[i], nova[i]));
    }
    if (horaPorDesenhar) ecraEnviarZona(ecraZonaDaHora);
  }
  ecraPainel.clearClipRect();
  ecraPainel.endWrite();

  for (uint8_t i = 0; i < ECRA_NUMERO_DE_PARTICULAS; i++) ecraZonaDaParticula[i] = nova[i];
  ecraQuadroInteiro = false;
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

//  A orientação (0x0B) e o formato do pixel (0x0C) que o painel tinha logo a
//  seguir à última iniciação: é contra eles que se confere. Um painel que
//  recebeu lixo como comandos (o DC solto) pode dizer que está ligado e no
//  modo normal (0x0A), e mostrar preto com estes trocados.
static uint8_t ecraOrientacaoDeReferencia = 0;
static uint8_t ecraFormatoDeReferencia    = 0;
static bool    ecraPainelJaIniciado       = false;

//  Os comandos de leitura que não têm bit de espera.
static uint8_t ecraLerByte(uint8_t comando) {
  return (uint8_t)(ecraPainel.lerComando(comando, 1, 0) & 0xFFu);
}

//  Falso sem painel ou sem sprite; a tarefa tenta de novo mais tarde. Serve
//  também para iniciar de novo um painel desconfigurado: o RST e a sequência
//  de iniciação, e o brilho volta na leitura seguinte da hora.
static bool ecraIniciarPainel() {
  //  A iniciação da LovyanGFX liga outra vez a luz ao LEDC, e o core 3.x
  //  recusa ligar um pino que já está ligado ("already attached"): a luz
  //  ficava como saída simples, a 0, e o ecrã preto para sempre. Solta-se
  //  antes.
  if (ecraPainelJaIniciado) ledcDetach(PINO_DO_ECRA_LUZ);
  ecraPainel.waitDMA();
  ecraQuadroInteiro = true;   // o painel novo não tem nada do que o sprite guarda

  if (!ecraPainel.init()) return false;
  ecraPainelJaIniciado = true;
  ecraPainel.setRotation(ROTACAO_DO_ECRA);
  ecraPainel.setBrightness(0);   // às escuras até ao primeiro quadro
  ecraPainel.fillScreen(lgfx::color565(ECRA_FUNDO_R, ECRA_FUNDO_G, ECRA_FUNDO_B));
  ecraBrilhoAplicado = 0;

  ecraPainel.waitDMA();
  if (PAINEL_DO_ECRA_LE) {
    ecraOrientacaoDeReferencia = ecraLerByte(COMANDO_DA_ORIENTACAO);
    ecraFormatoDeReferencia    = ecraLerByte(COMANDO_DO_FORMATO_DO_PIXEL);
  }

  if (ecraSprite.getBuffer() == nullptr) {
    ecraSprite.setPsram(true);
    ecraSprite.setColorDepth(16);
    if (ecraSprite.createSprite(LARGURA_DO_ECRA, LARGURA_DO_ECRA) == nullptr) return false;
    //  A letra é do sprite, e lê-se da flash onde está: só as tabelas dos
    //  12 caracteres vão para a PSRAM.
    ecraSprite.loadFont(ECRA_LETRA_DA_HORA);
  }
  return true;
}

// ---------------------------------------------------------------------------
//  A publicação
// ---------------------------------------------------------------------------

static void ecraPublicar(EstadoEcra& d, int64_t agora) {
  d.pilhaMinimaLivre.definir(pilhaMinimaLivreDestaTarefa());
  d.pilhaTotal.definir(PILHA_DO_ECRA);
  d.estadoAtualizadoEmMs.definir(agora);
  estadoDaTarefa.publicar(d);
}

// ---------------------------------------------------------------------------
//  A leitura do painel
// ---------------------------------------------------------------------------

static void ecraMudarSituacao(EstadoEcra& d, SituacaoDoPainel situacao, int64_t agora) {
  if (d.situacaoDoPainel.valor == situacao) return;
  d.situacaoDoPainel.definir(situacao);
  d.situacaoDoPainelMudouEmMs.definir(agora);
}

//  O identificador do modelo, ou, sem ele (o GC9B72 por confirmar), qualquer
//  um que não seja só zeros ou só uns: o SDA sem ninguém do outro lado.
static bool ecraIdentificadorCerto(uint32_t identificador) {
  if (IDENTIFICADOR_DO_PAINEL != 0u) return identificador == IDENTIFICADOR_DO_PAINEL;
  return identificador != 0x000000u && identificador != 0xFFFFFFu;
}

//  O identificador, o estado, a orientação e o formato do pixel, para o
//  estado. Entre dois quadros, com o DMA do anterior acabado. A readCommand
//  junta os bytes com o primeiro em baixo; o identificador escreve-se pela
//  ordem em que chegam, para se ler como na ficha.
static uint32_t ecraLerRegistosDoPainel(EstadoEcra& d) {
  ecraPainel.waitDMA();
  const uint32_t cru           = ecraPainel.lerComando(COMANDO_DO_IDENTIFICADOR, 3, 1);
  const uint32_t identificador = ((cru & 0xFFu) << 16) | (cru & 0xFF00u) | ((cru >> 16) & 0xFFu);
  d.identificadorDoPainel.definir(identificador);
  d.estadoDoPainel.definir(ecraLerByte(COMANDO_DO_ESTADO));
  d.orientacaoDoPainel.definir(ecraLerByte(COMANDO_DA_ORIENTACAO));
  d.formatoDoPixelDoPainel.definir(ecraLerByte(COMANDO_DO_FORMATO_DO_PIXEL));
  return identificador;
}

//  Inicia o painel de novo e lê-o logo, para o estado não ficar com o que
//  causou a iniciação.
static void ecraIniciarDeNovo(EstadoEcra& d, int64_t agora) {
  ecraMudarSituacao(d, PAINEL_A_INICIAR, agora);
  ecraPublicar(d, agora);
  d.reiniciosDoPainel.definir(d.reiniciosDoPainel.valor + 1);
  const bool    iniciado = ecraIniciarPainel();
  const int64_t depois   = agoraEmMs();
  if (iniciado && PAINEL_DO_ECRA_LE) ecraLerRegistosDoPainel(d);
  ecraMudarSituacao(d, iniciado ? PAINEL_A_FUNCIONAR : PAINEL_SEM_RESPOSTA, depois);
  d.situacaoDoPainelMudouEmMs.definir(depois);
}

// ---------------------------------------------------------------------------
//  Sem leitura: o TE e o reenvio da configuração
// ---------------------------------------------------------------------------
//  Cada impulso do TE soma 1; a vigilância vê se o contador andou desde a
//  vez anterior. O contador dá a volta, e só se usam diferenças.
static volatile uint32_t ecraImpulsosDoTe        = 0;
static uint32_t          ecraImpulsosNaVigilancia = 0;

static void IRAM_ATTR ecraContarImpulsoDoTe() { ecraImpulsosDoTe = ecraImpulsosDoTe + 1; }

static void ecraLigarTe() {
  if (PAINEL_DO_ECRA_LE || PINO_DO_ECRA_TE < 0) return;
  pinMode(PINO_DO_ECRA_TE, INPUT);
  attachInterrupt(PINO_DO_ECRA_TE, ecraContarImpulsoDoTe, RISING);
}

//  A vigilância seguinte conta só os impulsos daqui para a frente.
static void ecraRecomecarContagemDoTe() { ecraImpulsosNaVigilancia = ecraImpulsosDoTe; }

//  Sem impulsos desde a vez anterior, o painel morreu ou adormeceu: inicia-se
//  de novo, e fica Sem resposta até a vez seguinte ver o TE outra vez (a
//  iniciação, sozinha, não o diz).
static void ecraVigiarPeloTe(EstadoEcra& d, int64_t agora) {
  const uint32_t contador = ecraImpulsosDoTe;
  const uint32_t impulsos = contador - ecraImpulsosNaVigilancia;
  ecraImpulsosNaVigilancia = contador;

  if (impulsos > 0) {
    if (d.situacaoDoPainel.valor == PAINEL_SEM_RESPOSTA) registarLog(LOG_NOTA, LOG_PAINEL_VOLTOU, 0);
    ecraMudarSituacao(d, PAINEL_A_FUNCIONAR, agora);
    return;
  }

  if (d.situacaoDoPainel.valor != PAINEL_SEM_RESPOSTA) {
    registarLog(LOG_AVISO, LOG_PAINEL_SEM_RESPOSTA, 0);
  }
  ecraIniciarDeNovo(d, agora);
  ecraMudarSituacao(d, PAINEL_SEM_RESPOSTA, agoraEmMs());
  ecraRecomecarContagemDoTe();
}

//  A orientação e o formato do pixel (o setRotation manda os dois, com os
//  valores da iniciação), a inversão, o modo normal e o ecrã ligado. Fora do
//  sono não vai: pede 120 ms, e um painel adormecido já o apanha o TE. O
//  quadro inteiro também não: custava um salto nas partículas a cada minuto.
//  O que um painel rodado desenhou no sítio errado fica nos anéis das
//  partículas (meia volta leva um anel a ele próprio), e limpa-se quando elas
//  lá passam.
static void ecraReenviarConfiguracao() {
  ecraPainel.waitDMA();
  ecraPainel.setRotation(ROTACAO_DO_ECRA);
  ecraPainel.invertDisplay(false);
  ecraPainel.startWrite();
  ecraPainel.writeCommand(COMANDO_DO_MODO_NORMAL);
  ecraPainel.writeCommand(COMANDO_DO_ECRA_LIGADO);
  ecraPainel.endWrite();
}

//  Os logs saem só nas transições.
static void ecraVigiarPainel(EstadoEcra& d, int64_t agora) {
  if (!PAINEL_DO_ECRA_LE) {
    ecraVigiarPeloTe(d, agora);
    return;
  }
  const uint32_t identificador = ecraLerRegistosDoPainel(d);

  if (!ecraIdentificadorCerto(identificador)) {
    if (d.situacaoDoPainel.valor != PAINEL_SEM_RESPOSTA) {
      registarLog(LOG_AVISO, LOG_PAINEL_SEM_RESPOSTA, (int32_t)identificador);
    }
    ecraMudarSituacao(d, PAINEL_SEM_RESPOSTA, agora);
    return;
  }

  //  Enquanto não respondeu, não se sabe o que recebeu: um fio solto faz dos
  //  pixels comandos ao acaso, e há registos que nenhuma leitura mostra.
  //  Inicia-se sempre de novo.
  if (d.situacaoDoPainel.valor == PAINEL_SEM_RESPOSTA) {
    registarLog(LOG_NOTA, LOG_PAINEL_VOLTOU, 0);
    ecraIniciarDeNovo(d, agora);
    return;
  }

  const uint8_t estado     = d.estadoDoPainel.valor;
  const uint8_t orientacao = d.orientacaoDoPainel.valor;
  const uint8_t formato    = d.formatoDoPixelDoPainel.valor;
  if (estado == ESTADO_DO_PAINEL_A_FUNCIONAR && orientacao == ecraOrientacaoDeReferencia &&
      formato == ecraFormatoDeReferencia) {
    ecraMudarSituacao(d, PAINEL_A_FUNCIONAR, agora);
    return;
  }

  //  Responde, mas desconfigurado: reiniciou-se sozinho (o sono, 0x08), ou
  //  recebeu comandos que não eram para ele.
  registarLog(LOG_AVISO, LOG_PAINEL_DESCONFIGURADO,
              (int32_t)((uint32_t)estado | ((uint32_t)orientacao << 8) | ((uint32_t)formato << 16)));
  ecraIniciarDeNovo(d, agora);
}

// ---------------------------------------------------------------------------
//  O ensaio: adormecer o painel
// ---------------------------------------------------------------------------
//  Só em desenvolvimento. Manda ao painel o ecrã desligado (0x28) e o sono
//  (0x10), que é onde fica um painel reiniciado sozinho: a leitura seguinte
//  tem de dar com isso e iniciá-lo de novo, com o log 1902. Quem pede só
//  marca; é a tarefa do ecrã quem fala com o painel, que não é reentrante.
static std::atomic<bool> ecraPedidoDeAdormecer{false};

static const uint8_t COMANDO_DO_ECRA_DESLIGADO = 0x28;
static const uint8_t COMANDO_DO_SONO           = 0x10;

//  O sono pede 5 ms antes do comando seguinte; a leitura vem depois disto.
static const int64_t ECRA_LEITURA_DEPOIS_DE_ADORMECER_MS = 150LL;

static void ecraAdormecerPainel() {
  ecraPainel.waitDMA();
  ecraPainel.startWrite();
  ecraPainel.writeCommand(COMANDO_DO_ECRA_DESLIGADO);
  ecraPainel.writeCommand(COMANDO_DO_SONO);
  ecraPainel.endWrite();
}

static const ArgumentoDaRota ECRA_ARGUMENTOS_DE_ADORMECER[] = {
    {"autorizado", "1", "obrigatório"}};

static void ecraRotaAdormecer(const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  const char* autorizado = pedido.parametro("autorizado");
  if (autorizado == nullptr || strcmp(autorizado, "1") != 0) {
    resposta.erroDoArgumento("autorizado", autorizado, "1, obrigatório");
    return;
  }
  ecraPedidoDeAdormecer.store(true);
  EscritorJson json(resposta);
  json.abrirObjeto();
  json.texto("nota", "a adormecer o painel: o ecrã tem de o iniciar de novo");
  json.fecharObjeto();
}

// ---------------------------------------------------------------------------
//  O ensaio: desconfigurar o painel
// ---------------------------------------------------------------------------
//  Só em desenvolvimento, e só pela consola, para não gastar a última entrada
//  da tabela das rotas.
//  Manda ao painel a orientação sem rotação (0x36 a 0x08, só o BGR) e as
//  cores invertidas (0x21), como faria uma descarga: o
//  painel continua vivo, e num painel que não deixa ler só o reenvio da
//  configuração o endireita. Num que deixa ler, a leitura seguinte dá com
//  isso, com o log 1902.
static std::atomic<bool> ecraPedidoDeDesconfigurar{false};

static const uint8_t COMANDO_DA_ORIENTACAO_ESCRITA = 0x36;
static const uint8_t ORIENTACAO_ERRADA             = 0x08;
static const uint8_t COMANDO_DAS_CORES_INVERTIDAS  = 0x21;

static void ecraDesconfigurarPainel() {
  ecraPainel.waitDMA();
  ecraPainel.startWrite();
  ecraPainel.writeCommand(COMANDO_DA_ORIENTACAO_ESCRITA);
  ecraPainel.writeData(ORIENTACAO_ERRADA);
  ecraPainel.writeCommand(COMANDO_DAS_CORES_INVERTIDAS);
  ecraPainel.endWrite();
}

static void ecraComando(char** argumentos, uint8_t quantos) {
  const char* acao       = (quantos > 0) ? argumentos[0] : "";
  const char* autorizado = consolaParametro(argumentos, quantos, "autorizado");
  const bool  adormecer  = strcmp(acao, "adormecer") == 0;
  if (!adormecer && strcmp(acao, "desconfigurar") != 0) {
    Serial.println(F("erro: ecra adormecer|desconfigurar autorizado=1"));
    return;
  }
  if (autorizado == nullptr || strcmp(autorizado, "1") != 0) {
    Serial.println(F("erro: falta o autorizado=1"));
    return;
  }
  if (adormecer) {
    ecraPedidoDeAdormecer.store(true);
    Serial.println(F("a adormecer o painel: o resultado sai no estados ecra e nos logs"));
  } else {
    ecraPedidoDeDesconfigurar.store(true);
    Serial.println(F("a desconfigurar o painel: o resultado sai no estados ecra e nos logs"));
  }
}

// ---------------------------------------------------------------------------
//  O tempo da tarefa
// ---------------------------------------------------------------------------

//  O tempo em que esta tarefa correu desde o arranque, em microssegundos (o
//  contador do FreeRTOS, pelo esp_timer; dá a volta aos 71 min, e só se usam
//  diferenças). O FreeRTOS só o soma ao trocar de tarefa: o taskYIELD fecha a
//  conta da fatia em curso, e volta logo, sem outra tarefa de prioridade igual
//  pronta.
static uint32_t ecraTempoDaTarefaUs() {
  taskYIELD();
  TaskStatus_t info;
  vTaskGetInfo(nullptr, &info, pdFALSE, eRunning);
  return (uint32_t)info.ulRunTimeCounter;
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void ecraTarefa(void* /*parametro*/) {
  //  Os parâmetros gravados, por cima dos de fábrica. Não mudam até ao
  //  reinício: uma gravação reinicia o produto.
  configuracaoCarregar(REGISTO_DA_TAREFA, &ecraTrabalho);
  EstadoEcra& d = ecraTrabalho;

  ecraIniciarParticulas();
  d.situacaoDoPainelMudouEmMs.definir(agoraEmMs());

  while (!ecraIniciarPainel()) {
    d.cadenciaMs.definir(ECRA_NOVA_TENTATIVA_MS);
    ecraPublicar(d, agoraEmMs());
    vTaskDelay(pdMS_TO_TICKS(ECRA_NOVA_TENTATIVA_MS));
  }

  d.cadenciaMs.definir(ECRA_CADENCIA_MS);
  ecraLigarTe();

  //  A leitura vigia logo no primeiro quadro; o TE precisa de uma cadência
  //  inteira de impulsos antes da primeira vez.
  bool       jaDisseIniciado       = false;
  int64_t    ultimaLeituraDaHora   = -ECRA_LEITURA_DA_HORA_MS;
  int64_t    ultimaLeituraDoPainel = PAINEL_DO_ECRA_LE ? -ECRA_LEITURA_DO_PAINEL_MS : agoraEmMs();
  int64_t    ultimoReenvio         = agoraEmMs();
  int64_t    inicioDoSegundo       = agoraEmMs();
  uint16_t   quadrosNoSegundo      = 0;
  int64_t    fimDoQuadroAnterior   = -1;
  TickType_t ultimoAcordar         = xTaskGetTickCount();

  for (;;) {
    const int64_t  inicio         = agoraEmMs();
    const uint32_t inicioNaTarefa = ecraTempoDaTarefaUs();

    if (inicio - ultimaLeituraDaHora >= ECRA_LEITURA_DA_HORA_MS) {
      ecraLerHoraEBrilho(d);
      ultimaLeituraDaHora = inicio;
    }

    ecraDesenharQuadro();

    const int64_t fim     = agoraEmMs();
    const int64_t duracao = (int64_t)((ecraTempoDaTarefaUs() - inicioNaTarefa + 500u) / 1000u);
    d.duracaoDoUltimoQuadroMs.definir(duracao);
    if (!d.duracaoMaximaDoQuadroMs.valorJaExisteFuncao() ||
        duracao > d.duracaoMaximaDoQuadroMs.valor) {
      d.duracaoMaximaDoQuadroMs.definir(duracao);
    }
    if (fimDoQuadroAnterior >= 0) {
      const int64_t intervalo = fim - fimDoQuadroAnterior;
      if (!d.intervaloMaximoEntreQuadrosMs.valorJaExisteFuncao() ||
          intervalo > d.intervaloMaximoEntreQuadrosMs.valor) {
        d.intervaloMaximoEntreQuadrosMs.definir(intervalo);
      }
    }
    fimDoQuadroAnterior = fim;
    d.quadrosDesenhados.definir(d.quadrosDesenhados.valor + 1);
    quadrosNoSegundo++;
    if (fim - inicioDoSegundo >= ECRA_UM_SEGUNDO_MS) {
      d.quadrosNoUltimoSegundo.definir(quadrosNoSegundo);
      quadrosNoSegundo = 0;
      inicioDoSegundo  = fim;
    }

    if (!jaDisseIniciado) {
      //  Só depois do primeiro quadro: até lá, o painel tem o lixo do arranque.
      registarLog(LOG_NOTA, LOG_ECRA_INICIADO, (int32_t)LARGURA_DO_ECRA);
      jaDisseIniciado = true;
    }

    if (ecraPedidoDeAdormecer.exchange(false)) {
      ecraAdormecerPainel();
      ecraRecomecarContagemDoTe();
      ultimaLeituraDoPainel = fim - ECRA_LEITURA_DO_PAINEL_MS + ECRA_LEITURA_DEPOIS_DE_ADORMECER_MS;
    }
    if (ecraPedidoDeDesconfigurar.exchange(false)) {
      ecraDesconfigurarPainel();
      if (PAINEL_DO_ECRA_LE) ultimaLeituraDoPainel = fim - ECRA_LEITURA_DO_PAINEL_MS;
    }

    //  Fora da duração do quadro: é vigilância, e não desenho.
    if (fim - ultimaLeituraDoPainel >= ECRA_LEITURA_DO_PAINEL_MS) {
      ecraVigiarPainel(d, fim);
      ultimaLeituraDoPainel = agoraEmMs();
    }
    if (!PAINEL_DO_ECRA_LE && fim - ultimoReenvio >= ECRA_REENVIO_DA_CONFIGURACAO_MS) {
      ecraReenviarConfiguracao();
      ultimoReenvio = agoraEmMs();
    }

    ecraPublicar(d, agoraEmMs());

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

//  estado | orientação << 8 | formato do pixel << 16, como se leram.
static void ecraTraduzirDesconfigurado(int32_t valor, char* destino, size_t tamanho) {
  const uint32_t v = (uint32_t)valor;
  snprintf(destino, tamanho, "estado 0x%02lX, orientação 0x%02lX, pixel 0x%02lX",
           (unsigned long)(v & 0xFFu), (unsigned long)((v >> 8) & 0xFFu),
           (unsigned long)((v >> 16) & 0xFFu));
}

//  Num painel que não deixa ler, o que falta é o TE.
static void ecraTraduzirIdentificador(int32_t valor, char* destino, size_t tamanho) {
  if (!PAINEL_DO_ECRA_LE) {
    snprintf(destino, tamanho, "o TE parou");
    return;
  }
  snprintf(destino, tamanho, "identificador 0x%06lX", (unsigned long)(valor & 0xFFFFFF));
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

  LOGS_REGISTAR_TRADUTOR(LOG_ECRA_INICIADO,       ecraTraduzirIniciado);
  LOGS_REGISTAR_TRADUTOR(LOG_PAINEL_DESCONFIGURADO, ecraTraduzirDesconfigurado);
  LOGS_REGISTAR_TRADUTOR(LOG_PAINEL_SEM_RESPOSTA, ecraTraduzirIdentificador);

  rotasRegistar(ROTA_ECRA_ADORMECER, METODO_DA_ROTA_POST, ORIGEM_LOCAL, true, ecraRotaAdormecer,
                "adormece o painel, para ensaiar a deteção de um painel reiniciado "
                "(só em desenvolvimento)",
                ECRA_ARGUMENTOS_DE_ADORMECER);
  if (FIRMWARE_EM_DESENVOLVIMENTO) {
    consolaRegistarComando("ecra", ecraComando,
                           "o ecrã (só em desenvolvimento)\n"
                           "ecra adormecer autorizado=1       adormece o painel: o ecrã tem de o iniciar de novo\n"
                           "ecra desconfigurar autorizado=1   roda a imagem e inverte as cores: o ecrã tem de o corrigir");
  }

  if (xTaskCreatePinnedToCore(ecraTarefa, "ecra", PILHA_DO_ECRA, nullptr, PRIORIDADE_DO_ECRA,
                              &ecraHandle, NUCLEO_DO_ECRA) != pdPASS) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_CRIADA, (int32_t)BLOCO_DO_ECRA);
  }
}
