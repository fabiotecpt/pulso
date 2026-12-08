// ============================================================================
//  armazenamento.cpp — A flash e os ficheiros de registos
//
//  PAPEL
//    O ÚNICO DONO DA FLASH. Monta o LittleFS — formatando antes, se a
//    reposição for total —, recebe das agregações os registos já montados e
//    escreve-os nos ficheiros mensais, vigia o espaço e apaga o que tem de
//    sair. Quem mais precisar de um ficheiro usa as funções de ficheiro daqui,
//    que correm na tarefa de quem as chama. Quem quer ler registos lê-os por
//    aqui, também na tarefa de quem chama, pela família e pelo UTC.
//
//  ---------------------------------------------------------------------------
//  A MONTAGEM
//  ---------------------------------------------------------------------------
//  Corre no início da tarefa, antes de alguém ter ficheiros abertos: é a única
//  altura em que se pode formatar com segurança. Quem precisa da flash espera
//  pelo resultado (armazenamento.h).
//
//  Formatar apaga tudo, por isso tenta-se primeiro montar, até três vezes.
//  Só depois se formata e monta, outra vez até três vezes. Antes de formatar
//  publica-se a fase e espera-se um pouco, para o ecrã ter tempo de dizer
//  "a formatar" antes de a flash ocupar o processador.
//
//  O LittleFS SÓ SABE QUAL É A PARTIÇÃO DEPOIS DE UM begin(): antes disso o
//  nome dela é nulo, e o format() procura uma partição do subtipo littlefs,
//  que a nossa não é — falha sem formatar nada. Por isso, antes de formatar,
//  há sempre um begin(), tenha ele montado ou não.
//
//  ---------------------------------------------------------------------------
//  COMO SE GRAVA: UM REGISTO, UM FECHO
//  ---------------------------------------------------------------------------
//  Cada registo abre o ficheiro do mês, escreve na posição e fecha. O fecho é
//  o sync do LittleFS: até lá, o ficheiro continua a ser o que era; depois
//  dele, já é o novo. Um corte de energia a meio deixa o ficheiro como estava
//  no último fecho, inteiro. Perde-se no máximo o registo em curso e o que
//  ainda estiver na fila.
//
//  ---------------------------------------------------------------------------
//  OS FICHEIROS
//  ---------------------------------------------------------------------------
//  Um por família e por mês do UTC: "/" + prefixo + "-AAAA-MM.bin". Cabeçalho
//  de 20 B, big-endian: assinatura, versão do formato, família, t0 em UTC,
//  intervalo em segundos, tamanho do registo, reserva. O t0 é o início do mês,
//  e por isso
//
//      posição = (utc - t0) / intervalo      offset = 20 + posição × tamanho
//
//  é eterno. O utc de cada registo já vem como posição, posto por quem o
//  montou: o instante do limite, a que os totalizadores dizem respeito.
//
//  ---------------------------------------------------------------------------
//  REGRAS QUE NÃO SE NEGOCEIAM
//  ---------------------------------------------------------------------------
//  - Posição = instante. Sem hora não se grava: posição errada é pior do que
//    registo em falta.
//  - 0xFF é ausência, e ESCREVE-SE À MÃO. O LittleFS preenche com ZEROS o que
//    fica entre o fim de um ficheiro e uma escrita mais à frente; por isso
//    nunca se escreve para lá do fim — enche-se primeiro até lá com 0xFF.
//  - Um registo para uma posição já escrita escreve por cima. Acontece com um
//    recuo do relógio.
//  - Um ficheiro cujo cabeçalho não bate não se toca: fica de lado com
//    ".quarentena" no nome e começa-se outro. A perda fica confinada ao mês, e
//    os dados antigos continuam lá para quem os quiser ver.
//
//  ---------------------------------------------------------------------------
//  O ESPAÇO
//  ---------------------------------------------------------------------------
//  De minuto a minuto mede-se o espaço e percorre-se a pasta:
//    - POR IDADE, só as quarentenas: ficam dois meses inteiros, para se
//      descarregarem, e saem depois. A de outubro sai quando a família já tem
//      janeiro: conta-se do mês mais recente da família (e não do relógio:
//      uma hora errada não apaga nada sozinha). Os registos nunca saem por
//      idade.
//    - POR ESPAÇO: abaixo da reserva, apaga-se um ficheiro e mede-se outra vez.
//      Cada família tem um mínimo de meses, contados até ao mais recente dela:
//      48 no energia (os 4 anos prometidos) e 13 nos rotativos (o mês em curso
//      e o mesmo do ano anterior; e o ano inteiro da potência recomendada).
//      Sai, por esta ordem:
//        1. o mês mais antigo de qualquer família, fora do mínimo dela. Por
//           isso o energia e os rotativos acabam com a mesma idade, até um
//           deles bater no mínimo. As famílias de outro mundo (o
//           mono-eletrico num trifásico) não têm mínimo, e nelas sai também
//           o mês mais recente: saem por idade, a par com as outras;
//        2. o energia abaixo do mínimo;
//        3. as quarentenas, mesmo antes dos dois meses;
//        4. só no fim, os rotativos abaixo do mínimo.
//      Os 2 a 4 são casos anormais: num funcionamento normal os mínimos cabem.
//      O mês mais recente de cada família do mundo atual nunca sai. O mundo é
//      o da sondagem_mundo, e não o que os ficheiros parecem dizer: uma Base
//      parada meses não tira o mínimo a ninguém. Com o mundo por apurar, todas
//      as famílias contam como do mundo atual.
//
//  A RESERVA NÃO É SÓ ESPAÇO. Segura duas coisas que, perdidas, partem o
//  produto, e é a maior das duas que vale:
//
//    VIDA ÚTIL      o LittleFS reparte o desgaste pelos blocos livres; com
//                   poucos livres, os mesmos blocos levam com tudo. Com 2 MB
//                   livres, 512 blocos, o pior caso dá mais de trinta anos aos
//                   100 000 ciclos que a ficha do módulo garante.
//
//    O SUPERBLOCO   o diretório raiz começa nos blocos 0 e 1, que não mudam
//                   de sítio. Ao fim de block_cycles compactações, o LittleFS
//                   passa-o para um par novo — mas SÓ se mais de 1/8 do
//                   sistema de ficheiros estiver livre. Sem isso, os blocos 0
//                   e 1 levam com todos os commits do diretório até gastarem,
//                   e sem eles não há montagem.
//
//  Por isso a reserva é 1/6 da partição, com um chão de 2 MB. Calcula-se do
//  tamanho da partição medido, e acompanha qualquer tabela de partições.
//
//  CADÊNCIA
//    Um segundo, dormindo na fila: um registo acorda a tarefa no instante em
//    que chega.
// ============================================================================

#include <LittleFS.h>
#include <esp_heap_caps.h>
#include <time.h>

#include "armazenamento.h"
#include "configuracao.h"
#include "consola.h"
#include "logs.h"
#include "registo.h"
#include "relogio.h"
#include "valores.h"
#include "rotas.h"
#include "sondagem_mundo.h"
#include "erse.h"

#define LISTA_DADOS     "armazenamento_dados.h"
#define ESTADO          EstadoArmazenamento
#define NOME_DA_TAREFA  "armazenamento"
#define BLOCO_DA_TAREFA BLOCO_DO_ARMAZENAMENTO
#include "gerar_tabela.h"

static TaskHandle_t armazenamentoHandle = nullptr;

// ---------------------------------------------------------------------------
//  Medidas — só quem programa as muda
// ---------------------------------------------------------------------------

//  O livre que a rotação nunca deixa perder: a partição a dividir por isto,
//  com o chão de baixo. Ver "O ESPAÇO", em cima — É ESSENCIAL.
//
//  O DIVISOR TEM DE SER MENOR DO QUE 8. O LittleFS só muda o superbloco de
//  sítio com mais de 1/8 livre, e uma reserva de 1/8 ou menos deixava o
//  sistema de ficheiros chegar a esse ponto. O 6 dá folga para o que a
//  medição não vê: o diretório e os blocos em trânsito.
static const uint32_t ARMAZENAMENTO_DIVISOR_DA_RESERVA       = 6;
static const uint32_t ARMAZENAMENTO_RESERVA_MINIMA_EM_BYTES  = 2UL * 1024UL * 1024UL;

static_assert(ARMAZENAMENTO_DIVISOR_DA_RESERVA > 0 && ARMAZENAMENTO_DIVISOR_DA_RESERVA < 8,
              "a reserva tem de ser MAIS de 1/8 da particao, senao o LittleFS deixa de "
              "poder mudar o superbloco de sitio e os blocos 0 e 1 gastam-se");
static_assert(ARMAZENAMENTO_RESERVA_MINIMA_EM_BYTES >= 512UL * 4096UL,
              "o chao da reserva sao pelo menos 512 blocos livres, pela vida util");

static uint32_t armazenamentoReservaPara(uint32_t bytesTotais) {
  const uint32_t fracao = bytesTotais / ARMAZENAMENTO_DIVISOR_DA_RESERVA;
  return (fracao > ARMAZENAMENTO_RESERVA_MINIMA_EM_BYTES) ? fracao
                                                           : ARMAZENAMENTO_RESERVA_MINIMA_EM_BYTES;
}

//  As tentativas de montar, e depois as de formatar e montar: as mesmas.
static const uint8_t ARMAZENAMENTO_TENTATIVAS_DA_MONTAGEM       = 3;
static const int64_t ARMAZENAMENTO_PAUSA_ENTRE_TENTATIVAS_MS    = 200LL;

//  Entre publicar "a formatar" e começar. Chega para uma tarefa ler o estado
//  na sua cadência e desenhar.
//
//  Pode passar a uma confirmação do ecrã (pendente no armazenamento, 07).
static const int64_t ARMAZENAMENTO_ESPERA_ANTES_DE_FORMATAR_MS  = 1000LL;

//  O passo de quem espera pela montagem.
static const int64_t ARMAZENAMENTO_PASSO_DA_ESPERA_MS           = 50LL;

static const int64_t ARMAZENAMENTO_CADENCIA_MS                  = 1000LL;

//  De quanto em quanto tempo se mede o espaço e se percorre a pasta.
static const int64_t ARMAZENAMENTO_PERIODO_DO_INVENTARIO_MS     = 60000LL;

//  Sem registo gravado há mais do que isto, a situação passa a "sem
//  registos". Dois intervalos de cinco minutos.
static const int64_t ARMAZENAMENTO_SILENCIO_MS                  = 600000LL;

//  Os mínimos de meses que a rotação por espaço guarda, contados até ao mês
//  mais recente da família, ele incluído.
static const uint8_t ARMAZENAMENTO_MESES_MINIMOS_DO_ENERGIA     = 48;
static const uint8_t ARMAZENAMENTO_MESES_MINIMOS_DOS_ROTATIVOS  = 13;

//  Quantos meses inteiros uma quarentena fica antes de sair por idade.
static const int32_t ARMAZENAMENTO_MESES_DA_QUARENTENA          = 2;

//  Quantos ficheiros a rotação por espaço apaga numa passagem, no máximo. Em
//  regime basta um; o teto só impede que um engano apague tudo de uma vez.
static const uint8_t ARMAZENAMENTO_MAXIMO_APAGADOS_POR_ESPACO   = 4;

//  Quantos ficheiros a idade, ou a limpeza dos temporários, apaga numa
//  passagem. Os que sobrarem saem na passagem seguinte.
static const uint8_t ARMAZENAMENTO_MAXIMO_APAGADOS_POR_PASSAGEM = 24;

// --- o cabeçalho ------------------------------------------------------------
static const uint8_t  ARMAZENAMENTO_TAMANHO_DO_CABECALHO = 20;
static const uint16_t ARMAZENAMENTO_ASSINATURA           = 0x4D58;   // "MX"

//  O maior nome, "/tri-energia-2026-10.bin.quarentena", são 35 caracteres;
//  com o temporário de um nome de outros ficheiros também cabe. Fica folga.
static const uint8_t ARMAZENAMENTO_TAMANHO_DO_NOME = 48;

static const char ARMAZENAMENTO_SUFIXO_DA_QUARENTENA[] = ".quarentena";

//  O maior registo é o do tri-extremos.
static const uint8_t ARMAZENAMENTO_TAMANHO_MAXIMO_DO_REGISTO = TAMANHO_DO_REGISTO_TRI_EXTREMOS;

// --- os motivos de um registo recusado ----------------------------------------
static const uint8_t ARMAZENAMENTO_RECUSA_SEM_HORA  = 1;
static const uint8_t ARMAZENAMENTO_RECUSA_FAMILIA   = 2;
static const uint8_t ARMAZENAMENTO_RECUSA_TAMANHO   = 3;
static const uint8_t ARMAZENAMENTO_RECUSA_SEM_FLASH = 4;

// --- os motivos de uma formatação ---------------------------------------------
static const uint8_t ARMAZENAMENTO_FORMATACAO_A_PEDIDO     = 0;
static const uint8_t ARMAZENAMENTO_FORMATACAO_POR_NAO_MONTAR = 1;

// ---------------------------------------------------------------------------
//  As famílias
// ---------------------------------------------------------------------------
//  A posição na tabela é o número da FamiliaDeRegisto, e o compilador
//  confere-o.

