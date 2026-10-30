// ============================================================================
//  reiniciar.ino — Ciclo de vida do produto
//
//  PAPEL
//    Duas coisas, e são a mesma: o aparelho MORRER BEM e o aparelho SABER COMO
//    MORREU DA ÚLTIMA VEZ.
//
//    Recebe pedidos de reinício de quem os quiser fazer, e LIBERTA QUEM PEDIU
//    DE IMEDIATO. Entrega assíncrona sem retorno: não há resultado para ir
//    colher, porque depois do reinício não há quem colha.
//
//    NÃO SABE QUEM PEDE. Quem pede e porquê está no tipos.h, junto do enum dos
//    motivos e dos nomes deles: um motivo novo não mexe neste ficheiro.
//
//    Quem pede pode deixar uma linha de log para depois do reinício, e esta
//    tarefa guarda-a na memória RTC e regista-a no arranque seguinte, sem saber
//    o que ela quer dizer. Vem do tempo em que os logs viviam só em RAM; fica
//    até a gravação deles nos ficheiros ter corrido em bancada.
//
//    Anuncia que vai reiniciar; quem tem algo a perder trata de o salvar — o
//    armazenamento esvazia a fila de gravação, a logs grava o que o anel ainda
//    não passou aos ficheiros. Quem tem algo a salvar diz que já salvou por
//    uma função xxxJaSalvou(), e é a reiniciarTodosJaSalvaram() que lhes
//    pergunta.
//
//    NÃO ORDENA: anuncia e conta até um prazo curto. Passado esse prazo
//    reinicia de qualquer maneira, para não ficar refém de uma tarefa presa.
//
//  PORQUE É QUE A SAÚDE VIVE AQUI, E NÃO NUMA TAREFA PRÓPRIA
//    Porque esta é a única tarefa que sabe distinguir uma MORTE ANUNCIADA de
//    uma MORTE SUJA. Quando é ela a ordenar o reinício, deixa marca na memória
//    RTC dizendo que foi ela e porquê. Se no arranque seguinte a marca não lá
//    estiver mas a assinatura tiver sobrevivido, então o aparelho reiniciou com
//    corrente na tomada e sem ninguém ter pedido — watchdog, pânico, ou um
//    esp_restart() disparado de fora daqui.
//
//    Nenhuma outra tarefa consegue dar essa resposta, e é essa a pergunta a que
//    o estado desta tarefa responde: houve reinícios esta noite?
//
//    Ganha-se ainda um ciclo útil onde antes havia uma tarefa parada à espera
//    de uma fila que quase nunca recebe nada. É esse ciclo que amostra a RAM.
//
//  O QUE O esp_reset_reason() JÁ DÁ, E O QUE ELE NÃO DÁ
//    Dá quase tudo: POWERON (corte de luz ou botão), SW (esp_restart), PANIC,
//    TASK_WDT, INT_WDT, BROWNOUT. O mostrador.ino já o regista no arranque.
//    Não dá três coisas, e são essas que a memória RTC guarda:
//      - QUANTOS arranques houve, e não só como foi o último;
//      - QUANTO TEMPO viveu o arranque anterior — cinco minutos ou seis horas
//        é a diferença entre uma avaria de arranque e uma degradação lenta;
//      - QUEM pediu, porque um esp_restart() da biblioteca da OTA e um nosso
//        aparecem os dois como SW.
//
//  ESCREVE   estado_reiniciar, a saúde do produto, que sai por cópia pela
//            reiniciarLer — a razão de não ser um Estado<T> está no tipos.h. O
//            anúncio é uma variável que as outras tarefas leem, como tudo o
//            resto: quem precisa de saber, lê.
//  MOSTRA    o tempo ligado, os arranques e a memória livre, também para a API
//
//  O TEMPO PARTILHADO PASSA POR UM SPINLOCK
//    O instante do anúncio e as marcas de água da memória são escritos aqui e
//    lidos noutras tarefas — o diagnóstico e o reiniciarLer correm na
//    tarefa de quem pergunta. São de 64 bits, e num núcleo de 32 a leitura são
//    duas instruções. Por isso passam pela reiniciarTrancaDoTempo, nos dois
//    lados, e só para copiar. A regra está junto do agoraEmMs(), no tipos.h.
//
//  NOME
//    Continua a chamar-se reiniciar depois de ganhar a saúde, e é deliberado.
//    Um segundo nome para a mesma tarefa duplicava o prefixo que é o único
//    isolamento entre ficheiros — os .ino são uma só unidade de compilação —,
//    e o preço pagava-se em cada ficheiro aberto daqui em diante. A etiqueta
//    que o utilizador vê é a da tabela de diagnóstico e pode dizer outra coisa.
//
//  PENDÊNCIA
//    A espera máxima está por fixar. A mínima são cinco segundos e tem razão de
//    ser (ver a constante); a máxima é só um teto de segurança.
// ============================================================================

#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <esp_system.h>

#include "tipos.h"

static TaskHandle_t reiniciarHandle = nullptr;

