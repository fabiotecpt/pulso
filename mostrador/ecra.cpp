// ============================================================================
//  ecra.cpp — Apresentação local
//
//  PAPEL
//    Nasce no arranque e nunca acaba. Desenha num sprite na PSRAM e envia ao
//    painel só o que mudou, à cadência de ECRA_CADENCIA_MS. Lê o que há e
//    desenha o que dá: sem hora, a hora sai "--:--".
//
//  LÊ        a hora legal, pela relogio (relogioAgora, relogioParaHoraLegal);
//            a potência ativa, do codec_mundo; o consumo e o excedente por
//            hora e a estimativa do mês, do dinheiro; a temperatura e a
//            humidade, do ambiente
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
//
//  OS BOTÕES leem-se em cada quadro, comparando o nível com o da leitura
//  anterior, sem interrupções. Um toque inteiro durante uma paragem da tarefa
//  (a flash, a reconstrução do arranque) perde-se.
// ============================================================================

#include "ecra.h"
#include "relogio.h"
#include "codec_mundo.h"
#include "dinheiro.h"
#include "ambiente.h"
#include "registo.h"
#include "logs.h"
#include "configuracao.h"
#include "rotas.h"
#include "consola.h"
#include "letra_da_hora.h"

#include <LovyanGFX.hpp>
#include <esp_random.h>
#include <math.h>
#include <stdarg.h>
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

//  A hora, os valores e o brilho não mudam a cada quadro: leem-se a esta
//  cadência.
static const int64_t ECRA_LEITURA_DA_HORA_MS = 250LL;

//  Quanto demora a passar de um ecrã a outro. O tempo de cada ecrã é o
//  parâmetro tempoPorEcra (19006).
static const int64_t ECRA_DURACAO_DA_PASSAGEM_MS = 700LL;

//  O fundo branco.
static const uint8_t ECRA_FUNDO_R = 255, ECRA_FUNDO_G = 255, ECRA_FUNDO_B = 255;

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

//  O mínimo entre duas leituras dos botões: mais do que os contactos demoram
//  a assentar, e menos do que a cadência, para se lerem em todos os quadros.
static const int64_t ECRA_LEITURA_DOS_BOTOES_MS = 20LL;

//  O desenho mede-se num ecrã de 240 e escala-se pelo raio: o mesmo código
//  serve o de 360.
static const float ECRA_RAIO_DE_REFERENCIA = 120.0f;

static const uint8_t ECRA_NUMERO_DE_PARTICULAS = 55;

//  As letras, no tamanho exato do painel: o Nunito Bold com anti-aliasing,
//  gerado por ferramentas/letra_da_hora.
static const bool           ECRA_E_O_DE_360    = (MODELO_DO_ECRA == ECRA_GC9B72_360);
static const uint8_t* const ECRA_LETRA_DA_HORA = ECRA_E_O_DE_360 ? LETRA_DA_HORA_360 : LETRA_DA_HORA_240;
static const uint8_t* const ECRA_LETRA_DO_TEXTO =
    ECRA_E_O_DE_360 ? LETRA_DO_TEXTO_360 : LETRA_DO_TEXTO_240;
static const uint8_t* const ECRA_LETRA_DA_UNIDADE =
    ECRA_E_O_DE_360 ? LETRA_DA_UNIDADE_360 : LETRA_DA_UNIDADE_240;
static const uint8_t* const ECRA_LETRA_DO_AMBIENTE =
    ECRA_E_O_DE_360 ? LETRA_DO_AMBIENTE_360 : LETRA_DO_AMBIENTE_240;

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
      //  O GC9B72 tem o vermelho e o azul ao contrário do GC9A01.
      cfg.rgb_order    = (MODELO_DO_ECRA == ECRA_GC9B72_360);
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
//  Os ecrãs
// ---------------------------------------------------------------------------
//  Cada um é um conteúdo: o tema (as cores) e até três linhas de texto. Monta-se à
//  ECRA_LEITURA_DA_HORA_MS com o que as outras tarefas publicaram; um ecrã sem
//  valor não existe, e salta-se.

struct CorDoEcra {
  uint8_t r, g, b;
};

enum TemaDoEcra : uint8_t {
  TEMA_DA_HORA    = 0,
  TEMA_A_CONSUMIR = 1,
  TEMA_A_INJETAR  = 2,
  TEMA_DO_AMBIENTE = 3
};

static const CorDoEcra COR_DA_HORA        = {20, 20, 20};
static const CorDoEcra COR_DO_TEXTO       = {91, 108, 115};
static const CorDoEcra COR_A_CONSUMIR     = {10, 122, 128};
static const CorDoEcra COR_A_INJETAR      = {201, 133, 0};
static const CorDoEcra COR_DA_TEMPERATURA = {228, 87, 46};
static const CorDoEcra COR_DA_HUMIDADE    = {47, 128, 237};

static const uint8_t ECRA_NUMERO_DE_LINHAS = 3;