//  Em que mundos uma família se grava.
static const uint8_t ARMAZENAMENTO_DOS_DOIS_MUNDOS = 0;
static const uint8_t ARMAZENAMENTO_SO_MONO         = 1;
static const uint8_t ARMAZENAMENTO_SO_TRI          = 2;

struct ArmazenamentoFamilia {
  FamiliaDeRegisto familia;
  const char*      prefixo;
  int64_t          intervaloEmSegundos;
  uint8_t          tamanhoDoRegisto;
  uint8_t          mesesMinimos;        // o que a rotação por espaço guarda
  uint8_t          mundo;               // ARMAZENAMENTO_DOS_DOIS_MUNDOS, _SO_MONO ou _SO_TRI
  uint8_t          versaoDoFormato;     // no cabeçalho; sobe quando o registo muda de sentido
};

static constexpr ArmazenamentoFamilia ARMAZENAMENTO_FAMILIAS[] = {
    {FAMILIA_ENERGIA,     PREFIXO_ENERGIA,     INTERVALO_DOS_REGISTOS_DE_ENERGIA_S,
     TAMANHO_DO_REGISTO_DE_ENERGIA,     ARMAZENAMENTO_MESES_MINIMOS_DO_ENERGIA, ARMAZENAMENTO_DOS_DOIS_MUNDOS, 1},
    {FAMILIA_TRI_ENERGIA, PREFIXO_TRI_ENERGIA, INTERVALO_DOS_REGISTOS_DE_ENERGIA_S,
     TAMANHO_DO_REGISTO_DE_TRI_ENERGIA, ARMAZENAMENTO_MESES_MINIMOS_DOS_ROTATIVOS, ARMAZENAMENTO_SO_TRI, 1},
    {FAMILIA_MONO_ELETRICO, PREFIXO_MONO_ELETRICO, INTERVALO_DOS_REGISTOS_ELETRICOS_S,
     TAMANHO_DO_REGISTO_MONO_ELETRICO, ARMAZENAMENTO_MESES_MINIMOS_DOS_ROTATIVOS, ARMAZENAMENTO_SO_MONO, 2},
    {FAMILIA_TRI_ELETRICO, PREFIXO_TRI_ELETRICO, INTERVALO_DOS_REGISTOS_ELETRICOS_S,
     TAMANHO_DO_REGISTO_TRI_ELETRICO, ARMAZENAMENTO_MESES_MINIMOS_DOS_ROTATIVOS, ARMAZENAMENTO_SO_TRI, 2},
    {FAMILIA_MONO_EXTREMOS, PREFIXO_MONO_EXTREMOS, INTERVALO_DOS_REGISTOS_DE_EXTREMOS_S,
     TAMANHO_DO_REGISTO_MONO_EXTREMOS, ARMAZENAMENTO_MESES_MINIMOS_DOS_ROTATIVOS, ARMAZENAMENTO_SO_MONO, 2},
    {FAMILIA_TRI_EXTREMOS, PREFIXO_TRI_EXTREMOS, INTERVALO_DOS_REGISTOS_DE_EXTREMOS_S,
     TAMANHO_DO_REGISTO_TRI_EXTREMOS, ARMAZENAMENTO_MESES_MINIMOS_DOS_ROTATIVOS, ARMAZENAMENTO_SO_TRI, 2},
    {FAMILIA_AMBIENTE, PREFIXO_AMBIENTE, INTERVALO_DOS_REGISTOS_DE_AMBIENTE_S,
     TAMANHO_DO_REGISTO_DE_AMBIENTE, ARMAZENAMENTO_MESES_MINIMOS_DOS_ROTATIVOS, ARMAZENAMENTO_DOS_DOIS_MUNDOS, 1}};

static_assert(sizeof(ARMAZENAMENTO_FAMILIAS) / sizeof(ARMAZENAMENTO_FAMILIAS[0]) ==
                  NUMERO_DE_FAMILIAS_DE_REGISTO,
              "ARMAZENAMENTO_FAMILIAS tem de ter uma linha por FamiliaDeRegisto");

static_assert([]() constexpr {
                if (LISTA_DE_FamiliaDeRegisto.numero != NUMERO_DE_FAMILIAS_DE_REGISTO) return false;
                for (uint8_t i = 0; i < NUMERO_DE_FAMILIAS_DE_REGISTO; i++) {
                  if ((uint8_t)ARMAZENAMENTO_FAMILIAS[i].familia != i) return false;
                  if (ARMAZENAMENTO_FAMILIAS[i].tamanhoDoRegisto == 0 ||
                      ARMAZENAMENTO_FAMILIAS[i].tamanhoDoRegisto > ARMAZENAMENTO_TAMANHO_MAXIMO_DO_REGISTO) {
                    return false;
                  }
                  if (ARMAZENAMENTO_FAMILIAS[i].intervaloEmSegundos <= 0 ||
                      86400 % ARMAZENAMENTO_FAMILIAS[i].intervaloEmSegundos != 0) {
                    return false;
                  }
                }
                return true;
              }(),
              "ARMAZENAMENTO_FAMILIAS: fora de ordem, tamanho ou intervalo impossíveis");

static const char* armazenamentoPrefixo(uint8_t familia) {
  return (familia < NUMERO_DE_FAMILIAS_DE_REGISTO) ? ARMAZENAMENTO_FAMILIAS[familia].prefixo : nullptr;
}

// ---------------------------------------------------------------------------
//  O estado
// ---------------------------------------------------------------------------
//  Monta-se aqui e publica-se inteiro. Só esta tarefa lhe toca, a não ser no
//  armazenamentoIniciar(), antes de ela existir.
static EstadoArmazenamento armazenamentoTrabalho;

void armazenamentoLer(EstadoArmazenamento& destino) { estadoDaTarefa.ler(destino); }

void armazenamentoConsultar(void (*funcao)(const EstadoArmazenamento& estado, void* contexto),
                            void* contexto) {
  estadoDaTarefa.consultar([&](const EstadoArmazenamento& estado) { funcao(estado, contexto); });
}

//  Os dados de cada família, pelo número dela.
struct DadosDaFamilia {
  Dado<int64_t>*  ultimoRegistoEmUtc;
  Dado<int64_t>*  ultimaGravacaoEmMs;
  Dado<uint32_t>* gravados;
  Dado<uint16_t>* meses;
  Dado<int64_t>*  mesMaisAntigoEmUtc;
};

static DadosDaFamilia armazenamentoDadosDaFamilia(EstadoArmazenamento& d, uint8_t familia) {
  switch (familia) {
    case FAMILIA_TRI_ENERGIA:
      return {&d.ultimoRegistoDeTriEnergiaEmUtc, &d.ultimaGravacaoDeTriEnergiaEmMs,
              &d.registosDeTriEnergiaGravados, &d.mesesDeTriEnergia, &d.mesMaisAntigoDeTriEnergiaEmUtc};
    case FAMILIA_MONO_ELETRICO:
      return {&d.ultimoRegistoDeMonoEletricoEmUtc, &d.ultimaGravacaoDeMonoEletricoEmMs,
              &d.registosDeMonoEletricoGravados, &d.mesesDeMonoEletrico, &d.mesMaisAntigoDeMonoEletricoEmUtc};
    case FAMILIA_TRI_ELETRICO:
      return {&d.ultimoRegistoDeTriEletricoEmUtc, &d.ultimaGravacaoDeTriEletricoEmMs,
              &d.registosDeTriEletricoGravados, &d.mesesDeTriEletrico, &d.mesMaisAntigoDeTriEletricoEmUtc};
    case FAMILIA_MONO_EXTREMOS:
      return {&d.ultimoRegistoDeMonoExtremosEmUtc, &d.ultimaGravacaoDeMonoExtremosEmMs,
              &d.registosDeMonoExtremosGravados, &d.mesesDeMonoExtremos, &d.mesMaisAntigoDeMonoExtremosEmUtc};
    case FAMILIA_TRI_EXTREMOS:
      return {&d.ultimoRegistoDeTriExtremosEmUtc, &d.ultimaGravacaoDeTriExtremosEmMs,
              &d.registosDeTriExtremosGravados, &d.mesesDeTriExtremos, &d.mesMaisAntigoDeTriExtremosEmUtc};
    case FAMILIA_AMBIENTE:
      return {&d.ultimoRegistoDeAmbienteEmUtc, &d.ultimaGravacaoDeAmbienteEmMs,
              &d.registosDeAmbienteGravados, &d.mesesDeAmbiente, &d.mesMaisAntigoDeAmbienteEmUtc};
    default:
      return {&d.ultimoRegistoDeEnergiaEmUtc, &d.ultimaGravacaoDeEnergiaEmMs, &d.registosDeEnergiaGravados,
              &d.mesesDeEnergia, &d.mesMaisAntigoDeEnergiaEmUtc};
  }
}

// ---------------------------------------------------------------------------
//  A montagem, vista de fora
// ---------------------------------------------------------------------------
//  Escritas só por esta tarefa e lidas por todas, sem tranca: cada uma lê-se
//  numa instrução. A falha da formatação escreve-se ANTES da fase, e quem a lê
//  só a lê com a fase decidida.

static volatile MontagemDaFlash armazenamentoFase              = MONTAGEM_A_MONTAR;
static volatile bool            armazenamentoMontada           = false;
static volatile bool            armazenamentoFormatacaoFalhou  = false;

MontagemDaFlash armazenamentoMontagem() { return armazenamentoFase; }

bool armazenamentoMontagemDecidida() {
  const MontagemDaFlash fase = armazenamentoFase;
  return fase != MONTAGEM_A_MONTAR && fase != MONTAGEM_A_FORMATAR;
}

MontagemDaFlash armazenamentoEsperarMontagem() {
  while (!armazenamentoMontagemDecidida()) vTaskDelay(pdMS_TO_TICKS(ARMAZENAMENTO_PASSO_DA_ESPERA_MS));
  return armazenamentoFase;
}

bool armazenamentoFormatacaoDaReposicaoFalhou() { return armazenamentoFormatacaoFalhou; }

bool armazenamentoGuardaRegistos() { return armazenamentoMontada; }

// ---------------------------------------------------------------------------
//  A fila de gravação
// ---------------------------------------------------------------------------
//  Sem retorno. Quem entrega nunca bloqueia: com a fila cheia, sai o registo
//  MAIS ANTIGO e entra o novo. É quem entrega que o faz, dentro da
//  armazenamentoGravarRegisto.
//
//  Os descartes e as recusas contam-se em quem entrega e leem-se na tarefa:
//  passam pelo spinlock nos dois lados, porque um dia entregam duas tarefas.

struct RegistoNaFila {
  int64_t utc;
  uint8_t familia;
  uint8_t tamanho;
  uint8_t bytes[ARMAZENAMENTO_TAMANHO_MAXIMO_DO_REGISTO];
};

static QueueHandle_t armazenamentoFila = nullptr;
static StaticQueue_t armazenamentoControloDaFila;

static portMUX_TYPE      armazenamentoTrancaDosContadores = portMUX_INITIALIZER_UNLOCKED;
static volatile uint32_t armazenamentoDescartados         = 0;
static volatile uint32_t armazenamentoRecusados           = 0;

//  Verdadeiro entre tirar um registo da fila e acabar de o escrever. É o que
//  impede o "já salvei" de dizer que sim com um registo na mão.
static volatile bool armazenamentoAEscrever = false;

static void armazenamentoContar(volatile uint32_t& contador) {
  portENTER_CRITICAL(&armazenamentoTrancaDosContadores);
  contador = contador + 1;
  portEXIT_CRITICAL(&armazenamentoTrancaDosContadores);
}

static uint32_t armazenamentoLerContador(volatile uint32_t& contador) {
  portENTER_CRITICAL(&armazenamentoTrancaDosContadores);
  const uint32_t copia = contador;
  portEXIT_CRITICAL(&armazenamentoTrancaDosContadores);
  return copia;
}

static bool armazenamentoRecusar(uint8_t familia, uint8_t motivo) {
  armazenamentoContar(armazenamentoRecusados);
  registarLog(LOG_AVISO, LOG_REGISTO_RECUSADO, (int32_t)familia * 100 + motivo);
  return false;
}

bool armazenamentoGravarRegisto(FamiliaDeRegisto familia, int64_t utc, const uint8_t* bytes,
                                uint8_t tamanho) {
  const uint8_t f = (uint8_t)familia;
  if (f >= NUMERO_DE_FAMILIAS_DE_REGISTO) return armazenamentoRecusar(f, ARMAZENAMENTO_RECUSA_FAMILIA);
  if (utc <= 0) return armazenamentoRecusar(f, ARMAZENAMENTO_RECUSA_SEM_HORA);
  if (bytes == nullptr || tamanho != ARMAZENAMENTO_FAMILIAS[f].tamanhoDoRegisto) {
    return armazenamentoRecusar(f, ARMAZENAMENTO_RECUSA_TAMANHO);
  }
  //  Antes de decidida, o registo espera na fila; com a montagem falhada, não
  //  tem para onde ir.
  if (armazenamentoFase == MONTAGEM_FALHOU || armazenamentoFila == nullptr) {
    return armazenamentoRecusar(f, ARMAZENAMENTO_RECUSA_SEM_FLASH);
  }

  RegistoNaFila registo;
  registo.utc     = utc;
  registo.familia = f;
  registo.tamanho = tamanho;
  memcpy(registo.bytes, bytes, tamanho);

  if (xQueueSend(armazenamentoFila, &registo, 0) == pdTRUE) return true;

  RegistoNaFila maisAntigo;
  xQueueReceive(armazenamentoFila, &maisAntigo, 0);
  armazenamentoContar(armazenamentoDescartados);
  xQueueSend(armazenamentoFila, &registo, 0);
  return true;
}