static const uint8_t REINICIAR_ENTRADAS_DA_FILA = 4;

//  DUAS ESPERAS, E CADA UMA RESPONDE A UMA COISA DIFERENTE.
//
//  A MÍNIMA cumpre-se SEMPRE, mesmo que já toda a gente tenha salvo. É a que dá
//  sentido ao anúncio: cada tarefa lê o vaiReiniciar() na cadência dela, e se o
//  corte vier antes de ela acordar o anúncio nunca existiu para ela. Cinco
//  segundos cobrem com folga a cadência mais lenta que este produto tem hoje, e
//  são também o tempo em que quem escreveu o comando na consola lê a resposta
//  antes de a porta cair.
//
//  A MÁXIMA é o contrário: passado esse tempo reinicia-se de qualquer maneira.
//  Esta tarefa NÃO FICA REFÉM de quem não responde, aconteça o que acontecer.
//
//  Entre as duas é que o reiniciarTodosJaSalvaram() decide. Antes da mínima nem
//  sequer é consultado; depois da máxima já não interessa o que diga.
//
//  A máxima tem de ser maior do que a mínima. Se algum dia não for, o ciclo sai
//  pela máxima e o comportamento continua são — mas o anúncio deixa de ter
//  tempo, que é o que a mínima existe para garantir.
static const int64_t REINICIAR_ESPERA_MINIMA_EM_MS = 5000;
static const int64_t REINICIAR_ESPERA_MAXIMA_EM_MS = 15000;   // >>> POR FIXAR <<<

//  O passo do ciclo das esperas: de quanto em quanto tempo se volta a ver se
//  já se pode sair.
static const int64_t REINICIAR_PASSO_DA_ESPERA_MS = 50;

//  Cadência da amostra da memória. Um segundo é o mesmo compasso que a logs já
//  usa quando a fila esvazia, e o custo é uma leitura de contadores que o
//  gestor de heap mantém sempre — não percorre nada.
//
//  Não atrasa um pedido de reinício: o xQueueReceive devolve no instante em que
//  chega mensagem, e este valor é só o tempo máximo que se dorme sem nenhuma.
static const int64_t REINICIAR_CADENCIA_DA_AMOSTRA_MS = 1000;

// ---------------------------------------------------------------------------
//  Privado
// ---------------------------------------------------------------------------

static QueueHandle_t reiniciarFila = nullptr;

//  O spinlock do tempo partilhado. Cobre o anúncio — a bandeira e o instante,
//  sempre juntos — e as quatro marcas de água. Dentro dele só se copia: nem
//  logs, nem série, nem chamadas a outras tarefas.
static portMUX_TYPE reiniciarTrancaDoTempo = portMUX_INITIALIZER_UNLOCKED;

//  A bandeira lê-se também sozinha, sem tranca, pelo vaiReiniciar(): um bool
//  lê-se numa instrução, e quem só quer saber se vai reiniciar não precisa do
//  instante. Quem precisa dos dois juntos — o diagnóstico — lê-os sob a tranca.
static volatile bool reiniciarAnunciado   = false;
static int64_t       reiniciarAnunciadoEm = 0;   // agoraEmMs() do anúncio

// ---------------------------------------------------------------------------
//  A memória RTC
// ---------------------------------------------------------------------------
//  É SRAM alimentada pelo domínio RTC, não é flash: escrever custa um store,
//  não há ciclos de escrita a esgotar e não há latência nenhuma. Sobrevive a
//  reinício por software, a watchdog, a pânico e ao deep sleep; PERDE-SE quando
//  falta a energia, e é essa perda que se aproveita como informação.
//
//  RTC_NOINIT vem com lixo ao ligar à corrente — daí a assinatura, exatamente
//  como a marca de reposição da configuracao já faz.
//
//  A ASSINATURA ESCREVE-SE SEMPRE POR ÚLTIMO, para que o bloco nunca fique
//  marcado como válido antes de os campos lá estarem.
//
//  Estes campos são escritos só por esta tarefa e lidos só no arranque
//  seguinte, antes de haver outras tarefas: não precisam de tranca nenhuma.
//
//  A ASSINATURA MUDA SEMPRE QUE O BLOCO MUDA DE FORMA. Um firmware novo com
//  campos a mais põe-nos noutros endereços, e a assinatura velha a bater
//  faria ler os campos novos fora do sítio. Com a assinatura nova, o primeiro
//  arranque depois de gravar conta como se a energia tivesse faltado — que é o
//  lado seguro.

static const uint32_t REINICIAR_ASSINATURA_DA_SAUDE = 0x53415532UL;   // "SAU2"

static RTC_NOINIT_ATTR uint32_t reiniciarAssinaturaEmRtc;
static RTC_NOINIT_ATTR uint32_t reiniciarArranquesEmRtc;
static RTC_NOINIT_ATTR uint32_t reiniciarMortePedidaEmRtc;    // 0 ou 1
static RTC_NOINIT_ATTR uint32_t reiniciarMotivoDaMorteEmRtc;
static RTC_NOINIT_ATTR int64_t  reiniciarVidaEmRtc;           // ms deste arranque

