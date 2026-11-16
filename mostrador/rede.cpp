// ============================================================================
//  rede.cpp — AP e STA
//
//  PAPEL
//    Sobe o AP no arranque e mantém-no SEMPRE, com ou sem credenciais. Se
//    houver credenciais, liga a STA e reconecta quando cai. Monta o mDNS e
//    descobre onde mora a Base.
//
//    Modo AP é FUNCIONAMENTO NORMAL, não emergência — para casas sem internet,
//    com a Base associada ao AP do Mostrador. Nesse modo não há ligação
//    remota, OTA por descarga nem dados de mercado; o produto é autossuficiente
//    na mesma.
//
//  OS DADOS estão todos no rede_dados.h, os parâmetros incluídos. São lidos
//  uma vez, no arranque, pela configuracaoCarregar: gravar um parâmetro
//  reinicia o produto, e é esse reinício que os aplica.
//
//  CADÊNCIA
//    Variável: devagar quando estável, depressa quando caiu, a abrandar quando
//    insiste em falhar. Publica em todas as passagens.
//
//  NÃO SABE QUE EXISTEM CONSUMIDORES e não notifica ninguém.
//
//  ARMADILHA CONHECIDA
//    Em AP+STA, WiFi.mode(WIFI_STA) e WiFi.disconnect(true) derrubam o AP —
//    precisamente quando ele é mais útil, que é quando a rede caiu e o
//    utilizador quer ir ver o que se passa. Tem de ser WIFI_AP_STA, e a
//    reconexão da STA nunca pode tocar no AP. Neste ficheiro NÃO PODE aparecer
//    disconnect(true): é sempre disconnect(false).
//
//    Um só rádio, um só canal: o AP é forçado para o canal da STA. Se a STA
//    religar noutro canal, os clientes do AP caem — e com eles uma
//    transferência de ficheiro a meio. Não é evitável; serve-se de forma
//    retomável, ou pelo menos detetável.
//
//  A RAZÃO DE UMA TENTATIVA FALHADA VEM DE OUTRA TAREFA
//    O Wi-Fi não diz porquê a quem chama o begin(): publica um evento de
//    desligar, e o core do Arduino entrega-o numa tarefa sua, a
//    arduino_events. A função registada no redeIniciar corre lá, e só guarda
//    a razão num byte; a rede lê-o quando a tentativa esgota o prazo, ou
//    quando dá pela queda da ligação. Um byte lê-se e escreve-se numa
//    instrução só, e por isso não leva tranca.
//
//  PORQUE É QUE ESTA TAREFA FAZ HTTP, SE ISSO É DA BASE
//    Descobrir e falar são trabalhos diferentes. A base fica transporte puro e
//    nunca sabe que existem dois modos: lê o endereço já resolvido no
//    EstadoRede. Em troca, a descoberta tem de tocar num socket — mas só para
//    perguntar "está aí alguém que conheça esta porta", nunca para
//    interpretar o que vem lá dentro.
// ============================================================================

#include "rede.h"
#include "base.h"
#include "registo.h"
#include "configuracao.h"
#include "logs.h"
#include "valores.h"

#include <WiFi.h>
#include <WiFiUdp.h>
#include <ESPmDNS.h>
#include <esp_wifi.h>
#include <esp_wifi_ap_get_sta_list.h>
#include <esp_mac.h>

#define LISTA_DADOS     "rede_dados.h"
#define ESTADO          EstadoRede
#define NOME_DA_TAREFA  "rede"
#define BLOCO_DA_TAREFA BLOCO_DA_REDE
#include "gerar_tabela.h"

//  A confirmação HTTP é feita à mão sobre um WiFiClient, e não com o
//  HTTPClient: precisamos de UMA linha de resposta, o código de estado. O
//  HTTPClient traria bastante pilha e heap para não dar nada de novo.

static TaskHandle_t redeHandle = nullptr;

// ---------------------------------------------------------------------------
//  Constantes de comportamento
// ---------------------------------------------------------------------------

//  Quatro clientes é o que o AP aceita por omissão, e fica assim de propósito:
//  cada cliente associado é uma sessão TCP potencial contra um servidor que
//  corre no mesmo núcleo das outras tarefas.
static const uint8_t  REDE_MAXIMO_DE_CLIENTES_DO_AP = 4;

static const int64_t  REDE_TEMPO_MAXIMO_A_LIGAR_MS  = 20000;

//  A escada do recuo. Nunca desiste — tem TETO, não tem fim. O teto depende do
//  caminho para a Base porque o custo de tentar não é o mesmo nos dois:
//
//    pela STA — a rede do cliente é a linha de vida. Sem ela não há dados
//      nenhuns, e insistir vale a pena.
//
//    pelo AP — a STA só serve os extras (túnel, OTA, dados de mercado). O
//      aparelho funciona sem ela, e cada tentativa TIRA O RÁDIO DO CANAL DO AP,
//      ou seja, interrompe a conversa com a Base. Aqui insistir é ativamente
//      mau.
static const int64_t REDE_ESCADA_PELA_STA[] = { 5000,  15000,  30000,  60000};
static const int64_t REDE_ESCADA_PELO_AP[]  = {30000,  60000, 120000, 300000};
static const uint8_t REDE_DEGRAUS_DA_ESCADA =
    sizeof(REDE_ESCADA_PELA_STA) / sizeof(REDE_ESCADA_PELA_STA[0]);
static_assert(sizeof(REDE_ESCADA_PELA_STA) == sizeof(REDE_ESCADA_PELO_AP),
              "as duas escadas do recuo têm de ter os mesmos degraus");

//  Sem isto, uma noite com o router desligado enche os logs com a mesma
//  linha. Registam-se as transições, e de quinze em quinze minutos uma nota a
//  dizer que ainda não há rede.
static const int64_t REDE_INTERVALO_DA_NOTA_MS = 15LL * 60LL * 1000LL;

static const int64_t REDE_CADENCIA_ESTAVEL_MS  = 5000;
static const int64_t REDE_CADENCIA_ATIVA_MS    = 1000;

//  Descoberta da Base
static const int64_t  REDE_ESPERA_DA_SONDA_MS             = 300;
static const int64_t  REDE_PAUSA_DA_SONDA_MS              = 10;
static const int64_t  REDE_LIMITE_DA_CONFIRMACAO_MS       = 400;
static const int64_t  REDE_LIMITE_DA_LEITURA_MS           = 800;
static const int64_t  REDE_PAUSA_DA_LEITURA_MS            = 10;
static const uint8_t  REDE_ENDERECOS_POR_PASSAGEM         = 16;   // do varrimento
static const uint8_t  REDE_ULTIMO_DA_POOL_DO_AP           = 10;
static const int64_t  REDE_INTERVALO_ENTRE_DESCOBERTAS_MS = 30000;
static const uint32_t REDE_FALHAS_DA_BASE_PARA_REPETIR    = 5;

//  Sondagem de pontos. O limiar é o início do sinal fraco; a margem é o que
//  separa um ponto de facto melhor de dois pontos parecidos, entre os quais o
//  aparelho andaria a saltar.
static const int32_t  REDE_LIMIAR_DA_SONDAGEM_DBM                = -70;
static const int32_t  REDE_MARGEM_DA_SONDAGEM_DB                 = 8;
static const int64_t  REDE_PRIMEIRA_SONDAGEM_MS                  = 10LL * 60LL * 1000LL;
static const int64_t  REDE_INTERVALO_ENTRE_SONDAGENS_MS          = 60LL * 60LL * 1000LL;
static const uint8_t  REDE_SONDAGENS_ATE_DESISTIR                = 3;
static const uint8_t  REDE_SONDAGENS_SEM_PONTO_BOM_ATE_DESISTIR = 24;   // um dia
static const int64_t  REDE_TEMPO_POR_CANAL_DA_SONDAGEM_MS        = 120;
static const int64_t  REDE_LIMITE_DA_SONDAGEM_MS                 = 10000;

// ---------------------------------------------------------------------------
//  O estado
// ---------------------------------------------------------------------------
//  O estado de trabalho: os parâmetros, carregados no arranque, e os dados de
//  estado, atualizados em cada passagem. Monta-se aqui e publica-se de uma
//  vez. Só esta tarefa lhe toca.
static EstadoRede redeTrabalho;

void redeLer(EstadoRede& destino) { estadoDaTarefa.ler(destino); }

void redeConsultar(void (*funcao)(const EstadoRede& estado, void* contexto), void* contexto) {
  estadoDaTarefa.consultar([&](const EstadoRede& estado) { funcao(estado, contexto); });
}

// ---------------------------------------------------------------------------
//  Interior da tarefa — o que persiste entre passagens
// ---------------------------------------------------------------------------
//  Ninguém as lê de fora, portanto não há leitura partida ao meio a
//  acautelar. O que se publica copia-se daqui no fim de cada passagem.