//  Sem fila — a tarefa não nasceu — não há nada a salvar, e diz-se que sim.
bool armazenamentoJaSalvou() {
  if (armazenamentoFila == nullptr) return true;
  return uxQueueMessagesWaiting(armazenamentoFila) == 0 && !armazenamentoAEscrever;
}

// ---------------------------------------------------------------------------
//  A tranca dos ficheiros
// ---------------------------------------------------------------------------
//  Serializa quem grava: duas gravações do mesmo ficheiro ao mesmo tempo
//  usariam o mesmo temporário, e esta tarefa não escreve um registo a meio de
//  outra gravação. O LittleFS já se protege a si próprio; ler não grava, e a
//  leitura dos registos corre sem ela.

static SemaphoreHandle_t armazenamentoTrancaDosFicheiros = nullptr;

static bool armazenamentoTrancar() {
  if (!armazenamentoMontada || armazenamentoTrancaDosFicheiros == nullptr) return false;
  return xSemaphoreTake(armazenamentoTrancaDosFicheiros, portMAX_DELAY) == pdTRUE;
}

static void armazenamentoDestrancar() { xSemaphoreGive(armazenamentoTrancaDosFicheiros); }

// ---------------------------------------------------------------------------
//  Funções de ficheiro
// ---------------------------------------------------------------------------

int32_t armazenamentoTamanhoDoFicheiro(const char* nome) {
  if (nome == nullptr || !armazenamentoTrancar()) return -1;
  int32_t tamanho = -1;
  //  Confere-se antes de abrir: abrir o que não existe enche a série de avisos.
  if (LittleFS.exists(nome)) {
    File ficheiro = LittleFS.open(nome, FILE_READ);
    if (ficheiro) {
      tamanho = (int32_t)ficheiro.size();
      ficheiro.close();
    }
  }
  armazenamentoDestrancar();
  return tamanho;
}

bool armazenamentoLerFicheiro(const char* nome, uint8_t* destino, size_t capacidade,
                              size_t& lidos) {
  lidos = 0;
  if (nome == nullptr || destino == nullptr || !armazenamentoTrancar()) return false;

  bool leu = false;
  if (LittleFS.exists(nome)) {
    File ficheiro = LittleFS.open(nome, FILE_READ);
    if (ficheiro) {
      const size_t tamanho = ficheiro.size();
      if (tamanho <= capacidade) {
        lidos = ficheiro.read(destino, tamanho);
        leu   = (lidos == tamanho);
      }
      ficheiro.close();
    }
  }
  armazenamentoDestrancar();
  return leu;
}

//  O antigo NÃO se apaga antes da troca: a troca do LittleFS substitui o
//  destino de uma vez, e apagá-lo abria uma janela em que um corte deixava
//  ficheiro nenhum.
bool armazenamentoGravarFicheiro(const char* nome, const uint8_t* dados, size_t tamanho) {
  if (nome == nullptr || dados == nullptr || !armazenamentoTrancar()) return false;

  char temporario[ARMAZENAMENTO_TAMANHO_DO_NOME];
  const int n = snprintf(temporario, sizeof(temporario), "%s%s", nome, SUFIXO_DO_TEMPORARIO);
  if (n <= 0 || n >= (int)sizeof(temporario)) {
    armazenamentoDestrancar();
    return false;
  }

  bool gravou = false;
  File ficheiro = LittleFS.open(temporario, FILE_WRITE);
  if (ficheiro) {
    const size_t escritos = ficheiro.write(dados, tamanho);
    ficheiro.close();
    gravou = (escritos == tamanho) && LittleFS.rename(temporario, nome);
  }
  if (!gravou && LittleFS.exists(temporario)) LittleFS.remove(temporario);

  armazenamentoDestrancar();
  return gravou;
}

bool armazenamentoApagarFicheiro(const char* nome) {
  if (nome == nullptr || !armazenamentoTrancar()) return false;
  if (LittleFS.exists(nome)) LittleFS.remove(nome);
  const bool apagado = !LittleFS.exists(nome);
  armazenamentoDestrancar();
  return apagado;
}

//  Sem temporário: o acrescento já é atómico no fecho (armazenamento.h).
bool armazenamentoAcrescentarAoFicheiro(const char* nome, const uint8_t* dados, size_t tamanho) {
  if (nome == nullptr || dados == nullptr || !armazenamentoTrancar()) return false;

  bool gravou = false;
  File ficheiro = LittleFS.open(nome, FILE_APPEND);
  if (ficheiro) {
    const size_t escritos = ficheiro.write(dados, tamanho);
    ficheiro.close();
    gravou = (escritos == tamanho);
  }

  armazenamentoDestrancar();
  return gravou;
}

bool armazenamentoLerPedaco(const char* nome, uint32_t posicao, uint8_t* destino,
                            size_t capacidade, size_t& lidos, uint32_t& tamanhoDoFicheiro) {
  lidos             = 0;
  tamanhoDoFicheiro = 0;
  if (nome == nullptr || destino == nullptr || !armazenamentoTrancar()) return false;

  bool leu = false;
  if (LittleFS.exists(nome)) {
    File ficheiro = LittleFS.open(nome, FILE_READ);
    if (ficheiro) {
      tamanhoDoFicheiro = (uint32_t)ficheiro.size();
      leu = true;
      if (posicao < tamanhoDoFicheiro && capacidade > 0) {
        leu   = ficheiro.seek(posicao);
        lidos = leu ? ficheiro.read(destino, capacidade) : 0;
      }
      ficheiro.close();
    }
  }
  armazenamentoDestrancar();
  return leu;
}

//  O número de um nome "prefixo-NNNNNN.bin", com ou sem a barra do início.
static bool armazenamentoNumeroDoNome(const char* nome, const char* prefixo, uint32_t& numero) {
  if (nome[0] == '/') nome++;
  const size_t p = strlen(prefixo);
  //  "-NNNNNN.bin" são onze caracteres.
  if (strlen(nome) != p + 11 || strncmp(nome, prefixo, p) != 0) return false;
  const char* resto = nome + p;
  if (resto[0] != '-' || strcmp(resto + 7, ".bin") != 0) return false;
  numero = 0;
  for (uint8_t i = 1; i <= 6; i++) {
    if (resto[i] < '0' || resto[i] > '9') return false;
    numero = numero * 10 + (uint32_t)(resto[i] - '0');
  }
  return true;
}

bool armazenamentoProcurarNumerados(const char* prefixo, uint32_t& menor, uint32_t& maior,
                                    uint16_t& quantos) {
  menor   = 0;
  maior   = 0;
  quantos = 0;
  if (prefixo == nullptr || !armazenamentoTrancar()) return false;

  File pasta = LittleFS.open("/");
  if (!pasta) {
    armazenamentoDestrancar();
    return false;
  }
  File entrada = pasta.openNextFile();
  while (entrada) {
    uint32_t numero = 0;
    if (!entrada.isDirectory() && armazenamentoNumeroDoNome(entrada.name(), prefixo, numero)) {
      if (quantos == 0 || numero < menor) menor = numero;
      if (quantos == 0 || numero > maior) maior = numero;
      if (quantos < 0xFFFF) quantos++;
    }
    entrada.close();
    entrada = pasta.openNextFile();
  }
  pasta.close();
  armazenamentoDestrancar();
  return true;
}

// ---------------------------------------------------------------------------
//  O mês
// ---------------------------------------------------------------------------
//  Tudo em UTC: é o calendário dos nomes dos ficheiros, e não uma hora que se
//  mostre. Os meses contam-se por um índice — ano × 12 + mês − 1 — que faz das
//  contas de idade uma subtração.

static int32_t armazenamentoIndiceDoMes(int32_t ano, int32_t mes) { return ano * 12 + (mes - 1); }

//  Os dias desde 1970-01-01 de uma data do calendário (o algoritmo de Howard
//  Hinnant, days_from_civil).
static int64_t armazenamentoDiasDesde1970(int32_t ano, int32_t mes, int32_t dia) {
  ano -= (mes <= 2) ? 1 : 0;
  const int32_t  era = (ano >= 0 ? ano : ano - 399) / 400;
  const uint32_t ano_da_era = (uint32_t)(ano - era * 400);
  const uint32_t dia_do_ano = (uint32_t)((153 * (mes + (mes > 2 ? -3 : 9)) + 2) / 5 + dia - 1);
  const uint32_t dia_da_era = ano_da_era * 365 + ano_da_era / 4 - ano_da_era / 100 + dia_do_ano;
  return (int64_t)era * 146097 + (int64_t)dia_da_era - 719468;
}

//  O UTC do início do mês deste índice.
static int64_t armazenamentoInicioDoMes(int32_t indice) {
  return armazenamentoDiasDesde1970(indice / 12, indice % 12 + 1, 1) * 86400LL;
}

static int32_t armazenamentoIndiceDoUtc(int64_t utc) {
  const time_t segundos = (time_t)utc;
  struct tm partes;
  gmtime_r(&segundos, &partes);
  return armazenamentoIndiceDoMes(partes.tm_year + 1900, partes.tm_mon + 1);
}

//  O valor dos logs que falam de um mês: família × 1000000 + AAAAMM, negativo
//  se for a quarentena desse mês.
static int32_t armazenamentoValorDoMes(uint8_t familia, int32_t indice, bool quarentena) {
  const int32_t valor = (int32_t)familia * 1000000 + (indice / 12) * 100 + (indice % 12 + 1);
  return quarentena ? -valor : valor;
}

//  O valor do log das posições sem dados, à mesma escala: família × 1000000 +
//  posições. Dentro de um ficheiro nunca passa das posições de um mês.
static int32_t armazenamentoValorDasPosicoes(uint8_t familia, int64_t posicoes) {
  if (posicoes > 999999LL) posicoes = 999999LL;
  return (int32_t)familia * 1000000 + (int32_t)posicoes;
}

// ---------------------------------------------------------------------------
//  Os nomes
// ---------------------------------------------------------------------------

static bool armazenamentoNomeDoFicheiro(char* destino, size_t capacidade, uint8_t familia,
                                        int32_t indice, bool quarentena) {
  const char* prefixo = armazenamentoPrefixo(familia);
  if (prefixo == nullptr) return false;
  const int n = snprintf(destino, capacidade, "/%s-%04ld-%02ld.bin%s", prefixo, (long)(indice / 12),
                         (long)(indice % 12 + 1), quarentena ? ARMAZENAMENTO_SUFIXO_DA_QUARENTENA : "");
  return n > 0 && n < (int)capacidade;
}

//  O contrário: de um nome, a família, o mês e se é quarentena. Aceita o nome
//  com ou sem a barra do início. Falso para tudo o que não seja exatamente um
//  ficheiro de registos — a configuração, um temporário.
static bool armazenamentoInterpretarNome(const char* nome, uint8_t& familia, int32_t& indice,
                                         bool& quarentena) {
  if (nome == nullptr) return false;
  if (nome[0] == '/') nome++;
  size_t comprimento = strlen(nome);

  const size_t sufixo = sizeof(ARMAZENAMENTO_SUFIXO_DA_QUARENTENA) - 1;
  quarentena = comprimento > sufixo &&
               strcmp(nome + comprimento - sufixo, ARMAZENAMENTO_SUFIXO_DA_QUARENTENA) == 0;
  if (quarentena) comprimento -= sufixo;

  for (uint8_t f = 0; f < NUMERO_DE_FAMILIAS_DE_REGISTO; f++) {
    const char*  prefixo = ARMAZENAMENTO_FAMILIAS[f].prefixo;
    const size_t p       = strlen(prefixo);

    //  "-AAAA-MM.bin" são doze caracteres.
    if (comprimento != p + 12) continue;
    if (strncmp(nome, prefixo, p) != 0) continue;

    const char* resto = nome + p;
    if (resto[0] != '-' || resto[5] != '-' || strncmp(resto + 8, ".bin", 4) != 0) continue;

    int32_t ano = 0;
    int32_t mes = 0;
    bool    algarismos = true;
    for (uint8_t i = 1; i <= 4; i++) {
      if (resto[i] < '0' || resto[i] > '9') algarismos = false;
      ano = ano * 10 + (resto[i] - '0');
    }
    for (uint8_t i = 6; i <= 7; i++) {
      if (resto[i] < '0' || resto[i] > '9') algarismos = false;
      mes = mes * 10 + (resto[i] - '0');
    }
    if (!algarismos || mes < 1 || mes > 12) continue;

    familia = f;
    indice  = armazenamentoIndiceDoMes(ano, mes);
    return true;
  }
  return false;
}

static bool armazenamentoETemporario(const char* nome) {
  if (nome == nullptr) return false;
  const size_t comprimento = strlen(nome);
  const size_t sufixo      = strlen(SUFIXO_DO_TEMPORARIO);
  return comprimento > sufixo && strcmp(nome + comprimento - sufixo, SUFIXO_DO_TEMPORARIO) == 0;
}

