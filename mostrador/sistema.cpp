// ============================================================================
//  sistema.cpp — O ciclo de vida e a saúde do produto
//
//  PAPEL
//    Duas coisas, e são a mesma: o aparelho REINICIAR BEM e o aparelho SABER
//    COMO REINICIOU DA ÚLTIMA VEZ. Ganha-se ainda o ciclo que amostra a
//    memória livre e a temperatura do chip, uma vez por segundo, e o estado
//    diz também que firmware está a correr.
//
//  O REINÍCIO
//    Recebe pedidos de quem os quiser fazer, e liberta quem pediu de imediato:
//    não há resultado para colher, porque depois do reinício não há quem
//    colha. Não sabe quem pede: os motivos estão na lista (sistema_dados.h).
//
//    Anuncia, e quem tem algo a perder trata de o salvar e diz que já salvou
//    pela sua xxxJaSalvou(), que a sistemaReinicioTodosJaSalvaram() pergunta.
//    NÃO ORDENA: anuncia e espera. A espera mínima cumpre-se sempre; entre a
//    mínima e a máxima sai-se quando todos já salvaram; na máxima sai-se de
//    qualquer maneira, para não ficar refém de uma tarefa presa.
//
//  A MARCA NA MEMÓRIA RTC
//    Quando é o sistema a ordenar o reinício, deixa marca na memória RTC a
//    dizer que foi ele e porquê. Se no arranque seguinte a marca não estiver
//    lá mas a assinatura tiver sobrevivido, o aparelho reiniciou com corrente
//    e sem ninguém pedir — watchdog, pânico, um esp_restart() de fora daqui,
//    ou a gravação de firmware.
//
//    O esp_reset_reason() dá a mecânica. Não dá três coisas, e são essas que a
//    memória RTC guarda: QUANTOS arranques houve, QUANTO TEMPO viveu o
//    anterior, e QUEM pediu — um esp_restart() nosso e um da biblioteca da OTA
//    são os dois "por software".
//
//  CADÊNCIA
//    Um segundo, dormindo na fila dos pedidos: um pedido acorda a tarefa no
//    instante em que chega. Durante a espera do reinício, o passo da espera.
// ============================================================================

#include <esp_heap_caps.h>
#include <mbedtls/platform.h>

#include "sistema.h"
#include "agregacao_eletrica.h"
#include "ambiente.h"
#include "armazenamento.h"
#include "ota.h"
#include "registo.h"
#include "logs.h"
#include "valores.h"
#include "rotas.h"

#define LISTA_DADOS     "sistema_dados.h"
#define ESTADO          EstadoSistema
#define NOME_DA_TAREFA  "sistema"
#define BLOCO_DA_TAREFA BLOCO_DO_SISTEMA
#include "gerar_tabela.h"

static TaskHandle_t sistemaHandle = nullptr;

//  A amostra da memória custa uma leitura de contadores que o gestor do monte
//  mantém sempre: não percorre nada.
static const int64_t SISTEMA_CADENCIA_MS = 1000LL;

//  Abaixo disto, a mínima exata da RAM interna fica no log (documentação
//  do sistema, 08). O pior que se provocou de propósito foram 22 KB.
static const uint32_t SISTEMA_LIMIAR_DA_RAM_INTERNA = 20480;

//  De quanto em quanto tempo, durante a espera do reinício, se volta a ver se
//  já se pode sair.
static const int64_t SISTEMA_PASSO_DA_ESPERA_DO_REINICIO_MS = 50LL;

//  Na prática está sempre vazia: o primeiro pedido leva o produto abaixo. Os
//  outros lugares existem para dois pedidos quase simultâneos não se
//  atropelarem.
static const uint8_t SISTEMA_LUGARES_DA_FILA = 4;

// ---------------------------------------------------------------------------
//  O estado
// ---------------------------------------------------------------------------
//  Monta-se aqui e publica-se inteiro no fim de cada passagem. Só esta tarefa
//  lhe toca, a não ser no sistemaIniciar(), antes de ela existir.
static EstadoSistema sistemaTrabalho;