static SituacaoDaSta redeSituacao           = STA_SEM_CREDENCIAIS;
static bool          redeApSubiu            = false;
static bool          redeMdnsSubiu          = false;
static uint32_t      redeFalhasSeguidas     = 0;
static int64_t       redeMillisDaTentativa  = 0;   // início da tentativa em curso
static int64_t       redeMillisDaEspera     = 0;   // início da espera em curso
static int64_t       redeEsperaEmCursoMs    = 0;
static int64_t       redeMillisDaUltimaNota = 0;
static int64_t       redeMillisSemRede      = 0;
static char          redeEnderecoDaBase[16] = "";

//  Os avisos da STA dizem-se uma vez, e é por estas bandeiras e não pela
//  situação: a situação nasce em "sem credenciais", e um aparelho que
//  arrancasse sem credenciais nunca fazia a transição que dava o aviso.
//
//    sem credenciais   uma vez por arranque; as credenciais só mudam gravando,
//                      e isso reinicia.
//    não ligou         uma vez por episódio sem rede; rearma-se quando a STA
//                      liga.
static bool          redeAvisouSemCredenciais = false;
static bool          redeAvisouQueNaoLigou    = false;

//  A razão do último desligar que o Wi-Fi deu, nos números do ESP-IDF. É a
//  única variável deste ficheiro escrita fora da tarefa rede: escreve-a a
//  função do evento, na arduino_events. Um byte só, e volatile para a rede o
//  ler sempre da memória. Zero é "ainda nenhuma razão": a rede limpa-o antes
//  de cada begin() e quando a STA liga, para que uma queda leve a razão dela.
static volatile uint8_t redeRazaoDoDesligar = 0;

//  A razão da última falha concluída — o prazo esgotado de uma tentativa, ou a
//  queda —, tirada do byte de cima no momento da falha. Não se limpa quando a
//  STA liga: o que se quer ver depois de a rede voltar é porque é que tinha
//  ido.
static bool          redeHouveFalha          = false;
static uint8_t       redeRazaoDaUltimaFalha  = 0;

//  A sondagem de pontos. O porquê e as regras estão na secção dela.
static bool                redePontoBomExiste          = false;
static uint8_t             redeBssidDoPontoBom[6]      = {0};
static int32_t             redeRssiDoPontoBom          = 0;
static bool                redeSondagemArmada            = false;
static bool                redeSondagemPorTroca          = false;   // falso = armada no arranque
static bool                redeSondagemEmCurso           = false;
static int64_t             redeMillisDaProximaSondagem   = 0;
static int64_t             redeMillisDoInicioDaSondagem  = 0;
static uint8_t             redeSondagensSemMelhoria      = 0;
static uint8_t             redeSondagensSemPontoBom    = 0;
//  Sem valor até à primeira sondagem.
static Dado<ResultadoDaSondagem> redeResultadoDaUltimaSondagem = {};

//  Verdadeiro entre o begin() de uma troca e o fim dela, ligada ou falhada. É
//  o que impede a troca de ser contada como queda e como ligação nova.
static bool    redeATrocarDePonto   = false;
static int32_t redeRssiAntesDaTroca = 0;

//  A escada de descoberta. Nenhum grau guarda nada em flash — redescobre-se no
//  arranque, custa cerca de um segundo pelo primeiro grau, e não obriga a
//  persistir uma coisa que só se grava por ação humana.
static GrauDaDescoberta redeGrau                = DESCOBERTA_SONDA;
static uint8_t          redeProximoDoVarrimento = 1;
static int64_t          redeMillisDaUltimaBusca = 0;

//  Quando se aceitou o endereço atual. Só as falhas da base depois disto são
//  falhas DESTE endereço.
static int64_t          redeMillisDoEnderecoAceite = 0;

//  O aviso de que a Base não aparece dá-se UMA VEZ, e só volta a dar-se depois
//  de ela ter aparecido outra vez.
static bool             redeJaAvisouQueNaoAcha  = false;

//  Por onde a volta em curso pôde procurar, tirado no início dela (na sonda).
//  Uma interface que só sobe a meio da volta não conta: as buscas dela já
//  tinham falhado de imediato.
static bool             redeStaNoInicioDaVolta  = false;
static bool             redeApNoInicioDaVolta   = false;

//  O valor do aviso de que a Base não aparece: onde se procurou.
static const int32_t    REDE_PROCURADA_NA_STA   = 1;
static const int32_t    REDE_PROCURADA_NO_AP    = 2;
static const int32_t    REDE_STA_SEM_CREDENCIAIS = 4;

//  De onde veio o endereço. O redeGrau mostra o estado ATUAL, e no instante em
//  que encontra passa a "parada" — perdia-se logo a informação mais útil, que
//  é por onde a Base apareceu.
//  Sem valor enquanto não se sabe.
static Dado<OrigemDoEnderecoDaBase> redeOrigemDoEndereco = {};

//  O último endereço que o varrimento experimentou. Vazio = nunca se varreu.
static char             redeUltimoEnderecoVarrido[16] = "";

static WiFiUDP redeSonda;
static bool    redeSondaAberta = false;

// ---------------------------------------------------------------------------
//  Apoio
// ---------------------------------------------------------------------------

static void redeCopiarTexto(char* destino, size_t capacidade, const char* origem) {
  if (capacidade == 0) return;
  strncpy(destino, origem ? origem : "", capacidade - 1);
  destino[capacidade - 1] = '\0';
}