struct LinhaDoEcra {
  char           texto[24];
  const uint8_t* letra;
  float          linhaDeBase;   // em pixels de referência (240)
  CorDoEcra      cor;
};

struct ConteudoDoEcra {
  bool        existe;
  TemaDoEcra  tema;
  LinhaDoEcra linhas[ECRA_NUMERO_DE_LINHAS];
};

//  Pela ordem em que passam.
enum EcraDeDados : uint8_t {
  ECRA_DO_RELOGIO    = 0,
  ECRA_DA_POTENCIA   = 1,
  ECRA_DO_DINHEIRO   = 2,
  ECRA_DA_ESTIMATIVA = 3,
  ECRA_DO_AMBIENTE   = 4
};
static const uint8_t ECRA_NUMERO_DE_ECRAS = 5;

//  Dentro de um texto: daqui para a frente, a letra do texto (a unidade a
//  seguir a um número), e os ícones da letra do ambiente.
#define ECRA_PASSAR_AO_TEXTO "\001"
#define ECRA_TERMOMETRO      "\002"
#define ECRA_GOTA            "\003"

static ConteudoDoEcra ecraConteudos[ECRA_NUMERO_DE_ECRAS] = {};

static const char* const ECRA_DIAS_DA_SEMANA[] = {"Segunda-feira", "Terça-feira", "Quarta-feira",
                                                  "Quinta-feira",  "Sexta-feira", "Sábado",
                                                  "Domingo"};

static void ecraEscreverLinha(ConteudoDoEcra& conteudo, uint8_t linha, const uint8_t* letra,
                              float linhaDeBase, const CorDoEcra& cor, const char* formato, ...) {
  LinhaDoEcra& l = conteudo.linhas[linha];
  va_list      argumentos;
  va_start(argumentos, formato);
  vsnprintf(l.texto, sizeof(l.texto), formato, argumentos);
  va_end(argumentos);
  l.letra       = letra;
  l.linhaDeBase = linhaDeBase;
  l.cor         = cor;
}

//  Sem hora, só o "--:--", ao centro.
static void ecraMontarRelogio(ConteudoDoEcra& c, bool temHora, const HoraLegal& legal) {
  c        = {};
  c.existe = true;
  c.tema   = TEMA_DA_HORA;
  if (!temHora) {
    ecraEscreverLinha(c, 1, ECRA_LETRA_DA_HORA, 139.6f, COR_DA_HORA, "--:--");
    return;
  }
  ecraEscreverLinha(c, 0, ECRA_LETRA_DO_TEXTO, 84.3f, COR_DO_TEXTO, "%s",
                    ECRA_DIAS_DA_SEMANA[(legal.diaDaSemana + 6) % 7]);
  ecraEscreverLinha(c, 1, ECRA_LETRA_DA_HORA, 139.6f, COR_DA_HORA, "%02u:%02u", legal.hora,
                    legal.minuto);
  ecraEscreverLinha(c, 2, ECRA_LETRA_DO_TEXTO, 164.3f, COR_DO_TEXTO, "%02u/%02u/%u", legal.dia,
                    legal.mes, legal.ano);
}

//  Os ecrãs de um valor têm a mesma forma: o que é, o número e a unidade.
static void ecraMontarValor(ConteudoDoEcra& c, bool injeta, const char* titulo, const char* numero,
                            const uint8_t* letraDaUnidade, const char* unidade) {
  c        = {};
  c.existe = true;
  c.tema   = injeta ? TEMA_A_INJETAR : TEMA_A_CONSUMIR;
  const CorDoEcra& cor = injeta ? COR_A_INJETAR : COR_A_CONSUMIR;
  ecraEscreverLinha(c, 0, ECRA_LETRA_DO_TEXTO, 84.3f, COR_DO_TEXTO, "%s", titulo);
  ecraEscreverLinha(c, 1, ECRA_LETRA_DA_HORA, 139.6f, cor, "%s", numero);
  ecraEscreverLinha(c, 2, letraDaUnidade, 167.5f, cor, "%s", unidade);
}

struct PotenciaNoEcra {
  bool    tem;
  int32_t watts;
};

static void ecraCopiarPotencia(const EstadoCodecMundo& e, void* contexto) {
  PotenciaNoEcra* p = static_cast<PotenciaNoEcra*>(contexto);
  p->tem            = e.potenciaAtiva.valorJaExisteFuncao();
  p->watts          = e.potenciaAtiva.valor;
}

struct DinheiroNoEcra {
  bool    temConsumo, temExcedente;
  int32_t consumo, excedente;   // em milésimos de euro por hora
  bool    temEstimativa;
  int32_t estimativa;           // em cêntimos; negativa é a receber
};