void sistemaLer(EstadoSistema& destino) { estadoDaTarefa.ler(destino); }

void sistemaConsultar(void (*funcao)(const EstadoSistema& estado, void* contexto),
                      void* contexto) {
  estadoDaTarefa.consultar([&](const EstadoSistema& estado) { funcao(estado, contexto); });
}

struct PedidoDeReinicio {
  MotivoDoReinicio motivo;
  uint16_t         codigoDoLog;   // 0 = nenhuma linha a repetir
  int32_t          valorDoLog;
};

static QueueHandle_t sistemaFila = nullptr;

//  O anúncio. Um bool lê-se numa instrução: quem só quer saber se vai
//  reiniciar não precisa de tranca. O instante está no estado.
static volatile bool sistemaReinicioAnunciado = false;

//  Sem PSRAM, os dados dela ficam sem valor.
static bool sistemaTemPsram = false;

//  As vidas dos arranques anteriores, colhidas da RTC no arranque.
static int64_t sistemaVidasAnterioresMs = 0;

//  Como acabou o arranque anterior, colhido no sistemaIniciar(). Fica para o
//  registo no log; o que se mostra está no estado.
static bool     sistemaConheceOArranqueAnterior = false;
static uint16_t sistemaCodigoDoLogAnterior      = 0;
static int32_t  sistemaValorDoLogAnterior       = 0;
static bool     sistemaLogsSalvosAnterior       = false;

// ---------------------------------------------------------------------------
//  A memória RTC
// ---------------------------------------------------------------------------
//  É SRAM alimentada pelo domínio RTC, não é flash: escrever custa um store,
//  não desgasta nada e não tem latência. Sobrevive a reinício por software, a
//  watchdog e a pânico; PERDE-SE quando falta a energia, e é essa perda que se
//  aproveita como informação.
//
//  RTC_NOINIT vem com lixo ao ligar à corrente — daí a assinatura, como a
//  marca da reposição da configuracao. A ASSINATURA ESCREVE-SE SEMPRE POR
//  ÚLTIMO, para o bloco nunca ficar válido antes de os campos lá estarem.
//
//  A ASSINATURA MUDA SEMPRE QUE O BLOCO MUDA DE FORMA: com a velha a bater, um
//  firmware com campos noutros sítios lia-os fora do lugar. Com a nova, o
//  primeiro arranque conta como se a energia tivesse faltado — o lado seguro.
//
//  Só esta tarefa lhes toca, e o arranque seguinte lê-os antes de haver outras
//  tarefas: não precisam de tranca.
static const uint32_t SISTEMA_ASSINATURA_DA_MARCA = 0x53495333UL;   // "SIS3"

static RTC_NOINIT_ATTR uint32_t sistemaAssinaturaEmRtc;
static RTC_NOINIT_ATTR uint32_t sistemaArranquesEmRtc;
static RTC_NOINIT_ATTR uint32_t sistemaReinicioPedidoEmRtc;   // 0 ou 1
static RTC_NOINIT_ATTR uint32_t sistemaMotivoDoReinicioEmRtc;
static RTC_NOINIT_ATTR int64_t  sistemaVidaEmRtc;             // agoraEmMs() deste arranque

//  A soma das vidas dos arranques anteriores a este, desde a última falta de
//  energia. Somada à vida deste, dá o tempo desde a energia.
static RTC_NOINIT_ATTR int64_t  sistemaVidasAnterioresEmRtc;

//  A linha de log que quem pediu deixou para depois do reinício. Só vale com o
//  reinício pedido.
static RTC_NOINIT_ATTR uint32_t sistemaCodigoDoLogEmRtc;
static RTC_NOINIT_ATTR int32_t  sistemaValorDoLogEmRtc;

//  1 se, ao reiniciar, os logs diziam que já tinham salvo: a linha de quem
//  pediu chegou ao ficheiro, e não se repete. A 0 — um reinício forçado, um
//  watchdog durante a espera, uma flash que falhou — repete-se.
static RTC_NOINIT_ATTR uint32_t sistemaLogsSalvosEmRtc;