static void redeGuardarIp(char* destino, size_t capacidade, const IPAddress& ip) {
  snprintf(destino, capacidade, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}

static bool redeTemCredenciais(const EstadoRede& r) { return r.nomeDaRede.valor[0] != '\0'; }

//  O rótulo de uma opção, para os tradutores dos logs. Um valor fora da lista
//  dá nullptr.
static const char* redeRotuloDaRazao(int32_t razao) {
  const Opcao* opcao = opcaoDoValor(OpcoesDe<RazaoDoWifi>::lista, razao);
  return (opcao != nullptr && razao != RAZAO_NENHUMA) ? opcao->rotulo : nullptr;
}

static const char* redeRotuloDoGrau(int32_t grau) {
  const Opcao* opcao = opcaoDoValor(OpcoesDe<GrauDaDescoberta>::lista, grau);
  return (opcao != nullptr) ? opcao->rotulo : "?";
}

//  As razões que dizem que esta tentativa não vai ligar, por mais que se
//  espere: a password está errada, ou a rede não existe. Com elas a tentativa
//  acaba logo, sem esperar o prazo. As outras podem ser passageiras.
static bool redeRazaoEDefinitiva(uint8_t razao) {
  switch (razao) {
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_NO_AP_FOUND:
      return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
//  Os parâmetros derivados
// ---------------------------------------------------------------------------
//  O nome do AP de fábrica é mostrXXXX, dos últimos dois bytes do MAC, e o do
//  mDNS é o mesmo. Quando a regra do nome mudar, muda esta função e mais nada. Não precisa do Wi-Fi
//  iniciado.
static void redeDerivarNomeDoAp(char* destino, size_t capacidade) {
  uint8_t mac[6] = {0};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(destino, capacidade, "mostr%02X%02X", mac[4], mac[5]);
}

//  Só os que o ficheiro não trouxe. O nome do mDNS gravado vazio fica vazio, e
//  desliga o mDNS; a reposição da rede apaga-o, e volta o de fábrica.
static void redeCompletarParametros(EstadoRede& r) {
  char nome[sizeof(r.nomeDoAp.valor)];
  redeDerivarNomeDoAp(nome, sizeof(nome));
  if (!r.nomeDoAp.valorJaExisteFuncao() || r.nomeDoAp.valor[0] == '\0') r.nomeDoAp.definir(nome);
  if (!r.nomeMdnsDoMostrador.valorJaExisteFuncao()) r.nomeMdnsDoMostrador.definir(nome);
}

// ---------------------------------------------------------------------------
//  O AP — sobe uma vez e não volta a ser tocado
// ---------------------------------------------------------------------------
//  A password mínima de oito caracteres é garantida pela restrição do dado, e
//  por isso aqui não há rede de segurança nenhuma: um AP aberto ou um AP que
//  não sobe seriam ambos piores do que o problema que evitavam.

static void redeSubirOAp(const EstadoRede& r) {
  //  O endereço lê-se sempre: a restrição ip() do dado não deixa entrar outra
  //  coisa, nem pela escrita nem pelo ficheiro.
  IPAddress endereco;
  endereco.fromString(r.enderecoDoAp.valor);
  const IPAddress mascara(255, 255, 255, 0);

  //  O hostname tem de ser definido ANTES do mode(): é o que faz o aparelho
  //  aparecer com nome na lista de clientes do router do cliente.
  WiFi.setHostname(r.nomeDoAp.valor);

  WiFi.mode(WIFI_AP_STA);

  //  Alimentado da rede elétrica. O modem sleep só acrescentava latência ao AP
  //  e aos pedidos à Base, sem poupar nada que interesse.
  WiFi.setSleep(false);

  //  Um só dono da reconexão: a política é a escada, e não o automatismo do
  //  core a lutar com ela.
  WiFi.setAutoReconnect(false);

  WiFi.softAPConfig(endereco, endereco, mascara);

  redeApSubiu = WiFi.softAP(r.nomeDoAp.valor, r.passwordDoAp.valor, /*canal*/ 1, /*oculto*/ 0,
                            REDE_MAXIMO_DE_CLIENTES_DO_AP);

  if (redeApSubiu) registarLog(LOG_NOTA, LOG_AP_NO_AR, (int32_t)WiFi.channel());
  else             registarLog(LOG_FALHA, LOG_AP_NO_AR, -1);
}

// ---------------------------------------------------------------------------
//  O mDNS — útil quando funciona, irrelevante quando não
// ---------------------------------------------------------------------------
//  Uma tentativa, sem repetição. Se falhar, regista-se e segue-se — o mDNS
//  falha em routers com isolamento de clientes e com filtragem de multicast,
//  e nada neste produto pode depender dele. O AP em endereço fixo é que é a
//  promessa.
//
//  Quem ANUNCIA o serviço é a ligacao_local, porque o porto é conhecimento
//  dela. Aqui só se regista o nome e se diz que está de pé.

static void redeSubirOMdns(const EstadoRede& r) {
  if (r.nomeMdnsDoMostrador.valor[0] == '\0') return;
  redeMdnsSubiu = MDNS.begin(r.nomeMdnsDoMostrador.valor);
  if (!redeMdnsSubiu) registarLog(LOG_AVISO, LOG_MDNS_FALHOU, 0);
}

// ---------------------------------------------------------------------------
//  A STA — varrimento completo e escolha por sinal
// ---------------------------------------------------------------------------
//  Por omissão o ESP32 pega no PRIMEIRO ponto de acesso que encontrar com
//  aquele SSID e liga-se, sem comparar sinais. Numa casa com repetidores isso
//  é praticamente garantia de escolher o errado. Aconteceu no protótipo:
//  -86 dBm com o router ao lado, agarrado a um repetidor noutro sítio.
//
//  Com varrimento completo e ordenação por sinal escolhe-se o mais forte.
//  Custa dois a três segundos por tentativa, e cabem de sobra no prazo.
//
//  A escolha é feita uma vez, no begin(), e prende o módulo ao ponto escolhido
//  até a ligação cair. Quem corrige isso é a sondagem de pontos, mais abaixo.

static bool redeLigarASta(const EstadoRede& r) {
  if (!redeTemCredenciais(r)) return false;

  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);

  //  disconnect(false): o primeiro argumento é "desligar o rádio", e desligar o
  //  rádio derruba o AP. Nunca true, em circunstância nenhuma.
  WiFi.disconnect(false);

  //  A razão é desta tentativa e de mais nenhuma. O evento que o próprio
  //  disconnect possa gerar leva a razão "saí eu", que a função do evento
  //  ignora.
  redeRazaoDoDesligar = 0;

  WiFi.begin(r.nomeDaRede.valor, r.passwordDaRede.valor);

  redeMillisDaTentativa = agoraEmMs();
  return true;
}

//  Índice na escada, com teto. Nunca desiste: a última posição repete-se para
//  sempre.
static int64_t redeEsperaDaEscada(const EstadoRede& r) {
  const int64_t* escada =
      (r.caminhoParaABaseConfigurado.valor == BASE_PELA_STA) ? REDE_ESCADA_PELA_STA : REDE_ESCADA_PELO_AP;
  uint32_t indice = (redeFalhasSeguidas == 0) ? 0 : (redeFalhasSeguidas - 1);
  if (indice >= REDE_DEGRAUS_DA_ESCADA) indice = REDE_DEGRAUS_DA_ESCADA - 1;
  return escada[indice];
}

// ---------------------------------------------------------------------------
//  Confirmação de que um endereço é a Base
// ---------------------------------------------------------------------------
//  O critério é RESPONDEU, NÃO FOI 404, E DECLAROU JSON.
//
//  As duas primeiras condições não chegam, e isso aprendeu-se em hardware: um
//  router doméstico responde a QUALQUER caminho — 200 ou 302 para a página de
//  autenticação — e o primeiro ensaio elegeu o gateway como sendo a Base.
//  Também não serve exigir o 200: uma Base a quem ainda ninguém entregou a
//  lista de parâmetros pode responder àquela rota com um erro.
//
//  O tipo de conteúdo é que separa bem: a Base responde sempre em JSON, e uma
//  página de router é HTML. O corpo nem se lê.
//
//  Confirma-se a presença, e não a identidade (pendente na rede, 04).

static bool redeConfirmarQueEBase(const IPAddress& endereco) {
  WiFiClient cliente;
  //  O connect pede o limite em int32_t: converte-se aqui, no ponto de chamada.
  if (!cliente.connect(endereco, 80, (int32_t)REDE_LIMITE_DA_CONFIRMACAO_MS)) return false;

  char pedido[160];
  snprintf(pedido, sizeof(pedido),
           "GET %s HTTP/1.1\r\nHost: %u.%u.%u.%u\r\nConnection: close\r\n\r\n",
           ROTA_DA_BASE_DADOS, endereco[0], endereco[1], endereco[2], endereco[3]);
  cliente.print(pedido);

  const int64_t limite        = agoraEmMs() + REDE_LIMITE_DA_LEITURA_MS;
  bool          primeiraLinha = true;
  bool          codigoServe   = false;
  bool          declarouJson  = false;
  uint8_t       linhasLidas   = 0;

  //  A linha de estado e os cabeçalhos, até à linha em branco. Teto de linhas
  //  e teto de tempo, para uma resposta enorme ou um servidor mudo não
  //  prenderem a tarefa.
  while (agoraEmMs() < limite && linhasLidas < 24) {
    if (!cliente.available()) {
      if (!cliente.connected()) break;
      vTaskDelay(pdMS_TO_TICKS(REDE_PAUSA_DA_LEITURA_MS));
      continue;
    }

    String linha = cliente.readStringUntil('\n');
    linha.trim();
    linhasLidas++;

    if (primeiraLinha) {
      primeiraLinha = false;
      if (!linha.startsWith("HTTP/1.")) break;
      const int codigo = linha.substring(9, 12).toInt();
      if (codigo <= 0 || codigo == 404) break;
      codigoServe = true;
      continue;
    }

    if (linha.length() == 0) break;   // fim dos cabeçalhos

    linha.toLowerCase();
    if (linha.startsWith("content-type:") && linha.indexOf("json") >= 0) {
      declarouJson = true;
      break;
    }
  }
  cliente.stop();

  return codigoServe && declarouJson;
}

//  A origem de um endereço achado, pelo grau que o achou. Só os graus que
//  procuram acham; os outros não chegam aqui.
static void redeGuardarOrigemDoGrau(GrauDaDescoberta grau) {
  switch (grau) {
    case DESCOBERTA_SONDA:      redeOrigemDoEndereco.definir(ORIGEM_SONDA);      break;
    case DESCOBERTA_MDNS:       redeOrigemDoEndereco.definir(ORIGEM_MDNS);       break;
    case DESCOBERTA_CLIENTES:   redeOrigemDoEndereco.definir(ORIGEM_CLIENTES);   break;
    case DESCOBERTA_VARRIMENTO: redeOrigemDoEndereco.definir(ORIGEM_VARRIMENTO); break;
    default:                    redeOrigemDoEndereco.semValor();                 break;
  }
}

static void redeAceitarEndereco(const IPAddress& endereco) {
  const GrauDaDescoberta grauQueAchou = redeGrau;   // antes de o apagar
  redeGuardarIp(redeEnderecoDaBase, sizeof(redeEnderecoDaBase), endereco);
  redeGuardarOrigemDoGrau(grauQueAchou);
  redeGrau                   = DESCOBERTA_PARADA;
  redeJaAvisouQueNaoAcha     = false;
  redeMillisDoEnderecoAceite = agoraEmMs();

  //  O valor leva as duas coisas, e lê-se de olho: 4164 é "grau 4, endereço
  //  .164". O estado perde-se num reinício, o log não.
  const int32_t valor = (int32_t)grauQueAchou * 1000 + (int32_t)endereco[3];
  registarLog(LOG_NOTA, LOG_BASE_ENCONTRADA, valor);
}

// ---------------------------------------------------------------------------
//  Grau 1 — a sonda em difusão
// ---------------------------------------------------------------------------
//  Um pacote curto para a difusão de cada sub-rede onde possa estar a Base; o
//  ENDEREÇO DE ORIGEM da resposta é o que queremos. É mDNS caseiro, e existe
//  por uma razão simples: fazemos os dois firmwares.
//
//  A Base já responde. O que ainda não faz é dizer QUAL Base é: numa rede com
//  mais de uma, ganha a primeira que responder.
//  O emparelhamento com a Base certa está por decidir (pendente na rede, 04).

static IPAddress redeDifusaoDe(const IPAddress& endereco, const IPAddress& mascara) {
  IPAddress difusao;
  for (int i = 0; i < 4; i++) difusao[i] = endereco[i] | (uint8_t)(~mascara[i]);
  return difusao;
}

static bool redeGrauDaSonda() {
  if (!redeSondaAberta) {
    redeSondaAberta = redeSonda.begin(PORTO_DA_SONDA_DA_BASE);
    if (!redeSondaAberta) return false;
  }

  //  Pelas duas interfaces explicitamente. Um 255.255.255.255 sairia só pela
  //  rota por omissão, e é a outra que muitas vezes interessa.
  IPAddress destinos[2];
  uint8_t   quantos = 0;
  if (redeApSubiu) destinos[quantos++] = redeDifusaoDe(WiFi.softAPIP(), IPAddress(255, 255, 255, 0));
  if (WiFi.status() == WL_CONNECTED) destinos[quantos++] = redeDifusaoDe(WiFi.localIP(), WiFi.subnetMask());

  for (uint8_t i = 0; i < quantos; i++) {
    redeSonda.beginPacket(destinos[i], PORTO_DA_SONDA_DA_BASE);
    redeSonda.write((const uint8_t*)SONDA_PERGUNTA_PELA_BASE, strlen(SONDA_PERGUNTA_PELA_BASE));
    redeSonda.endPacket();
  }

  const int64_t limite = agoraEmMs() + REDE_ESPERA_DA_SONDA_MS;
  while (agoraEmMs() < limite) {
    const int tamanho = redeSonda.parsePacket();
    if (tamanho > 0) {
      char      resposta[32] = {0};
      const int lidos        = redeSonda.read((uint8_t*)resposta, sizeof(resposta) - 1);
      if (lidos > 0 &&
          strncmp(resposta, SONDA_RESPOSTA_DA_BASE, strlen(SONDA_RESPOSTA_DA_BASE)) == 0) {
        redeAceitarEndereco(redeSonda.remoteIP());
        return true;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(REDE_PAUSA_DA_SONDA_MS));
  }
  return false;
}

// ---------------------------------------------------------------------------
//  Grau 2 — pergunta ao mDNS
// ---------------------------------------------------------------------------
//  De borla quando está de pé, e às vezes acerta. Pergunta-se por serviços HTTP
//  e confirma-se cada candidato — a Base ainda não anuncia serviço próprio, e
//  quando anunciar isto estreita-se para uma pergunta só.

static bool redeGrauDoMdns() {
  if (!redeMdnsSubiu) return false;
  const int achados = MDNS.queryService("http", "tcp");
  for (int i = 0; i < achados; i++) {
    if (redeConfirmarQueEBase(MDNS.address(i))) {
      redeAceitarEndereco(MDNS.address(i));
      return true;
    }
  }
  return false;
}

// ---------------------------------------------------------------------------
//  Grau 3 — os clientes do nosso AP
// ---------------------------------------------------------------------------
//  Quando a Base está associada ao nosso AP, fomos nós que lhe demos o
//  endereço. O AP aceita QUATRO clientes e o DHCP começa no .2, portanto a
//  Base vive entre o .2 e o .5; varrer até ao .10 cobre tudo com folga.
//
//  Cobre também uma Base com endereço fixo, que se associa ao AP sem passar
//  pelo nosso DHCP.

static bool redeGrauDosClientes() {
  const IPAddress nosso = WiFi.softAPIP();
  for (uint8_t ultimo = 2; ultimo <= REDE_ULTIMO_DA_POOL_DO_AP; ultimo++) {
    const IPAddress candidato(nosso[0], nosso[1], nosso[2], ultimo);
    if (candidato == nosso) continue;
    if (redeConfirmarQueEBase(candidato)) {
      redeAceitarEndereco(candidato);
      return true;
    }
  }
  return false;
}

// ---------------------------------------------------------------------------
//  Grau 4 — varrer a sub-rede
// ---------------------------------------------------------------------------
//  A sub-rede da STA. Duzentos e cinquenta e quatro endereços são lentos, e por
//  isso NÃO se fazem de uma vez: dezasseis por passagem, com o índice
//  guardado. Uma varredura completa demora cerca de um minuto e meio, sem
//  prender ninguém.
//
//  Devolve verdadeiro quando encontra; o fim da sub-rede assinala-se pelo
//  índice a voltar a um.

static bool redeGrauDoVarrimento() {
  if (WiFi.status() != WL_CONNECTED) return false;

  const IPAddress nosso   = WiFi.localIP();
  const IPAddress gateway = WiFi.gatewayIP();
  uint8_t         feitos  = 0;

  while (feitos < REDE_ENDERECOS_POR_PASSAGEM && redeProximoDoVarrimento <= 254) {
    const uint8_t   ultimo = redeProximoDoVarrimento++;
    const IPAddress candidato(nosso[0], nosso[1], nosso[2], ultimo);
    feitos++;
    redeGuardarIp(redeUltimoEnderecoVarrido, sizeof(redeUltimoEnderecoVarrido), candidato);

    if (candidato == nosso)   continue;
    //  O router responde a tudo. O tipo de conteúdo já o rejeita, mas não há
    //  razão nenhuma para lhe bater à porta.
    if (candidato == gateway) continue;
    if (redeConfirmarQueEBase(candidato)) {
      redeProximoDoVarrimento = 1;
      redeAceitarEndereco(candidato);
      return true;
    }
  }

  if (redeProximoDoVarrimento > 254) redeProximoDoVarrimento = 1;
  return false;
}

// ---------------------------------------------------------------------------
//  A escada, uma passagem de cada vez
// ---------------------------------------------------------------------------
//  Um grau por passagem do ciclo. Nenhum prende a tarefa mais do que uma
//  fração de segundo, tirando o varrimento, que já vem aos pedaços.

//  Uma volta que acabe sem achar nada NÃO recomeça já: espera o intervalo.
//  Sem isto, uma Base ausente fazia a escada rodar sem parar e escrever um
//  log em cada volta.
//
//  O aviso só sai se o caminho configurado estava pronto no início da volta.
//  No arranque, a primeira volta corre antes de a STA ligar e falharia sempre:
//  um aviso em todos os arranques normais ensinava a ignorá-lo. Uma STA sem
//  credenciais nunca vai ligar, e por isso conta como pronta: aí a Base só
//  pode estar no AP, e não a achar é de avisar.
static void redeFecharAVolta(const EstadoRede& r) {
  const bool caminhoPronto = (r.caminhoParaABaseConfigurado.valor == BASE_PELO_AP)
                                 ? redeApNoInicioDaVolta
                                 : (redeStaNoInicioDaVolta || !redeTemCredenciais(r));
  if (caminhoPronto && !redeJaAvisouQueNaoAcha) {
    const int32_t onde = (redeStaNoInicioDaVolta  ? REDE_PROCURADA_NA_STA    : 0) |
                         (redeApNoInicioDaVolta   ? REDE_PROCURADA_NO_AP     : 0) |
                         (!redeTemCredenciais(r)  ? REDE_STA_SEM_CREDENCIAIS : 0);
    registarLog(LOG_AVISO, LOG_BASE_NAO_ENCONTRADA, onde);
    redeJaAvisouQueNaoAcha = true;
  }
  redeGrau                = DESCOBERTA_EM_PAUSA;
  redeProximoDoVarrimento = 1;
  redeMillisDaUltimaBusca = agoraEmMs();
}

//  Depois do mDNS vêm as duas buscas por endereço: os clientes do nosso AP e o
//  varrimento da sub-rede da STA. Tentam-se AS DUAS, sempre — o caminho para a
//  Base decide apenas QUAL VEM PRIMEIRO.
//
//  Numa versão anterior o parâmetro ESCOLHIA a busca em vez de a ordenar, e
//  uma Base associada ao AP com "pela STA" na configuração ficava invisível.
//  A exclusão nunca se pagou: o intervalo do AP são nove endereços, e o
//  varrimento devolve falso de imediato sem STA.
static GrauDaDescoberta redePrimeiraBuscaPorEndereco(const EstadoRede& r) {
  return (r.caminhoParaABaseConfigurado.valor == BASE_PELO_AP) ? DESCOBERTA_CLIENTES : DESCOBERTA_VARRIMENTO;
}

static GrauDaDescoberta redeSegundaBuscaPorEndereco(const EstadoRede& r) {
  return (r.caminhoParaABaseConfigurado.valor == BASE_PELO_AP) ? DESCOBERTA_VARRIMENTO : DESCOBERTA_CLIENTES;
}

static void redeDescobrirABase(const EstadoRede& r) {
  //  Endereço escrito à mão é sobreposição: é este, não se procura.
  if (r.enderecoDaBase.valor[0] != '\0') {
    redeCopiarTexto(redeEnderecoDaBase, sizeof(redeEnderecoDaBase), r.enderecoDaBase.valor);
    redeGrau             = DESCOBERTA_PARADA;
    redeOrigemDoEndereco.definir(ORIGEM_CONFIGURACAO);   // não foi achada, foi dada
    return;
  }

  if (redeGrau == DESCOBERTA_PARADA) return;

  if (redeGrau == DESCOBERTA_EM_PAUSA) {
    if ((agoraEmMs() - redeMillisDaUltimaBusca) < REDE_INTERVALO_ENTRE_DESCOBERTAS_MS) return;
    redeGrau = DESCOBERTA_SONDA;
    return;
  }

  bool achou = false;
  switch (redeGrau) {
    case DESCOBERTA_SONDA:
      //  A sonda abre sempre a volta: é aqui que se vê por onde se pode procurar.
      redeStaNoInicioDaVolta = (WiFi.status() == WL_CONNECTED);
      redeApNoInicioDaVolta  = redeApSubiu;
      achou = redeGrauDaSonda();
      if (!achou) redeGrau = DESCOBERTA_MDNS;
      break;

    case DESCOBERTA_MDNS:
      achou = redeGrauDoMdns();
      if (!achou) redeGrau = redePrimeiraBuscaPorEndereco(r);
      break;

    case DESCOBERTA_CLIENTES:
      achou = redeGrauDosClientes();
      if (!achou) {
        //  Se foi a primeira das duas, ainda falta a outra; se foi a segunda,
        //  a volta fecha aqui.
        if (redePrimeiraBuscaPorEndereco(r) == DESCOBERTA_CLIENTES) {
          redeGrau = redeSegundaBuscaPorEndereco(r);
        } else {
          redeFecharAVolta(r);
        }
      }
      break;

    case DESCOBERTA_VARRIMENTO:
      //  Vem aos pedaços: o índice a voltar a um é que assinala o fim.
      achou = redeGrauDoVarrimento();
      if (!achou && redeProximoDoVarrimento == 1) {
        if (redePrimeiraBuscaPorEndereco(r) == DESCOBERTA_VARRIMENTO) {
          redeGrau = redeSegundaBuscaPorEndereco(r);
        } else {
          redeFecharAVolta(r);
        }
      }
      break;

    default:
      break;
  }
}

//  O que a rede lê da base, da mesma publicação.
struct FalhasDaBase {
  uint32_t falhasSeguidas;
  bool     temUltimoPedido;
  int64_t  ultimoPedidoEmMs;
};

static void redeCopiarFalhasDaBase(const EstadoBase& base, void* contexto) {
  FalhasDaBase& f    = *static_cast<FalhasDaBase*>(contexto);
  f.falhasSeguidas   = base.falhasSeguidasDaBase.valor;
  f.temUltimoPedido  = base.ultimoPedidoEmMs.valorJaExisteFuncao();
  f.ultimoPedidoEmMs = base.ultimoPedidoEmMs.valor;
}

//  Quando é que o endereço publicado deixou de servir: quando quem fala com a
//  Base diz que ela não responde, com REDE_FALHAS_DA_BASE_PARA_REPETIR falhas
//  seguidas. É o sinal certo, e ler um estado não acopla nada.
//
//  AS FALHAS TÊM DE SER DESTE ENDEREÇO: o último pedido tem de ser posterior a
//  ele ter sido aceite. Depois de se redescobrir a Base, as falhas da base só
//  voltam a zero no primeiro pedido que ela atenda; sem esta condição, voltava
//  a procurar-se a cada intervalo até esse pedido chegar.
static void redeRepetirDescobertaSeAImagemEnvelheceu(const EstadoRede& r) {
  if (r.enderecoDaBase.valor[0] != '\0') return;            // dado à mão, não se mexe
  if (redeGrau != DESCOBERTA_PARADA) return;          // já anda à procura
  if (redeEnderecoDaBase[0] == '\0') {
    redeGrau = DESCOBERTA_SONDA;
    return;
  }

  if ((agoraEmMs() - redeMillisDaUltimaBusca) < REDE_INTERVALO_ENTRE_DESCOBERTAS_MS) return;

  FalhasDaBase base = {};
  baseConsultar(redeCopiarFalhasDaBase, &base);
  if (base.falhasSeguidas < REDE_FALHAS_DA_BASE_PARA_REPETIR) return;
  if (!base.temUltimoPedido || base.ultimoPedidoEmMs <= redeMillisDoEnderecoAceite) return;

  redeEnderecoDaBase[0]   = '\0';
  redeOrigemDoEndereco.semValor();
  redeGrau                = DESCOBERTA_SONDA;
  redeProximoDoVarrimento = 1;
  redeMillisDaUltimaBusca = agoraEmMs();
}

// ---------------------------------------------------------------------------
//  A sondagem de pontos — trocar de extensor quando o sinal piorou
// ---------------------------------------------------------------------------
//  O begin() escolhe o ponto mais forte DAQUELE momento e fica com ele. Depois
//  de uma queda ou de uma falta de luz, esse momento pode ser o de um extensor
//  afastado, com o ponto próximo ainda a arrancar. Sem nada que o corrija,
//  ficava assim meses.
//
//  O PONTO BOM é o último ponto de acesso que a rede deu como bom: é com ele
//  que se compara cada ligação nova. Vive em RAM: depois de um arranque não há
//  nenhum.
//
//  QUANDO SE ARMA — decide-se em cada ligação nova, e só aí:
//    com ponto bom   ligou a um BSSID diferente do ponto bom, pelo menos
//                    REDE_MARGEM_DA_SONDAGEM_DB pior e abaixo do limiar.
//    sem ponto bom   o arranque. Uma falta de luz leva-o. Arma-se só por estar
//                    abaixo do limiar.
//  Quando não se arma, a ligação passa a ser o ponto bom.
//
//  COMO CORRE: a primeira sondagem REDE_PRIMEIRA_SONDAGEM_MS depois de ligar,
//  e depois de hora a hora. Cada uma é um varrimento assíncrono só deste SSID,
//  colhido nas passagens seguintes. Tira o rádio do canal durante uns
//  segundos, e é por isso que é rara.
//
//  O QUE SE CONCLUI de cada uma, por esta ordem:
//    um outro melhor      melhor pela margem: troca-se para ele.
//    nenhum outro BSSID   só armada no arranque: não há repetidores. O ponto
//                         atual passa a ponto bom e desarma.
//    ponto bom ausente    só armada por troca: os repetidores estão provados,
//                         portanto o ponto bom que não aparece está desligado.
//                         Ao fim de um dia seguido sem ele, o ponto atual passa
//                         a ponto bom: o router pode ter sido trocado.
//    nada melhor          conta-se. Ao fim de REDE_SONDAGENS_ATE_DESISTIR, o
//                         ponto atual passa a ponto bom e desarma.
//
//  A TROCA NÃO É UMA QUEDA: não sai "rede caiu" nem "rede ligada", não conta
//  para a escada e não mexe na descoberta da Base. Sai uma linha só.

static bool redeMesmoBssid(const uint8_t* a, const uint8_t* b) { return memcmp(a, b, 6) == 0; }

static void redeFixarPontoBom(const uint8_t* bssid, int32_t rssi) {
  memcpy(redeBssidDoPontoBom, bssid, 6);
  redeRssiDoPontoBom = rssi;
  redePontoBomExiste = true;
}

//  Não zera as sondagens sem melhoria: depois de desistir, continua a ver-se
//  quantas foram. Zera-as quem arma.
static void redeDesarmarSondagem() {
  if (redeSondagemEmCurso) WiFi.scanDelete();
  redeSondagemEmCurso = false;
  redeSondagemArmada  = false;
}

//  Na transição para ligada, fora de uma troca.
static void redeAvaliarLigacaoNova() {
  redeDesarmarSondagem();

  const uint8_t* bssid = WiFi.BSSID();
  if (bssid == nullptr) return;
  const int32_t rssi   = WiFi.RSSI();
  const bool    abaixo = (rssi < REDE_LIMIAR_DA_SONDAGEM_DBM);

  bool armar = abaixo;
  if (redePontoBomExiste) {
    armar = abaixo && !redeMesmoBssid(bssid, redeBssidDoPontoBom) &&
            (rssi <= redeRssiDoPontoBom - REDE_MARGEM_DA_SONDAGEM_DB);
  }

  if (armar) {
    redeSondagemArmada          = true;
    redeSondagemPorTroca        = redePontoBomExiste;
    redeSondagensSemMelhoria    = 0;
    redeSondagensSemPontoBom  = 0;
    redeMillisDaProximaSondagem = agoraEmMs() + REDE_PRIMEIRA_SONDAGEM_MS;
  } else {
    redeFixarPontoBom(bssid, rssi);
  }
}

static void redeTrocarDePonto(const EstadoRede& r, const uint8_t* bssid, int32_t canal,
                              int32_t rssiAntes) {
  redeDesarmarSondagem();
  redeATrocarDePonto   = true;
  redeRssiAntesDaTroca = rssiAntes;

  //  disconnect(false), pela armadilha do cabeçalho.
  WiFi.disconnect(false);
  redeRazaoDoDesligar = 0;
  WiFi.begin(r.nomeDaRede.valor, r.passwordDaRede.valor, canal, bssid);

  //  A partir daqui é uma tentativa como as outras: se esgotar o prazo, conta
  //  como falha e entra na escada.
  redeSituacao          = STA_A_LIGAR;
  redeMillisDaTentativa = agoraEmMs();
  redeMillisSemRede     = agoraEmMs();
}

static void redeTratarDaSondagem(const EstadoRede& r) {
  if (!redeSondagemArmada || redeSituacao != STA_LIGADA) return;
  const int64_t agora = agoraEmMs();

  if (!redeSondagemEmCurso) {
    if (agora < redeMillisDaProximaSondagem) return;
    const int16_t arranque = WiFi.scanNetworks(
        /*assincrono*/ true, /*ocultas*/ false, /*passivo*/ false,
        (uint32_t)REDE_TEMPO_POR_CANAL_DA_SONDAGEM_MS, /*todos os canais*/ 0, r.nomeDaRede.valor);
    if (arranque == WIFI_SCAN_FAILED) {
      redeResultadoDaUltimaSondagem.definir(SONDAGEM_FALHOU);
      redeMillisDaProximaSondagem   = agora + REDE_INTERVALO_ENTRE_SONDAGENS_MS;
      return;
    }
    redeSondagemEmCurso          = true;
    redeMillisDoInicioDaSondagem = agora;
    return;
  }

  const int16_t achados = WiFi.scanComplete();
  if (achados == WIFI_SCAN_RUNNING) {
    if ((agora - redeMillisDoInicioDaSondagem) >= REDE_LIMITE_DA_SONDAGEM_MS) {
      WiFi.scanDelete();
      redeSondagemEmCurso           = false;
      redeResultadoDaUltimaSondagem.definir(SONDAGEM_FALHOU);
      redeMillisDaProximaSondagem   = agora + REDE_INTERVALO_ENTRE_SONDAGENS_MS;
    }
    return;
  }
  redeSondagemEmCurso = false;

  //  Uma sondagem que falha não conta como "nada melhor": não se sabe.
  if (achados < 0) {
    redeResultadoDaUltimaSondagem.definir(SONDAGEM_FALHOU);
    redeMillisDaProximaSondagem   = agora + REDE_INTERVALO_ENTRE_SONDAGENS_MS;
    return;
  }

  uint8_t        bssidAtual[6] = {0};
  const uint8_t* atual         = WiFi.BSSID();
  if (atual != nullptr) memcpy(bssidAtual, atual, 6);
  const int32_t rssiAtual = WiFi.RSSI();

  //  O SSID filtra-se também aqui: o filtro do varrimento não é igual em todas
  //  as versões do core.
  uint8_t outros        = 0;
  bool    viuPontoBom = false;
  int     melhor        = -1;
  int32_t rssiMelhor    = 0;
  for (int i = 0; i < achados; i++) {
    if (strcmp(WiFi.SSID(i).c_str(), r.nomeDaRede.valor) != 0) continue;
    const uint8_t* bssid = WiFi.BSSID(i);
    if (bssid == nullptr || redeMesmoBssid(bssid, bssidAtual)) continue;
    outros++;
    if (redePontoBomExiste && redeMesmoBssid(bssid, redeBssidDoPontoBom)) viuPontoBom = true;
    if (melhor < 0 || WiFi.RSSI(i) > rssiMelhor) {
      melhor     = i;
      rssiMelhor = WiFi.RSSI(i);
    }
  }

  //  Um ponto melhor pela margem ganha sempre, seja o ponto bom ou outro.
  if (melhor >= 0 && rssiMelhor >= rssiAtual + REDE_MARGEM_DA_SONDAGEM_DB) {
    uint8_t bssidNovo[6];
    memcpy(bssidNovo, WiFi.BSSID(melhor), 6);
    const int32_t canal = WiFi.channel(melhor);
    WiFi.scanDelete();
    redeResultadoDaUltimaSondagem.definir(SONDAGEM_TROCOU);
    redeTrocarDePonto(r, bssidNovo, canal, rssiAtual);
    return;
  }
  WiFi.scanDelete();

  if (!redeSondagemPorTroca && outros == 0) {
    redeResultadoDaUltimaSondagem.definir(SONDAGEM_SO_UM_PONTO);
    redeFixarPontoBom(bssidAtual, rssiAtual);
    redeDesarmarSondagem();
    return;
  }

  if (redeSondagemPorTroca && !viuPontoBom) {
    redeResultadoDaUltimaSondagem.definir(SONDAGEM_PONTO_BOM_AUSENTE);
    redeSondagensSemPontoBom++;
    if (redeSondagensSemPontoBom >= REDE_SONDAGENS_SEM_PONTO_BOM_ATE_DESISTIR) {
      redeFixarPontoBom(bssidAtual, rssiAtual);
      redeDesarmarSondagem();
      return;
    }
    redeMillisDaProximaSondagem = agora + REDE_INTERVALO_ENTRE_SONDAGENS_MS;
    return;
  }

  //  Seguidas quer dizer seguidas: o ponto bom voltou a aparecer.
  redeSondagensSemPontoBom    = 0;
  redeResultadoDaUltimaSondagem.definir(SONDAGEM_SEM_MELHORIA);
  redeSondagensSemMelhoria++;
  if (redeSondagensSemMelhoria >= REDE_SONDAGENS_ATE_DESISTIR) {
    redeFixarPontoBom(bssidAtual, rssiAtual);
    redeDesarmarSondagem();
    return;
  }
  redeMillisDaProximaSondagem = agora + REDE_INTERVALO_ENTRE_SONDAGENS_MS;
}

// ---------------------------------------------------------------------------
//  A máquina da STA
// ---------------------------------------------------------------------------

static void redeTratarDaSta(const EstadoRede& r) {
  const bool ligada = (WiFi.status() == WL_CONNECTED);

  if (!redeTemCredenciais(r)) {
    //  Pela bandeira e não pela situação: ver a nota das bandeiras no interior.
    if (!redeAvisouSemCredenciais) {
      registarLog(LOG_AVISO, LOG_REDE_SEM_CREDENCIAIS, 0);
      redeAvisouSemCredenciais = true;
    }
    redeSituacao = STA_SEM_CREDENCIAIS;
    return;
  }

  if (ligada) {
    if (redeSituacao != STA_LIGADA) {
      if (redeATrocarDePonto) {
        //  O fim de uma troca: uma linha só, e o ponto novo passa a ponto bom.
        //  Não se avalia como ligação nova, senão podia voltar a armar.
        const int32_t rssi  = WiFi.RSSI();
        const int32_t valor = (int32_t)labs((long)redeRssiAntesDaTroca) * 1000 +
                              (int32_t)labs((long)rssi);
        registarLog(LOG_NOTA, LOG_REDE_TROCOU_DE_PONTO, valor);
        const uint8_t* bssid = WiFi.BSSID();
        if (bssid != nullptr) redeFixarPontoBom(bssid, rssi);
        redeATrocarDePonto = false;
      } else {
        registarLog(LOG_NOTA, LOG_REDE_LIGADA, (int32_t)WiFi.RSSI());
        redeAvaliarLigacaoNova();
      }
      redeSituacao           = STA_LIGADA;
      redeFalhasSeguidas     = 0;
      redeEsperaEmCursoMs    = 0;
      redeMillisSemRede      = 0;
      redeMillisDaUltimaNota = 0;
      redeAvisouQueNaoLigou  = false;   // o episódio sem rede acabou
      redeRazaoDoDesligar    = 0;       // a próxima razão é a da queda

      //  Uma sub-rede nova acabou de aparecer. Se a Base ainda não foi achada,
      //  a volta em curso — ou a que já fechou — correu sem ela: a sonda só
      //  saiu pelo AP e o varrimento não tinha onde varrer. Recomeça-se já pela
      //  sonda. Em hardware, a volta velha ainda estava nos clientes do AP
      //  quando a STA ligou, e a Base só apareceu aos 41 s quando podia ter
      //  sido aos 7.
      if (redeGrau != DESCOBERTA_PARADA) {
        redeGrau                = DESCOBERTA_SONDA;
        redeProximoDoVarrimento = 1;
      }
    }
    return;
  }

  //  Daqui para baixo não está ligada.
  if (redeSituacao == STA_LIGADA) {
    //  O evento chega em milissegundos e esta tarefa olha de segundos a
    //  segundos, portanto a razão já cá está quase sempre. Quando não está,
    //  sai o zero.
    redeHouveFalha         = true;
    redeRazaoDaUltimaFalha = redeRazaoDoDesligar;
    registarLog(LOG_AVISO, LOG_REDE_CAIU, (int32_t)redeRazaoDaUltimaFalha);
    redeDesarmarSondagem();   // a ligação nova decide de novo
    redeSituacao        = STA_A_AGUARDAR;
    redeFalhasSeguidas  = 0;
    redeMillisSemRede   = agoraEmMs();
    redeMillisDaEspera  = agoraEmMs();
    redeEsperaEmCursoMs = 0;        // a primeira volta é imediata
    return;
  }

  if (redeSituacao == STA_SEM_CREDENCIAIS) {
    //  Há credenciais: a primeira volta é imediata.
    redeSituacao             = STA_A_AGUARDAR;
    redeMillisSemRede        = agoraEmMs();
    redeMillisDaEspera       = agoraEmMs();
    redeEsperaEmCursoMs      = 0;
    redeAvisouSemCredenciais = false;
    return;
  }

  if (redeSituacao == STA_A_LIGAR) {
    //  Uma razão definitiva acaba a tentativa logo; as outras esperam o prazo.
    const bool definitiva = redeRazaoEDefinitiva(redeRazaoDoDesligar);
    if (!definitiva && (agoraEmMs() - redeMillisDaTentativa) < REDE_TEMPO_MAXIMO_A_LIGAR_MS) {
      return;   // ainda dentro do prazo
    }
    redeATrocarDePonto = false;   // se era uma troca, falhou como outra qualquer
    redeFalhasSeguidas++;

    //  A razão guarda-se em todas as falhas, para se ver a da mais recente. No
    //  log só a primeira do episódio; as seguintes ficam para a nota.
    redeHouveFalha         = true;
    redeRazaoDaUltimaFalha = redeRazaoDoDesligar;
    if (!redeAvisouQueNaoLigou) {
      registarLog(LOG_AVISO, LOG_REDE_NAO_LIGOU, (int32_t)redeRazaoDaUltimaFalha);
      redeAvisouQueNaoLigou = true;
    }

    redeSituacao        = STA_A_AGUARDAR;
    redeMillisDaEspera  = agoraEmMs();
    redeEsperaEmCursoMs = redeEsperaDaEscada(r);
    return;
  }

  //  STA_A_AGUARDAR
  if ((agoraEmMs() - redeMillisDaEspera) >= redeEsperaEmCursoMs) {
    if (redeLigarASta(r)) redeSituacao = STA_A_LIGAR;
  }
}

//  A nota de persistência, para os logs não ficarem só com uma linha repetida
//  mil vezes.
static void redeNotaDePersistencia() {
  if (redeSituacao == STA_LIGADA || redeSituacao == STA_SEM_CREDENCIAIS) return;
  if (redeMillisSemRede == 0) return;

  const int64_t agora       = agoraEmMs();
  const int64_t desdeAUltima = (redeMillisDaUltimaNota == 0) ? (agora - redeMillisSemRede)
                                                             : (agora - redeMillisDaUltimaNota);
  if (desdeAUltima < REDE_INTERVALO_DA_NOTA_MS) return;

  //  O valor de um log é int32_t: converte-se aqui. Em minutos, só dá a volta
  //  ao fim de quatro mil anos sem rede.
  const int32_t minutos = (int32_t)((agora - redeMillisSemRede) / 60000LL);
  registarLog(LOG_AVISO, LOG_REDE_A_INSISTIR, minutos);
  redeMillisDaUltimaNota = agora;
}

// ---------------------------------------------------------------------------
//  Por onde está a Base, e com que sinal
// ---------------------------------------------------------------------------
//  O caminho tira-se do endereço: na sub-rede do AP — que é sempre /24, ver
//  redeSubirOAp — está pelo AP; noutra qualquer, está pela STA. Não se
//  pergunta à configuração, que só ordena a procura e pode estar mal
//  preenchida.
//  Falso sem endereço: aí não se sabe.
static bool redeCaminhoDaBase(const char* enderecoDaBase, CaminhoParaABase& caminho) {
  IPAddress base;
  if (enderecoDaBase == nullptr || enderecoDaBase[0] == '\0' || !base.fromString(enderecoDaBase)) {
    return false;
  }
  const IPAddress ap           = WiFi.softAPIP();
  const bool      mesmaSubRede = (base[0] == ap[0] && base[1] == ap[1] && base[2] == ap[2]);
  caminho = mesmaSubRede ? BASE_PELO_AP : BASE_PELA_STA;
  return true;
}

//  O sinal com que o AP recebe a Base, em dBm. Falso quando não se sabe.
//
//  O ESP32 dá o sinal de cada cliente do AP pelo MAC, e da Base só se conhece o
//  IP. A ponte é a tabela de concessões do DHCP do AP. Uma Base com endereço
//  fixo não passa pelo DHCP: nesse caso só se sabe qual é quando é o único
//  cliente. Com mais de um e nenhum casamento, não se sabe — mostrar o sinal de
//  um telemóvel como se fosse o da Base era pior do que não mostrar nada.
static bool redeSinalDaBaseNoAp(const char* enderecoDaBase, int32_t& rssi) {
  IPAddress base;
  if (!base.fromString(enderecoDaBase)) return false;

  wifi_sta_list_t estacoes = {};
  if (esp_wifi_ap_get_sta_list(&estacoes) != ESP_OK || estacoes.num <= 0) return false;

  wifi_sta_mac_ip_list_t comIp = {};
  if (esp_wifi_ap_get_sta_list_with_ip(&estacoes, &comIp) == ESP_OK) {
    for (int i = 0; i < comIp.num; i++) {
      //  Os dois em ordem de rede: o IPAddress guarda os octetos como chegam.
      if (comIp.sta[i].ip.addr != (uint32_t)base) continue;
      for (int j = 0; j < estacoes.num; j++) {
        if (memcmp(estacoes.sta[j].mac, comIp.sta[i].mac, 6) == 0) {
          rssi = (int32_t)estacoes.sta[j].rssi;
          return true;
        }
      }
    }
  }

  if (estacoes.num == 1) {
    rssi = (int32_t)estacoes.sta[0].rssi;
    return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
//  O retrato — monta-se completo e publica-se de uma vez
// ---------------------------------------------------------------------------
//  Só os dados de estado. Os parâmetros foram carregados no arranque e não
//  mudam em execução.

static void redeApurarEstado(EstadoRede& d, int64_t cadenciaEmMs) {
  // --- o AP ---
  d.apNoAr.definir(redeApSubiu);
  d.canalDoAp.definir((uint8_t)WiFi.channel());
  d.clientesNoAp.definir((uint8_t)WiFi.softAPgetStationNum());
  d.mdnsNoAr.definir(redeMdnsSubiu);

  // --- a STA ---
  //  O IP, o sinal e o BSSID só têm valor com a STA ligada.
  d.situacaoDaSta.definir(redeSituacao);
  const uint8_t* bssid = WiFi.BSSID();
  if (redeSituacao == STA_LIGADA && bssid != nullptr) {
    char ip[16];
    redeGuardarIp(ip, sizeof(ip), WiFi.localIP());
    d.ipDaSta.definir(ip);
    d.sinalDaSta.definir((int32_t)WiFi.RSSI());
    d.bssidDaSta.definir(bssid);
  } else {
    d.ipDaSta.semValor();
    d.sinalDaSta.semValor();
    d.bssidDaSta.semValor();
  }

  d.tentativasFalhadasSeguidas.definir(redeFalhasSeguidas);
  if (redeHouveFalha) d.razaoDaUltimaFalha.definir((RazaoDoWifi)redeRazaoDaUltimaFalha);
  else                d.razaoDaUltimaFalha.semValor();

  if (redeSituacao == STA_A_AGUARDAR && redeEsperaEmCursoMs > 0) {
    d.proximaTentativaEmMs.definir(redeMillisDaEspera + redeEsperaEmCursoMs);
  } else {
    d.proximaTentativaEmMs.semValor();
  }

  // --- a sondagem ---
  d.temPontoBom.definir(redePontoBomExiste);
  if (redePontoBomExiste) {
    d.bssidDoPontoBom.definir(redeBssidDoPontoBom);
    d.sinalDoPontoBom.definir(redeRssiDoPontoBom);
  } else {
    d.bssidDoPontoBom.semValor();
    d.sinalDoPontoBom.semValor();
  }

  if (redeSondagemEmCurso) {
    d.situacaoDaSondagem.definir(SONDAGEM_EM_CURSO);
  } else if (redeSondagemArmada) {
    d.situacaoDaSondagem.definir(redeSondagemPorTroca ? SONDAGEM_ARMADA_POR_TROCA
                                                      : SONDAGEM_ARMADA_NO_ARRANQUE);
  } else {
    d.situacaoDaSondagem.definir(SONDAGEM_DESARMADA);
  }
  if (redeSondagemArmada && !redeSondagemEmCurso) {
    d.proximaSondagemEmMs.definir(redeMillisDaProximaSondagem);
  } else {
    d.proximaSondagemEmMs.semValor();
  }
  d.resultadoDaUltimaSondagem = redeResultadoDaUltimaSondagem;
  d.sondagensSemMelhoria.definir(redeSondagensSemMelhoria);
  d.sondagensSemPontoBom.definir(redeSondagensSemPontoBom);

  // --- a Base ---
  //  O endereço, a origem e o caminho só têm valor com a Base conhecida; o
  //  sinal, só pelo AP e com a Base identificada entre os clientes.
  if (redeEnderecoDaBase[0] != '\0') {
    d.enderecoDaBaseApurado.definir(redeEnderecoDaBase);
    d.origemDoEnderecoDaBase = redeOrigemDoEndereco;
  } else {
    d.enderecoDaBaseApurado.semValor();
    d.origemDoEnderecoDaBase.semValor();
  }

  CaminhoParaABase caminho = BASE_PELA_STA;
  if (redeCaminhoDaBase(redeEnderecoDaBase, caminho)) d.caminhoParaABaseEmUso.definir(caminho);
  else                                                d.caminhoParaABaseEmUso.semValor();

  bool alcancavel = false;
  if (d.caminhoParaABaseEmUso.valorJaExisteFuncao()) {
    alcancavel = (caminho == BASE_PELO_AP) ? redeApSubiu : (redeSituacao == STA_LIGADA);
  }
  d.baseAlcancavel.definir(alcancavel);

  int32_t rssiDaBase = 0;
  if (d.caminhoParaABaseEmUso.valorJaExisteFuncao() && caminho == BASE_PELO_AP &&
      redeSinalDaBaseNoAp(redeEnderecoDaBase, rssiDaBase)) {
    d.sinalDaBaseNoAp.definir(rssiDaBase);
  } else {
    d.sinalDaBaseNoAp.semValor();
  }

  d.grauDaDescoberta.definir(redeGrau);
  if (redeUltimoEnderecoVarrido[0] != '\0') {
    d.ultimoEnderecoVarrido.definir(redeUltimoEnderecoVarrido);
  } else {
    d.ultimoEnderecoVarrido.semValor();
  }
  if (redeGrau == DESCOBERTA_EM_PAUSA) {
    d.proximaDescobertaEmMs.definir(redeMillisDaUltimaBusca + REDE_INTERVALO_ENTRE_DESCOBERTAS_MS);
  } else {
    d.proximaDescobertaEmMs.semValor();
  }

  // --- a tarefa ---
  d.pilhaMinimaLivre.definir(pilhaMinimaLivreDestaTarefa());
  d.pilhaTotal.definir(PILHA_DA_REDE);
  d.cadenciaMs.definir(cadenciaEmMs);
  d.estadoAtualizadoEmMs.definir(agoraEmMs());
}

// ---------------------------------------------------------------------------
//  Cadência
// ---------------------------------------------------------------------------
//  Devagar quando não há nada a fazer, depressa quando há. O recuo de quem
//  falha não está aqui: está na escada, e é ela que decide QUANDO se tenta.

static int64_t redeProximaEsperaEmMs() {
  const bool estavel = (redeSituacao == STA_LIGADA || redeSituacao == STA_SEM_CREDENCIAIS);
  const bool procura = (redeGrau != DESCOBERTA_PARADA && redeGrau != DESCOBERTA_EM_PAUSA);

  //  Uma sondagem em curso colhe-se depressa, para o rádio não ficar mais
  //  tempo do que o preciso por conta dela.
  if (estavel && !procura && !redeSondagemEmCurso) return REDE_CADENCIA_ESTAVEL_MS;
  return REDE_CADENCIA_ATIVA_MS;
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void redeTarefa(void* /*parametro*/) {
  //  Os parâmetros gravados, por cima dos valores iniciais. Espera-se por eles
  //  e só por eles: com a flash avariada a configuracao devolve na mesma, e
  //  ficam os iniciais — o AP sobe sempre, que é a via de recuperação.
  configuracaoCarregar(REGISTO_DA_TAREFA, &redeTrabalho);
  redeCompletarParametros(redeTrabalho);

  redeSubirOAp(redeTrabalho);
  redeSubirOMdns(redeTrabalho);

  for (;;) {
    redeTratarDaSta(redeTrabalho);
    redeTratarDaSondagem(redeTrabalho);
    redeNotaDePersistencia();

    redeRepetirDescobertaSeAImagemEnvelheceu(redeTrabalho);
    redeDescobrirABase(redeTrabalho);

    const int64_t espera = redeProximaEsperaEmMs();
    redeApurarEstado(redeTrabalho, espera);
    estadoDaTarefa.publicar(redeTrabalho);

    vTaskDelay(pdMS_TO_TICKS(espera));
  }
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  O texto que a logs mostra ao lado do valor cru. São puros: só o valor, sem
//  estados nem trancas, porque correm na tarefa de quem pede a lista.

static void redeTraduzirApNoAr(int32_t valor, char* destino, size_t tamanho) {
  if (valor < 0) snprintf(destino, tamanho, "o AP não subiu");
  else           snprintf(destino, tamanho, "canal %ld", (long)valor);
}

static void redeTraduzirRssi(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%ld dBm", (long)valor);
}

//  Os minutos sem rede, na forma única das durações.
static void redeTraduzirInsistencia(int32_t valor, char* destino, size_t tamanho) {
  char duracao[LARGURA_DA_DURACAO];
  formatarDuracao((int64_t)valor * 60000LL, duracao, sizeof(duracao));
  snprintf(destino, tamanho, "sem rede há %s", duracao);
}

//  O zero aqui é o prazo esgotado sem o Wi-Fi ter dito nada.
static void redeTraduzirNaoLigou(int32_t valor, char* destino, size_t tamanho) {
  const char* texto = redeRotuloDaRazao(valor);
  if (valor == 0)   snprintf(destino, tamanho, "prazo esgotado sem razão do Wi-Fi");
  else if (texto)   snprintf(destino, tamanho, "%s", texto);
  else              destino[0] = '\0';
}

//  O zero aqui é a queda vista antes de o evento chegar.
static void redeTraduzirCaiu(int32_t valor, char* destino, size_t tamanho) {
  const char* texto = redeRotuloDaRazao(valor);
  if (valor == 0)   snprintf(destino, tamanho, "sem razão do Wi-Fi");
  else if (texto)   snprintf(destino, tamanho, "%s", texto);
  else              destino[0] = '\0';
}

//  |RSSI antes| × 1000 + |RSSI depois|: 86059 é de -86 para -59 dBm.
static void redeTraduzirTrocaDePonto(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "de -%ld para -%ld dBm", (long)(valor / 1000), (long)(valor % 1000));
}

//  grau × 1000 + último octeto: 4164 é o varrimento a achá-la no .164.
static void redeTraduzirBaseEncontrada(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s, .%ld", redeRotuloDoGrau(valor / 1000), (long)(valor % 1000));
}

static void redeTraduzirBaseNaoEncontrada(int32_t valor, char* destino, size_t tamanho) {
  const bool naSta          = (valor & REDE_PROCURADA_NA_STA)    != 0;
  const bool noAp           = (valor & REDE_PROCURADA_NO_AP)     != 0;
  const bool semCredenciais = (valor & REDE_STA_SEM_CREDENCIAIS) != 0;
  const char* texto = (naSta && noAp)         ? "procurada na STA e no AP"
                    : naSta                   ? "procurada só na STA: o AP não estava no ar"
                    : (noAp && semCredenciais) ? "procurada só no AP: a STA não tem credenciais"
                    : noAp                    ? "procurada só no AP: a STA não estava ligada"
                    :                           "sem STA nem AP onde procurar";
  snprintf(destino, tamanho, "%s", texto);
}

// ---------------------------------------------------------------------------
//  O evento do Wi-Fi
// ---------------------------------------------------------------------------
//  A razão de cada desligar da STA. Corre na arduino_events, não na rede, e
//  por isso só guarda o byte: nada de logs, de série nem de trancas.
//
//  A razão "saí eu" é o rasto do disconnect(false) que antecede cada begin()
//  e não diz nada sobre a tentativa; ignora-se.
static void redeAoDesligar(arduino_event_id_t /*evento*/, arduino_event_info_t informacao) {
  const uint8_t razao = informacao.wifi_sta_disconnected.reason;
  if (razao == WIFI_REASON_ASSOC_LEAVE) return;
  redeRazaoDoDesligar = razao;
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void redeIniciar() {
  estadoDaTarefa.iniciar();
  REGISTO_DA_TAREFA.aplicarIniciais(&redeTrabalho);

  //  Antes de qualquer tarefa correr: a consola só vê as tarefas registadas.
  if (!registoRegistar(REGISTO_DA_TAREFA)) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_REGISTADA, (int32_t)BLOCO_DA_REDE);
  }

  LOGS_REGISTAR_TRADUTOR(LOG_AP_NO_AR,             redeTraduzirApNoAr);
  LOGS_REGISTAR_TRADUTOR(LOG_REDE_LIGADA,          redeTraduzirRssi);
  LOGS_REGISTAR_TRADUTOR(LOG_REDE_A_INSISTIR,      redeTraduzirInsistencia);
  LOGS_REGISTAR_TRADUTOR(LOG_REDE_CAIU,            redeTraduzirCaiu);
  LOGS_REGISTAR_TRADUTOR(LOG_REDE_NAO_LIGOU,       redeTraduzirNaoLigou);
  LOGS_REGISTAR_TRADUTOR(LOG_REDE_TROCOU_DE_PONTO, redeTraduzirTrocaDePonto);
  LOGS_REGISTAR_TRADUTOR(LOG_BASE_ENCONTRADA,      redeTraduzirBaseEncontrada);
  LOGS_REGISTAR_TRADUTOR(LOG_BASE_NAO_ENCONTRADA,  redeTraduzirBaseNaoEncontrada);

  WiFi.onEvent(redeAoDesligar, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);

  if (xTaskCreatePinnedToCore(redeTarefa, "rede", PILHA_DA_REDE, nullptr, PRIORIDADE_DA_REDE,
                              &redeHandle, NUCLEO_DA_REDE) != pdPASS) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_CRIADA, (int32_t)BLOCO_DA_REDE);
  }
}