static void ecraCopiarDinheiro(const EstadoDinheiro& e, void* contexto) {
  DinheiroNoEcra* d = static_cast<DinheiroNoEcra*>(contexto);
  d->temConsumo     = e.consumoPorHora.valorJaExisteFuncao();
  d->consumo        = e.consumoPorHora.valor;
  d->temExcedente   = e.excedentePorHora.valorJaExisteFuncao();
  d->excedente      = e.excedentePorHora.valor;
  d->temEstimativa  = e.estimativaAtualTotal.valorJaExisteFuncao();
  d->estimativa     = e.estimativaAtualTotal.valor;
}

//  Milésimos em centésimos, arredondados, com a vírgula.
static void ecraFormatarCentesimos(int32_t milesimos, char* destino, size_t tamanho) {
  const int32_t centesimos = (milesimos + 5) / 10;
  snprintf(destino, tamanho, "%ld,%02ld", (long)(centesimos / 100), (long)(centesimos % 100));
}

//  Com a Base em falta, o codec_mundo expira a potência, e nem ela nem o
//  dinheiro dela se mostram.
static void ecraMontarPotencia() {
  PotenciaNoEcra p = {};
  codecMundoConsultar(ecraCopiarPotencia, &p);
  ecraConteudos[ECRA_DA_POTENCIA].existe = false;
  if (!p.tem) return;

  char       numero[16];
  const bool injeta = p.watts < 0;
  ecraFormatarCentesimos(injeta ? -p.watts : p.watts, numero, sizeof(numero));
  ecraMontarValor(ecraConteudos[ECRA_DA_POTENCIA], injeta, injeta ? "A injetar" : "A consumir",
                  numero, ECRA_LETRA_DA_UNIDADE, "kW");
}

static void ecraMontarDinheiro() {
  DinheiroNoEcra d = {};
  char           numero[16];
  dinheiroConsultar(ecraCopiarDinheiro, &d);

  ecraConteudos[ECRA_DO_DINHEIRO].existe = false;
  if (d.temConsumo || d.temExcedente) {
    const bool    rende = d.temExcedente;
    const int32_t valor = rende ? d.excedente : d.consumo;
    if (valor > 0 && valor < 10) snprintf(numero, sizeof(numero), "<0,01");
    else                         ecraFormatarCentesimos(valor, numero, sizeof(numero));
    ecraMontarValor(ecraConteudos[ECRA_DO_DINHEIRO], rende, rende ? "Rende agora" : "Custa agora",
                    numero, ECRA_LETRA_DO_TEXTO, "€ por hora");
  }

  //  Em euros certos: numa estimativa, os cêntimos davam uma certeza que ela
  //  não tem, e com eles os algarismos não cabiam.
  ecraConteudos[ECRA_DA_ESTIMATIVA].existe = false;
  if (d.temEstimativa) {
    const bool    receber  = d.estimativa < 0;
    const int32_t centimos = receber ? -d.estimativa : d.estimativa;
    snprintf(numero, sizeof(numero), "%ld", (long)((centimos + 50) / 100));
    ecraMontarValor(ecraConteudos[ECRA_DA_ESTIMATIVA], receber, receber ? "A receber" : "Estimativa",
                    numero, ECRA_LETRA_DO_TEXTO, "€ este mês");
  }
}

struct AmbienteNoEcra {
  bool    tem;
  int16_t temperatura;   // em décimas
  uint8_t humidade;
};

static void ecraCopiarAmbiente(const EstadoAmbiente& e, void* contexto) {
  AmbienteNoEcra* a = static_cast<AmbienteNoEcra*>(contexto);
  a->tem = e.temperaturaCorrigida.valorJaExisteFuncao() && e.humidadeCorrigida.valorJaExisteFuncao();
  a->temperatura = e.temperaturaCorrigida.valor;
  a->humidade    = e.humidadeCorrigida.valor;
}

static void ecraMontarAmbiente() {
  ConteudoDoEcra& c = ecraConteudos[ECRA_DO_AMBIENTE];
  AmbienteNoEcra  a = {};
  ambienteConsultar(ecraCopiarAmbiente, &a);
  c.existe = false;
  if (!a.tem) return;

  c        = {};
  c.existe = true;
  c.tema   = TEMA_DO_AMBIENTE;
  const int decimas = abs(a.temperatura);
  ecraEscreverLinha(c, 0, ECRA_LETRA_DO_AMBIENTE, 108.2f, COR_DA_TEMPERATURA,
                    ECRA_TERMOMETRO "%s%d,%d" ECRA_PASSAR_AO_TEXTO "°C", a.temperatura < 0 ? "-" : "",
                    decimas / 10, decimas % 10);
  ecraEscreverLinha(c, 1, ECRA_LETRA_DO_AMBIENTE, 158.9f, COR_DA_HUMIDADE,
                    ECRA_GOTA "%u" ECRA_PASSAR_AO_TEXTO "%%", a.humidade);
}

// ---------------------------------------------------------------------------
//  A passagem entre ecrãs
// ---------------------------------------------------------------------------
//  O texto que está desvanece, o seguinte aparece, e as partículas vão de um
//  tema ao outro pelo caminho. O sentido da energia que muda a meio de um ecrã
//  passa da mesma forma, para as cores não saltarem.