// ---------------------------------------------------------------------------
//  O cabeçalho
// ---------------------------------------------------------------------------

static void armazenamentoMontarCabecalho(uint8_t* cabecalho, uint8_t familia, int64_t inicio) {
  const uint32_t t0        = (uint32_t)inicio;
  const uint16_t intervalo = (uint16_t)ARMAZENAMENTO_FAMILIAS[familia].intervaloEmSegundos;

  memset(cabecalho, 0, ARMAZENAMENTO_TAMANHO_DO_CABECALHO);   // a reserva vai a zero
  cabecalho[0]  = (uint8_t)(ARMAZENAMENTO_ASSINATURA >> 8);
  cabecalho[1]  = (uint8_t)(ARMAZENAMENTO_ASSINATURA & 0xFF);
  cabecalho[2]  = ARMAZENAMENTO_FAMILIAS[familia].versaoDoFormato;
  cabecalho[3]  = familia;
  cabecalho[4]  = (uint8_t)(t0 >> 24);
  cabecalho[5]  = (uint8_t)(t0 >> 16);
  cabecalho[6]  = (uint8_t)(t0 >> 8);
  cabecalho[7]  = (uint8_t)(t0 & 0xFF);
  cabecalho[8]  = (uint8_t)(intervalo >> 8);
  cabecalho[9]  = (uint8_t)(intervalo & 0xFF);
  cabecalho[10] = ARMAZENAMENTO_FAMILIAS[familia].tamanhoDoRegisto;
}

//  Confere-se tudo menos a reserva: um firmware futuro pode escrever lá, e um
//  ficheiro dele continua a servir enquanto a versão do formato for a mesma.
static bool armazenamentoCabecalhoBate(const uint8_t* lido, const uint8_t* esperado) {
  return memcmp(lido, esperado, 11) == 0;
}

// ---------------------------------------------------------------------------
//  A leitura dos registos
// ---------------------------------------------------------------------------
//  Corre na tarefa de quem chama, SEM TRANCA: ler não grava, e o LittleFS
//  protege-se a si próprio. Um ficheiro lido enquanto esta tarefa lhe
//  acrescenta um registo vem com ou sem esse registo — nunca com metade,
//  porque cada registo é um fecho.
//
//  O que não existe vem a 0xFF: um mês sem ficheiro, as posições depois do fim
//  de um ficheiro, e um ficheiro cujo cabeçalho não bate, que até ser posto
//  de quarentena não se lê como se fosse bom. NÃO SE LÊ O FUTURO: a leitura
//  para no registo do instante atual.

bool armazenamentoLerRegistos(FamiliaDeRegisto familia, int64_t desdeUtc, uint16_t quantos,
                              uint8_t* destino, size_t capacidade, uint16_t& lidos) {
  lidos = 0;
  const uint8_t f = (uint8_t)familia;
  if (f >= NUMERO_DE_FAMILIAS_DE_REGISTO || destino == nullptr || desdeUtc <= 0 ||
      !armazenamentoMontada) {
    return false;
  }
  int64_t agora = 0;
  if (!relogioAgora(agora)) return false;

  const uint8_t tamanho   = ARMAZENAMENTO_FAMILIAS[f].tamanhoDoRegisto;
  const int64_t intervalo = ARMAZENAMENTO_FAMILIAS[f].intervaloEmSegundos;

  const size_t cabem = capacidade / tamanho;
  if ((size_t)quantos > cabem) quantos = (uint16_t)cabem;

  int64_t utc = desdeUtc - desdeUtc % intervalo;

  while (lidos < quantos && utc <= agora) {
    const int32_t indice   = armazenamentoIndiceDoUtc(utc);
    const int64_t inicio   = armazenamentoInicioDoMes(indice);
    const int64_t fimDoMes = armazenamentoInicioDoMes(indice + 1);

    //  Quantos registos deste mês se leem nesta volta: até ao fim do mês, até
    //  agora e até ao que falta pedir.
    int64_t       nesteMes = (fimDoMes - utc) / intervalo;
    const int64_t ateAgora = (agora - utc) / intervalo + 1;
    if (ateAgora < nesteMes) nesteMes = ateAgora;
    if ((int64_t)(quantos - lidos) < nesteMes) nesteMes = (int64_t)(quantos - lidos);
    if (nesteMes <= 0) break;

    uint8_t* alvo = destino + (size_t)lidos * tamanho;
    memset(alvo, 0xFF, (size_t)nesteMes * tamanho);

    char nome[ARMAZENAMENTO_TAMANHO_DO_NOME];
    if (armazenamentoNomeDoFicheiro(nome, sizeof(nome), f, indice, false) && LittleFS.exists(nome)) {
      File ficheiro = LittleFS.open(nome, FILE_READ);
      if (!ficheiro) return false;

      const int64_t tamanhoDoFicheiro = (int64_t)ficheiro.size();
      uint8_t esperado[ARMAZENAMENTO_TAMANHO_DO_CABECALHO];
      uint8_t lido[ARMAZENAMENTO_TAMANHO_DO_CABECALHO];
      armazenamentoMontarCabecalho(esperado, f, inicio);

      const bool bate = tamanhoDoFicheiro >= ARMAZENAMENTO_TAMANHO_DO_CABECALHO &&
                        ficheiro.read(lido, ARMAZENAMENTO_TAMANHO_DO_CABECALHO) ==
                            ARMAZENAMENTO_TAMANHO_DO_CABECALHO &&
                        armazenamentoCabecalhoBate(lido, esperado);

      if (bate) {
        const int64_t disponiveis = (tamanhoDoFicheiro - ARMAZENAMENTO_TAMANHO_DO_CABECALHO) / tamanho;
        const int64_t posicao     = (utc - inicio) / intervalo;
        if (posicao < disponiveis) {
          int64_t aLer = disponiveis - posicao;
          if (aLer > nesteMes) aLer = nesteMes;
          const size_t bytes = (size_t)aLer * tamanho;
          const bool   leu =
              ficheiro.seek((uint32_t)(ARMAZENAMENTO_TAMANHO_DO_CABECALHO + posicao * tamanho), SeekSet) &&
              ficheiro.read(alvo, bytes) == bytes;
          if (!leu) {
            ficheiro.close();
            return false;
          }
        }
      }
      ficheiro.close();
    }

    lidos = (uint16_t)(lidos + nesteMes);
    utc += nesteMes * intervalo;
  }
  return true;
}

// ---------------------------------------------------------------------------
//  A escrita de um registo
// ---------------------------------------------------------------------------
//  Na tarefa, com a tranca dos ficheiros na mão.

//  O que enche os buracos: 0xFF, aos bocados de 256 B, para um mês criado a
//  meio não pedir um buffer do tamanho dele.
static uint8_t armazenamentoVazio[256];

//  Para a situação: a última escrita falhou, e a última gravação bem feita.
static bool    armazenamentoUltimaEscritaFalhou = false;
static int64_t armazenamentoUltimaGravacaoEmMs  = 0;   // 0 = nenhuma

static bool armazenamentoFalhou(EstadoArmazenamento& d, uint8_t familia, EtapaDaEscrita etapa) {
  d.escritasFalhadas.definir(d.escritasFalhadas.valor + 1);
  d.familiaDaUltimaFalha.definir((FamiliaDeRegisto)familia);
  d.etapaDaUltimaFalha.definir(etapa);
  d.ultimaFalhaEmMs.definir(agoraEmMs());
  armazenamentoUltimaEscritaFalhou = true;
  registarLog(LOG_FALHA, LOG_ESCRITA_FALHOU, (int32_t)familia * 100 + (int32_t)etapa);
  return false;
}

static bool armazenamentoEscreverRegisto(EstadoArmazenamento& d, const RegistoNaFila& registo) {
  const uint8_t familia   = registo.familia;
  const uint8_t tamanho   = ARMAZENAMENTO_FAMILIAS[familia].tamanhoDoRegisto;
  const int64_t intervalo = ARMAZENAMENTO_FAMILIAS[familia].intervaloEmSegundos;

  const int32_t indice  = armazenamentoIndiceDoUtc(registo.utc);
  const int64_t inicio  = armazenamentoInicioDoMes(indice);
  const int64_t posicao = (registo.utc - inicio) / intervalo;

  char nome[ARMAZENAMENTO_TAMANHO_DO_NOME];
  if (!armazenamentoNomeDoFicheiro(nome, sizeof(nome), familia, indice, false)) {
    return armazenamentoFalhou(d, familia, ETAPA_ABRIR);
  }

  uint8_t esperado[ARMAZENAMENTO_TAMANHO_DO_CABECALHO];
  armazenamentoMontarCabecalho(esperado, familia, inicio);

  // --- abrir o que existe, ou pô-lo de lado ---------------------------------
  File    ficheiro;
  int64_t tamanhoAtual = 0;
  bool    criado       = false;

  if (LittleFS.exists(nome)) {
    ficheiro = LittleFS.open(nome, "r+");
    if (!ficheiro) return armazenamentoFalhou(d, familia, ETAPA_ABRIR);
    tamanhoAtual = (int64_t)ficheiro.size();

    uint8_t    lido[ARMAZENAMENTO_TAMANHO_DO_CABECALHO];
    const bool bate = tamanhoAtual >= ARMAZENAMENTO_TAMANHO_DO_CABECALHO &&
                      ficheiro.read(lido, ARMAZENAMENTO_TAMANHO_DO_CABECALHO) ==
                          ARMAZENAMENTO_TAMANHO_DO_CABECALHO &&
                      armazenamentoCabecalhoBate(lido, esperado);

    if (!bate) {
      ficheiro.close();
      char quarentena[ARMAZENAMENTO_TAMANHO_DO_NOME];
      if (!armazenamentoNomeDoFicheiro(quarentena, sizeof(quarentena), familia, indice, true) ||
          !LittleFS.rename(nome, quarentena)) {
        return armazenamentoFalhou(d, familia, ETAPA_QUARENTENA);
      }
      //  Não é falha da escrita, que continua num ficheiro novo: diz-se, e
      //  segue-se.
      registarLog(LOG_AVISO, LOG_FICHEIRO_EM_QUARENTENA, armazenamentoValorDoMes(familia, indice, false));
      tamanhoAtual = 0;
    }
  }

  // --- ou criar ---------------------------------------------------------------
  if (!ficheiro) {
    ficheiro = LittleFS.open(nome, FILE_WRITE);
    if (!ficheiro) return armazenamentoFalhou(d, familia, ETAPA_CRIAR);
    if (ficheiro.write(esperado, ARMAZENAMENTO_TAMANHO_DO_CABECALHO) != ARMAZENAMENTO_TAMANHO_DO_CABECALHO) {
      ficheiro.close();
      LittleFS.remove(nome);
      return armazenamentoFalhou(d, familia, ETAPA_CRIAR);
    }
    //  O tamanho de um ficheiro acabado de escrever não se pede ao ficheiro:
    //  ainda não chegou ao sistema de ficheiros. Sabe-se: é o cabeçalho.
    tamanhoAtual = ARMAZENAMENTO_TAMANHO_DO_CABECALHO;
    criado       = true;
  }

  // --- encher até à posição ---------------------------------------------------
  //  Um resto que não chegue a registo inteiro conta como por escrever, e
  //  fica por baixo do enchimento.
  int64_t ocupadas = (tamanhoAtual - ARMAZENAMENTO_TAMANHO_DO_CABECALHO) / tamanho;
  if (ocupadas < 0) ocupadas = 0;

  if (posicao > ocupadas) {
    const int64_t emFalta = posicao - ocupadas;
    bool encheu = ficheiro.seek((uint32_t)(ARMAZENAMENTO_TAMANHO_DO_CABECALHO + ocupadas * tamanho), SeekSet);

    int64_t porEncher = emFalta * tamanho;
    while (encheu && porEncher > 0) {
      const size_t bocado = (porEncher > (int64_t)sizeof(armazenamentoVazio)) ? sizeof(armazenamentoVazio)
                                                                              : (size_t)porEncher;
      encheu = (ficheiro.write(armazenamentoVazio, bocado) == bocado);
      porEncher -= (int64_t)bocado;
    }
    if (!encheu) {
      ficheiro.close();
      return armazenamentoFalhou(d, familia, ETAPA_ENCHER);
    }
    d.posicoesPreenchidasSemDados.definir(d.posicoesPreenchidasSemDados.valor + (uint32_t)emFalta);
    registarLog(LOG_NOTA, LOG_POSICOES_SEM_DADOS, armazenamentoValorDasPosicoes(familia, emFalta));
  }

  // --- o registo ---------------------------------------------------------------
  if (!ficheiro.seek((uint32_t)(ARMAZENAMENTO_TAMANHO_DO_CABECALHO + posicao * tamanho), SeekSet)) {
    ficheiro.close();
    return armazenamentoFalhou(d, familia, ETAPA_POSICIONAR);
  }
  if (ficheiro.write(registo.bytes, tamanho) != tamanho) {
    ficheiro.close();
    return armazenamentoFalhou(d, familia, ETAPA_ESCREVER);
  }

  //  O fecho é o sync: é aqui que o registo fica a salvo. Não devolve erro
  //  nenhum, e por isso confere-se pelo tamanho, que só avança se o sync
  //  chegou ao fim.
  ficheiro.close();
  const int64_t minimo      = ARMAZENAMENTO_TAMANHO_DO_CABECALHO + (posicao + 1) * tamanho;
  File          conferencia = LittleFS.open(nome, FILE_READ);
  const int64_t final       = conferencia ? (int64_t)conferencia.size() : -1;
  if (conferencia) conferencia.close();
  if (final < minimo) return armazenamentoFalhou(d, familia, ETAPA_FECHAR);

  // --- correu bem ---------------------------------------------------------------
  const int64_t        agora = agoraEmMs();
  const DadosDaFamilia dados = armazenamentoDadosDaFamilia(d, familia);
  dados.ultimoRegistoEmUtc->definir(registo.utc);
  dados.ultimaGravacaoEmMs->definir(agora);
  dados.gravados->definir(dados.gravados->valorJaExisteFuncao() ? dados.gravados->valor + 1 : 1);
  armazenamentoUltimaGravacaoEmMs  = agora;
  armazenamentoUltimaEscritaFalhou = false;

  if (criado) {
    d.ficheirosCriados.definir(d.ficheirosCriados.valor + 1);
    registarLog(LOG_NOTA, LOG_FICHEIRO_CRIADO, armazenamentoValorDoMes(familia, indice, false));
  }
  return true;
}