//  A linha de log que quem pediu deixou para depois do reinício. Código zero é
//  nenhuma. Só vale com a morte pedida.
static RTC_NOINIT_ATTR uint32_t reiniciarCodigoDoLogEmRtc;
static RTC_NOINIT_ATTR int32_t  reiniciarValorDoLogEmRtc;

// ---------------------------------------------------------------------------
//  A saúde, em RAM
// ---------------------------------------------------------------------------
//  O que se leu da RTC no arranque, mais o que se vai amostrando. Escrito só
//  pela tarefa; lido por cópia através do reiniciarLer. Ver no tipos.h a
//  razão de isto não ser um Estado<T>.
//
//  Os campos do arranque anterior escrevem-se uma vez, no reiniciarCriar(),
//  antes de existir quem os leia: não precisam de tranca. As marcas de água
//  mudam com a tarefa a correr, e passam pela reiniciarTrancaDoTempo.

static uint32_t reiniciarArranques                 = 0;
static uint8_t  reiniciarRazaoDoReset              = 0;
static bool     reiniciarMortePedida               = false;
static uint8_t  reiniciarMotivoDaMorte             = 0;
static int64_t  reiniciarVidaDoArranqueAnteriorMs  = 0;
static bool     reiniciarHouveArranqueAnterior     = false;
static uint16_t reiniciarCodigoDoLogAnterior       = 0;
static int32_t  reiniciarValorDoLogAnterior        = 0;

static bool           reiniciarTemPsram   = false;
static MarcaDeMemoria reiniciarHeapMinimo  = {0, 0, 0};
static MarcaDeMemoria reiniciarHeapMaximo  = {0, 0, 0};
static MarcaDeMemoria reiniciarPsramMinimo = {0, 0, 0};
static MarcaDeMemoria reiniciarPsramMaximo = {0, 0, 0};

// ---------------------------------------------------------------------------
//  Contrato assíncrono — entrega sem retorno
// ---------------------------------------------------------------------------

//  Duas portas e não um argumento por omissão: o IDE copia os argumentos por
//  omissão para os protótipos que gera, e a definição repetida não compila.
//  Quem não tem linha a deixar continua a chamar a primeira, como sempre.

void pedirReinicio(MotivoDoReinicio motivo) { pedirReinicioComLog(motivo, 0, 0); }

//  Com uma linha de log para o arranque seguinte. Código zero é nenhuma.
void pedirReinicioComLog(MotivoDoReinicio motivo, uint16_t codigoDoLog,
                         int32_t valorDoLog) {
  if (reiniciarFila == nullptr) return;
  PedidoDeReinicio pedido;
  pedido.motivo      = motivo;
  pedido.codigoDoLog = codigoDoLog;
  pedido.valorDoLog  = valorDoLog;
  xQueueSend(reiniciarFila, &pedido, 0);   // entrega e continua
}

// O anúncio. Quem tem algo a perder lê isto na sua cadência e salva.
bool vaiReiniciar() { return reiniciarAnunciado; }

// ---------------------------------------------------------------------------
//  Leitura da saúde
// ---------------------------------------------------------------------------
//  Cópia e larga, como todos os leitores deste produto. O tempo ligado calcula-
//  -se no momento da leitura e não se guarda: guardado, envelhecia.
//
//  Corre na tarefa de quem pergunta. As marcas copiam-se sob a tranca; as
//  leituras do heap ficam fora dela, porque são chamadas ao sistema e dentro
//  de um spinlock só se copia.

void reiniciarLer(EstadoReiniciar& destino) {
  destino.tempoLigadoEmMs = agoraEmMs();

  destino.arranques                  = reiniciarArranques;
  destino.razaoDoReset               = reiniciarRazaoDoReset;
  destino.mortePedida                = reiniciarMortePedida;
  destino.motivoDaMorte              = reiniciarMotivoDaMorte;
  destino.vidaDoArranqueAnteriorEmMs = reiniciarVidaDoArranqueAnteriorMs;
  destino.houveArranqueAnterior      = reiniciarHouveArranqueAnterior;

  destino.heapLivre           = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  destino.heapMinimoDoSistema = (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  destino.heapMaiorBloco      = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);

  destino.temPsram = reiniciarTemPsram;
  if (reiniciarTemPsram) {
    destino.psramLivre           = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    destino.psramMinimoDoSistema = (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM);
    destino.psramMaiorBloco      = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
  } else {
    destino.psramLivre           = 0;
    destino.psramMinimoDoSistema = 0;
    destino.psramMaiorBloco      = 0;
  }

  portENTER_CRITICAL(&reiniciarTrancaDoTempo);
  destino.heapMinimo  = reiniciarHeapMinimo;
  destino.heapMaximo  = reiniciarHeapMaximo;
  destino.psramMinimo = reiniciarPsramMinimo;
  destino.psramMaximo = reiniciarPsramMaximo;
  portEXIT_CRITICAL(&reiniciarTrancaDoTempo);
}