// ---------------------------------------------------------------------------
//  Nomes
// ---------------------------------------------------------------------------

const char* sistemaNomeDoMotivoDoReinicio(int32_t motivo) {
  const Opcao* opcao = opcaoDoValor(&LISTA_DE_MotivoDoReinicio, motivo);
  return (opcao != nullptr) ? opcao->rotulo : "?";
}

// ---------------------------------------------------------------------------
//  Contrato assíncrono — entrega sem retorno
// ---------------------------------------------------------------------------

void pedirReinicio(MotivoDoReinicio motivo) { pedirReinicioComLog(motivo, 0, 0); }

void pedirReinicioComLog(MotivoDoReinicio motivo, uint16_t codigo, int32_t valor) {
  if (codigo != 0) registarLog(LOG_NOTA, codigo, valor);
  if (sistemaFila == nullptr) return;
  PedidoDeReinicio pedido;
  pedido.motivo      = motivo;
  pedido.codigoDoLog = codigo;
  pedido.valorDoLog  = valor;
  xQueueSend(sistemaFila, &pedido, 0);   // entrega e continua
}

bool vaiReiniciar() { return sistemaReinicioAnunciado; }

// ---------------------------------------------------------------------------
//  O arranque anterior
// ---------------------------------------------------------------------------

//  Lê o que sobreviveu, conta mais um arranque e deixa o bloco limpo para
//  este. Corre no sistemaIniciar(), antes de a tarefa nascer.
//
//  ASSINATURA QUE NÃO BATE = a energia faltou. Não é avaria: é o caso normal
//  depois de um corte de luz e no primeiro arranque com este bloco. A contagem
//  recomeça em 1, e o arranque anterior fica sem valor.
static void sistemaColherAMarcaDoReinicio(EstadoSistema& d) {
  d.razaoDoReset.definir((RazaoDoReset)esp_reset_reason());

  uint32_t arranques = 1;
  sistemaVidasAnterioresMs        = 0;
  sistemaConheceOArranqueAnterior = (sistemaAssinaturaEmRtc == SISTEMA_ASSINATURA_DA_MARCA);
  if (sistemaConheceOArranqueAnterior) {
    arranques                = sistemaArranquesEmRtc + 1;
    sistemaVidasAnterioresMs = sistemaVidasAnterioresEmRtc + sistemaVidaEmRtc;
    const bool pedido = (sistemaReinicioPedidoEmRtc != 0);
    d.reinicioAnteriorPedido.definir(pedido);
    d.vidaDoArranqueAnteriorMs.definir(sistemaVidaEmRtc);
    if (pedido) {
      d.motivoDoReinicioAnterior.definir((MotivoDoReinicio)sistemaMotivoDoReinicioEmRtc);
      sistemaCodigoDoLogAnterior = (uint16_t)sistemaCodigoDoLogEmRtc;
      sistemaValorDoLogAnterior  = sistemaValorDoLogEmRtc;
      sistemaLogsSalvosAnterior  = (sistemaLogsSalvosEmRtc != 0);
    }
  }
  d.arranquesSemFaltarEnergia.definir(arranques);

  sistemaArranquesEmRtc        = arranques;
  sistemaVidasAnterioresEmRtc  = sistemaVidasAnterioresMs;
  sistemaReinicioPedidoEmRtc   = 0;
  sistemaMotivoDoReinicioEmRtc = 0;
  sistemaCodigoDoLogEmRtc      = 0;
  sistemaValorDoLogEmRtc       = 0;
  sistemaLogsSalvosEmRtc       = 0;
  sistemaVidaEmRtc             = 0;
  sistemaAssinaturaEmRtc       = SISTEMA_ASSINATURA_DA_MARCA;   // por último
}