// ---------------------------------------------------------------------------
//  O inventário: o espaço e a pasta
// ---------------------------------------------------------------------------

//  Em décimas de %: a mesma conta para o 7006 e para a lista dos ficheiros.
static uint16_t armazenamentoPercentagemLivre(uint32_t livre, uint32_t total) {
  return (uint16_t)(((uint64_t)livre * 1000ULL + total / 2) / total);
}

static void armazenamentoMedirEspaco(EstadoArmazenamento& d) {
  const uint32_t total   = (uint32_t)LittleFS.totalBytes();
  const uint32_t ocupado = (uint32_t)LittleFS.usedBytes();
  const uint32_t livre   = (ocupado < total) ? total - ocupado : 0;

  d.flashTotal.definir(total);
  d.flashLivre.definir(livre);
  d.flashReserva.definir(armazenamentoReservaPara(total));
  if (total > 0) {
    d.flashLivrePercentagem.definir(armazenamentoPercentagemLivre(livre, total));
  } else {
    d.flashLivrePercentagem.semValor();
  }
  d.espacoMedidoEmMs.definir(agoraEmMs());
}

static bool armazenamentoAbaixoDaReserva(const EstadoArmazenamento& d) {
  return d.flashLivre.valor < d.flashReserva.valor;
}

//  Uma passagem pela pasta: por família, o mês bom mais recente e o mais
//  antigo e quantos são; a quarentena mais antiga de todas, e quantas.
struct InventarioDaPasta {
  int32_t  maisRecente[NUMERO_DE_FAMILIAS_DE_REGISTO];   // -1 = nenhum
  int32_t  maisAntigo[NUMERO_DE_FAMILIAS_DE_REGISTO];
  uint16_t meses[NUMERO_DE_FAMILIAS_DE_REGISTO];
  int32_t  quarentenaMaisAntiga;                        // -1 = nenhuma
  uint8_t  familiaDaQuarentenaMaisAntiga;
  uint16_t quarentenas;
};

static bool armazenamentoInventariar(InventarioDaPasta& inv) {
  for (uint8_t f = 0; f < NUMERO_DE_FAMILIAS_DE_REGISTO; f++) {
    inv.maisRecente[f] = -1;
    inv.maisAntigo[f]  = -1;
    inv.meses[f]       = 0;
  }
  inv.quarentenaMaisAntiga          = -1;
  inv.familiaDaQuarentenaMaisAntiga = 0;
  inv.quarentenas                   = 0;

  File pasta = LittleFS.open("/");
  if (!pasta) return false;
  File entrada = pasta.openNextFile();
  while (entrada) {
    uint8_t f          = 0;
    int32_t indice     = 0;
    bool    quarentena = false;
    if (!entrada.isDirectory() && armazenamentoInterpretarNome(entrada.name(), f, indice, quarentena)) {
      if (quarentena) {
        if (inv.quarentenaMaisAntiga < 0 || indice < inv.quarentenaMaisAntiga) {
          inv.quarentenaMaisAntiga          = indice;
          inv.familiaDaQuarentenaMaisAntiga = f;
        }
        if (inv.quarentenas < 0xFFFF) inv.quarentenas++;
      } else {
        if (inv.maisRecente[f] < 0 || indice > inv.maisRecente[f]) inv.maisRecente[f] = indice;
        if (inv.maisAntigo[f] < 0 || indice < inv.maisAntigo[f]) inv.maisAntigo[f] = indice;
        if (inv.meses[f] < 0xFFFF) inv.meses[f]++;
      }
    }
    entrada.close();
    entrada = pasta.openNextFile();
  }
  pasta.close();
  return true;
}

static void armazenamentoPublicarInventario(EstadoArmazenamento& d, const InventarioDaPasta& inv) {
  for (uint8_t f = 0; f < NUMERO_DE_FAMILIAS_DE_REGISTO; f++) {
    const DadosDaFamilia dados = armazenamentoDadosDaFamilia(d, f);
    dados.meses->definir(inv.meses[f]);
    if (inv.maisAntigo[f] >= 0) dados.mesMaisAntigoEmUtc->definir(armazenamentoInicioDoMes(inv.maisAntigo[f]));
    else                        dados.mesMaisAntigoEmUtc->semValor();
  }
  d.ficheirosEmQuarentena.definir(inv.quarentenas);
}

static bool armazenamentoApagarDeDados(uint8_t familia, int32_t indice, bool quarentena) {
  char nome[ARMAZENAMENTO_TAMANHO_DO_NOME];
  if (!armazenamentoNomeDoFicheiro(nome, sizeof(nome), familia, indice, quarentena)) return false;
  return LittleFS.remove(nome);
}

//  Por idade, só as quarentenas. A referência de cada família é o mês mais
//  recente dela, bom ou de quarentena. Primeiro recolhem-se, depois
//  apagam-se: apagar a meio da listagem de uma pasta é pedir para saltar
//  entradas.
static void armazenamentoExpirar(EstadoArmazenamento& d, const InventarioDaPasta& inv) {
  int32_t referencia[NUMERO_DE_FAMILIAS_DE_REGISTO];
  for (uint8_t f = 0; f < NUMERO_DE_FAMILIAS_DE_REGISTO; f++) referencia[f] = inv.maisRecente[f];

  struct Velho {
    uint8_t familia;
    int32_t indice;
    bool    quarentena;
  };
  Velho   velhos[ARMAZENAMENTO_MAXIMO_APAGADOS_POR_PASSAGEM];
  uint8_t quantos = 0;

  File pasta = LittleFS.open("/");
  if (!pasta) return;
  File entrada = pasta.openNextFile();
  while (entrada && quantos < ARMAZENAMENTO_MAXIMO_APAGADOS_POR_PASSAGEM) {
    uint8_t f          = 0;
    int32_t indice     = 0;
    bool    quarentena = false;
    if (!entrada.isDirectory() && armazenamentoInterpretarNome(entrada.name(), f, indice, quarentena)) {
      int32_t ref = referencia[f];
      if (quarentena && indice > ref) ref = indice;   // sem mês bom, conta a própria quarentena
      if (quarentena && indice < ref - ARMAZENAMENTO_MESES_DA_QUARENTENA) {
        velhos[quantos++] = {f, indice, quarentena};
      }
    }
    entrada.close();
    entrada = pasta.openNextFile();
  }
  pasta.close();

  for (uint8_t i = 0; i < quantos; i++) {
    if (!armazenamentoApagarDeDados(velhos[i].familia, velhos[i].indice, velhos[i].quarentena)) continue;
    d.ficheirosApagadosPorIdade.definir(d.ficheirosApagadosPorIdade.valor + 1);
    registarLog(LOG_NOTA, LOG_FICHEIRO_APAGADO_POR_IDADE,
                armazenamentoValorDoMes(velhos[i].familia, velhos[i].indice, velhos[i].quarentena));
  }
}

//  O mundo para a rotação: por apurar, ou o monofásico ou o trifásico.
static const int8_t ARMAZENAMENTO_MUNDO_POR_APURAR = -1;
static const int8_t ARMAZENAMENTO_MUNDO_MONO       = 0;
static const int8_t ARMAZENAMENTO_MUNDO_TRI        = 1;

static bool armazenamentoDoMundoAtual(uint8_t familia, int8_t mundo) {
  const uint8_t daFamilia = ARMAZENAMENTO_FAMILIAS[familia].mundo;
  if (daFamilia == ARMAZENAMENTO_DOS_DOIS_MUNDOS || mundo == ARMAZENAMENTO_MUNDO_POR_APURAR) return true;
  return (daFamilia == ARMAZENAMENTO_SO_TRI) == (mundo == ARMAZENAMENTO_MUNDO_TRI);
}

//  O que sai por espaço, pela ordem de "O ESPAÇO", em cima. Falso sem nada
//  que se possa apagar.
static bool armazenamentoEscolherPorEspaco(const InventarioDaPasta& inv, int8_t mundo,
                                           int16_t& escolhida, int32_t& indice, bool& quarentena) {
  escolhida  = -1;
  indice     = 0;
  quarentena = false;

  //  1. O mais antigo fora do mínimo. Com a mesma idade, sai antes o rotativo.
  for (uint8_t f = 0; f < NUMERO_DE_FAMILIAS_DE_REGISTO; f++) {
    if (inv.maisAntigo[f] < 0) continue;
    const bool doMundo = armazenamentoDoMundoAtual(f, mundo);
    if (doMundo && inv.maisAntigo[f] >= inv.maisRecente[f]) continue;   // só o mais recente
    const bool foraDoMinimo = !doMundo ||
        inv.maisAntigo[f] <= inv.maisRecente[f] - ARMAZENAMENTO_FAMILIAS[f].mesesMinimos;
    if (!foraDoMinimo) continue;
    if (escolhida < 0 || inv.maisAntigo[f] < indice ||
        (inv.maisAntigo[f] == indice && escolhida == FAMILIA_ENERGIA)) {
      escolhida = f;
      indice    = inv.maisAntigo[f];
    }
  }
  if (escolhida >= 0) return true;

  //  2. O energia abaixo do mínimo.
  if (inv.maisAntigo[FAMILIA_ENERGIA] >= 0 &&
      inv.maisAntigo[FAMILIA_ENERGIA] < inv.maisRecente[FAMILIA_ENERGIA]) {
    escolhida = FAMILIA_ENERGIA;
    indice    = inv.maisAntigo[FAMILIA_ENERGIA];
    return true;
  }

  //  3. As quarentenas, antes dos dois meses.
  if (inv.quarentenaMaisAntiga >= 0) {
    escolhida  = inv.familiaDaQuarentenaMaisAntiga;
    indice     = inv.quarentenaMaisAntiga;
    quarentena = true;
    return true;
  }

  //  4. Os rotativos abaixo do mínimo, o mais antigo de todos.
  for (uint8_t f = 0; f < NUMERO_DE_FAMILIAS_DE_REGISTO; f++) {
    if (f == FAMILIA_ENERGIA) continue;
    if (inv.maisAntigo[f] < 0 || inv.maisAntigo[f] >= inv.maisRecente[f]) continue;
    if (escolhida < 0 || inv.maisAntigo[f] < indice) {
      escolhida = f;
      indice    = inv.maisAntigo[f];
    }
  }
  return escolhida >= 0;
}

//  Por espaço: abaixo da reserva, apaga-se um ficheiro e mede-se outra vez.
//  Sem nada que se possa apagar, fica-se abaixo da reserva e diz-se na
//  situação; continua a gravar-se enquanto houver onde.
static void armazenamentoCopiarMundo(const EstadoSondagemMundo& e, void* contexto) {
  int8_t& mundo = *static_cast<int8_t*>(contexto);
  if (!e.mundoApurado.valorJaExisteFuncao() || !e.mundoApurado.valor || !e.numeroDeFases.valorJaExisteFuncao()) {
    mundo = ARMAZENAMENTO_MUNDO_POR_APURAR;
  } else {
    mundo = e.numeroDeFases.valor == FASES_TRIFASICO ? ARMAZENAMENTO_MUNDO_TRI : ARMAZENAMENTO_MUNDO_MONO;
  }
}

static void armazenamentoRodarPorEspaco(EstadoArmazenamento& d) {
  int8_t mundo = ARMAZENAMENTO_MUNDO_POR_APURAR;
  sondagemMundoConsultar(armazenamentoCopiarMundo, &mundo);

  for (uint8_t volta = 0; volta < ARMAZENAMENTO_MAXIMO_APAGADOS_POR_ESPACO; volta++) {
    if (!armazenamentoAbaixoDaReserva(d)) return;

    InventarioDaPasta inv;
    if (!armazenamentoInventariar(inv)) return;

    int16_t escolhida  = -1;
    int32_t indice     = 0;
    bool    quarentena = false;
    if (!armazenamentoEscolherPorEspaco(inv, mundo, escolhida, indice, quarentena)) return;
    if (!armazenamentoApagarDeDados((uint8_t)escolhida, indice, quarentena)) return;

    d.ficheirosApagadosPorEspaco.definir(d.ficheirosApagadosPorEspaco.valor + 1);
    registarLog(LOG_AVISO, LOG_FICHEIRO_APAGADO_POR_ESPACO,
                armazenamentoValorDoMes((uint8_t)escolhida, indice, quarentena));
    armazenamentoMedirEspaco(d);
  }
}