// ---------------------------------------------------------------------------
//  Nomes
// ---------------------------------------------------------------------------
//  Vivem aqui e não no rotas.ino porque o significado é desta tarefa. Quem
//  mostra pede o nome e não sabe o que o número quer dizer.
//
//  Sem acentos: isto sai pela porta série.

const char* reiniciarNomeDaRazaoDoReset(uint8_t razao) {
  switch ((esp_reset_reason_t)razao) {
    case ESP_RST_POWERON:  return "energia (corte ou botao)";
    case ESP_RST_EXT:      return "reset externo";
    case ESP_RST_SW:       return "software";
    case ESP_RST_PANIC:    return "panico";
    case ESP_RST_INT_WDT:  return "watchdog de interrupcao";
    case ESP_RST_TASK_WDT: return "watchdog de tarefa";
    case ESP_RST_WDT:      return "watchdog";
    case ESP_RST_DEEPSLEEP:return "deep sleep";
    case ESP_RST_BROWNOUT: return "tensao em baixo";
    case ESP_RST_SDIO:     return "sdio";
    //  O reset pela USB-Serial-JTAG: é o que aparece ao gravar firmware, e por
    //  isso esse arranque sai como não anunciado — a marca RTC sobrevive.
    case ESP_RST_USB:      return "usb (gravacao de firmware)";
    case ESP_RST_UNKNOWN:  return "desconhecida";
    default:               return "desconhecida";
  }
}

//  Os nomes dos motivos vivem no tipos.h, ao lado do enum: esta tarefa não sabe
//  quem lhe pede reinícios.
const char* reiniciarNomeDoMotivo(uint8_t motivo) {
  if (motivo < NUMERO_DE_MOTIVOS_DE_REINICIO) return NOMES_DOS_MOTIVOS_DE_REINICIO[motivo];
  return "?";
}

// ---------------------------------------------------------------------------
//  Funções internas
// ---------------------------------------------------------------------------

//  Lê o que sobreviveu, conta mais um arranque e deixa o bloco limpo para esta
//  vida. Corre no reiniciarCriar(), antes de a tarefa nascer e antes de alguém
//  poder mexer aqui.
//
//  ASSINATURA QUE NÃO BATE = a energia faltou. Não é avaria: é o caso normal
//  depois de um corte de luz e na primeira vez que este código corre. Nesse
//  caso a contagem recomeça em 1 e não há vida anterior conhecida.
static void reiniciarColherAMarcaDaSaude() {
  reiniciarRazaoDoReset = (uint8_t)esp_reset_reason();

  if (reiniciarAssinaturaEmRtc == REINICIAR_ASSINATURA_DA_SAUDE) {
    reiniciarArranques                = reiniciarArranquesEmRtc + 1;
    reiniciarMortePedida              = (reiniciarMortePedidaEmRtc != 0);
    reiniciarMotivoDaMorte            = (uint8_t)reiniciarMotivoDaMorteEmRtc;
    reiniciarVidaDoArranqueAnteriorMs = reiniciarVidaEmRtc;
    reiniciarHouveArranqueAnterior    = true;

    //  A linha só vale com a morte pedida: é escrita junto da marca.
    if (reiniciarMortePedida) {
      reiniciarCodigoDoLogAnterior = (uint16_t)reiniciarCodigoDoLogEmRtc;
      reiniciarValorDoLogAnterior  = reiniciarValorDoLogEmRtc;
    }
  } else {
    reiniciarArranques                = 1;
    reiniciarMortePedida              = false;
    reiniciarMotivoDaMorte            = 0;
    reiniciarVidaDoArranqueAnteriorMs = 0;
    reiniciarHouveArranqueAnterior    = false;
  }

  reiniciarArranquesEmRtc     = reiniciarArranques;
  reiniciarMortePedidaEmRtc   = 0;
  reiniciarMotivoDaMorteEmRtc = 0;
  reiniciarCodigoDoLogEmRtc   = 0;
  reiniciarValorDoLogEmRtc    = 0;
  reiniciarVidaEmRtc          = 0;
  reiniciarAssinaturaEmRtc    = REINICIAR_ASSINATURA_DA_SAUDE;   // por último
}