static EcraDeDados    ecraEmVigor            = ECRA_DO_RELOGIO;
static int64_t        ecraEmVigorDesdeMs     = 0;
static int64_t        ecraInicioDaPassagemMs = -1;    // -1 = nenhuma em curso
static ConteudoDoEcra ecraQueSai             = {};    // o que desvanece, parado
static ConteudoDoEcra ecraMostrado           = {};    // o do último quadro
static float          ecraAvancoDaPassagem   = 1.0f;  // 0..1, do tema que sai ao que entra
static float          ecraOpacidadeDoTexto   = 1.0f;

//  Os toques por atender: para a frente, positivos; para trás, negativos.
static int16_t ecraPassosPedidos = 0;

//  O ecrã com valor a seguir a este ou, com o sentido a -1, o anterior; o
//  próprio, se não houver outro.
static EcraDeDados ecraVizinho(EcraDeDados de, int8_t sentido) {
  for (uint8_t i = 1; i < ECRA_NUMERO_DE_ECRAS; i++) {
    const uint8_t salto     = (sentido > 0) ? i : (uint8_t)(ECRA_NUMERO_DE_ECRAS - i);
    const uint8_t candidato = (uint8_t)((de + salto) % ECRA_NUMERO_DE_ECRAS);
    if (ecraConteudos[candidato].existe) return (EcraDeDados)candidato;
  }
  return de;
}

//  Os toques dados durante uma passagem esperam pelo fim dela, e atendem-se
//  todos numa passagem só: dois seguidos saltam dois ecrãs.
static void ecraEscolherConteudo(int64_t agora, int64_t tempoPorEcraMs) {
  if (ecraInicioDaPassagemMs < 0) {
    const ConteudoDoEcra& atual = ecraConteudos[ecraEmVigor];
    EcraDeDados           alvo  = ecraEmVigor;
    if (ecraPassosPedidos != 0) {
      for (; ecraPassosPedidos > 0; ecraPassosPedidos--) alvo = ecraVizinho(alvo, 1);
      for (; ecraPassosPedidos < 0; ecraPassosPedidos++) alvo = ecraVizinho(alvo, -1);
      ecraEmVigorDesdeMs = agora;
    } else if (!atual.existe || agora - ecraEmVigorDesdeMs >= tempoPorEcraMs) {
      alvo = ecraVizinho(ecraEmVigor, 1);
    }

    if (alvo != ecraEmVigor || (atual.existe && ecraMostrado.existe && atual.tema != ecraMostrado.tema)) {
      ecraQueSai             = ecraMostrado;
      ecraInicioDaPassagemMs = agora;
      if (alvo != ecraEmVigor) ecraEmVigorDesdeMs = agora;
      ecraEmVigor            = alvo;
    }
  }

  ecraAvancoDaPassagem = 1.0f;
  ecraOpacidadeDoTexto = 1.0f;
  if (ecraInicioDaPassagemMs >= 0) {
    const float avanco = (float)(agora - ecraInicioDaPassagemMs) / (float)ECRA_DURACAO_DA_PASSAGEM_MS;
    if (avanco >= 1.0f) {
      ecraInicioDaPassagemMs = -1;
    } else {
      ecraAvancoDaPassagem = avanco;
      ecraOpacidadeDoTexto = fabsf(1.0f - 2.0f * avanco);
      if (avanco < 0.5f) {
        ecraMostrado = ecraQueSai;
        return;
      }
    }
  }
  //  Um ecrã que deixou de ter valor a meio da passagem fica com o último até
  //  ela acabar, e salta-se a seguir.
  if (ecraConteudos[ecraEmVigor].existe) ecraMostrado = ecraConteudos[ecraEmVigor];
}

// ---------------------------------------------------------------------------
//  Os botões
// ---------------------------------------------------------------------------
//  Conta a mudança de solto para premido; ficar premido não repete. O do
//  centro ainda não faz nada, e por isso não se lê.

struct BotaoDoEcra {
  int8_t pino;
  int8_t passo;      // o que um toque pede: 1 o ecrã seguinte, -1 o anterior
  bool   premido;    // o da última leitura
};

static BotaoDoEcra ecraBotoes[] = {{PINO_DO_BOTAO_ESQUERDO, -1, false},
                                   {PINO_DO_BOTAO_DIREITO, 1, false}};

static void ecraIniciarBotoes() {
  pinMode(PINO_DO_BOTAO_DO_CENTRO, INPUT_PULLUP);
  for (BotaoDoEcra& b : ecraBotoes) pinMode(b.pino, INPUT_PULLUP);
}

static void ecraLerBotoes(int64_t agora) {
  static int64_t ultimaLeitura = 0;
  if (agora - ultimaLeitura < ECRA_LEITURA_DOS_BOTOES_MS) return;
  ultimaLeitura = agora;
  for (BotaoDoEcra& b : ecraBotoes) {
    const bool premido = digitalRead(b.pino) == LOW;
    if (premido && !b.premido) ecraPassosPedidos = (int16_t)(ecraPassosPedidos + b.passo);
    b.premido = premido;
  }
}