//  Tudo o que se faz de minuto a minuto, com a tranca dos ficheiros.
static void armazenamentoInventarioCompleto(EstadoArmazenamento& d) {
  if (!armazenamentoTrancar()) return;
  armazenamentoMedirEspaco(d);

  InventarioDaPasta inv;
  if (armazenamentoInventariar(inv)) armazenamentoExpirar(d, inv);
  armazenamentoMedirEspaco(d);
  armazenamentoRodarPorEspaco(d);

  if (armazenamentoInventariar(inv)) armazenamentoPublicarInventario(d, inv);
  d.abaixoDaReserva.definir(armazenamentoAbaixoDaReserva(d));
  armazenamentoDestrancar();
}

//  Os temporários de uma gravação atómica cortada a meio nunca servem para
//  nada. Só na montagem: depois dela, um temporário pode ser de uma gravação
//  em curso.
static void armazenamentoApagarTemporarios() {
  char    nomes[ARMAZENAMENTO_MAXIMO_APAGADOS_POR_PASSAGEM][ARMAZENAMENTO_TAMANHO_DO_NOME];
  uint8_t quantos = 0;

  File pasta = LittleFS.open("/");
  if (!pasta) return;
  File entrada = pasta.openNextFile();
  while (entrada && quantos < ARMAZENAMENTO_MAXIMO_APAGADOS_POR_PASSAGEM) {
    if (!entrada.isDirectory() && armazenamentoETemporario(entrada.name())) {
      snprintf(nomes[quantos], sizeof(nomes[quantos]), "/%s", entrada.name());
      quantos++;
    }
    entrada.close();
    entrada = pasta.openNextFile();
  }
  pasta.close();

  uint8_t apagados = 0;
  for (uint8_t i = 0; i < quantos; i++) {
    if (LittleFS.remove(nomes[i])) apagados++;
  }
  if (apagados > 0) registarLog(LOG_NOTA, LOG_TEMPORARIOS_APAGADOS, apagados);
}

// ---------------------------------------------------------------------------
//  Publicar
// ---------------------------------------------------------------------------

static void armazenamentoDefinirSituacao(EstadoArmazenamento& d, int64_t agora) {
  if (!armazenamentoMontagemDecidida()) {
    d.situacaoDoArmazenamento.semValor();
  } else if (!armazenamentoMontada) {
    d.situacaoDoArmazenamento.definir(ARMAZENAMENTO_SEM_FLASH);
  } else if (armazenamentoUltimaEscritaFalhou) {
    d.situacaoDoArmazenamento.definir(ARMAZENAMENTO_ESCRITA_FALHOU);
  } else if (d.abaixoDaReserva.valorJaExisteFuncao() && d.abaixoDaReserva.valor) {
    d.situacaoDoArmazenamento.definir(ARMAZENAMENTO_SEM_ESPACO);
  } else if (armazenamentoUltimaGravacaoEmMs == 0 ||
             (agora - armazenamentoUltimaGravacaoEmMs) > ARMAZENAMENTO_SILENCIO_MS) {
    d.situacaoDoArmazenamento.definir(ARMAZENAMENTO_SEM_REGISTOS);
  } else {
    d.situacaoDoArmazenamento.definir(ARMAZENAMENTO_A_GRAVAR);
  }
}

static void armazenamentoPublicar(EstadoArmazenamento& d) {
  const int64_t agora = agoraEmMs();
  d.montagemDaFlash.definir(armazenamentoFase);
  armazenamentoDefinirSituacao(d, agora);

  d.registosNaFila.definir((armazenamentoFila != nullptr) ? (uint16_t)uxQueueMessagesWaiting(armazenamentoFila) : 0);
  d.registosDescartadosComAFilaCheia.definir(armazenamentoLerContador(armazenamentoDescartados));
  d.registosRecusados.definir(armazenamentoLerContador(armazenamentoRecusados));

  d.pilhaMinimaLivre.definir(pilhaMinimaLivreDestaTarefa());
  d.pilhaTotal.definir(PILHA_DO_ARMAZENAMENTO);
  d.cadenciaMs.definir(ARMAZENAMENTO_CADENCIA_MS);
  d.estadoAtualizadoEmMs.definir(agora);

  estadoDaTarefa.publicar(d);
}

// ---------------------------------------------------------------------------
//  A montagem
// ---------------------------------------------------------------------------

static void armazenamentoMudarDeFase(EstadoArmazenamento& d, MontagemDaFlash fase) {
  armazenamentoFase = fase;
  armazenamentoPublicar(d);
}

static void armazenamentoPausa() { vTaskDelay(pdMS_TO_TICKS(ARMAZENAMENTO_PAUSA_ENTRE_TENTATIVAS_MS)); }

//  Formata, até três vezes. Antes, diz que vai formatar e dá tempo ao ecrã.
//  Precisa de um begin() feito antes, tenha montado ou não (ver em cima), e
//  deixa a flash desmontada.
static bool armazenamentoFormatar(EstadoArmazenamento& d, uint8_t motivo) {
  armazenamentoMudarDeFase(d, MONTAGEM_A_FORMATAR);
  vTaskDelay(pdMS_TO_TICKS(ARMAZENAMENTO_ESPERA_ANTES_DE_FORMATAR_MS));

  for (uint8_t tentativa = 1; tentativa <= ARMAZENAMENTO_TENTATIVAS_DA_MONTAGEM; tentativa++) {
    const int64_t inicio = agoraEmMs();
    if (LittleFS.format()) {
      LittleFS.end();
      //  O valor diz quanto demorou, em décimas de segundo: é o que o ecrã
      //  tem de cobrir.
      registarLog(LOG_AVISO, LOG_FLASH_FORMATADA,
                  (int32_t)motivo * 100000 + (int32_t)((agoraEmMs() - inicio) / 100));
      return true;
    }
    registarLog(LOG_FALHA, LOG_FORMATACAO_FALHOU, (int32_t)motivo * 10 + tentativa);
    armazenamentoPausa();
  }
  LittleFS.end();
  return false;
}

//  Montar até três vezes. O valor do log da falha diz a tentativa, e mais dez
//  depois de formatar.
static bool armazenamentoTentarMontar(uint8_t depoisDeFormatar) {
  for (uint8_t tentativa = 1; tentativa <= ARMAZENAMENTO_TENTATIVAS_DA_MONTAGEM; tentativa++) {
    if (LittleFS.begin(false)) return true;
    registarLog(LOG_AVISO, LOG_MONTAGEM_FALHOU, (int32_t)depoisDeFormatar * 10 + tentativa);
    armazenamentoPausa();
  }
  return false;
}

static void armazenamentoMontar(EstadoArmazenamento& d) {
  bool formatou = false;

  //  A reposição total formata antes da montagem normal.
  if (configuracaoAmbitoDoArranque() == REPOR_TUDO) {
    LittleFS.begin(false);
    formatou = armazenamentoFormatar(d, ARMAZENAMENTO_FORMATACAO_A_PEDIDO);
    armazenamentoFormatacaoFalhou = !formatou;
    d.formatacaoDaReposicaoFalhou.definir(!formatou);
    armazenamentoMudarDeFase(d, MONTAGEM_A_MONTAR);
  }

  bool montou = armazenamentoTentarMontar(0);

  //  Não montou: ou é a primeira vez, ou está estragada. Formatar é a única
  //  saída, e é preferível a ficar sem sítio nenhum para gravar.
  if (!montou) {
    if (armazenamentoFormatar(d, ARMAZENAMENTO_FORMATACAO_POR_NAO_MONTAR)) {
      formatou = true;
      armazenamentoMudarDeFase(d, MONTAGEM_A_MONTAR);
      montou = armazenamentoTentarMontar(1);
    }
  }

  if (!montou) {
    registarLog(LOG_FALHA, LOG_SEM_FLASH, 0);
    armazenamentoMudarDeFase(d, MONTAGEM_FALHOU);
    return;
  }

  //  Antes de decidir: enquanto ninguém mais tem a flash.
  armazenamentoApagarTemporarios();
  armazenamentoMontada = true;
  armazenamentoInventarioCompleto(d);
  armazenamentoMudarDeFase(d, formatou ? MONTAGEM_FEITA_DEPOIS_DE_FORMATAR : MONTAGEM_FEITA);
}

// ---------------------------------------------------------------------------
//  Os descartes, nos logs
// ---------------------------------------------------------------------------
//  Só as transições: um episódio começa no primeiro descarte e acaba quando a
//  fila esvazia, com o total perdido.

static uint32_t armazenamentoDescartesVistos      = 0;
static uint32_t armazenamentoDescartesNoInicio    = 0;
static bool     armazenamentoEmEpisodioDeDescarte = false;