//  Põe no registo o que se soube do arranque anterior. Corre depois de colher a
//  marca, e a logs já existe: é a primeira da tabela de criação.
//
//  Um reinício não anunciado COM a marca viva é o caso que interessa contar: o
//  aparelho tinha corrente e reiniciou sem ninguém pedir. Sem marca não se
//  regista nada aqui — foi falta de energia, e o LOG_ARRANQUE do mostrador.ino
//  já o diz pela razão do reset.
//
//  Um reinício pedido diz-se também, com o motivo, porque o "reinicio pedido"
//  do arranque anterior perdeu-se com o anel. Logo a seguir vai a linha que
//  quem pediu deixou, se deixou — com o código dele, que o tradutor dele lê.
static void reiniciarRegistarOArranqueAnterior() {
  if (!reiniciarHouveArranqueAnterior) return;

  if (!reiniciarMortePedida) {
    registarLog(LOG_AVISO, LOG_REINICIO_NAO_ANUNCIADO,
                (int32_t)reiniciarRazaoDoReset);
  } else {
    registarLog(LOG_NOTA, LOG_REINICIO_ANTERIOR_PEDIDO,
                (int32_t)reiniciarMotivoDaMorte);
    if (reiniciarCodigoDoLogAnterior != 0) {
      registarLog(LOG_NOTA, reiniciarCodigoDoLogAnterior, reiniciarValorDoLogAnterior);
    }
  }

  //  O valor de um log é int32_t: converte-se aqui. Em segundos, cabe até 68
  //  anos de vida anterior.
  registarLog(LOG_NOTA, LOG_VIDA_DO_ARRANQUE_ANTERIOR,
              (int32_t)(reiniciarVidaDoArranqueAnteriorMs / 1000LL));
}

//  Uma amostra de uma marca de água. Só mexe quando o número passa o que lá
//  está, e carimba com a hora do momento — que fica a zero para sempre se ainda
//  não havia relógio, pela mesma regra dos logs: não se volta atrás a carimbar
//  o que já lá está.
//
//  Ler a marca para decidir não precisa de tranca: só esta tarefa a escreve.
//  O UTC calcula-se FORA da tranca, porque o logsUtcDoEvento lê um estado; lá
//  dentro só se copia a marca nova inteira.
static void reiniciarAmostrarMarca(MarcaDeMemoria& marca, uint32_t bytes,
                                   bool eMinimo, int64_t agora) {
  const bool primeira = (marca.emMs == 0);
  const bool passou   = eMinimo ? (bytes < marca.bytes) : (bytes > marca.bytes);
  if (!primeira && !passou) return;

  MarcaDeMemoria nova;
  nova.bytes = bytes;
  nova.emMs  = agora;
  nova.emUtc = logsUtcDoEvento(agora);

  portENTER_CRITICAL(&reiniciarTrancaDoTempo);
  marca = nova;
  portEXIT_CRITICAL(&reiniciarTrancaDoTempo);
}