// ---------------------------------------------------------------------------
//  As partículas
// ---------------------------------------------------------------------------

struct Particula {
  float angulo;        // rad
  float raioBase;      // em pixels de referência (240)
  float tamanho;       // idem
  float velocidade;    // rad por quadro, com sinal
  float fase;          // rad
  float opacidade;     // 0..1
  float tom;           // 0..1, entre a cor do tema e um tom mais claro dela
  CorDoEcra cor;       // a do tema da hora, sorteada ao nascer
  bool      daHumidade;   // no tema do ambiente, metade é da humidade
  bool      apagada;   // no fundo do ciclo: volta a nascer com outra cor
};

static Particula ecraParticulas[ECRA_NUMERO_DE_PARTICULAS];
static float     ecraTempoDaAnimacao = 0.0f;

static float ecraAleatorio(float minimo, float maximo) {
  return minimo + (maximo - minimo) * ((float)(esp_random() & 0xFFFF) / 65535.0f);
}

//  Uma cor viva ao acaso: a matiz em toda a volta, saturada de 50 a 100 %, e
//  sempre com o brilho todo.
static CorDoEcra ecraCorAleatoria() {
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
  return {(uint8_t)(r * 255.0f), (uint8_t)(g * 255.0f), (uint8_t)(z * 255.0f)};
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
    p.tom        = ecraAleatorio(0.0f, 0.4f);
    p.cor        = ecraCorAleatoria();
    p.daHumidade = (i & 1) != 0;
  }
}

static const CorDoEcra ECRA_FUNDO = {ECRA_FUNDO_R, ECRA_FUNDO_G, ECRA_FUNDO_B};

//  De uma cor a outra: 0 é a primeira, 1 a segunda.
static CorDoEcra ecraMistura(const CorDoEcra& de, const CorDoEcra& para, float quanto) {
  if (quanto < 0.0f) quanto = 0.0f;
  if (quanto > 1.0f) quanto = 1.0f;
  return {(uint8_t)(de.r + ((float)para.r - (float)de.r) * quanto),
          (uint8_t)(de.g + ((float)para.g - (float)de.g) * quanto),
          (uint8_t)(de.b + ((float)para.b - (float)de.b) * quanto)};
}

static uint16_t ecraCor565(const CorDoEcra& cor) { return lgfx::color565(cor.r, cor.g, cor.b); }

static CorDoEcra ecraCorNoTema(const Particula& p, TemaDoEcra tema) {
  if (tema == TEMA_DA_HORA) return p.cor;
  CorDoEcra cor = COR_A_CONSUMIR;
  if (tema == TEMA_A_INJETAR)   cor = COR_A_INJETAR;
  if (tema == TEMA_DO_AMBIENTE) cor = p.daHumidade ? COR_DA_HUMIDADE : COR_DA_TEMPERATURA;
  return ecraMistura(cor, ECRA_FUNDO, p.tom);
}

//  A meio de uma passagem, entre o tema que sai e o que entra.
static CorDoEcra ecraCorDaParticula(const Particula& p) {
  const TemaDoEcra entra = ecraConteudos[ecraEmVigor].tema;
  if (ecraAvancoDaPassagem >= 1.0f) return ecraCorNoTema(p, entra);
  return ecraMistura(ecraCorNoTema(p, ecraQueSai.tema), ecraCorNoTema(p, entra),
                     ecraAvancoDaPassagem);
}

// ---------------------------------------------------------------------------
//  As zonas
// ---------------------------------------------------------------------------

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

//  Em coordenadas e tamanhos pares, porque o GC9B72 não atualiza bem uma zona
//  que comece ou acabe num pixel ímpar: a linha da beira ficava com o que lá
//  estava.
static void ecraEnviarZona(const ZonaDoEcra& zona) {
  if (zona.largura <= 0) return;
  int16_t x0 = zona.x & ~1, y0 = zona.y & ~1;
  int16_t x1 = (zona.x + zona.largura + 1) & ~1, y1 = (zona.y + zona.altura + 1) & ~1;
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > LARGURA_DO_ECRA) x1 = LARGURA_DO_ECRA;
  if (y1 > LARGURA_DO_ECRA) y1 = LARGURA_DO_ECRA;
  ecraPainel.setClipRect(x0, y0, x1 - x0, y1 - y0);
  ecraPainel.pushImage(0, 0, LARGURA_DO_ECRA, LARGURA_DO_ECRA,
                       (const lgfx::swap565_t*)ecraSprite.getBuffer());
}