//  Põe no log o que se soube do arranque anterior. A linha que quem pediu o
//  reinício deixou na RTC é uma reserva: só se repete se não chegou ao
//  ficheiro dos logs.
//
//  Um reinício NÃO ANUNCIADO com a marca viva é o caso que interessa: o
//  aparelho tinha corrente e reiniciou sem ninguém pedir. Sem marca não se
//  regista nada aqui: faltou a energia, e o "Arranque" do mostrador.ino já o
//  diz pela razão do reset.
static void sistemaRegistarOReinicioAnterior(const EstadoSistema& d) {
  if (!sistemaConheceOArranqueAnterior) return;

  if (!d.reinicioAnteriorPedido.valor) {
    registarLog(LOG_AVISO, LOG_REINICIO_NAO_ANUNCIADO, (int32_t)d.razaoDoReset.valor);
  } else {
    registarLog(LOG_NOTA, LOG_REINICIO_ANTERIOR_PEDIDO, (int32_t)d.motivoDoReinicioAnterior.valor);
    if (sistemaCodigoDoLogAnterior != 0 && !sistemaLogsSalvosAnterior) {
      registarLog(LOG_NOTA, sistemaCodigoDoLogAnterior, sistemaValorDoLogAnterior);
    }
  }

  //  O valor de um log é int32_t: em segundos, cabe até 68 anos.
  registarLog(LOG_NOTA, LOG_VIDA_DO_ARRANQUE_ANTERIOR,
              (int32_t)(d.vidaDoArranqueAnteriorMs.valor / 1000LL));
}

// ---------------------------------------------------------------------------
//  A memória
// ---------------------------------------------------------------------------

//  A mínima vista só mexe quando a amostra desce abaixo do que lá está.
static void sistemaAmostrarMinima(Dado<uint32_t, false>& minima, Dado<int64_t, false>& em,
                                  uint32_t livre, int64_t agora) {
  if (minima.valorJaExisteFuncao() && livre >= minima.valor) return;
  minima.definir(livre);
  em.definir(agora);
}

//  Uma parte do total, em décimas de percentagem: 1000 é tudo. Sem total não
//  há percentagem.
static void sistemaDefinirPercentagem(Dado<uint16_t, false>& percentagem, uint32_t parte,
                                      const Dado<uint32_t, false>& total) {
  if (!total.valorJaExisteFuncao() || total.valor == 0) {
    percentagem.semValor();
    return;
  }
  percentagem.definir((uint16_t)(((uint64_t)parte * 1000ULL + total.valor / 2) / total.valor));
}