//  Corre a cada REINICIAR_CADENCIA_DA_AMOSTRA_MS.
//
//  A vida vai para a RTC AQUI, e não só antes do esp_restart(). Escrita só na
//  altura de morrer, um pânico ou um watchdog deixavam lá um valor velho — e o
//  pânico é precisamente o caso em que se quer saber quanto tempo aguentou.
//  Assim a vida anterior fica certa a menos de um segundo, aconteça o que
//  acontecer.
static void reiniciarAmostrar() {
  const int64_t agora = agoraEmMs();

  reiniciarVidaEmRtc = agora;

  const uint32_t heap =
      (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  reiniciarAmostrarMarca(reiniciarHeapMinimo, heap, true,  agora);
  reiniciarAmostrarMarca(reiniciarHeapMaximo, heap, false, agora);

  if (reiniciarTemPsram) {
    const uint32_t psram = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    reiniciarAmostrarMarca(reiniciarPsramMinimo, psram, true,  agora);
    reiniciarAmostrarMarca(reiniciarPsramMaximo, psram, false, agora);
  }
}

//  Falso enquanto houver quem ainda não tenha acabado de salvar.
//
//  QUEM TEM ALGO A SALVAR ENTRA AQUI, com a sua função xxxJaSalvou(). Hoje são
//  dois:
//    armazenamento  já salvou quando a fila de gravação está vazia e não há
//                   registo a meio de ser escrito — cada registo escrito já
//                   foi fechado;
//    logs           já salvou quando a fila dela está vazia e o anel está todo
//                   nos ficheiros. Grava logo que lê o anúncio, e sem flash diz
//                   que sim.
//
//  Quem não tem nada pendente diz que sim: dizer que não fazia todos os
//  reinícios esperarem até à espera máxima e saírem com um AVISO de "reinicio
//  forcado" — um aviso a dizer que se atropelou alguém. Um aviso que aparece
//  sempre deixa de se ler.
//
//  Isto NÃO encurta o reinício abaixo da espera mínima: essa cumpre-se de
//  qualquer maneira, e é ela que garante que o anúncio chega a toda a gente.
static bool reiniciarTodosJaSalvaram() {
  return armazenamentoJaSalvou() && logsJaSalvou();
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void reiniciarTarefa(void* /*parametro*/) {
  for (;;) {
    PedidoDeReinicio pedido;

    //  Dorme na fila com prazo. Sem mensagem, acorda e amostra; com mensagem,
    //  devolve no instante em que ela chega — a cadência não atrasa ninguém.
    if (xQueueReceive(reiniciarFila, &pedido,
                      pdMS_TO_TICKS(REINICIAR_CADENCIA_DA_AMOSTRA_MS)) != pdTRUE) {
      reiniciarAmostrar();
      continue;
    }

    registarLog(LOG_NOTA, LOG_REINICIO_PEDIDO, (int32_t)pedido.motivo);

    //  O instante e a bandeira mudam JUNTOS, dentro da tranca: o diagnóstico
    //  nunca apanha o anúncio verdadeiro com o instante ainda a zero.
    const int64_t anunciadoEm = agoraEmMs();
    portENTER_CRITICAL(&reiniciarTrancaDoTempo);
    reiniciarAnunciadoEm = anunciadoEm;
    reiniciarAnunciado   = true;
    portEXIT_CRITICAL(&reiniciarTrancaDoTempo);

    //  A marca fica logo, e não à beira do esp_restart(): entre este ponto e o
    //  reinício há uma espera inteira em que um watchdog pode entrar primeiro.
    //  Se entrar, o arranque seguinte fica a saber que a morte tinha sido
    //  pedida — que é verdade — em vez de acusar um reinício sujo que não houve.
    //
    //  A linha de log de quem pediu vai antes da marca: a marca é o que a faz
    //  valer, e um bloco nunca fica marcado antes de os campos lá estarem.
    reiniciarCodigoDoLogEmRtc   = (uint32_t)pedido.codigoDoLog;
    reiniciarValorDoLogEmRtc    = pedido.valorDoLog;
    reiniciarMotivoDaMorteEmRtc = (uint32_t)pedido.motivo;
    reiniciarMortePedidaEmRtc   = 1;

    //  O ciclo das duas esperas. Sai por um de dois motivos, e a ordem dos
    //  testes é a que garante que nenhum deles atropela o outro:
    //    1. passou a espera MÁXIMA — vai-se, tenham salvo ou não;
    //    2. passou a MÍNIMA e já toda a gente salvou.
    //  Antes da mínima não se sai por motivo nenhum.
    //
    //  Conta pelo MESMO instante que o diagnóstico usa — a cópia local é o
    //  valor que acabou de ser publicado —, para que o que ele mostra e o que
    //  aqui acontece nunca sejam duas contas diferentes.
    for (;;) {
      const int64_t agora     = agoraEmMs();
      const int64_t decorrido = agora - anunciadoEm;

      reiniciarVidaEmRtc = agora;   // a vida continua a contar até ao fim

      if (decorrido >= REINICIAR_ESPERA_MAXIMA_EM_MS) break;
      if (decorrido >= REINICIAR_ESPERA_MINIMA_EM_MS &&
          reiniciarTodosJaSalvaram()) {
        break;
      }
      vTaskDelay(pdMS_TO_TICKS(REINICIAR_PASSO_DA_ESPERA_MS));
    }

    //  Só é FORÇADO se se saiu pela máxima com alguém ainda por salvar. Sair
    //  pela mínima com toda a gente pronta é o caso normal e não leva aviso.
    if (!reiniciarTodosJaSalvaram()) {
      registarLog(LOG_AVISO, LOG_REINICIO_FORCADO, (int32_t)pedido.motivo);
    }

    reiniciarVidaEmRtc = agoraEmMs();

    //  A última coisa antes de cortar. Esvazia o que ficou na FIFO da UART.
    Serial.flush();

    esp_restart();
  }
}

// ---------------------------------------------------------------------------
//  Mostrar — a saúde do produto, e o reinício em curso
// ---------------------------------------------------------------------------
//  Responde a uma pergunta concreta: deixei isto ligado a noite toda —
//  reiniciou? Para isso chegam o tempo ligado, os arranques e a memória. O
//  espaço em flash vê-se no comando ficheiros, e a pilha de cada tarefa no
//  estado de cada uma.
//
//  Quatro números vão também para a API, para se seguirem de fora: o tempo
//  ligado, os arranques e a memória livre, interna e PSRAM.

static constexpr DescritorDeCampo REINICIAR_CAMPOS[] = {
    {"tempo ligado",          "Tempo ligado",                              MOSTRAR_NA_API, FORMA_NUMERO, 0, "s"},
    {"arranques",             "Arranques desde a última falta de energia", MOSTRAR_NA_API, FORMA_NUMERO, 0, ""},
    {"memoria interna livre", "Memória interna livre",                     MOSTRAR_NA_API, FORMA_NUMERO, 0, "B"},
    {"psram livre",           "PSRAM livre",                               MOSTRAR_NA_API, FORMA_NUMERO, 0, "B"}};

static_assert(nomesCabem(REINICIAR_CAMPOS),
              "uma chave da reiniciar passa do LARGURA_DO_NOME (vocabulario.h)");

//  Um UTC em ISO, ou a palavra que diz que não havia hora. Zero não é uma
//  data: é a ausência dela, e escrever 1970 seria inventar.
static void reiniciarEscreverUtc(Escritor& e, const char* nome, int64_t utc) {
  char texto[32];
  if (utc == 0 || !relogioFormatarIsoUtc(utc, texto, sizeof(texto))) {
    snprintf(texto, sizeof(texto), "(nao havia hora)");
  }
  escreverTexto(e, nome, texto);
}

static void reiniciarEscreverDuracao(Escritor& e, const char* nome, int64_t ms) {
  char texto[LARGURA_DA_DURACAO];
  formatarDuracao(ms, texto, sizeof(texto));
  escreverTexto(e, nome, texto);
}

//  Uma memória: o livre de agora, o maior bloco e as marcas de água. As duas
//  mínimas são de propósito: a do sistema é EXATA e não sabe quando; a
//  amostrada sabe quando e pode ter falhado um pico entre amostras.
static void reiniciarEscreverMemoria(Escritor& e, const char* nome, uint32_t livre,
                                     uint32_t maiorBloco, uint32_t minimoExato,
                                     const MarcaDeMemoria& minimo,
                                     const MarcaDeMemoria& maximo) {
  abrirObjeto(e, nome);
  escreverInteiro(e, "livre (B)", (int64_t)livre);
  //  O que parte alocações não é o total livre: é o maior bloco seguido.
  escreverInteiro(e, "maior bloco (B)", (int64_t)maiorBloco);
  escreverInteiro(e, "minimo exato (B)", (int64_t)minimoExato);
  escreverInteiro(e, "minimo visto (B)", (int64_t)minimo.bytes);
  reiniciarEscreverDuracao(e, "minimo visto as", minimo.emMs);
  reiniciarEscreverUtc(e, "minimo visto em", minimo.emUtc);
  escreverInteiro(e, "maximo visto (B)", (int64_t)maximo.bytes);
  reiniciarEscreverDuracao(e, "maximo visto as", maximo.emMs);
  fecharObjeto(e);
}

void reiniciarMostrar(Escritor& e) {
  diagnosticoDaTarefa(e, reiniciarHandle, PILHA_DA_REINICIAR);

  EstadoReiniciar saude = {};
  reiniciarLer(saude);

  // --- as grandezas ---------------------------------------------------------
  mostrarCampo(e, REINICIAR_CAMPOS[0], true, saude.tempoLigadoEmMs / 1000LL, nullptr, 0);
  mostrarCampo(e, REINICIAR_CAMPOS[1], true, (int64_t)saude.arranques, nullptr, 0);
  mostrarCampo(e, REINICIAR_CAMPOS[2], true, (int64_t)saude.heapLivre, nullptr, 0);
  mostrarCampo(e, REINICIAR_CAMPOS[3], saude.temPsram, (int64_t)saude.psramLivre, nullptr, 0);

  // --- tempo ligado e arranques ---------------------------------------------
  reiniciarEscreverDuracao(e, "ligado ha", saude.tempoLigadoEmMs);

  //  DUAS PERGUNTAS DIFERENTES SOBRE O MESMO ACONTECIMENTO. O "como" vem do
  //  esp_reset_reason() e descreve a mecânica; o "quem" vem da marca na
  //  memória RTC e diz se alguém pediu. Um esp_restart() nosso e um da
  //  biblioteca da OTA são os dois "software" no primeiro, e distinguem-se só
  //  no segundo.
  abrirObjeto(e, "arranques");
  escreverTexto(e, "como este arrancou", reiniciarNomeDaRazaoDoReset(saude.razaoDoReset));
  if (!saude.houveArranqueAnterior) {
    //  Sem marca sobrevivente: o domínio RTC perdeu a alimentação. Gravar
    //  firmware NÃO cai aqui — a marca sobrevive e o arranque aparece como não
    //  anunciado, que é o que de facto foi.
    escreverTexto(e, "arranque anterior", "nenhum conhecido (faltou a energia)");
  } else {
    escreverTexto(e, "quem pediu o anterior",
                  saude.mortePedida ? reiniciarNomeDoMotivo(saude.motivoDaMorte)
                                    : "NINGUEM (watchdog, panico ou restart de fora)");
    reiniciarEscreverDuracao(e, "vida do anterior", saude.vidaDoArranqueAnteriorEmMs);
  }
  fecharObjeto(e);

  // --- memória --------------------------------------------------------------
  //  Interna e PSRAM separadas: somadas, um aperto de RAM interna escondia-se
  //  atrás de oito megabytes de folga externa.
  reiniciarEscreverMemoria(e, "memoria interna", saude.heapLivre, saude.heapMaiorBloco,
                           saude.heapMinimoDoSistema, saude.heapMinimo, saude.heapMaximo);
  if (saude.temPsram) {
    reiniciarEscreverMemoria(e, "psram", saude.psramLivre, saude.psramMaiorBloco,
                             saude.psramMinimoDoSistema, saude.psramMinimo,
                             saude.psramMaximo);
  } else {
    escreverAusente(e, "psram");
  }

  // --- o reinício -----------------------------------------------------------
  //  Corre na tarefa de quem pergunta: a bandeira e o instante copiam-se
  //  juntos, sob a tranca.
  bool    anunciado;
  int64_t anunciadoEm;
  portENTER_CRITICAL(&reiniciarTrancaDoTempo);
  anunciado   = reiniciarAnunciado;
  anunciadoEm = reiniciarAnunciadoEm;
  portEXIT_CRITICAL(&reiniciarTrancaDoTempo);

  escreverBooleano(e, "reinicio anunciado", anunciado);
  escreverBooleano(e, "todos ja salvaram", reiniciarTodosJaSalvaram());

  //  A contagem só existe depois do anúncio. Fora disso não há nada a contar, e
  //  campos a zero permanentes leem-se como se houvesse.
  //
  //  O "falta até" fica preso a zero de propósito: passar a mínima é o percurso
  //  normal enquanto se espera pela máxima, e um negativo ali não indicaria
  //  problema nenhum.
  if (anunciado) {
    const int64_t decorrido = agoraEmMs() - anunciadoEm;

    escreverInteiro(e, "anunciado ha (ms)", decorrido);
    escreverInteiro(e, "falta ate a minima (ms)",
                    decorrido >= REINICIAR_ESPERA_MINIMA_EM_MS
                        ? 0
                        : REINICIAR_ESPERA_MINIMA_EM_MS - decorrido);
    escreverInteiro(e, "falta ate a maxima (ms)",
                    decorrido >= REINICIAR_ESPERA_MAXIMA_EM_MS
                        ? 0
                        : REINICIAR_ESPERA_MAXIMA_EM_MS - decorrido);
  }

  //  A fila é a de PEDIDOS DE REINÍCIO, e não a de mensagens: quem quer
  //  reiniciar deixa aqui o pedido e continua, sem esperar por resposta — não
  //  há resposta nenhuma depois de o aparelho reiniciar. Na prática está sempre
  //  a zero: o primeiro pedido que a tarefa colhe leva o produto abaixo, e os
  //  outros lugares só existem para que dois pedidos quase simultâneos não se
  //  atropelem.
  escreverInteiro(e, "pedidos a espera",
                  (int64_t)(reiniciarFila != nullptr
                                ? (uint32_t)uxQueueMessagesWaiting(reiniciarFila)
                                : 0));
  escreverInteiro(e, "fila (capacidade)", (int64_t)REINICIAR_ENTRADAS_DA_FILA);

  //  De quanto em quanto tempo a tarefa acorda para ler a memória livre e
  //  escrever a vida na RTC. Não tem nada que ver com o reinício.
  escreverInteiro(e, "amostra da memoria (ms)", REINICIAR_CADENCIA_DA_AMOSTRA_MS);
  escreverInteiro(e, "espera minima (ms)", REINICIAR_ESPERA_MINIMA_EM_MS);
  escreverInteiro(e, "espera maxima (ms)", REINICIAR_ESPERA_MAXIMA_EM_MS);
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  O texto que a logs mostra ao lado do valor cru. Registam-se no criar, mais
//  abaixo. São puros: só o valor, sem estados nem trancas, porque correm na
//  tarefa de quem pede a lista. Sem acentos, que isto sai pela série.
//
//  O LOG_ARRANQUE regista-o o mostrador.ino, mas o significado do valor — a
//  razão do reset — é desta tarefa, e por isso o tradutor é daqui.

static void reiniciarTraduzirRazao(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s", reiniciarNomeDaRazaoDoReset((uint8_t)valor));
}

static void reiniciarTraduzirMotivo(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s", reiniciarNomeDoMotivo((uint8_t)valor));
}

static void reiniciarTraduzirVida(int32_t valor, char* destino, size_t tamanho) {
  formatarDuracao((int64_t)valor * 1000LL, destino, tamanho);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void reiniciarCriar() {
  reiniciarFila = xQueueCreate(REINICIAR_ENTRADAS_DA_FILA, sizeof(PedidoDeReinicio));

  logsRegistarTradutor(LOG_ARRANQUE,                  reiniciarTraduzirRazao);
  logsRegistarTradutor(LOG_REINICIO_NAO_ANUNCIADO,    reiniciarTraduzirRazao);
  logsRegistarTradutor(LOG_REINICIO_PEDIDO,           reiniciarTraduzirMotivo);
  logsRegistarTradutor(LOG_REINICIO_FORCADO,          reiniciarTraduzirMotivo);
  logsRegistarTradutor(LOG_VIDA_DO_ARRANQUE_ANTERIOR, reiniciarTraduzirVida);
  logsRegistarTradutor(LOG_REINICIO_ANTERIOR_PEDIDO,  reiniciarTraduzirMotivo);

  //  Antes de tudo o resto: o bloco RTC ainda tem o que sobreviveu, e a partir
  //  daqui passa a ser desta vida.
  reiniciarColherAMarcaDaSaude();
  reiniciarRegistarOArranqueAnterior();

  reiniciarTemPsram = (heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0);

  //  Primeira amostra já aqui, para que o estado pedido nos primeiros
  //  segundos não apareça com as marcas a zero.
  reiniciarAmostrar();

  xTaskCreatePinnedToCore(reiniciarTarefa, "reiniciar", PILHA_DA_REINICIAR, nullptr,
                          PRIORIDADE_DA_REINICIAR, &reiniciarHandle, NUCLEO_DA_REINICIAR);
}