static void armazenamentoVigiarDescartes() {
  const uint32_t descartados = armazenamentoLerContador(armazenamentoDescartados);

  if (descartados != armazenamentoDescartesVistos) {
    if (!armazenamentoEmEpisodioDeDescarte) {
      armazenamentoEmEpisodioDeDescarte = true;
      armazenamentoDescartesNoInicio    = armazenamentoDescartesVistos;
      registarLog(LOG_AVISO, LOG_REGISTOS_DESCARTADOS, (int32_t)LUGARES_DA_FILA_DO_ARMAZENAMENTO);
    }
    armazenamentoDescartesVistos = descartados;
  }

  if (armazenamentoEmEpisodioDeDescarte && armazenamentoFila != nullptr &&
      uxQueueMessagesWaiting(armazenamentoFila) == 0) {
    armazenamentoEmEpisodioDeDescarte = false;
    registarLog(LOG_AVISO, LOG_DESCARTES_TERMINARAM,
                (int32_t)(armazenamentoDescartesVistos - armazenamentoDescartesNoInicio));
  }
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void armazenamentoTarefa(void* /*parametro*/) {
  EstadoArmazenamento& d = armazenamentoTrabalho;

  armazenamentoMontar(d);
  int64_t ultimoInventario = agoraEmMs();

  for (;;) {
    //  Espreita primeiro e só depois tira: entre as duas, a fila não está
    //  vazia; depois de tirar, há um registo na mão. O "já salvei" nunca
    //  apanha um registo a meio do caminho. O que se tira pode não ser o que
    //  se espreitou — com a fila cheia, quem entrega pode tê-lo descartado
    //  entretanto. Escreve-se o que se tirou.
    RegistoNaFila registo;
    if (armazenamentoFila == nullptr) {
      vTaskDelay(pdMS_TO_TICKS(ARMAZENAMENTO_CADENCIA_MS));
    } else if (xQueuePeek(armazenamentoFila, &registo, pdMS_TO_TICKS(ARMAZENAMENTO_CADENCIA_MS)) == pdTRUE) {
      const uint16_t naFila = (uint16_t)uxQueueMessagesWaiting(armazenamentoFila);
      if (naFila > d.maximoDeRegistosNaFila.valor) d.maximoDeRegistosNaFila.definir(naFila);

      armazenamentoAEscrever = true;
      if (xQueueReceive(armazenamentoFila, &registo, 0) == pdTRUE) {
        if (armazenamentoTrancar()) {
          armazenamentoEscreverRegisto(d, registo);
          armazenamentoDestrancar();
        } else {
          //  Entrou na fila antes de a montagem falhar.
          armazenamentoRecusar(registo.familia, ARMAZENAMENTO_RECUSA_SEM_FLASH);
        }
      }
      armazenamentoAEscrever = false;
    }

    armazenamentoVigiarDescartes();

    const int64_t agora = agoraEmMs();
    if (armazenamentoMontada && (agora - ultimoInventario) >= ARMAZENAMENTO_PERIODO_DO_INVENTARIO_MS) {
      armazenamentoInventarioCompleto(d);
      ultimoInventario = agora;
    }

    armazenamentoPublicar(d);
  }
}

// ---------------------------------------------------------------------------
//  A pasta: a lista e o espaço
// ---------------------------------------------------------------------------
//  Sem tranca, como o resto da leitura: um ficheiro apagado entretanto pode
//  faltar ou sobrar, o que numa listagem não tem importância. LISTA TODOS, a
//  configuração incluída: o nome e o tamanho não são segredo, e ver um
//  temporário esquecido ou uma quarentena é diagnóstico.

bool armazenamentoListarFicheiros(FicheiroDaFlash* destino, uint16_t capacidade, uint16_t& quantos,
                                  uint16_t& total, EspacoDaFlash& espaco) {
  quantos = 0;
  total   = 0;
  espaco  = {};
  if (!armazenamentoMontada) return false;

  espaco.total = (uint32_t)LittleFS.totalBytes();
  const uint32_t ocupado = (uint32_t)LittleFS.usedBytes();
  espaco.livre = (ocupado < espaco.total) ? espaco.total - ocupado : 0;
  espaco.livrePercentagem = (espaco.total > 0) ? armazenamentoPercentagemLivre(espaco.livre, espaco.total) : 0;

  File pasta = LittleFS.open("/");
  if (pasta && pasta.isDirectory()) {
    File entrada = pasta.openNextFile();
    while (entrada) {
      if (!entrada.isDirectory()) {
        if (destino != nullptr && quantos < capacidade) {
          snprintf(destino[quantos].nome, sizeof(destino[quantos].nome), "%s", entrada.name());
          destino[quantos].tamanho = (uint32_t)entrada.size();
          quantos++;
        }
        total++;
      }
      entrada.close();
      entrada = pasta.openNextFile();
    }
  }
  if (pasta) pasta.close();
  return true;
}

// ---------------------------------------------------------------------------
//  O comando ficheiros da consola
// ---------------------------------------------------------------------------

static const uint16_t ARMAZENAMENTO_MAXIMO_DA_LISTA = 160;

static FicheiroDaFlash* armazenamentoReservarLista() {
  const size_t bytes = sizeof(FicheiroDaFlash) * ARMAZENAMENTO_MAXIMO_DA_LISTA;
  void*        lista = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (lista == nullptr) lista = heap_caps_malloc(bytes, MALLOC_CAP_8BIT);
  return static_cast<FicheiroDaFlash*>(lista);
}

//  O texto da lista, o mesmo na consola e na rota (formato=texto).
static void armazenamentoFicheirosEmTexto(Print& saida) {
  if (!armazenamentoMontada) {
    saida.printf("sem flash: %s\n", opcaoDoValor(&LISTA_DE_MontagemDaFlash, armazenamentoFase)->rotulo);
    return;
  }
  FicheiroDaFlash* lista = armazenamentoReservarLista();
  if (lista == nullptr) {
    saida.println("erro: sem memória para a lista");
    return;
  }
  uint16_t      quantos = 0;
  uint16_t      total   = 0;
  EspacoDaFlash espaco;
  armazenamentoListarFicheiros(lista, ARMAZENAMENTO_MAXIMO_DA_LISTA, quantos, total, espaco);

  uint64_t bytes = 0;
  for (uint16_t i = 0; i < quantos; i++) {
    saida.printf("  %-40s %10lu B\n", lista[i].nome, (unsigned long)lista[i].tamanho);
    bytes += lista[i].tamanho;
  }
  if (total > quantos) saida.printf("  (e mais %u, que não couberam na lista)\n", (unsigned)(total - quantos));
  saida.printf("  %u ficheiros, %llu B; livre %lu de %lu B (%u.%u %%)\n", (unsigned)total,
               (unsigned long long)bytes, (unsigned long)espaco.livre, (unsigned long)espaco.total,
               (unsigned)(espaco.livrePercentagem / 10), (unsigned)(espaco.livrePercentagem % 10));
  heap_caps_free(lista);
}

static void armazenamentoComandoFicheiros(char** /*argumentos*/, uint8_t /*quantos*/) {
  armazenamentoFicheirosEmTexto(Serial);
}

// ---------------------------------------------------------------------------
//  As rotas
// ---------------------------------------------------------------------------

//  /api/ficheiros: a mesma lista, em JSON.
static const ArgumentoDaRota ARMAZENAMENTO_ARGUMENTOS_DE_FICHEIROS[] = {
    {"formato", "json|texto", "json (por omissão), ou o texto do comando ficheiros, para ler no browser"}};

static void armazenamentoRotaFicheiros(const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  const char* formato = pedido.parametro("formato");
  if (formato != nullptr && strcmp(formato, "texto") == 0) {
    resposta.comecar(200, "text/plain; charset=utf-8", -1, nullptr);
    TextoDaRota saida(resposta);
    armazenamentoFicheirosEmTexto(saida);
    return;
  }
  if (formato != nullptr && strcmp(formato, "json") != 0) {
    resposta.erroDoArgumento("formato", formato, "json|texto");
    return;
  }
  if (!armazenamentoMontada) {
    resposta.erro(503, opcaoDoValor(&LISTA_DE_MontagemDaFlash, armazenamentoFase)->rotulo);
    return;
  }
  FicheiroDaFlash* lista = armazenamentoReservarLista();
  if (lista == nullptr) {
    resposta.erro(503, "sem memória para a lista");
    return;
  }
  uint16_t      quantos = 0;
  uint16_t      total   = 0;
  EspacoDaFlash espaco;
  armazenamentoListarFicheiros(lista, ARMAZENAMENTO_MAXIMO_DA_LISTA, quantos, total, espaco);

  EscritorJson json(resposta);
  json.abrirObjeto();
  json.abrirLista("ficheiros");
  uint64_t bytes = 0;
  for (uint16_t i = 0; i < quantos; i++) {
    json.abrirObjeto();
    json.texto("nome", lista[i].nome);
    json.inteiro("tamanho", lista[i].tamanho);
    json.fecharObjeto();
    bytes += lista[i].tamanho;
  }
  json.fecharLista();
  json.inteiro("numeroDeFicheiros", total);
  json.booleano("listaCompleta", total == quantos);
  json.inteiro("bytesNosFicheiros", (int64_t)bytes);
  json.inteiro("flashTotal", espaco.total);
  json.inteiro("flashLivre", espaco.livre);
  json.inteiro("flashLivrePercentagem", espaco.livrePercentagem);   // em décimas de %, como o 7006
  char texto[16];
  snprintf(texto, sizeof(texto), "%u.%u %%", (unsigned)(espaco.livrePercentagem / 10),
           (unsigned)(espaco.livrePercentagem % 10));
  json.texto("flashLivreTexto", texto);
  json.fecharObjeto();
  heap_caps_free(lista);
}

//  O que o /api/descarregar deixa sair tal como está: os registos (e as
//  quarentenas deles), os ficheiros dos logs, a tabela da ERSE, o da ota, os
//  dos tarifários e o do fantasma. Os
//  temporários não. Os da configuração vão pela configuracao, ofuscados.
static bool armazenamentoComecaPor(const char* nome, const char* prefixo) {
  const size_t n = strlen(prefixo);
  return strncmp(nome, prefixo, n) == 0 && nome[n] == '-';
}

static bool armazenamentoPodeSairCru(const char* nome) {
  if (nome[0] == '/') nome++;
  const size_t n = strlen(nome);
  const size_t s = strlen(SUFIXO_DO_TEMPORARIO);
  if (n >= s && strcmp(nome + n - s, SUFIXO_DO_TEMPORARIO) == 0) return false;
  if (strcmp(nome, FICHEIRO_DA_TABELA_ERSE + 1) == 0) return true;
  if (strcmp(nome, FICHEIRO_DA_OTA + 1) == 0) return true;
  if (strcmp(nome, FICHEIRO_DOS_TARIFARIOS_LOCAIS + 1) == 0) return true;
  if (strcmp(nome, FICHEIRO_DOS_TARIFARIOS_REMOTOS + 1) == 0) return true;
  if (strcmp(nome, FICHEIRO_DO_FANTASMA + 1) == 0) return true;
  if (armazenamentoComecaPor(nome, PREFIXO_LOGS)) return true;
  for (uint8_t f = 0; f < NUMERO_DE_FAMILIAS_DE_REGISTO; f++) {
    if (armazenamentoComecaPor(nome, ARMAZENAMENTO_FAMILIAS[f].prefixo)) return true;
  }
  return false;
}

static bool armazenamentoEDaConfiguracao(const char* nome) {
  //  "/configuracao.json" e tudo o que nasça dele: o temporário, uma
  //  quarentena futura. A regra é a mesma para todos.
  const char* base = FICHEIRO_DE_CONFIGURACAO + 1;           // "configuracao.json"
  const char* ponto = strchr(base, '.');
  const size_t n = (ponto != nullptr) ? (size_t)(ponto - base) : strlen(base);
  if (nome[0] == '/') nome++;
  return strncmp(nome, base, n) == 0;
}

static const size_t ARMAZENAMENTO_TAMANHO_DO_PEDACO = 16384;

static uint8_t* armazenamentoReservarPedaco() {
  return (uint8_t*)heap_caps_malloc(ARMAZENAMENTO_TAMANHO_DO_PEDACO, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

//  /api/descarregar?nome=energia-2026-11.bin — o ficheiro inteiro e cru.
//
//  O TAMANHO FIXA-SE NO PRIMEIRO PEDAÇO: o mês corrente cresce enquanto se
//  descarrega, e quem descarrega recebe o ficheiro como estava ao começar. É
//  esse tamanho que vai no Content-Length.
static void armazenamentoRotaDescarregar(const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  const char* nomePedido = pedido.parametro("nome");
  if (nomePedido == nullptr || nomePedido[0] == '\0') {
    resposta.erro(400, "falta nome=ficheiro, como nome=energia-2026-11.bin (a lista está em /api/ficheiros)");
    return;
  }
  char nome[64];
  snprintf(nome, sizeof(nome), "%s%s", nomePedido[0] == '/' ? "" : "/", nomePedido);
  if (strchr(nome + 1, '/') != nullptr || strstr(nome, "..") != nullptr) {
    resposta.erro(400, "nome: só ficheiros da raiz");
    return;
  }
  const char* formato = pedido.parametro("formato");
  const char* origem  = pedido.parametro("origem");
  const bool  emTexto = (formato != nullptr && strcmp(formato, "texto") == 0);
  if (formato != nullptr && !emTexto && strcmp(formato, "bin") != 0) {
    resposta.erroDoArgumento("formato", formato, "bin|texto");
    return;
  }
  const bool doCodigo = (origem != nullptr && strcmp(origem, "codigo") == 0);
  if (origem != nullptr && !doCodigo && strcmp(origem, "flash") != 0) {
    resposta.erroDoArgumento("origem", origem, "flash|codigo");
    return;
  }
  if (origem != nullptr && strcmp(nome, FICHEIRO_DA_TABELA_ERSE) != 0) {
    resposta.erro(400, "a origem só se aplica à tabela_erse.json");
    return;
  }
  if (doCodigo) {
    //  A tabela do firmware não é um ficheiro da flash: vem da erse.
    const char* texto   = nullptr;
    size_t      tamanho = 0;
    erseTabelaDoCodigo(texto, tamanho);
    resposta.comecar(200, "application/json; charset=utf-8", (int64_t)tamanho, FICHEIRO_DA_TABELA_ERSE);
    resposta.escrever(texto, tamanho);
    return;
  }
  if (emTexto) {
    logsDescarregarEmTexto(nome, resposta);   // é a logs a dona do formato
    return;
  }
  if (armazenamentoEDaConfiguracao(nome)) {
    configuracaoDescarregar(nome, pedido.canalDeConfiguracao, resposta);
    return;
  }
  if (!armazenamentoPodeSairCru(nome)) {
    resposta.erro(403, "só ficheiros de registos, de logs, a tabela da ERSE, o da ota, os dos tarifários, o do fantasma e a configuração");
    return;
  }

  uint8_t* pedaco = armazenamentoReservarPedaco();
  if (pedaco == nullptr) {
    resposta.erro(503, "sem memória para o pedaço");
    return;
  }

  bool     primeiro     = true;
  uint32_t deslocamento = 0;
  uint32_t tamanho      = 0;
  while (primeiro || deslocamento < tamanho) {
    size_t   lidos        = 0;
    uint32_t tamanhoAgora = 0;
    if (!armazenamentoLerPedaco(nome, deslocamento, pedaco, ARMAZENAMENTO_TAMANHO_DO_PEDACO, lidos, tamanhoAgora)) {
      if (primeiro) resposta.erro(404, "ficheiro inexistente, ou flash por montar");
      else          resposta.interromper();
      break;
    }
    if (primeiro) {
      primeiro = false;
      tamanho  = tamanhoAgora;
      const size_t n    = strlen(nome);
      const bool   json = (n > 5 && strcmp(nome + n - 5, ".json") == 0);
      resposta.comecar(200, json ? "application/json; charset=utf-8" : "application/octet-stream",
                       (int64_t)tamanho, nome);
      if (tamanho == 0) break;
    }
    //  O que cresceu depois do primeiro pedaço não se envia.
    const uint32_t emFalta = tamanho - deslocamento;
    if (lidos > emFalta) lidos = emFalta;
    if (lidos == 0) {
      resposta.interromper();   // o ficheiro encolheu a meio
      break;
    }
    resposta.escrever(pedaco, lidos);
    if (resposta.interrompida()) break;
    deslocamento += (uint32_t)lidos;
  }
  heap_caps_free(pedaco);
}

static const ArgumentoDaRota ARMAZENAMENTO_ARGUMENTOS_DE_DESCARREGAR[] = {
    {"nome", "energia-2026-11.bin", "o ficheiro, da lista do /api/ficheiros"},
    {"formato", "bin|texto", "num ficheiro dos logs, texto dá-o traduzido, com as linhas da consola (logs-NNNNNN.txt)"},
    {"origem", "flash|codigo", "na tabela_erse.json: a gravada na flash (por omissão) ou a do código do firmware"}};

//  As famílias que o /api/ler aceita, escritas uma vez para a lista do /api e para o erro.
static const char ARMAZENAMENTO_FAMILIAS_DO_LER[] =
    "energia|tri_energia|mono_eletrico|tri_eletrico|mono_extremos|tri_extremos|ambiente";

static const ArgumentoDaRota ARMAZENAMENTO_ARGUMENTOS_DE_LER[] = {
    {"familia", ARMAZENAMENTO_FAMILIAS_DO_LER, "a família dos registos"},
    {"desde", "UTC, em segundos", "o primeiro registo, arredondado ao limite do intervalo"},
    {"quantos", "1 a 65535", "quantos registos; para no agora"}};

//  /api/ler?familia=energia&desde=<UTC>&quantos=N — os registos seguidos de
//  uma família, crus e sem cabeçalho, desde o limite deste UTC, a atravessar
//  meses e sem ler o futuro. O que não existe vem a 0xFF. Quantidades sempre
//  em registos, nunca em tempo.
static void armazenamentoRotaLer(const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  const char*  textoDaFamilia = pedido.parametro("familia");
  const Opcao* opcao          = (textoDaFamilia != nullptr) ? opcaoDoTexto(&LISTA_DE_FamiliaDeRegisto, textoDaFamilia)
                                                            : nullptr;
  if (opcao == nullptr) {
    resposta.erroDoArgumento("familia", textoDaFamilia, ARMAZENAMENTO_FAMILIAS_DO_LER);
    return;
  }
  const char* textoDesde   = pedido.parametro("desde");
  const char* textoQuantos = pedido.parametro("quantos");
  const long long desde    = (textoDesde != nullptr) ? atoll(textoDesde) : -1;
  const long      quantos  = (textoQuantos != nullptr) ? atol(textoQuantos) : -1;
  if (desde <= 0) {
    resposta.erroDoArgumento("desde", textoDesde, "o UTC do primeiro registo, em segundos");
    return;
  }
  if (quantos < 1 || quantos > 0xFFFF) {
    resposta.erroDoArgumento("quantos", textoQuantos, "1 a 65535 registos");
    return;
  }

  const ArmazenamentoFamilia& familia = ARMAZENAMENTO_FAMILIAS[opcao->valor];
  uint8_t* pedaco = armazenamentoReservarPedaco();
  if (pedaco == nullptr) {
    resposta.erro(503, "sem memória para o pedaço");
    return;
  }

  const uint16_t porPedaco = (uint16_t)(ARMAZENAMENTO_TAMANHO_DO_PEDACO / familia.tamanhoDoRegisto);
  int64_t        utc       = (int64_t)desde;
  long           emFalta   = quantos;
  char           nome[48];
  snprintf(nome, sizeof(nome), "%s-%lld.bin", familia.prefixo, (long long)desde);

  while (emFalta > 0) {
    const uint16_t pedir = (emFalta < porPedaco) ? (uint16_t)emFalta : porPedaco;
    uint16_t       lidos = 0;
    const bool     leu   = armazenamentoLerRegistos(familia.familia, utc, pedir, pedaco,
                                                    ARMAZENAMENTO_TAMANHO_DO_PEDACO, lidos);
    if (!resposta.comecou()) {
      if (!leu) {
        resposta.erro(503, "sem flash, sem hora, ou a leitura falhou");
        break;
      }
      resposta.comecar(200, "application/octet-stream", -1, nome);
    }
    if (lidos > 0) resposta.escrever(pedaco, (size_t)lidos * familia.tamanhoDoRegisto);
    if (!leu) {
      resposta.interromper();
      break;
    }
    if (lidos < pedir || resposta.interrompida()) break;   // chegou ao agora
    emFalta -= lidos;
    utc += (int64_t)lidos * familia.intervaloEmSegundos;
  }
  heap_caps_free(pedaco);
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  Puros: só o valor e as tabelas em flash.

static const char* armazenamentoRotulo(const ListaDeOpcoes* lista, int32_t valor) {
  const Opcao* opcao = opcaoDoValor(lista, valor);
  return (opcao != nullptr) ? opcao->rotulo : "?";
}

//  família × 1000000 + AAAAMM, negativo se for a quarentena ->
//  "tri-energia 2026-10 (quarentena)"
static void armazenamentoTraduzirMes(int32_t valor, char* destino, size_t tamanho) {
  const bool    quarentena = valor < 0;
  if (quarentena) valor = -valor;
  const uint8_t familia = (uint8_t)(valor / 1000000);
  const int32_t aaaamm  = valor % 1000000;
  const char*   prefixo = armazenamentoPrefixo(familia);
  snprintf(destino, tamanho, "%s %04ld-%02ld%s", prefixo != nullptr ? prefixo : "?", (long)(aaaamm / 100),
           (long)(aaaamm % 100), quarentena ? " (quarentena)" : "");
}

//  família × 1000000 + posições -> "energia, 2 posições a 0xFF
//  (+0000:00:10:00.000)". O tempo sai do intervalo da família, que é uma
//  constante da tabela: o tradutor continua puro.
static void armazenamentoTraduzirPosicoes(int32_t valor, char* destino, size_t tamanho) {
  const uint8_t familia  = (uint8_t)(valor / 1000000);
  const int32_t posicoes = valor % 1000000;
  const char*   prefixo  = armazenamentoPrefixo(familia);
  if (prefixo == nullptr) {
    snprintf(destino, tamanho, "família %u, %ld posições a 0xFF", (unsigned)familia, (long)posicoes);
    return;
  }
  char duracao[LARGURA_DA_DURACAO];
  formatarDuracao((int64_t)posicoes * ARMAZENAMENTO_FAMILIAS[familia].intervaloEmSegundos * 1000LL, duracao,
                  sizeof(duracao));
  snprintf(destino, tamanho, "%s, %ld posições a 0xFF (%s)", prefixo, (long)posicoes, duracao);
}

static void armazenamentoTraduzirFalha(int32_t valor, char* destino, size_t tamanho) {
  const char* prefixo = armazenamentoPrefixo((uint8_t)(valor / 100));
  snprintf(destino, tamanho, "%s: %s", prefixo != nullptr ? prefixo : "?",
           armazenamentoRotulo(&LISTA_DE_EtapaDaEscrita, valor % 100));
}

static void armazenamentoTraduzirRecusa(int32_t valor, char* destino, size_t tamanho) {
  const char* motivo = "?";
  switch (valor % 100) {
    case ARMAZENAMENTO_RECUSA_SEM_HORA:  motivo = "sem hora"; break;
    case ARMAZENAMENTO_RECUSA_FAMILIA:   motivo = "família desconhecida"; break;
    case ARMAZENAMENTO_RECUSA_TAMANHO:   motivo = "tamanho errado"; break;
    case ARMAZENAMENTO_RECUSA_SEM_FLASH: motivo = "sem flash"; break;
  }
  const char* prefixo = armazenamentoPrefixo((uint8_t)(valor / 100));
  if (prefixo != nullptr) snprintf(destino, tamanho, "%s: %s", prefixo, motivo);
  else                    snprintf(destino, tamanho, "família %ld: %s", (long)(valor / 100), motivo);
}

static const char* armazenamentoMotivoDaFormatacao(int32_t motivo) {
  return (motivo == ARMAZENAMENTO_FORMATACAO_A_PEDIDO) ? "a pedido" : "a flash não montava";
}

//  motivo × 100000 + décimas de segundo -> "a pedido, em 12.3 s"
static void armazenamentoTraduzirFormatada(int32_t valor, char* destino, size_t tamanho) {
  const int32_t decimas = valor % 100000;
  snprintf(destino, tamanho, "%s, em %ld.%ld s", armazenamentoMotivoDaFormatacao(valor / 100000),
           (long)(decimas / 10), (long)(decimas % 10));
}

//  motivo × 10 + tentativa -> "a pedido, tentativa 2 de 3"
static void armazenamentoTraduzirFormatacaoFalhou(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s, tentativa %ld de %u", armazenamentoMotivoDaFormatacao(valor / 10),
           (long)(valor % 10), (unsigned)ARMAZENAMENTO_TENTATIVAS_DA_MONTAGEM);
}

//  depois de formatar × 10 + tentativa -> "tentativa 2 de 3, depois de formatar"
static void armazenamentoTraduzirMontagemFalhou(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "tentativa %ld de %u%s", (long)(valor % 10),
           (unsigned)ARMAZENAMENTO_TENTATIVAS_DA_MONTAGEM, (valor >= 10) ? ", depois de formatar" : "");
}

static void armazenamentoTraduzirFilaCheia(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "fila de %ld cheia: sai o mais antigo", (long)valor);
}

static void armazenamentoTraduzirPerdidos(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%ld registos perdidos", (long)valor);
}

static void armazenamentoTraduzirTemporarios(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%ld temporários de gravações cortadas", (long)valor);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void armazenamentoIniciar() {
  estadoDaTarefa.iniciar();
  REGISTO_DA_TAREFA.aplicarIniciais(&armazenamentoTrabalho);

  if (!registoRegistar(REGISTO_DA_TAREFA)) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_REGISTADA, (int32_t)BLOCO_DO_ARMAZENAMENTO);
  }

  LOGS_REGISTAR_TRADUTOR(LOG_FLASH_FORMATADA,             armazenamentoTraduzirFormatada);
  LOGS_REGISTAR_TRADUTOR(LOG_FORMATACAO_FALHOU,           armazenamentoTraduzirFormatacaoFalhou);
  LOGS_REGISTAR_TRADUTOR(LOG_MONTAGEM_FALHOU,             armazenamentoTraduzirMontagemFalhou);
  LOGS_REGISTAR_TRADUTOR(LOG_FICHEIRO_CRIADO,             armazenamentoTraduzirMes);
  LOGS_REGISTAR_TRADUTOR(LOG_POSICOES_SEM_DADOS,          armazenamentoTraduzirPosicoes);
  LOGS_REGISTAR_TRADUTOR(LOG_FICHEIRO_APAGADO_POR_ESPACO, armazenamentoTraduzirMes);
  LOGS_REGISTAR_TRADUTOR(LOG_FICHEIRO_APAGADO_POR_IDADE,  armazenamentoTraduzirMes);
  LOGS_REGISTAR_TRADUTOR(LOG_ESCRITA_FALHOU,              armazenamentoTraduzirFalha);
  LOGS_REGISTAR_TRADUTOR(LOG_FICHEIRO_EM_QUARENTENA,      armazenamentoTraduzirMes);
  LOGS_REGISTAR_TRADUTOR(LOG_REGISTOS_DESCARTADOS,        armazenamentoTraduzirFilaCheia);
  LOGS_REGISTAR_TRADUTOR(LOG_DESCARTES_TERMINARAM,        armazenamentoTraduzirPerdidos);
  LOGS_REGISTAR_TRADUTOR(LOG_REGISTO_RECUSADO,            armazenamentoTraduzirRecusa);
  LOGS_REGISTAR_TRADUTOR(LOG_TEMPORARIOS_APAGADOS,        armazenamentoTraduzirTemporarios);

  consolaRegistarComando("ficheiros", armazenamentoComandoFicheiros,
                         "os ficheiros da flash, o tamanho de cada um, e o espaço livre");

  //  Também pelo túnel: sem elas não há gráficos à distância. Só leem; o da
  //  configuração sai com as palavras-passe ofuscadas, como em casa.
  rotasRegistar(ROTA_FICHEIROS, METODO_DA_ROTA_GET, ORIGEM_LOCAL | ORIGEM_REMOTA, false, armazenamentoRotaFicheiros,
                "os ficheiros da flash, o tamanho de cada um, e o espaço livre", ARMAZENAMENTO_ARGUMENTOS_DE_FICHEIROS);
  rotasRegistar(ROTA_DESCARREGAR, METODO_DA_ROTA_GET, ORIGEM_LOCAL | ORIGEM_REMOTA, false, armazenamentoRotaDescarregar,
                "a única rota que descarrega ficheiros do produto: um ficheiro inteiro, com o tamanho à cabeça; o da configuração sai com as palavras-passe ofuscadas",
                ARMAZENAMENTO_ARGUMENTOS_DE_DESCARREGAR);
  rotasRegistar(ROTA_LER, METODO_DA_ROTA_GET, ORIGEM_LOCAL | ORIGEM_REMOTA, false, armazenamentoRotaLer,
                "os registos seguidos de uma família, crus, sem cabeçalho; o que não existe vem a 0xFF",
                ARMAZENAMENTO_ARGUMENTOS_DE_LER);

  armazenamentoTrancaDosFicheiros = xSemaphoreCreateMutex();
  memset(armazenamentoVazio, 0xFF, sizeof(armazenamentoVazio));

  //  A fila vive na PSRAM; sem PSRAM, vai para a interna.
  const size_t bytesDaFila = (size_t)LUGARES_DA_FILA_DO_ARMAZENAMENTO * sizeof(RegistoNaFila);
  uint8_t*     armazem     = (uint8_t*)heap_caps_malloc(bytesDaFila, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (armazem != nullptr) {
    armazenamentoFila = xQueueCreateStatic(LUGARES_DA_FILA_DO_ARMAZENAMENTO, sizeof(RegistoNaFila), armazem,
                                           &armazenamentoControloDaFila);
  } else {
    armazenamentoFila = xQueueCreate(LUGARES_DA_FILA_DO_ARMAZENAMENTO, sizeof(RegistoNaFila));
  }

  estadoDaTarefa.publicar(armazenamentoTrabalho);

  if (xTaskCreatePinnedToCore(armazenamentoTarefa, "armazenamento", PILHA_DO_ARMAZENAMENTO, nullptr,
                              PRIORIDADE_DO_ARMAZENAMENTO, &armazenamentoHandle,
                              NUCLEO_DO_ARMAZENAMENTO) != pdPASS) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_CRIADA, (int32_t)BLOCO_DO_ARMAZENAMENTO);
    armazenamentoFase = MONTAGEM_FALHOU;   // quem espera não fica à espera para sempre
  }
}