// ---------------------------------------------------------------------------
//  As letras
// ---------------------------------------------------------------------------
//  Lidas da flash onde estão, no formato VLW: 24 bytes de cabeçalho (o
//  primeiro número é quantos caracteres), 28 por caráter, e os mapas de alfa a
//  seguir, pela mesma ordem. Não se usa a drawString da LovyanGFX: não mistura
//  letras na mesma linha nem desvanece, e copiava cada caráter para a pilha
//  (perto de 3 KB num algarismo grande).

struct CaraterDaLetra {
  int16_t        altura, largura, avanco;
  int16_t        acimaDaBase;   // do topo do mapa à linha de base
  int16_t        desvio;        // do cursor ao lado esquerdo do mapa
  const uint8_t* alfa;
};

static int32_t ecraInteiroDaLetra(const uint8_t* p) {
  return (int32_t)(((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]);
}

static bool ecraCaraterDaLetra(const uint8_t* letra, uint16_t codigo, CaraterDaLetra& destino) {
  const int32_t  quantos = ecraInteiroDaLetra(letra);
  const uint8_t* alfa    = letra + 24 + 28 * quantos;
  for (int32_t i = 0; i < quantos; i++) {
    const uint8_t* c       = letra + 24 + 28 * i;
    const int32_t  altura  = ecraInteiroDaLetra(c + 4);
    const int32_t  largura = ecraInteiroDaLetra(c + 8);
    if (ecraInteiroDaLetra(c) == codigo) {
      destino = {(int16_t)altura,
                 (int16_t)largura,
                 (int16_t)ecraInteiroDaLetra(c + 12),
                 (int16_t)ecraInteiroDaLetra(c + 16),
                 (int16_t)ecraInteiroDaLetra(c + 20),
                 alfa};
      return true;
    }
    alfa += altura * largura;
  }
  return false;
}

//  O caráter seguinte de um texto em UTF-8 (até três bytes, que chega ao "€"),
//  ou 0 no fim.
static uint16_t ecraCodigoSeguinte(const char*& texto) {
  const uint8_t a = (uint8_t)*texto;
  if (a == 0) return 0;
  texto++;
  if (a < 0x80) return a;
  const uint8_t b = (uint8_t)*texto;
  if (b == 0) return 0;
  texto++;
  if (a < 0xE0) return (uint16_t)(((a & 0x1F) << 6) | (b & 0x3F));
  const uint8_t c = (uint8_t)*texto;
  if (c == 0) return 0;
  texto++;
  return (uint16_t)(((a & 0x0F) << 12) | ((b & 0x3F) << 6) | (c & 0x3F));
}

//  O caráter seguinte de uma linha, na letra em vigor. Ao passar à letra do
//  texto, o cursor leva o espaço entre o número e a unidade. Falso no fim.
static bool ecraCaraterSeguinte(const char*& texto, const uint8_t*& letra, float escala,
                                int16_t& cursor, CaraterDaLetra& c) {
  for (uint16_t codigo = ecraCodigoSeguinte(texto); codigo != 0; codigo = ecraCodigoSeguinte(texto)) {
    if (codigo == (uint16_t)ECRA_PASSAR_AO_TEXTO[0]) {
      letra  = ECRA_LETRA_DO_TEXTO;
      cursor = (int16_t)(cursor + (int16_t)(4.0f * escala));
    } else if (ecraCaraterDaLetra(letra, codigo, c)) {
      return true;
    }
  }
  return false;
}

//  A margem à volta de uma linha: fica branca, e limpa a beira da que lá
//  estava.
static const int16_t ECRA_MARGEM_DA_LINHA = 2;

//  O retângulo de uma linha, com a margem, centrada no ecrã; o cursor é onde
//  ela começa.
static ZonaDoEcra ecraMedirLinha(const LinhaDoEcra& linha, float escala, int16_t& cursor) {
  if (linha.texto[0] == '\0') return {0, 0, 0, 0};
  const int16_t  base  = (int16_t)(linha.linhaDeBase * escala + 0.5f);
  int16_t        total = 0, acima = 0, abaixo = 0, esquerda = 0, direita = 0;
  CaraterDaLetra c;
  const char*    texto = linha.texto;
  const uint8_t* letra = linha.letra;
  while (ecraCaraterSeguinte(texto, letra, escala, total, c)) {
    if (c.acimaDaBase > acima)                    acima    = c.acimaDaBase;
    if (c.altura - c.acimaDaBase > abaixo)        abaixo   = (int16_t)(c.altura - c.acimaDaBase);
    if (total + c.desvio < esquerda)              esquerda = (int16_t)(total + c.desvio);
    if (total + c.desvio + c.largura > direita)   direita  = (int16_t)(total + c.desvio + c.largura);
    total = (int16_t)(total + c.avanco);
  }
  cursor = (int16_t)((LARGURA_DO_ECRA - total) / 2);
  return {(int16_t)(cursor + esquerda - ECRA_MARGEM_DA_LINHA),
          (int16_t)(base - acima - ECRA_MARGEM_DA_LINHA),
          (int16_t)(direita - esquerda + 2 * ECRA_MARGEM_DA_LINHA),
          (int16_t)(acima + abaixo + 2 * ECRA_MARGEM_DA_LINHA)};
}

//  Escreve a linha no sprite, sobre o fundo já limpo.
static void ecraEscreverNoSprite(const LinhaDoEcra& linha, int16_t cursor, float escala,
                                 float opacidade) {
  if (linha.texto[0] == '\0') return;
  uint16_t*      destino = (uint16_t*)ecraSprite.getBuffer();
  const int16_t  base    = (int16_t)(linha.linhaDeBase * escala + 0.5f);
  const uint32_t forca   = (uint32_t)(opacidade * 256.0f);

  CaraterDaLetra c;
  const char*    texto = linha.texto;
  const uint8_t* letra = linha.letra;
  while (ecraCaraterSeguinte(texto, letra, escala, cursor, c)) {
    const uint8_t* alfa = c.alfa;
    for (int16_t j = 0; j < c.altura; j++) {
      const int16_t y = (int16_t)(base - c.acimaDaBase + j);
      for (int16_t i = 0; i < c.largura; i++) {
        const uint32_t a = (*alfa++ * forca) >> 8;
        const int16_t  x = (int16_t)(cursor + c.desvio + i);
        if (a == 0 || x < 0 || y < 0 || x >= LARGURA_DO_ECRA || y >= LARGURA_DO_ECRA) continue;
        const uint8_t r = (uint8_t)((linha.cor.r * a + ECRA_FUNDO_R * (255u - a)) / 255u);
        const uint8_t g = (uint8_t)((linha.cor.g * a + ECRA_FUNDO_G * (255u - a)) / 255u);
        const uint8_t b = (uint8_t)((linha.cor.b * a + ECRA_FUNDO_B * (255u - a)) / 255u);
        destino[y * LARGURA_DO_ECRA + x] = __builtin_bswap16(lgfx::color565(r, g, b));
      }
    }
    cursor = (int16_t)(cursor + c.avanco);
  }
}

// ---------------------------------------------------------------------------
//  O quadro
// ---------------------------------------------------------------------------
//  O sprite guarda o que o painel mostra, e só se apaga, redesenha e envia o
//  que mudou: onde cada partícula estava e onde está, e as linhas de texto
//  quando mudam, desvanecem ou uma partícula lhes passa por cima. O quadro
//  inteiro só depois de iniciar o painel.
static ZonaDoEcra  ecraZonaDaParticula[ECRA_NUMERO_DE_PARTICULAS] = {};
static ZonaDoEcra  ecraZonaDaLinha[ECRA_NUMERO_DE_LINHAS]         = {};
static LinhaDoEcra ecraLinhaNoPainel[ECRA_NUMERO_DE_LINHAS]       = {};
static float       ecraOpacidadeNoPainel                          = -1.0f;
static bool        ecraQuadroInteiro                              = true;

static bool ecraLinhasIguais(const LinhaDoEcra& a, const LinhaDoEcra& b) {
  return strcmp(a.texto, b.texto) == 0 && a.letra == b.letra && a.linhaDeBase == b.linhaDeBase &&
         a.cor.r == b.cor.r && a.cor.g == b.cor.g && a.cor.b == b.cor.b;
}

static void ecraDesenharQuadro(int64_t agora, int64_t tempoPorEcraMs) {
  const int32_t  centro = LARGURA_DO_ECRA / 2;
  const float    escala = (float)centro / ECRA_RAIO_DE_REFERENCIA;
  const uint16_t fundo  = ecraCor565(ECRA_FUNDO);

  ecraEscolherConteudo(agora, tempoPorEcraMs);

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
      p.cor     = ecraCorAleatoria();
      p.apagada = false;
    }
    px[i] = (int16_t)(centro + cosf(p.angulo) * raio);
    py[i] = (int16_t)(centro + sinf(p.angulo) * raio);
    int16_t tamanho = (int16_t)(p.tamanho * escala + 0.5f);
    if (tamanho < 1) tamanho = 1;
    pt[i]   = tamanho;
    pcor[i] = ecraCor565(ecraMistura(ECRA_FUNDO, ecraCorDaParticula(p), opacidade));
    nova[i] = {(int16_t)(px[i] - tamanho - 1), (int16_t)(py[i] - tamanho - 1),
               (int16_t)(2 * tamanho + 3), (int16_t)(2 * tamanho + 3)};
  }

  //  As linhas: onde vão ficar, e quais se redesenham.
  static ZonaDoEcra zonaNova[ECRA_NUMERO_DE_LINHAS];
  int16_t           cursor[ECRA_NUMERO_DE_LINHAS]     = {};
  bool              porDesenhar[ECRA_NUMERO_DE_LINHAS] = {};
  const bool        outraOpacidade = ecraOpacidadeDoTexto != ecraOpacidadeNoPainel;
  for (uint8_t l = 0; l < ECRA_NUMERO_DE_LINHAS; l++) {
    const LinhaDoEcra& linha = ecraMostrado.linhas[l];
    zonaNova[l]    = ecraMedirLinha(linha, escala, cursor[l]);
    porDesenhar[l] = ecraQuadroInteiro || outraOpacidade ||
                     !ecraLinhasIguais(linha, ecraLinhaNoPainel[l]);
    for (uint8_t i = 0; i < ECRA_NUMERO_DE_PARTICULAS && !porDesenhar[l]; i++) {
      porDesenhar[l] = ecraZonasCruzam(ecraZonaDaParticula[i], zonaNova[l]) ||
                       ecraZonasCruzam(nova[i], zonaNova[l]);
    }
  }

  //  Apagar o que estava.
  if (ecraQuadroInteiro) {
    ecraSprite.fillSprite(fundo);
  } else {
    for (uint8_t i = 0; i < ECRA_NUMERO_DE_PARTICULAS; i++) {
      const ZonaDoEcra& z = ecraZonaDaParticula[i];
      if (z.largura > 0) ecraSprite.fillRect(z.x, z.y, z.largura, z.altura, fundo);
    }
    for (uint8_t l = 0; l < ECRA_NUMERO_DE_LINHAS; l++) {
      if (!porDesenhar[l]) continue;
      const ZonaDoEcra z = ecraUniao(ecraZonaDaLinha[l], zonaNova[l]);
      if (z.largura > 0) ecraSprite.fillRect(z.x, z.y, z.largura, z.altura, fundo);
    }
  }

  //  O texto, e as partículas por cima.
  for (uint8_t l = 0; l < ECRA_NUMERO_DE_LINHAS; l++) {
    if (!porDesenhar[l]) continue;
    ecraEscreverNoSprite(ecraMostrado.linhas[l], cursor[l], escala, ecraOpacidadeDoTexto);
  }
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
    for (uint8_t l = 0; l < ECRA_NUMERO_DE_LINHAS; l++) {
      if (porDesenhar[l]) ecraEnviarZona(ecraUniao(ecraZonaDaLinha[l], zonaNova[l]));
    }
  }
  ecraPainel.clearClipRect();
  ecraPainel.endWrite();

  for (uint8_t i = 0; i < ECRA_NUMERO_DE_PARTICULAS; i++) ecraZonaDaParticula[i] = nova[i];
  for (uint8_t l = 0; l < ECRA_NUMERO_DE_LINHAS; l++) {
    ecraZonaDaLinha[l]   = zonaNova[l];
    ecraLinhaNoPainel[l] = ecraMostrado.linhas[l];
  }
  ecraOpacidadeNoPainel = ecraOpacidadeDoTexto;
  ecraQuadroInteiro     = false;
  ecraTempoDaAnimacao += 0.016f;
}