static void sistemaAmostrarMemoria(EstadoSistema& d, int64_t agora) {
  const uint32_t interna = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
  const uint32_t livre   = (uint32_t)heap_caps_get_free_size(interna);
  const uint32_t minima  = (uint32_t)heap_caps_get_minimum_free_size(interna);
  d.ramInternaLivre.definir(livre);
  d.ramInternaMaiorBloco.definir((uint32_t)heap_caps_get_largest_free_block(interna));
  d.ramInternaMinimaExata.definir(minima);

  //  A mínima exata não diz quando: o log diz, com a amostra de cada segundo. É
  //  EVENTO, para se gravar logo. O limiar passa a metade a cada aviso, e por
  //  isso são poucos, e mostram até onde desceu.
  static uint32_t limiar = SISTEMA_LIMIAR_DA_RAM_INTERNA;
  if (minima < limiar) {
    registarLog(LOG_EVENTO, LOG_RAM_INTERNA_EM_BAIXO, (int32_t)minima);
    limiar = minima / 2;
  }

  sistemaDefinirPercentagem(d.ramInternaLivrePercentagem, livre, d.ramInternaTotal);
  sistemaDefinirPercentagem(d.ramInternaMinimaPercentagem, minima, d.ramInternaTotal);
  sistemaAmostrarMinima(d.ramInternaMinimaVista, d.ramInternaMinimaVistaEmMs, livre, agora);

  if (!sistemaTemPsram) return;
  const uint32_t psram       = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  const uint32_t psramMinima = (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM);
  d.psramLivre.definir(psram);
  d.psramMaiorBloco.definir((uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
  d.psramMinimaExata.definir(psramMinima);
  sistemaDefinirPercentagem(d.psramLivrePercentagem, psram, d.psramTotal);
  sistemaDefinirPercentagem(d.psramMinimaPercentagem, psramMinima, d.psramTotal);
  sistemaAmostrarMinima(d.psramMinimaVista, d.psramMinimaVistaEmMs, psram, agora);
}

//  O sensor dá graus em vírgula flutuante, e NAN quando não responde; guarda-se
//  em décimas, como todos os valores escalados.
static void sistemaAmostrarTemperatura(EstadoSistema& d) {
  const float graus = temperatureRead();
  if (isnan(graus)) d.temperaturaDoChip.semValor();
  else              d.temperaturaDoChip.definir((int16_t)lroundf(graus * 10.0f));
}

// ---------------------------------------------------------------------------
//  O reinício
// ---------------------------------------------------------------------------

//  Falso enquanto houver quem ainda não tenha acabado de salvar.
//
//  QUEM TEM ALGO A SALVAR ENTRA AQUI, com a sua xxxJaSalvou(): a
//  agregacao_eletrica, com o minuto e os 5 min a meio, o ambiente, com o
//  quarto de hora a meio, o armazenamento, com a
//  fila de gravação, os logs, com o anel, e a ota, que com a imagem por
//  confirmar decide se a confirma antes do reinício.
//  Quem não tem nada pendente diz que sim: dizer que não fazia todos os
//  reinícios esperarem até à máxima e saírem com um aviso de "reinício
//  forçado" — e um aviso que aparece sempre deixa de se ler.
//  A agregacao_eletrica e o ambiente entregam ao armazenamento o que vai a
//  meio: vêm antes dele, para a fila não parecer vazia antes de a entrega lá
//  chegar.
static bool sistemaReinicioTodosJaSalvaram() {
  return agregacaoEletricaJaSalvou() && ambienteJaSalvou() && armazenamentoJaSalvou() && logsJaSalvou() &&
         otaJaSalvou();
}

//  O anúncio, e a marca na RTC LOGO AQUI, e não à beira do esp_restart():
//  durante a espera um watchdog pode entrar primeiro, e o arranque seguinte
//  fica a saber que o reinício tinha sido pedido — que é verdade — em vez de
//  acusar um reinício sujo que não houve. A linha de quem pediu vai antes da
//  marca: é a marca que a faz valer.
static void sistemaAnunciarReinicio(EstadoSistema& d, const PedidoDeReinicio& pedido) {
  registarLog(LOG_NOTA, LOG_REINICIO_PEDIDO, (int32_t)pedido.motivo);

  const int64_t agora = agoraEmMs();
  d.reinicioAnunciadoEmMs.definir(agora);
  d.motivoDoReinicioAnunciado.definir(pedido.motivo);
  d.reinicioNaoAntesDeEmMs.definir(agora + d.esperaMinimaDoReinicioMs.valor);
  d.reinicioNoMaximoEmMs.definir(agora + d.esperaMaximaDoReinicioMs.valor);

  sistemaCodigoDoLogEmRtc      = (uint32_t)pedido.codigoDoLog;
  sistemaValorDoLogEmRtc       = pedido.valorDoLog;
  sistemaMotivoDoReinicioEmRtc = (uint32_t)pedido.motivo;
  sistemaReinicioPedidoEmRtc   = 1;

  sistemaReinicioAnunciado = true;
}

static void sistemaReiniciarAgora() {
  sistemaVidaEmRtc       = agoraEmMs();
  sistemaLogsSalvosEmRtc = logsJaSalvou() ? 1 : 0;
  Serial.flush();   // a última coisa antes de cortar
  esp_restart();
}

//  Sai por um de dois motivos, e a ordem dos testes é a que garante que
//  nenhum atropela o outro: passou a MÁXIMA, e vai-se, tenham salvo ou não;
//  passou a MÍNIMA e todos já salvaram. Antes da mínima não se sai.
static void sistemaReiniciarSePuder(const EstadoSistema& d) {
  const int64_t agora = agoraEmMs();
  if (agora >= d.reinicioNoMaximoEmMs.valor) {
    //  Só é forçado se se saiu pela máxima com alguém ainda por salvar.
    if (!sistemaReinicioTodosJaSalvaram()) {
      registarLog(LOG_AVISO, LOG_REINICIO_FORCADO, (int32_t)d.motivoDoReinicioAnunciado.valor);
    }
    sistemaReiniciarAgora();
  }
  if (agora >= d.reinicioNaoAntesDeEmMs.valor && sistemaReinicioTodosJaSalvaram()) {
    sistemaReiniciarAgora();
  }
}

// ---------------------------------------------------------------------------
//  Uma passagem
// ---------------------------------------------------------------------------
//  A vida vai para a RTC EM CADA PASSAGEM, e não só antes do esp_restart():
//  um pânico ou um watchdog deixavam lá um valor velho, e o pânico é
//  precisamente o caso em que se quer saber quanto tempo aguentou.

static void sistemaPassagem() {
  EstadoSistema& d    = sistemaTrabalho;
  const int64_t agora = agoraEmMs();

  sistemaVidaEmRtc = agora;

  d.tempoDesdeOArranqueMs.definir(agora);
  d.tempoDesdeAEnergiaMs.definir(sistemaVidasAnterioresMs + agora);
  sistemaAmostrarMemoria(d, agora);
  sistemaAmostrarTemperatura(d);

  d.pilhaMinimaLivre.definir(pilhaMinimaLivreDestaTarefa());
  d.pilhaTotal.definir(PILHA_DO_SISTEMA);
  d.cadenciaMs.definir(sistemaReinicioAnunciado ? SISTEMA_PASSO_DA_ESPERA_DO_REINICIO_MS
                                                : SISTEMA_CADENCIA_MS);
  d.estadoAtualizadoEmMs.definir(agora);

  estadoDaTarefa.publicar(d);
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void sistemaTarefa(void* /*parametro*/) {
  for (;;) {
    if (!sistemaReinicioAnunciado) {
      //  Sem pedido, acorda e amostra; com pedido, devolve no instante em que
      //  ele chega.
      PedidoDeReinicio pedido;
      if (xQueueReceive(sistemaFila, &pedido, pdMS_TO_TICKS(SISTEMA_CADENCIA_MS)) == pdTRUE) {
        sistemaAnunciarReinicio(sistemaTrabalho, pedido);
      }
    } else {
      vTaskDelay(pdMS_TO_TICKS(SISTEMA_PASSO_DA_ESPERA_DO_REINICIO_MS));
    }

    sistemaPassagem();

    if (sistemaReinicioAnunciado) sistemaReiniciarSePuder(sistemaTrabalho);
  }
}

// ---------------------------------------------------------------------------
//  A rota
// ---------------------------------------------------------------------------
//  /api/reiniciar?autorizado=1, por POST. Exige o autorizado=1 como a consola:
//  reiniciar um produto em serviço interrompe a recolha. O motivo sai da
//  origem, e não de um parâmetro: quem pede não o declara.
//  Sem controlo de acesso ainda (pendente, documentação geral, 65).
static const ArgumentoDaRota SISTEMA_ARGUMENTOS_DE_REINICIAR[] = {
    {"autorizado", "1", "obrigatório"}};

static void sistemaRotaReiniciar(const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  const char* autorizado = pedido.parametro("autorizado");
  if (autorizado == nullptr || strcmp(autorizado, "1") != 0) {
    resposta.erroDoArgumento("autorizado", autorizado, "1, obrigatório");
    return;
  }
  //  Responde-se PRIMEIRO; a espera mínima dá-lhe tempo de sair.
  EscritorJson json(resposta);
  json.abrirObjeto();
  json.texto("motivo", sistemaNomeDoMotivoDoReinicio(REINICIO_POR_ROTA));
  json.texto("nota", "a reiniciar");
  json.fecharObjeto();
  pedirReinicio(REINICIO_POR_ROTA);
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  São puros: só o valor e as listas em flash.

static void sistemaTraduzirMotivo(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s", sistemaNomeDoMotivoDoReinicio(valor));
}

//  A mesma forma do "Arranque" do mostrador.ino, que lê a mesma lista.
static void sistemaTraduzirRazao(int32_t valor, char* destino, size_t tamanho) {
  const Opcao* opcao = opcaoDoValor(&LISTA_DE_RazaoDoReset, valor);
  if (opcao != nullptr) snprintf(destino, tamanho, "%s (%ld)", opcao->rotulo, (long)valor);
  else                  snprintf(destino, tamanho, "razão desconhecida (%ld)", (long)valor);
}

static void sistemaTraduzirRamEmBaixo(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "mínima exata de %ld B", (long)valor);
}

static void sistemaTraduzirVida(int32_t valor, char* destino, size_t tamanho) {
  formatarDuracao((int64_t)valor * 1000LL, destino, tamanho);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

//  A memória do mbedTLS vai para a PSRAM.
static void* sistemaCallocDoTls(size_t numero, size_t tamanho) {
  void* p = heap_caps_calloc(numero, tamanho, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return (p != nullptr) ? p : heap_caps_calloc(numero, tamanho, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

static void sistemaFreeDoTls(void* p) { heap_caps_free(p); }

void sistemaIniciar() {
  //  Antes do Wi-Fi e de qualquer TLS: o que já estiver reservado liberta-se
  //  na mesma pelo heap_caps_free, de qualquer memória.
  mbedtls_platform_set_calloc_free(sistemaCallocDoTls, sistemaFreeDoTls);

  estadoDaTarefa.iniciar();
  REGISTO_DA_TAREFA.aplicarIniciais(&sistemaTrabalho);

  if (!registoRegistar(REGISTO_DA_TAREFA)) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_REGISTADA, (int32_t)BLOCO_DO_SISTEMA);
  }

  LOGS_REGISTAR_TRADUTOR(LOG_REINICIO_PEDIDO,           sistemaTraduzirMotivo);
  LOGS_REGISTAR_TRADUTOR(LOG_REINICIO_FORCADO,          sistemaTraduzirMotivo);
  LOGS_REGISTAR_TRADUTOR(LOG_REINICIO_NAO_ANUNCIADO,    sistemaTraduzirRazao);
  LOGS_REGISTAR_TRADUTOR(LOG_VIDA_DO_ARRANQUE_ANTERIOR, sistemaTraduzirVida);
  LOGS_REGISTAR_TRADUTOR(LOG_REINICIO_ANTERIOR_PEDIDO,  sistemaTraduzirMotivo);
  LOGS_REGISTAR_TRADUTOR(LOG_RAM_INTERNA_EM_BAIXO,      sistemaTraduzirRamEmBaixo);

  rotasRegistar(ROTA_REINICIAR, METODO_DA_ROTA_POST, ORIGEM_LOCAL, false, sistemaRotaReiniciar,
                "reinicia o produto", SISTEMA_ARGUMENTOS_DE_REINICIAR);

  //  Antes de tudo o resto: o bloco RTC ainda tem o que sobreviveu, e a partir
  //  daqui passa a ser deste arranque.
  sistemaColherAMarcaDoReinicio(sistemaTrabalho);
  sistemaRegistarOReinicioAnterior(sistemaTrabalho);

  //  Os totais não mudam num arranque.
  sistemaTrabalho.ramInternaTotal.definir(
      (uint32_t)heap_caps_get_total_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  const uint32_t psramTotal = (uint32_t)heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
  sistemaTemPsram = (psramTotal > 0);
  if (sistemaTemPsram) sistemaTrabalho.psramTotal.definir(psramTotal);

  sistemaFila = xQueueCreate(SISTEMA_LUGARES_DA_FILA, sizeof(PedidoDeReinicio));

  if (xTaskCreatePinnedToCore(sistemaTarefa, "sistema", PILHA_DO_SISTEMA, nullptr,
                              PRIORIDADE_DO_SISTEMA, &sistemaHandle, NUCLEO_DO_SISTEMA) != pdPASS) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_CRIADA, (int32_t)BLOCO_DO_SISTEMA);
  }
}