// ---------------------------------------------------------------------------
//  O brilho e os valores
// ---------------------------------------------------------------------------

//  Inclusive nas duas pontas; um início maior do que o fim atravessa a
//  meia-noite.
static bool ecraHoraNaJanela(uint8_t hora, uint8_t inicio, uint8_t fim) {
  if (inicio <= fim) return hora >= inicio && hora <= fim;
  return hora >= inicio || hora <= fim;
}

static int16_t ecraBrilhoAplicado = -1;   // -1 = nenhum ainda

static void ecraLerValoresEBrilho(EstadoEcra& d) {
  int64_t    utc     = 0;
  HoraLegal  legal   = {};
  const bool temHora = relogioAgora(utc) && relogioParaHoraLegal(utc, legal);
  ecraMontarRelogio(ecraConteudos[ECRA_DO_RELOGIO], temHora, legal);
  ecraMontarPotencia();
  ecraMontarDinheiro();
  ecraMontarAmbiente();

  if (!d.brilhoReduzidoDeNoite.valor) {
    d.brilhoReduzidoEmVigor.definir(false);
  } else if (temHora) {
    d.brilhoReduzidoEmVigor.definir(ecraHoraNaJanela(legal.hora,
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
  //  Os parâmetros gravados, por cima dos de fábrica. Mudam todos
  //  depois sem reiniciar, pela configuracaoAplicarNovos no ciclo.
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
  ecraIniciarBotoes();
  ecraEmVigorDesdeMs = agoraEmMs();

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

    //  Os parâmetros gravados sem reiniciar: o brilho refaz-se já, sem esperar pela hora.
    if (configuracaoAplicarNovos(REGISTO_DA_TAREFA, &ecraTrabalho)) {
      ultimaLeituraDaHora = inicio - ECRA_LEITURA_DA_HORA_MS;
    }

    if (inicio - ultimaLeituraDaHora >= ECRA_LEITURA_DA_HORA_MS) {
      ecraLerValoresEBrilho(d);
      ultimaLeituraDaHora = inicio;
    }

    ecraLerBotoes(inicio);
    ecraDesenharQuadro(inicio, (int64_t)d.tempoPorEcra.valor * ECRA_UM_SEGUNDO_MS);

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
