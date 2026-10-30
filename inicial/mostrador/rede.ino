// ============================================================================
//  rede.ino — AP e STA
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
//  ESCREVE   estado_rede
//  MOSTRA    para a API e o ecrã, o caminho, o IP e o sinal da Base, e o canal
//  LÊ        estado_configuracao (credenciais, caminho para a Base)
//            estado_base         (só as falhas seguidas, para saber quando o
//                                 endereço que publicou deixou de servir)
//
//  CADÊNCIA
//    Interna é variável: devagar quando estável, depressa quando caiu, a
//    abrandar quando insiste em falhar.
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
//    arduino_events. A função registada no redeCriar corre lá, e só guarda a
//    razão num byte; a rede lê-o quando a tentativa esgota o prazo, ou quando
//    dá pela queda da ligação. Um byte lê-se e escreve-se numa instrução só, e
//    por isso não leva tranca.
//
//  PORQUE É QUE ESTA TAREFA FAZ HTTP, SE ISSO É DA BASE
//    Descobrir e falar são trabalhos diferentes, como a sondagem_mundo e o
//    codec_mundo. A base fica transporte puro e nunca sabe que existem dois
//    modos: lê o endereço já resolvido no estado_rede. Em troca, a descoberta
//    tem de tocar num socket — mas só para perguntar "está aí alguém que
//    conheça esta porta", nunca para interpretar o que vem lá dentro.
// ============================================================================

#include "tipos.h"

#include <WiFi.h>
#include <WiFiUdp.h>
#include <ESPmDNS.h>
#include <esp_wifi.h>
#include <esp_wifi_ap_get_sta_list.h>

//  A confirmação HTTP é feita à mão sobre um WiFiClient, e não com o
//  HTTPClient: precisamos de UMA linha de resposta, o código de estado. O
//  HTTPClient traria bastante pilha e heap para não dar nada de novo. A pilha
//  desta tarefa está no vocabulario.h.

static TaskHandle_t redeHandle = nullptr;

// ---------------------------------------------------------------------------
//  Constantes de comportamento
// ---------------------------------------------------------------------------

//  Quatro clientes é o que o AP aceita por omissão, e fica assim de propósito:
//  cada cliente associado é uma sessão TCP potencial contra um servidor que
//  corre no mesmo núcleo das outras tarefas. Subir isto é uma linha, mas é uma
//  decisão de latência e não de conforto.
static const uint8_t  REDE_MAXIMO_DE_CLIENTES_DO_AP = 4;

static const int64_t  REDE_TEMPO_MAXIMO_A_LIGAR_MS  = 20000;

//  A escada do recuo. Nunca desiste — tem TETO, não tem fim. O teto depende do
//  modo porque o custo de tentar não é o mesmo nos dois:
//
//    BASE_PELA_STA — a rede do cliente é a linha de vida. Sem ela não há dados
//      nenhuns, e insistir vale a pena.
//
//    BASE_PELO_AP — a STA só serve os extras (túnel, OTA, dados de mercado). O
//      aparelho funciona sem ela, e cada tentativa TIRA O RÁDIO DO CANAL DO AP,
//      ou seja, interrompe a conversa com a Base, que é o que interessa. Aqui
//      insistir é ativamente mau.
static const int64_t REDE_ESCADA_PELA_STA[] = {  5000,  15000,  30000,  60000 };
static const int64_t REDE_ESCADA_PELO_AP[]  = { 30000,  60000, 120000, 300000 };

//  Nota de persistência: sem isto, uma noite com o router desligado enche o
//  anel dos logs com a mesma linha. Registam-se as transições, e de quinze em
//  quinze minutos uma nota a dizer que ainda não há rede.
static const int64_t REDE_INTERVALO_DA_NOTA_MS = 15LL * 60LL * 1000LL;

static const int64_t REDE_CADENCIA_ESTAVEL_MS  = 5000;
static const int64_t REDE_CADENCIA_ATIVA_MS    = 1000;

//  Espera pela primeira publicação da configuracao. Curta: ela publica logo a
//  seguir a montar a flash, e o AP é a via de recuperação do aparelho.
static const int64_t REDE_ESPERA_PELA_CONFIGURACAO_MS = 50;

//  Descoberta da Base
static const int64_t  REDE_ESPERA_DA_SONDA_MS          = 300;
static const int64_t  REDE_PAUSA_DA_SONDA_MS           = 10;
static const int64_t  REDE_LIMITE_DA_CONFIRMACAO_MS    = 400;
static const int64_t  REDE_LIMITE_DA_LEITURA_MS        = 800;
static const int64_t  REDE_PAUSA_DA_LEITURA_MS         = 10;
static const uint8_t  REDE_ENDERECOS_POR_PASSAGEM      = 16;   // do varrimento
static const uint8_t  REDE_ULTIMO_DA_POOL_DO_AP        = 10;
static const uint32_t REDE_FALHAS_DA_BASE_PARA_REPETIR = 5;
static const int64_t  REDE_INTERVALO_ENTRE_DESCOBERTAS_MS = 30000;

//  Sondagem de pontos. O limiar é o início do sinal fraco; a margem é o que
//  separa um ponto de facto melhor de dois pontos parecidos, entre os quais o
//  aparelho andaria a saltar.
static const int32_t  REDE_LIMIAR_DA_SONDAGEM_DBM          = -70;
static const int32_t  REDE_MARGEM_DA_SONDAGEM_DB           = 8;
static const int64_t  REDE_PRIMEIRA_SONDAGEM_MS            = 10LL * 60LL * 1000LL;
static const int64_t  REDE_INTERVALO_ENTRE_SONDAGENS_MS    = 60LL * 60LL * 1000LL;
static const uint8_t  REDE_SONDAGENS_ATE_DESISTIR          = 3;
static const uint8_t  REDE_SONDAGENS_SEM_REFERENCIA_ATE_DESISTIR = 24;   // um dia
static const int64_t  REDE_TEMPO_POR_CANAL_DA_SONDAGEM_MS  = 120;
static const int64_t  REDE_LIMITE_DA_SONDAGEM_MS           = 10000;

// ---------------------------------------------------------------------------
//  O estado que esta tarefa escreve
// ---------------------------------------------------------------------------

static Estado<EstadoRede> redeEstado;

void redeLer(EstadoRede& destino) { redeEstado.ler(destino); }

static void redePublicar(const EstadoRede& novo) { redeEstado.publicar(novo); }

// ---------------------------------------------------------------------------
//  Interior da tarefa — o que persiste entre passagens
// ---------------------------------------------------------------------------
//  O retrato publicado monta-se de uma vez a partir daqui. Estas variáveis são
//  o interior; o EstadoRede é a fronteira. Ninguém as lê de fora, portanto não
//  há leitura partida ao meio a acautelar.

static SituacaoDaSta redeSituacao          = STA_SEM_CREDENCIAIS;
static bool          redeApSubiu           = false;
static bool          redeMdnsSubiu         = false;
static uint32_t      redeFalhasSeguidas    = 0;
static int64_t       redeMillisDaTentativa = 0;   // início da tentativa em curso
static int64_t       redeMillisDaEspera    = 0;   // início da espera em curso
static int64_t       redeEsperaEmCursoMs   = 0;
static int64_t       redeMillisDaUltimaNota = 0;
static int64_t       redeMillisSemRede     = 0;
static char          redeEnderecoDaBase[16] = "";

//  Os avisos da STA dizem-se uma vez, e é por estas bandeiras e não pela
//  situação. A situação nasce em "sem credenciais", e por isso um aparelho que
//  arrancasse sem credenciais nunca fazia a transição que dava o aviso: o
//  primeiro arranque de fábrica ficava sem linha nenhuma nos logs.
//
//    sem credenciais   uma vez por arranque; as credenciais só mudam gravando
//                      a configuração, e isso reinicia.
//    não ligou         uma vez por episódio sem rede; rearma-se quando a STA
//                      liga.
static bool          redeAvisouSemCredenciais = false;
static bool          redeAvisouQueNaoLigou    = false;

//  A razão do último desligar que o Wi-Fi deu, nos números do ESP-IDF. É a
//  única variável deste ficheiro escrita fora da tarefa rede: escreve-a a
//  função do evento, na arduino_events. Um byte só, e volatile para a rede o
//  ler sempre da memória. Zero é "ainda nenhuma razão": a rede limpa-o antes
//  de cada begin() e quando a STA liga, para que uma queda leve a razão dela e
//  não o rasto das tentativas que a antecederam.
static volatile uint8_t redeRazaoDoDesligar = 0;

//  A razão da última falha concluída — o prazo esgotado de uma tentativa, ou a
//  queda —, tirada do byte de cima no momento da falha. Ao contrário dele, não
//  se limpa quando a STA liga: é o que o diagnóstico mostra, e o que se quer
//  ver depois de a rede voltar é porque é que tinha ido.
static uint8_t          redeRazaoDaUltimaFalha = 0;

//  A sondagem de pontos. O porquê e as regras estão na secção dela, mais
//  abaixo.
enum SituacaoDaSondagem : uint8_t {
  SONDAGEM_DESARMADA          = 0,
  SONDAGEM_ARMADA_POR_TROCA   = 1,
  SONDAGEM_ARMADA_NO_ARRANQUE = 2,
  SONDAGEM_EM_CURSO           = 3
};

//  O que concluiu a última sondagem, para o diagnóstico. Fica até à seguinte.
enum ResultadoDaSondagem : uint8_t {
  SONDAGEM_SEM_RESULTADO      = 0,   // ainda não houve nenhuma
  SONDAGEM_TROCOU             = 1,
  SONDAGEM_SEM_MELHORIA       = 2,
  SONDAGEM_REFERENCIA_AUSENTE = 3,
  SONDAGEM_SO_UM_PONTO        = 4,
  SONDAGEM_FALHOU             = 5
};

static bool    redeReferenciaExiste          = false;
static uint8_t redeBssidDeReferencia[6]      = {0};
static int32_t redeRssiDeReferencia          = 0;
static bool    redeSondagemArmada            = false;
static bool    redeSondagemPorTroca          = false;   // falso = armada no arranque
static bool    redeSondagemEmCurso           = false;
static int64_t redeMillisDaProximaSondagem   = 0;
static int64_t redeMillisDoInicioDaSondagem  = 0;
static uint8_t redeSondagensSemMelhoria      = 0;
static uint8_t redeSondagensSemReferencia    = 0;
static uint8_t redeResultadoDaUltimaSondagem = SONDAGEM_SEM_RESULTADO;

//  Verdadeiro entre o begin() de uma troca e o fim dela, ligada ou falhada. É
//  o que impede a troca de ser contada como queda e como ligação nova.
static bool    redeATrocarDePonto            = false;
static int32_t redeRssiAntesDaTroca          = 0;

//  Graus da escada de descoberta, por esta ordem. O primeiro que der resposta
//  ganha; nenhum deles guarda nada em flash — redescobre-se no arranque, custa
//  cerca de um segundo pelo primeiro grau, e não obriga a persistir uma coisa
//  que a configuracao só grava por ação humana.
enum GrauDaDescoberta : uint8_t {
  DESCOBERTA_PARADA     = 0,   // já se sabe, ou foi dado à mão
  DESCOBERTA_SONDA      = 1,   // difusão UDP — o nosso mDNS caseiro
  DESCOBERTA_MDNS       = 2,   // se estiver de pé, é de borla
  DESCOBERTA_CLIENTES   = 3,   // intervalo do DHCP do nosso AP
  DESCOBERTA_VARRIMENTO = 4,   // 254 endereços da sub-rede da STA, aos pedaços
                               // Estes dois fazem-se sempre os dois; o
                               // caminho_ate_a_base só decide a ordem.

  //  Entre voltas completas da escada. Sem isto, uma Base ausente fazia a
  //  escada rodar de segundo a segundo e escrever um log em cada volta — uma
  //  noite com a Base desligada enchia o anel com a mesma linha.
  DESCOBERTA_EM_PAUSA   = 5
};

static GrauDaDescoberta redeGrau                  = DESCOBERTA_SONDA;
static uint8_t          redeProximoDoVarrimento   = 1;
static int64_t          redeMillisDaUltimaBusca   = 0;

//  O aviso de que a Base não aparece dá-se UMA VEZ, e só volta a dar-se depois
//  de ela ter aparecido outra vez. O que interessa no log é a transição, não a
//  insistência.
static bool             redeJaAvisouQueNaoAcha    = false;

//  Qual o grau que ganhou. O redeGrau mostra o estado ATUAL, e no instante em
//  que encontra passa a "parada" — perdia-se logo a informação mais útil, que é
//  por onde é que ela apareceu. DESCOBERTA_PARADA aqui significa que não foi
//  descoberta nenhuma: veio escrita na configuração.
static uint8_t          redeGrauQueAchou          = DESCOBERTA_PARADA;

static WiFiUDP redeSonda;
static bool    redeSondaAberta = false;

// ---------------------------------------------------------------------------
//  Nomes legíveis — sem acentos, que isto sai pela série
// ---------------------------------------------------------------------------

static const char* redeNomeDaSituacao(SituacaoDaSta situacao) {
  switch (situacao) {
    case STA_SEM_CREDENCIAIS: return "sem credenciais";
    case STA_A_LIGAR:         return "a ligar";
    case STA_LIGADA:          return "ligada";
    case STA_A_AGUARDAR:      return "a aguardar nova tentativa";
  }
  return "?";
}

//  As razões do Wi-Fi, nos números do ESP-IDF. Só as que dizem alguma coisa a
//  quem instala; as outras dão nullptr e mostra-se só o número, que se procura
//  na lista do ESP-IDF. O zero também dá nullptr: o que ele quer dizer depende
//  de quem pergunta, e cada um diz o seu.
//
//  Recebe int32_t e não o enum do ESP-IDF pela razão de sempre: o protótipo
//  gerado vai parar ao mostrador.ino.
static const char* redeTextoDaRazao(int32_t razao) {
  switch (razao) {
    case WIFI_REASON_NO_AP_FOUND:          return "rede nao encontrada";
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:    return "handshake falhou, password errada?";
    case WIFI_REASON_AUTH_FAIL:            return "autenticacao falhou";
    case WIFI_REASON_ASSOC_FAIL:           return "associacao falhou";
    case WIFI_REASON_BEACON_TIMEOUT:       return "sinal do router perdido";
    case WIFI_REASON_CONNECTION_FAIL:      return "ligacao falhou";
  }
  return nullptr;
}

//  As razões que dizem que esta tentativa não vai ligar, por mais que se
//  espere: a password está errada, ou a rede não existe. Com elas a tentativa
//  acaba logo, sem esperar o prazo. As outras podem ser passageiras, e
//  esperam.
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

//  uint8_t pela mesma razão do redeNomeDoGrau.
static const char* redeNomeDaSondagem(uint8_t situacao) {
  switch (situacao) {
    case SONDAGEM_DESARMADA:          return "desarmada";
    case SONDAGEM_ARMADA_POR_TROCA:   return "armada por troca de ponto";
    case SONDAGEM_ARMADA_NO_ARRANQUE: return "armada no arranque";
    case SONDAGEM_EM_CURSO:           return "em curso";
  }
  return "?";
}

static const char* redeNomeDoResultado(uint8_t resultado) {
  switch (resultado) {
    case SONDAGEM_SEM_RESULTADO:      return "nenhuma ainda";
    case SONDAGEM_TROCOU:             return "trocou";
    case SONDAGEM_SEM_MELHORIA:       return "sem melhoria";
    case SONDAGEM_REFERENCIA_AUSENTE: return "referencia ausente";
    case SONDAGEM_SO_UM_PONTO:        return "so um ponto";
    case SONDAGEM_FALHOU:             return "falhou";
  }
  return "?";
}

//  Recebe uint8_t e não GrauDaDescoberta de propósito: o IDE gera protótipos
//  até para as funções static e põe-nos no mostrador.ino, que não conhece este
//  enum — ele é interior da tarefa e não tem nada que ir para o tipos.h, que só
//  leva formas partilhadas.
static const char* redeNomeDoGrau(uint8_t grau) {
  switch (grau) {
    case DESCOBERTA_PARADA:     return "parada";
    case DESCOBERTA_SONDA:      return "sonda em difusao";
    case DESCOBERTA_MDNS:       return "mDNS";
    case DESCOBERTA_CLIENTES:   return "clientes do AP";
    case DESCOBERTA_VARRIMENTO: return "varrimento da sub-rede";
    case DESCOBERTA_EM_PAUSA:   return "em pausa";
  }
  return "?";
}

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

static void redeFormatarBssid(const uint8_t* bssid, char* destino, size_t capacidade) {
  snprintf(destino, capacidade, "%02x:%02x:%02x:%02x:%02x:%02x", bssid[0], bssid[1],
           bssid[2], bssid[3], bssid[4], bssid[5]);
}

static void redeLerConfiguracao(EstadoConfiguracao& destino) {
  configuracaoLer(destino);
}

static bool redeTemCredenciais(const EstadoConfiguracao& config) {
  return config.nomeDaRede[0] != '\0';
}

// ---------------------------------------------------------------------------
//  O AP — sobe uma vez e não volta a ser tocado
// ---------------------------------------------------------------------------
//  O nome e a password vêm da configuracao já calculados: o descritor do
//  parâmetro tem a marca "derivado", e é lá que o mostrXXXX nasce do MAC. Esta
//  tarefa USA, não deriva nada — assim as configurações ficam todas na mesma
//  casa, hoje e no dia em que a regra do nome mudar.
//
//  A password mínima de oito caracteres é garantida pela tabela descritora
//  (o parâmetro recusa menos do que isso), e por isso aqui não há rede de
//  segurança nenhuma: um AP aberto ou um AP que não sobe seriam ambos piores do
//  que o problema que evitavam, e o problema não chega cá.
//
//  LÊ-SE UMA VEZ, NO ARRANQUE, e é decisão: o AP e o mDNS não voltam a olhar
//  para a configuração. Não faz falta — gravar parâmetros pede sempre um
//  reinício (REINICIO_POR_CONFIGURACAO), e é esse reinício que aplica o nome,
//  a password e o endereço novos. Reconfigurar o AP a quente derrubava os
//  clientes a meio, incluindo quem acabou de carregar em "gravar".

static void redeSubirOAp(const EstadoConfiguracao& config) {
  IPAddress endereco;
  if (!endereco.fromString(config.enderecoDoAp)) {
    //  Um endereço ilegível não pode deixar o aparelho sem via de recuperação.
    endereco = IPAddress(192, 168, 5, 1);
  }
  const IPAddress mascara(255, 255, 255, 0);

  //  O hostname tem de ser definido ANTES do mode(): é o que faz o aparelho
  //  aparecer com nome na lista de clientes do router do cliente.
  WiFi.setHostname(config.nomeDoAp);

  WiFi.mode(WIFI_AP_STA);

  //  Alimentado da rede elétrica. O modem sleep só acrescentava latência ao AP
  //  e aos pedidos à Base, sem poupar nada que interesse.
  WiFi.setSleep(false);

  //  Um só dono da reconexão: a política é a escada aqui em baixo, e não o
  //  automatismo do core a lutar com ela.
  WiFi.setAutoReconnect(false);

  WiFi.softAPConfig(endereco, endereco, mascara);

  redeApSubiu = WiFi.softAP(config.nomeDoAp, config.passwordDoAp,
                            /*canal*/ 1, /*oculto*/ 0,
                            REDE_MAXIMO_DE_CLIENTES_DO_AP);

  if (redeApSubiu) {
    registarLog(LOG_NOTA, LOG_AP_NO_AR, (int32_t)WiFi.channel());
  } else {
    registarLog(LOG_FALHA, LOG_AP_NO_AR, -1);
  }
}

// ---------------------------------------------------------------------------
//  O mDNS — útil quando funciona, irrelevante quando não
// ---------------------------------------------------------------------------
//  Nome vazio significa sem mDNS, como está fechado na configuração: a ausência
//  representa-se pelo vazio e não por um booleano paralelo.
//
//  Uma tentativa, guardada, sem repetição. Se falhar, regista-se e segue-se —
//  o mDNS falha em routers com isolamento de clientes e com filtragem de
//  multicast, e nada neste produto pode depender dele. O AP em endereço fixo é
//  que é a promessa.
//
//  Como o AP, lê o nome uma vez no arranque: mudar o nome é gravar e reiniciar.
//
//  Quem ANUNCIA o serviço é a ligacao_local, porque o porto é conhecimento
//  dela. Aqui só se regista o nome e se diz que está de pé.

static void redeSubirOMdns(const EstadoConfiguracao& config) {
  if (config.nomeMdns[0] == '\0') return;

  redeMdnsSubiu = MDNS.begin(config.nomeMdns);
  if (!redeMdnsSubiu) registarLog(LOG_AVISO, LOG_MDNS_FALHOU, 0);
}

// ---------------------------------------------------------------------------
//  A STA — varrimento completo e escolha por sinal
// ---------------------------------------------------------------------------
//  Por omissão o ESP32 faz varrimento rápido: pega no PRIMEIRO ponto de acesso
//  que encontrar com aquele SSID e liga-se, sem comparar sinais. Numa casa com
//  repetidores a anunciar todos a mesma rede, isso é praticamente garantia de
//  escolher o errado — o varrimento começa nos canais baixos e fica-se pelo que
//  aparecer primeiro, que pode ser o mais distante.
//
//  Aconteceu exatamente isso no protótipo: -86 dBm com o router ao lado, porque
//  o módulo estava agarrado a um repetidor noutro sítio da casa.
//
//  Com varrimento completo e ordenação por sinal percorrem-se todos os canais e
//  escolhe-se o mais forte. Custa dois a três segundos por tentativa, e cabem
//  de sobra nos vinte de REDE_TEMPO_MAXIMO_A_LIGAR_MS.
//
//  A escolha é feita uma vez, no begin(), e prende o módulo ao ponto escolhido
//  até a ligação cair. Depois de uma queda ou de uma falta de luz, esse ponto
//  pode ser um extensor afastado, porque o próximo ainda estava a arrancar. Era
//  um limite aceite até se ver em bancada; quem o corrige agora é a sondagem
//  de pontos, mais abaixo.

static bool redeLigarASta(const EstadoConfiguracao& config) {
  if (!redeTemCredenciais(config)) return false;

  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);

  //  disconnect(false): o primeiro argumento é "desligar o rádio", e desligar o
  //  rádio derruba o AP. Nunca true, em circunstância nenhuma.
  WiFi.disconnect(false);

  //  A razão é desta tentativa e de mais nenhuma. O evento que o próprio
  //  disconnect possa gerar chega depois, mas leva a razão "saí eu", que a
  //  função do evento ignora — não vem sujar o que se limpa aqui.
  redeRazaoDoDesligar = 0;

  WiFi.begin(config.nomeDaRede, config.passwordDaRede);

  redeMillisDaTentativa = agoraEmMs();
  return true;
}

//  Índice na escada, com teto. Nunca desiste: a última posição repete-se para
//  sempre.
static int64_t redeEsperaDaEscada(const EstadoConfiguracao& config) {
  const bool     pelaSta = (config.caminhoParaABase == BASE_PELA_STA);
  const int64_t* escada  = pelaSta ? REDE_ESCADA_PELA_STA : REDE_ESCADA_PELO_AP;
  const uint8_t  degraus = 4;

  uint32_t indice = (redeFalhasSeguidas == 0) ? 0 : (redeFalhasSeguidas - 1);
  if (indice >= degraus) indice = degraus - 1;
  return escada[indice];
}

// ---------------------------------------------------------------------------
//  Confirmação de que um endereço é a Base
// ---------------------------------------------------------------------------
//  O critério é RESPONDEU, NÃO FOI 404, E DECLAROU JSON.
//
//  As duas primeiras condições não chegam, e isso aprendeu-se em hardware: um
//  router doméstico responde a QUALQUER caminho — 200 ou 302 para a página de
//  autenticação — e o primeiro ensaio elegeu o gateway em 192.168.1.1 como
//  sendo a Base. Também não serve exigir o 200: uma Base a quem ainda ninguém
//  entregou a lista de parâmetros pode responder àquela rota com um erro, e com
//  esse critério nunca a encontrávamos, precisamente no aparelho acabado de
//  sair da fábrica.
//
//  O tipo de conteúdo é que separa bem: a Base responde sempre em JSON, com
//  parâmetros ou sem eles, e uma página de router é HTML.
//
//  Isto NÃO é conhecer o contrato: usa-se um nome do vocabulário partilhado,
//  olha-se para o código de estado e para um cabeçalho. O corpo é do
//  codec_mundo e aqui nem se lê.
//
//  >>> AQUI: quando a Base tiver a rota de identidade (o /api/estado com
//      nome_produto), passa a confirmar-se a IDENTIDADE e não só a presença.
//      É trocar o caminho e ler um campo. <<<

static bool redeConfirmarQueEBase(const IPAddress& endereco) {
  WiFiClient cliente;
  //  O connect pede o limite em int32_t: converte-se aqui, no ponto de chamada.
  if (!cliente.connect(endereco, 80, (int32_t)REDE_LIMITE_DA_CONFIRMACAO_MS)) {
    return false;
  }

  char pedido[160];
  snprintf(pedido, sizeof(pedido),
           "GET %s HTTP/1.1\r\nHost: %u.%u.%u.%u\r\nConnection: close\r\n\r\n",
           ROTA_DA_BASE_DADOS, endereco[0], endereco[1], endereco[2], endereco[3]);
  cliente.print(pedido);

  const int64_t limite = agoraEmMs() + REDE_LIMITE_DA_LEITURA_MS;
  bool    primeiraLinha  = true;
  bool    codigoServe    = false;
  bool    declarouJson   = false;
  uint8_t linhasLidas    = 0;

  //  Lê a linha de estado e os cabeçalhos, e para na linha em branco. Nunca
  //  toca no corpo: teto de linhas e teto de tempo, para uma resposta enorme ou
  //  um servidor mudo não prenderem a tarefa.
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

static void redeAceitarEndereco(const IPAddress& endereco) {
  redeGuardarIp(redeEnderecoDaBase, sizeof(redeEnderecoDaBase), endereco);
  redeGrauQueAchou        = (uint8_t)redeGrau;   // antes de o apagar
  redeGrau                = DESCOBERTA_PARADA;
  redeJaAvisouQueNaoAcha  = false;

  //  O valor leva as duas coisas, e lê-se de olho na consola: 4164 é "grau 4,
  //  endereço .164". O estado perde-se num reinício, o log não.
  const int32_t valor = (int32_t)redeGrauQueAchou * 1000 + (int32_t)endereco[3];
  registarLog(LOG_NOTA, LOG_BASE_ENCONTRADA, valor);
}

// ---------------------------------------------------------------------------
//  Grau 1 — a sonda em difusão
// ---------------------------------------------------------------------------
//  Um pacote curto para a difusão de cada sub-rede onde possa estar a Base; ela
//  responde, e o ENDEREÇO DE ORIGEM da resposta é o que queremos. Um pacote,
//  resposta em milissegundos, sem multicast e sem pilha de terceiros.
//
//  É mDNS caseiro, e existe por uma razão simples: fazemos os dois firmwares.
//
//  A Base já responde. O que ainda não faz é dizer QUAL Base é: numa rede com
//  mais de uma, ganha a primeira que responder.
//  >>> AQUI: quando houver código de emparelhamento entre o Mostrador e a sua
//      Base, a pergunta leva-o e só a Base certa responde — ou, sem código,
//      vale a primeira, como hoje. Regra por definir; ver as pendências no
//      esquema. <<<

static IPAddress redeDifusaoDe(const IPAddress& endereco, const IPAddress& mascara) {
  IPAddress difusao;
  for (int i = 0; i < 4; i++) difusao[i] = endereco[i] | (uint8_t)(~mascara[i]);
  return difusao;
}

static bool redeGrauDaSonda(const EstadoConfiguracao& config) {
  if (!redeSondaAberta) {
    redeSondaAberta = redeSonda.begin(PORTO_DA_SONDA_DA_BASE);
    if (!redeSondaAberta) return false;
  }

  //  Manda-se pelas duas interfaces explicitamente. Um 255.255.255.255 sairia
  //  só pela rota por omissão, e é a outra que muitas vezes interessa.
  IPAddress destinos[2];
  uint8_t   quantos = 0;

  if (redeApSubiu) {
    destinos[quantos++] = redeDifusaoDe(WiFi.softAPIP(), IPAddress(255, 255, 255, 0));
  }
  if (WiFi.status() == WL_CONNECTED) {
    destinos[quantos++] = redeDifusaoDe(WiFi.localIP(), WiFi.subnetMask());
  }

  for (uint8_t i = 0; i < quantos; i++) {
    redeSonda.beginPacket(destinos[i], PORTO_DA_SONDA_DA_BASE);
    redeSonda.write((const uint8_t*)SONDA_PERGUNTA_PELA_BASE,
                    strlen(SONDA_PERGUNTA_PELA_BASE));
    redeSonda.endPacket();
  }

  const int64_t limite = agoraEmMs() + REDE_ESPERA_DA_SONDA_MS;
  while (agoraEmMs() < limite) {
    const int tamanho = redeSonda.parsePacket();
    if (tamanho > 0) {
      char resposta[32] = {0};
      const int lidos = redeSonda.read((uint8_t*)resposta, sizeof(resposta) - 1);
      if (lidos > 0 && strncmp(resposta, SONDA_RESPOSTA_DA_BASE,
                               strlen(SONDA_RESPOSTA_DA_BASE)) == 0) {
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
//  Grau 3 — a lista de clientes do nosso AP
// ---------------------------------------------------------------------------
//  O caminho mais direto quando a Base está associada ao nosso AP: fomos nós
//  que lhe demos o endereço. Não é exclusivo do modo AP — faz-se sempre, mais
//  cedo ou mais tarde conforme o caminho_ate_a_base.
//
//  A intenção original era casar MAC com IP pela tabela de concessões do nosso
//  DHCP, mas a API que faz isso (esp_netif_get_sta_list) não está exposta neste
//  core. Não faz falta, e a aritmética explica porquê: o AP aceita QUATRO
//  clientes, o DHCP começa no .2, portanto a Base vive entre o .2 e o .5.
//  Varrer até ao .10 cobre tudo com folga, em ligações curtas.
//
//  De borla, cobre também o caso que a tabela de concessões NÃO cobria: uma
//  Base configurada com endereço fixo associa-se ao AP na mesma e nunca passa
//  pelo nosso DHCP — não apareceria em lista nenhuma, mas aparece aqui.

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
//  A sub-rede da STA. Duzentos e cinquenta e quatro endereços
//  são lentos, e por isso NÃO se fazem de uma vez: dezasseis por passagem, com
//  o índice guardado. A tarefa nunca fica presa, e uma varredura completa
//  demora cerca de um minuto e meio a correr por baixo, sem prender ninguém.
//
//  Devolve verdadeiro quando encontra; o fim da sub-rede assinala-se pelo
//  índice a voltar a um.

static bool redeGrauDoVarrimento() {
  if (WiFi.status() != WL_CONNECTED) return false;

  const IPAddress nosso   = WiFi.localIP();
  const IPAddress gateway = WiFi.gatewayIP();
  uint8_t feitos = 0;

  while (feitos < REDE_ENDERECOS_POR_PASSAGEM && redeProximoDoVarrimento <= 254) {
    const uint8_t   ultimo = redeProximoDoVarrimento++;
    const IPAddress candidato(nosso[0], nosso[1], nosso[2], ultimo);
    feitos++;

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
//  Um grau por passagem do ciclo. Nenhum deles prende a tarefa mais do que uma
//  fração de segundo, tirando o varrimento, que já vem aos pedaços.

//  Uma volta da escada que acabe sem achar nada NÃO recomeça já: espera o
//  intervalo, e nesse tempo a tarefa volta à cadência lenta. É o que impede
//  uma Base ausente de fazer a escada rodar sem parar.
//  O uint8_t no parâmetro é pela mesma razão do redeNomeDoGrau: o protótipo
//  gerado vai parar ao mostrador.ino.
static void redeFecharAVolta(uint8_t grauQueFalhou) {
  if (!redeJaAvisouQueNaoAcha) {
    registarLog(LOG_AVISO, LOG_BASE_NAO_ENCONTRADA, (int32_t)grauQueFalhou);
    redeJaAvisouQueNaoAcha = true;
  }
  redeGrau                = DESCOBERTA_EM_PAUSA;
  redeProximoDoVarrimento = 1;
  redeMillisDaUltimaBusca = agoraEmMs();
}

//  Depois do mDNS vêm as duas buscas por endereço: o intervalo do DHCP do nosso
//  AP e o varrimento da sub-rede da STA. Tentam-se AS DUAS, sempre — o
//  caminho_ate_a_base decide apenas QUAL VEM PRIMEIRO.
//
//  Foi assim corrigido depois de uma pergunta que expôs o defeito: em versão
//  anterior o parâmetro ESCOLHIA a busca em vez de a ordenar, e uma Base
//  associada ao AP com `pela_sta` na configuração ficava invisível — as duas
//  buscas procuravam na sub-rede errada e o utilizador não tinha como saber
//  porquê.
//
//  A exclusão nunca se pagou: o intervalo do AP são nove endereços, e o
//  varrimento devolve falso de imediato se a STA não estiver ligada. O
//  parâmetro continua a valer, porque poupa uma busca no caso normal, mas
//  deixa de ser capaz de esconder a Base por estar mal preenchido — e um
//  cliente que mude a Base do router para o AP, ou o contrário, e se esqueça de
//  o dizer, continua a ter produto a funcionar.
static uint8_t redePrimeiraBuscaPorEndereco(const EstadoConfiguracao& config) {
  return (config.caminhoParaABase == BASE_PELO_AP) ? DESCOBERTA_CLIENTES
                                                   : DESCOBERTA_VARRIMENTO;
}

static uint8_t redeSegundaBuscaPorEndereco(const EstadoConfiguracao& config) {
  return (config.caminhoParaABase == BASE_PELO_AP) ? DESCOBERTA_VARRIMENTO
                                                   : DESCOBERTA_CLIENTES;
}

static void redeDescobrirABase(const EstadoConfiguracao& config) {
  //  Endereço escrito à mão é sobreposição: é este, não se procura. Vazio
  //  significa "descobre tu", que é o caso do cliente normal.
  if (config.enderecoDaBase[0] != '\0') {
    redeCopiarTexto(redeEnderecoDaBase, sizeof(redeEnderecoDaBase),
                    config.enderecoDaBase);
    redeGrau         = DESCOBERTA_PARADA;
    redeGrauQueAchou = DESCOBERTA_PARADA;   // não foi achado, foi dado
    return;
  }

  if (redeGrau == DESCOBERTA_PARADA) return;

  if (redeGrau == DESCOBERTA_EM_PAUSA) {
    if ((agoraEmMs() - redeMillisDaUltimaBusca) <
        REDE_INTERVALO_ENTRE_DESCOBERTAS_MS) {
      return;
    }
    redeGrau = DESCOBERTA_SONDA;
    return;
  }

  bool achou = false;
  switch (redeGrau) {
    case DESCOBERTA_SONDA:
      achou = redeGrauDaSonda(config);
      if (!achou) redeGrau = DESCOBERTA_MDNS;
      break;

    case DESCOBERTA_MDNS:
      achou = redeGrauDoMdns();
      if (!achou) redeGrau = (GrauDaDescoberta)redePrimeiraBuscaPorEndereco(config);
      break;

    case DESCOBERTA_CLIENTES:
      achou = redeGrauDosClientes();
      if (!achou) {
        //  Se foi a primeira das duas, ainda falta a outra; se foi a segunda,
        //  a volta fecha aqui.
        if (redePrimeiraBuscaPorEndereco(config) == DESCOBERTA_CLIENTES) {
          redeGrau = (GrauDaDescoberta)redeSegundaBuscaPorEndereco(config);
        } else {
          redeFecharAVolta(DESCOBERTA_CLIENTES);
        }
      }
      break;

    case DESCOBERTA_VARRIMENTO:
      //  Vem aos pedaços: o índice a voltar a um é que assinala o fim da
      //  sub-rede, e só então se passa adiante.
      achou = redeGrauDoVarrimento();
      if (!achou && redeProximoDoVarrimento == 1) {
        if (redePrimeiraBuscaPorEndereco(config) == DESCOBERTA_VARRIMENTO) {
          redeGrau = (GrauDaDescoberta)redeSegundaBuscaPorEndereco(config);
        } else {
          redeFecharAVolta(DESCOBERTA_VARRIMENTO);
        }
      }
      break;

    default:
      break;
  }
}

//  Quando é que o endereço publicado deixou de servir: quando quem fala com a
//  Base diz que ela não responde. É o sinal certo, e ler um estado não acopla
//  nada — é o mecanismo normal da casa.
//
//  Lê o estado_base pelo acessor dela, baseLerEstado().
static void redeRepetirDescobertaSeAImagemEnvelheceu(const EstadoConfiguracao& config) {
  if (config.enderecoDaBase[0] != '\0') return;      // dado à mão, não se mexe
  if (redeGrau != DESCOBERTA_PARADA) return;         // já anda à procura
  if (redeEnderecoDaBase[0] == '\0') { redeGrau = DESCOBERTA_SONDA; return; }

  if ((agoraEmMs() - redeMillisDaUltimaBusca) <
      REDE_INTERVALO_ENTRE_DESCOBERTAS_MS) {
    return;
  }

  //  "= {}" obrigatório: se a base ainda não existir, o ler sai sem
  //  escrever, e um falhasSeguidas apanhado do lixo da pilha podia valer cinco
  //  ou mais — apagava-se um endereço bom e voltava-se a procurar sem motivo.
  //  Com zeros, "nenhuma falha" é a resposta certa.
  EstadoBase base = {};
  baseLerEstado(base);
  if (base.falhasSeguidas >= REDE_FALHAS_DA_BASE_PARA_REPETIR) {
    redeEnderecoDaBase[0]   = '\0';
    redeGrau                = DESCOBERTA_SONDA;
    redeGrauQueAchou        = DESCOBERTA_PARADA;
    redeProximoDoVarrimento = 1;
    redeMillisDaUltimaBusca = agoraEmMs();
  }
}

// ---------------------------------------------------------------------------
//  A sondagem de pontos — trocar de extensor quando o sinal piorou
// ---------------------------------------------------------------------------
//  O begin() escolhe o ponto mais forte DAQUELE momento e fica com ele. Depois
//  de uma queda ou de uma falta de luz, esse momento pode ser o de um extensor
//  afastado, com o ponto próximo ainda a arrancar. Aconteceu em bancada: -86 dBm
//  com o router ao lado. Sem nada que o corrija, ficava assim meses.
//
//  QUANDO SE ARMA — decide-se em cada ligação nova, e só aí:
//    com referência   ligou a um BSSID diferente do da referência, pelo menos
//                     REDE_MARGEM_DA_SONDAGEM_DB pior e abaixo do limiar. Ligar
//                     a um ponto melhor não é problema nenhum.
//    sem referência   o arranque. A referência vive em RAM e uma falta de luz
//                     leva-a, precisamente no caso mais comum. Arma-se só por
//                     estar abaixo do limiar.
//  Quando não se arma, a ligação passa a ser a referência.
//
//  COMO CORRE: a primeira sondagem REDE_PRIMEIRA_SONDAGEM_MS depois de ligar —
//  o tempo de o resto da rede acabar de arrancar — e depois de
//  REDE_INTERVALO_ENTRE_SONDAGENS_MS em REDE_INTERVALO_ENTRE_SONDAGENS_MS. Cada
//  uma é um varrimento assíncrono só deste SSID, colhido nas passagens
//  seguintes sem prender a tarefa. Tira o rádio do canal durante uns segundos,
//  ao AP e à Base também, e é por isso que é rara.
//
//  O QUE SE CONCLUI de cada uma, por esta ordem:
//    um outro melhor      melhor pela margem: troca-se para ele, pelo BSSID e
//                         pelo canal. Vale nos dois casos.
//    nenhum outro BSSID   só armada no arranque: não há repetidores. O ponto
//                         atual passa a referência e desarma até à próxima
//                         ligação.
//    referência ausente   só armada por troca. Os repetidores estão provados —
//                         o aparelho viu dois pontos com o mesmo nome —, e
//                         portanto a referência que não aparece está
//                         desligada, não deixou de existir. Não conta como
//                         "nada melhor" e não toca na referência. Ao fim de
//                         REDE_SONDAGENS_SEM_REFERENCIA_ATE_DESISTIR seguidas o
//                         ponto atual passa a referência e desarma: o router
//                         pode ter sido trocado.
//    nada melhor          conta-se. Ao fim de REDE_SONDAGENS_ATE_DESISTIR, o
//                         ponto atual passa a referência e desarma: o aparelho
//                         pode simplesmente ter mudado de sítio.
//
//  Foi em bancada que se viu porque é que a ausência não pode ser lida como
//  "não há repetidores": com o router ainda desligado aos 10 min, a sondagem
//  concluía isso, punha o extensor afastado como referência e desarmava — e
//  quando o router voltou já não havia nada que o fosse buscar.
//
//  A TROCA NÃO É UMA QUEDA: não sai "rede caiu" nem "rede ligada", não conta
//  para a escada e não mexe na descoberta da Base. Sai uma linha só, a da
//  troca, e no máximo uma por hora. Se o ponto escolhido não ligar, é uma falha
//  normal, e a escada volta a escolher pelo sinal.

static bool redeMesmoBssid(const uint8_t* a, const uint8_t* b) {
  return memcmp(a, b, 6) == 0;
}

static void redeFixarReferencia(const uint8_t* bssid, int32_t rssi) {
  memcpy(redeBssidDeReferencia, bssid, 6);
  redeRssiDeReferencia = rssi;
  redeReferenciaExiste = true;
}

//  Não zera as sondagens sem melhoria: depois de desistir, o diagnóstico
//  continua a mostrar quantas foram. Zera-as quem arma.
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
  if (redeReferenciaExiste) {
    armar = abaixo && !redeMesmoBssid(bssid, redeBssidDeReferencia) &&
            (rssi <= redeRssiDeReferencia - REDE_MARGEM_DA_SONDAGEM_DB);
  }

  if (armar) {
    redeSondagemArmada          = true;
    redeSondagemPorTroca        = redeReferenciaExiste;
    redeSondagensSemMelhoria    = 0;
    redeSondagensSemReferencia  = 0;
    redeMillisDaProximaSondagem = agoraEmMs() + REDE_PRIMEIRA_SONDAGEM_MS;
  } else {
    redeFixarReferencia(bssid, rssi);
  }
}

static void redeTrocarDePonto(const EstadoConfiguracao& config, const uint8_t* bssid,
                              int32_t canal, int32_t rssiAntes) {
  redeDesarmarSondagem();
  redeATrocarDePonto   = true;
  redeRssiAntesDaTroca = rssiAntes;

  //  disconnect(false), pela armadilha do cabeçalho. O evento "saí eu" que ele
  //  gera é ignorado pela função do evento.
  WiFi.disconnect(false);
  redeRazaoDoDesligar = 0;
  WiFi.begin(config.nomeDaRede, config.passwordDaRede, canal, bssid);

  //  A partir daqui é uma tentativa como as outras: se esgotar o prazo, conta
  //  como falha e entra na escada.
  redeSituacao          = STA_A_LIGAR;
  redeMillisDaTentativa = agoraEmMs();
  redeMillisSemRede     = agoraEmMs();
}

static void redeTratarDaSondagem(const EstadoConfiguracao& config) {
  if (!redeSondagemArmada || redeSituacao != STA_LIGADA) return;
  const int64_t agora = agoraEmMs();

  if (!redeSondagemEmCurso) {
    if (agora < redeMillisDaProximaSondagem) return;
    const int16_t arranque = WiFi.scanNetworks(
        /*assincrono*/ true, /*ocultas*/ false, /*passivo*/ false,
        (uint32_t)REDE_TEMPO_POR_CANAL_DA_SONDAGEM_MS, /*todos os canais*/ 0,
        config.nomeDaRede);
    if (arranque == WIFI_SCAN_FAILED) {
      redeResultadoDaUltimaSondagem = SONDAGEM_FALHOU;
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
      redeResultadoDaUltimaSondagem = SONDAGEM_FALHOU;
      redeMillisDaProximaSondagem   = agora + REDE_INTERVALO_ENTRE_SONDAGENS_MS;
    }
    return;
  }
  redeSondagemEmCurso = false;

  //  Uma sondagem que falha não conta como "nada melhor": não se sabe.
  if (achados < 0) {
    redeResultadoDaUltimaSondagem = SONDAGEM_FALHOU;
    redeMillisDaProximaSondagem   = agora + REDE_INTERVALO_ENTRE_SONDAGENS_MS;
    return;
  }

  uint8_t bssidAtual[6] = {0};
  const uint8_t* atual  = WiFi.BSSID();
  if (atual != nullptr) memcpy(bssidAtual, atual, 6);
  const int32_t rssiAtual = WiFi.RSSI();

  //  O SSID filtra-se também aqui: o filtro do varrimento não é igual em todas
  //  as versões do core.
  uint8_t outros       = 0;
  bool    viuReferencia = false;
  int     melhor       = -1;
  int32_t rssiMelhor   = 0;
  for (int i = 0; i < achados; i++) {
    if (strcmp(WiFi.SSID(i).c_str(), config.nomeDaRede) != 0) continue;
    const uint8_t* bssid = WiFi.BSSID(i);
    if (bssid == nullptr || redeMesmoBssid(bssid, bssidAtual)) continue;
    outros++;
    if (redeReferenciaExiste && redeMesmoBssid(bssid, redeBssidDeReferencia)) {
      viuReferencia = true;
    }
    if (melhor < 0 || WiFi.RSSI(i) > rssiMelhor) {
      melhor     = i;
      rssiMelhor = WiFi.RSSI(i);
    }
  }

  //  Um ponto melhor pela margem ganha sempre, seja a referência ou outro.
  if (melhor >= 0 && rssiMelhor >= rssiAtual + REDE_MARGEM_DA_SONDAGEM_DB) {
    uint8_t bssidNovo[6];
    memcpy(bssidNovo, WiFi.BSSID(melhor), 6);
    const int32_t canal = WiFi.channel(melhor);
    WiFi.scanDelete();
    redeResultadoDaUltimaSondagem = SONDAGEM_TROCOU;
    redeTrocarDePonto(config, bssidNovo, canal, rssiAtual);
    return;
  }
  WiFi.scanDelete();

  if (!redeSondagemPorTroca && outros == 0) {
    redeResultadoDaUltimaSondagem = SONDAGEM_SO_UM_PONTO;
    redeFixarReferencia(bssidAtual, rssiAtual);
    redeDesarmarSondagem();
    return;
  }

  if (redeSondagemPorTroca && !viuReferencia) {
    redeResultadoDaUltimaSondagem = SONDAGEM_REFERENCIA_AUSENTE;
    redeSondagensSemReferencia++;
    if (redeSondagensSemReferencia >= REDE_SONDAGENS_SEM_REFERENCIA_ATE_DESISTIR) {
      redeFixarReferencia(bssidAtual, rssiAtual);
      redeDesarmarSondagem();
      return;
    }
    redeMillisDaProximaSondagem = agora + REDE_INTERVALO_ENTRE_SONDAGENS_MS;
    return;
  }

  //  Seguidas quer dizer seguidas: a referência voltou a aparecer.
  redeSondagensSemReferencia    = 0;
  redeResultadoDaUltimaSondagem = SONDAGEM_SEM_MELHORIA;
  redeSondagensSemMelhoria++;
  if (redeSondagensSemMelhoria >= REDE_SONDAGENS_ATE_DESISTIR) {
    redeFixarReferencia(bssidAtual, rssiAtual);
    redeDesarmarSondagem();
    return;
  }
  redeMillisDaProximaSondagem = agora + REDE_INTERVALO_ENTRE_SONDAGENS_MS;
}

// ---------------------------------------------------------------------------
//  A máquina da STA
// ---------------------------------------------------------------------------

static void redeTratarDaSta(const EstadoConfiguracao& config) {
  const bool ligada = (WiFi.status() == WL_CONNECTED);

  if (!redeTemCredenciais(config)) {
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
        //  O fim de uma troca: uma linha só, e o ponto novo passa a referência.
        //  Não se avalia como ligação nova, senão podia voltar a armar.
        const int32_t rssi = WiFi.RSSI();
        const int32_t valor = (int32_t)labs((long)redeRssiAntesDaTroca) * 1000 +
                              (int32_t)labs((long)rssi);
        registarLog(LOG_NOTA, LOG_REDE_TROCOU_DE_PONTO, valor);
        const uint8_t* bssid = WiFi.BSSID();
        if (bssid != nullptr) redeFixarReferencia(bssid, rssi);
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
      //  sonda, a meio da volta ou em pausa, em vez de acabar a volta velha e
      //  esperar o intervalo entre descobertas. Em hardware, a volta velha
      //  ainda estava nos clientes do AP quando a STA ligou, fechou sem achar,
      //  e a Base só apareceu aos 41 s quando podia ter sido aos 7.
      //
      //  O lado do AP não se perde: a sonda sai pelas duas interfaces, e a
      //  busca nos clientes do AP faz-se em todas as voltas. Uma Base que já
      //  foi achada, por um lado ou pelo outro, não se procura outra vez.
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
    //  sai o zero, e o tradutor diz que o Wi-Fi não a deu.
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
    //  Acabaram de aparecer credenciais.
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
    if (!definitiva &&
        (agoraEmMs() - redeMillisDaTentativa) < REDE_TEMPO_MAXIMO_A_LIGAR_MS) {
      return;   // ainda dentro do prazo
    }
    redeATrocarDePonto = false;   // se era uma troca, falhou como outra qualquer
    redeFalhasSeguidas++;

    //  A razão guarda-se em todas as falhas, para o diagnóstico mostrar a da
    //  mais recente. No log só a primeira do episódio; as seguintes ficam para
    //  a nota de persistência.
    redeRazaoDaUltimaFalha = redeRazaoDoDesligar;
    if (!redeAvisouQueNaoLigou) {
      registarLog(LOG_AVISO, LOG_REDE_NAO_LIGOU, (int32_t)redeRazaoDaUltimaFalha);
      redeAvisouQueNaoLigou = true;
    }

    redeSituacao        = STA_A_AGUARDAR;
    redeMillisDaEspera  = agoraEmMs();
    redeEsperaEmCursoMs = redeEsperaDaEscada(config);
    return;
  }

  //  STA_A_AGUARDAR
  if ((agoraEmMs() - redeMillisDaEspera) >= redeEsperaEmCursoMs) {
    if (redeLigarASta(config)) redeSituacao = STA_A_LIGAR;
  }
}

//  A nota de persistência, para o anel dos logs não ficar só com uma linha
//  repetida mil vezes.
static void redeNotaDePersistencia() {
  if (redeSituacao == STA_LIGADA || redeSituacao == STA_SEM_CREDENCIAIS) return;
  if (redeMillisSemRede == 0) return;

  const int64_t agora = agoraEmMs();
  const int64_t desdeAUltima =
      (redeMillisDaUltimaNota == 0) ? (agora - redeMillisSemRede)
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
//  redeSubirOAp — está pelo AP; noutra qualquer, está pela STA. Não se pergunta
//  à configuração, que só ordena a procura e pode estar mal preenchida.
static CaminhoDaBaseApurado redeCaminhoDaBase(const char* enderecoDaBase) {
  IPAddress base;
  if (enderecoDaBase == nullptr || enderecoDaBase[0] == '\0' ||
      !base.fromString(enderecoDaBase)) {
    return CAMINHO_DA_BASE_POR_SABER;
  }
  const IPAddress ap = WiFi.softAPIP();
  const bool mesmaSubRede = (base[0] == ap[0] && base[1] == ap[1] && base[2] == ap[2]);
  return mesmaSubRede ? CAMINHO_DA_BASE_PELO_AP : CAMINHO_DA_BASE_PELA_STA;
}

//  O sinal com que o AP recebe a Base, em dBm; 0 quando não se sabe.
//
//  O ESP32 dá o sinal de cada cliente do AP pelo MAC, e da Base só se conhece o
//  IP. A ponte é a tabela de concessões do servidor de DHCP do AP, que casa um
//  com o outro. Uma Base com endereço fixo não passa pelo DHCP e não aparece
//  nessa tabela: nesse caso só se sabe qual é quando é o único cliente.
//
//  Com mais de um cliente e nenhum casamento, devolve 0 — mostrar o sinal de
//  um telemóvel como se fosse o da Base era pior do que não mostrar nada.
static int32_t redeSinalDaBaseNoAp(const char* enderecoDaBase) {
  IPAddress base;
  if (!base.fromString(enderecoDaBase)) return 0;

  wifi_sta_list_t estacoes = {};
  if (esp_wifi_ap_get_sta_list(&estacoes) != ESP_OK || estacoes.num <= 0) return 0;

  wifi_sta_mac_ip_list_t comIp = {};
  if (esp_wifi_ap_get_sta_list_with_ip(&estacoes, &comIp) == ESP_OK) {
    for (int i = 0; i < comIp.num; i++) {
      //  Os dois em ordem de rede: o IPAddress guarda os octetos como chegam.
      if (comIp.sta[i].ip.addr != (uint32_t)base) continue;
      for (int j = 0; j < estacoes.num; j++) {
        if (memcmp(estacoes.sta[j].mac, comIp.sta[i].mac, 6) == 0) {
          return (int32_t)estacoes.sta[j].rssi;
        }
      }
    }
  }

  if (estacoes.num == 1) return (int32_t)estacoes.sta[0].rssi;
  return 0;
}

static const char* redeNomeDoCaminho(CaminhoDaBaseApurado caminho) {
  switch (caminho) {
    case CAMINHO_DA_BASE_PELO_AP:  return "pelo ap";
    case CAMINHO_DA_BASE_PELA_STA: return "pela sta";
    default:                       return "por saber";
  }
}

// ---------------------------------------------------------------------------
//  O retrato — monta-se completo e publica-se de uma vez
// ---------------------------------------------------------------------------

static void redeApurarEstado(EstadoRede& destino) {
  destino = EstadoRede();

  destino.apNoAr = redeApSubiu;
  redeGuardarIp(destino.ipDoAp, sizeof(destino.ipDoAp), WiFi.softAPIP());
  redeCopiarTexto(destino.nomeDoAp, sizeof(destino.nomeDoAp), WiFi.softAPSSID().c_str());

  destino.situacaoDaSta = redeSituacao;
  destino.staLigada     = (redeSituacao == STA_LIGADA);

  if (destino.staLigada) {
    redeGuardarIp(destino.ipDaSta, sizeof(destino.ipDaSta), WiFi.localIP());
    destino.rssi = WiFi.RSSI();
  } else {
    destino.ipDaSta[0] = '\0';
    destino.rssi       = 0;
  }
  destino.canal = WiFi.channel();

  destino.tentativasFalhadasSeguidas = redeFalhasSeguidas;
  destino.razaoDaUltimaFalha         = redeRazaoDaUltimaFalha;

  if (destino.staLigada) {
    const uint8_t* bssid = WiFi.BSSID();
    if (bssid != nullptr) memcpy(destino.bssid, bssid, 6);
  }

  destino.temReferencia = redeReferenciaExiste;
  memcpy(destino.bssidDeReferencia, redeBssidDeReferencia, 6);
  destino.rssiDeReferencia = redeRssiDeReferencia;

  if (redeSondagemEmCurso) {
    destino.situacaoDaSondagem = SONDAGEM_EM_CURSO;
  } else if (redeSondagemArmada) {
    destino.situacaoDaSondagem = redeSondagemPorTroca ? SONDAGEM_ARMADA_POR_TROCA
                                                      : SONDAGEM_ARMADA_NO_ARRANQUE;
  } else {
    destino.situacaoDaSondagem = SONDAGEM_DESARMADA;
  }
  destino.resultadoDaUltimaSondagem = redeResultadoDaUltimaSondagem;
  destino.sondagensSemReferencia    = redeSondagensSemReferencia;
  //  Preso a zero, como os outros "segundos até".
  if (redeSondagemArmada && !redeSondagemEmCurso) {
    const int64_t falta = redeMillisDaProximaSondagem - agoraEmMs();
    destino.segundosAteNovaSondagem = (falta > 0) ? falta / 1000LL : 0;
  } else {
    destino.segundosAteNovaSondagem = 0;
  }
  destino.sondagensSemMelhoria = redeSondagensSemMelhoria;

  //  Fica preso a zero quando o prazo já passou. Este campo é publicado e o
  //  ecrã vai lê-lo para dizer "a tentar dentro de 40 s"; ultrapassar o prazo
  //  entre duas passagens da tarefa é normal, e um negativo ali não diria nada
  //  de útil a quem está à frente do aparelho.
  if (redeSituacao == STA_A_AGUARDAR && redeEsperaEmCursoMs > 0) {
    const int64_t decorrido = agoraEmMs() - redeMillisDaEspera;
    destino.segundosAteNovaTentativa =
        (decorrido >= redeEsperaEmCursoMs) ? 0
                                           : (redeEsperaEmCursoMs - decorrido) / 1000LL;
  } else {
    destino.segundosAteNovaTentativa = 0;
  }

  destino.mdnsNoAr = redeMdnsSubiu;
  redeCopiarTexto(destino.enderecoDaBase, sizeof(destino.enderecoDaBase),
                  redeEnderecoDaBase);

  destino.caminhoDaBase = redeCaminhoDaBase(destino.enderecoDaBase);
  destino.rssiDaBase    = (destino.caminhoDaBase == CAMINHO_DA_BASE_PELO_AP)
                              ? redeSinalDaBaseNoAp(destino.enderecoDaBase)
                              : 0;

  //  A descoberta. Os graus vão como estão: o significado é deste ficheiro, e
  //  quem os escreve por extenso é o redeMostrar, que é daqui.
  destino.grauDaDescoberta = (uint8_t)redeGrau;
  destino.grauQueAchou     = redeGrauQueAchou;

  destino.proximoDoVarrimento =
      (redeGrau == DESCOBERTA_VARRIMENTO) ? redeProximoDoVarrimento : 0;

  //  Preso a zero pela mesma razão do segundosAteNovaTentativa: o prazo pode
  //  ter passado entre duas passagens, e um negativo não diz nada.
  if (redeGrau == DESCOBERTA_EM_PAUSA) {
    const int64_t decorrido = agoraEmMs() - redeMillisDaUltimaBusca;
    destino.segundosAteNovaDescoberta =
        (decorrido >= REDE_INTERVALO_ENTRE_DESCOBERTAS_MS)
            ? 0
            : (REDE_INTERVALO_ENTRE_DESCOBERTAS_MS - decorrido) / 1000LL;
  } else {
    destino.segundosAteNovaDescoberta = 0;
  }

  destino.apuradoEmMs   = agoraEmMs();
}

// ---------------------------------------------------------------------------
//  Cadência
// ---------------------------------------------------------------------------
//  Devagar quando não há nada a fazer, depressa quando há. O recuo de quem
//  falha não está aqui: está na escada, e é ela que decide QUANDO se tenta.
//  Este intervalo é só o do ciclo.

static int64_t redeProximaEsperaEmMs(const EstadoRede& estado) {
  const bool estavel = (estado.situacaoDaSta == STA_LIGADA ||
                        estado.situacaoDaSta == STA_SEM_CREDENCIAIS);
  const bool procura = (redeGrau != DESCOBERTA_PARADA &&
                        redeGrau != DESCOBERTA_EM_PAUSA);

  //  Uma sondagem em curso colhe-se depressa, para o rádio não ficar mais
  //  tempo do que o preciso por conta dela.
  if (estavel && !procura && !redeSondagemEmCurso) return REDE_CADENCIA_ESTAVEL_MS;
  return REDE_CADENCIA_ATIVA_MS;
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void redeTarefa(void* /*parametro*/) {
  //  Espera-se pelo estaPublicada, e só por ele. A ordem da tabela
  //  garante que a configuracao é CRIADA primeiro, não que já publicou; até lá
  //  o que se lê são zeros, e nenhum campo tem significado.
  //
  //  NÃO se espera pelo flashMontada: esta tarefa não abre ficheiros, e com a
  //  flash avariada a configuracao publica na mesma, de fábrica, com o
  //  flashMontada a falso para sempre. Esperar por ele deixava o aparelho sem
  //  AP — sem a via de recuperação — precisamente quando mais falta faz.
  //
  //  "= {}" obrigatório: se o ler sair sem escrever, o estaPublicada
  //  lê-se falso, que é a resposta certa. Sem isso, lixo da pilha podia passar
  //  por configuração publicada e o AP subia com nome e password aleatórios.
  EstadoConfiguracao config = {};
  for (;;) {
    redeLerConfiguracao(config);
    if (config.estaPublicada) break;
    vTaskDelay(pdMS_TO_TICKS(REDE_ESPERA_PELA_CONFIGURACAO_MS));
  }

  redeSubirOAp(config);
  redeSubirOMdns(config);

  //  Depois de publicado, o estaPublicada nunca volta a falso: a configuracao
  //  publica uma só vez por arranque, e gravar ou repor parâmetros passa sempre
  //  por um reinício. Por isso o ciclo não volta a conferi-lo.
  for (;;) {
    redeLerConfiguracao(config);

    redeTratarDaSta(config);
    redeTratarDaSondagem(config);
    redeNotaDePersistencia();

    redeRepetirDescobertaSeAImagemEnvelheceu(config);
    redeDescobrirABase(config);

    EstadoRede estado;
    redeApurarEstado(estado);
    redePublicar(estado);

    vTaskDelay(pdMS_TO_TICKS(redeProximaEsperaEmMs(estado)));
  }
}

// ---------------------------------------------------------------------------
//  Diagnóstico — o que esta tarefa mostra de si
// ---------------------------------------------------------------------------

//  A ligação à Base, para a API e o ecrã. As quatro existem sempre, e o
//  instante de todas é o da última publicação.
//
//  O SINAL MUDA DE SIGNIFICADO COM O CAMINHO, e é de propósito: é sempre o da
//  ligação de que a Base depende e que o Mostrador consegue ver. Pelo AP é o
//  da Base no AP; pela STA é o do Mostrador ao router — o da Base ao router o
//  Mostrador não vê. Sem Base conhecida fica vazio.
static constexpr DescritorDeCampo REDE_CAMPOS[] = {
    {"caminho da base", "Caminho até à Base",   MOSTRAR_NA_API_E_NO_ECRA, FORMA_CODIGO, 0, ""},
    {"ip da base",      "Endereço IP da Base",  MOSTRAR_NA_API_E_NO_ECRA, FORMA_TEXTO,  0, ""},
    {"sinal",           "Sinal da ligação à Base", MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, "dBm"},
    {"canal",           "Canal Wi-Fi",          MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, ""}};

static_assert(nomesCabem(REDE_CAMPOS),
              "uma chave da rede passa do LARGURA_DO_NOME (vocabulario.h)");

static void redeMostrarGrandezas(Escritor& e, const EstadoRede& r) {
  const bool    publicado = (r.apuradoEmMs != 0);
  const int64_t quando    = r.apuradoEmMs;

  mostrarCampo(e, REDE_CAMPOS[0], publicado && r.caminhoDaBase != CAMINHO_DA_BASE_POR_SABER,
               (int64_t)r.caminhoDaBase, redeNomeDoCaminho(r.caminhoDaBase), quando);
  mostrarCampo(e, REDE_CAMPOS[1], publicado && r.enderecoDaBase[0] != '\0', 0,
               r.enderecoDaBase, quando);

  int64_t sinal = 0;
  if (r.caminhoDaBase == CAMINHO_DA_BASE_PELO_AP) {
    sinal = (int64_t)r.rssiDaBase;
  } else if (r.caminhoDaBase == CAMINHO_DA_BASE_PELA_STA && r.staLigada) {
    sinal = (int64_t)r.rssi;
  }
  mostrarCampo(e, REDE_CAMPOS[2], publicado && sinal != 0, sinal, nullptr, quando);
  mostrarCampo(e, REDE_CAMPOS[3], publicado && r.canal != 0, (int64_t)r.canal, nullptr, quando);
}

void redeMostrar(Escritor& e) {
  diagnosticoDaTarefa(e, redeHandle, PILHA_DA_REDE);

  EstadoRede r = {};   // o ler() pode sair sem escrever
  redeLer(r);
  redeMostrarGrandezas(e, r);

  escreverBooleano(e, "AP no ar", r.apNoAr);
  escreverTexto(e, "nome do AP", r.nomeDoAp);
  escreverTexto(e, "IP do AP", r.ipDoAp);
  escreverTexto(e, "situacao da STA", redeNomeDaSituacao(r.situacaoDaSta));
  escreverBooleano(e, "STA ligada", r.staLigada);
  escreverTexto(e, "IP da STA", r.ipDaSta);
  if (r.staLigada) escreverInteiro(e, "RSSI da STA (dBm)", (int64_t)r.rssi);
  else             escreverAusente(e, "RSSI da STA (dBm)");
  escreverInteiro(e, "falhas seguidas", (int64_t)r.tentativasFalhadasSeguidas);
  if (r.razaoDaUltimaFalha != 0) {
    char razao[48];
    const char* texto = redeTextoDaRazao((int32_t)r.razaoDaUltimaFalha);
    if (texto) snprintf(razao, sizeof(razao), "%u %s", (unsigned)r.razaoDaUltimaFalha, texto);
    else       snprintf(razao, sizeof(razao), "%u", (unsigned)r.razaoDaUltimaFalha);
    escreverTexto(e, "razao da ultima falha", razao);
  } else {
    escreverAusente(e, "razao da ultima falha");
  }

  if (r.staLigada) {
    char bssid[18];
    redeFormatarBssid(r.bssid, bssid, sizeof(bssid));
    escreverTexto(e, "BSSID da STA", bssid);
  } else {
    escreverAusente(e, "BSSID da STA");
  }

  if (r.temReferencia) {
    char bssid[18];
    char referencia[40];
    redeFormatarBssid(r.bssidDeReferencia, bssid, sizeof(bssid));
    snprintf(referencia, sizeof(referencia), "%s a %ld dBm", bssid,
             (long)r.rssiDeReferencia);
    escreverTexto(e, "ponto de referencia", referencia);
  } else {
    escreverAusente(e, "ponto de referencia");
  }

  escreverTexto(e, "sondagem de pontos", redeNomeDaSondagem(r.situacaoDaSondagem));
  if (r.segundosAteNovaSondagem > 0)
    escreverInteiro(e, "nova sondagem em (s)", r.segundosAteNovaSondagem);
  else
    escreverAusente(e, "nova sondagem em (s)");
  escreverTexto(e, "ultima sondagem", redeNomeDoResultado(r.resultadoDaUltimaSondagem));
  escreverInteiro(e, "sondagens sem melhoria", (int64_t)r.sondagensSemMelhoria);
  escreverInteiro(e, "sondagens sem referencia", (int64_t)r.sondagensSemReferencia);
  if (r.segundosAteNovaTentativa > 0)
    escreverInteiro(e, "nova tentativa em (s)", r.segundosAteNovaTentativa);
  else
    escreverAusente(e, "nova tentativa em (s)");
  escreverBooleano(e, "mDNS no ar", r.mdnsNoAr);

  //  Enquanto procura mostra-se onde vai; depois de achar mostra-se por onde
  //  apareceu, que é o que se quer mesmo saber.
  //  Tudo do estado publicado: esta função corre na tarefa de quem pergunta, e
  //  o interior da rede não se lê daqui.
  if (r.enderecoDaBase[0] != '\0') {
    char comoApareceu[64];
    if (r.grauQueAchou == DESCOBERTA_PARADA) {
      snprintf(comoApareceu, sizeof(comoApareceu), "dada na configuracao");
    } else {
      snprintf(comoApareceu, sizeof(comoApareceu), "achada por %s",
               redeNomeDoGrau(r.grauQueAchou));
    }
    escreverTexto(e, "descoberta da Base", comoApareceu);
  } else {
    escreverTexto(e, "descoberta da Base", redeNomeDoGrau(r.grauDaDescoberta));
  }

  if (r.proximoDoVarrimento != 0) {
    char progresso[16];
    snprintf(progresso, sizeof(progresso), ".%u de 254", (unsigned)r.proximoDoVarrimento);
    escreverTexto(e, "varrimento vai em", progresso);
  } else {
    escreverAusente(e, "varrimento vai em");
  }

  if (r.segundosAteNovaDescoberta > 0)
    escreverInteiro(e, "nova descoberta em (s)", r.segundosAteNovaDescoberta);
  else
    escreverAusente(e, "nova descoberta em (s)");
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  O texto que a logs mostra ao lado do valor cru. Registam-se no criar, mais
//  abaixo. São puros: só o valor, sem estados nem trancas, porque correm na
//  tarefa de quem pede a lista. Sem acentos, que isto sai pela série.

static void redeTraduzirApNoAr(int32_t valor, char* destino, size_t tamanho) {
  if (valor < 0) snprintf(destino, tamanho, "o AP nao subiu");
  else           snprintf(destino, tamanho, "canal %ld", (long)valor);
}

static void redeTraduzirRssi(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%ld dBm", (long)valor);
}

//  Os minutos sem rede, na forma única das durações.
static void redeTraduzirInsistencia(int32_t valor, char* destino, size_t tamanho) {
  char duracao[LARGURA_DA_DURACAO];
  formatarDuracao((int64_t)valor * 60000LL, duracao, sizeof(duracao));
  snprintf(destino, tamanho, "sem rede ha %s", duracao);
}

//  A razão de uma tentativa falhada. O zero aqui é o prazo esgotado sem o
//  Wi-Fi ter dito nada.
static void redeTraduzirNaoLigou(int32_t valor, char* destino, size_t tamanho) {
  const char* texto = redeTextoDaRazao(valor);
  if (valor == 0)   snprintf(destino, tamanho, "prazo esgotado sem razao do wifi");
  else if (texto)   snprintf(destino, tamanho, "%s", texto);
  else              destino[0] = '\0';
}

//  A razão de uma queda. O zero aqui é a queda vista antes de o evento chegar.
static void redeTraduzirCaiu(int32_t valor, char* destino, size_t tamanho) {
  const char* texto = redeTextoDaRazao(valor);
  if (valor == 0)   snprintf(destino, tamanho, "sem razao do wifi");
  else if (texto)   snprintf(destino, tamanho, "%s", texto);
  else              destino[0] = '\0';
}

//  |RSSI antes| × 1000 + |RSSI depois|: 86059 é de -86 para -59 dBm.
static void redeTraduzirTrocaDePonto(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "de -%ld para -%ld dBm", (long)(valor / 1000),
           (long)(valor % 1000));
}

//  grau × 1000 + último octeto: 4164 é o varrimento a achá-la no .164.
static void redeTraduzirBaseEncontrada(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s, .%ld", redeNomeDoGrau((uint8_t)(valor / 1000)),
           (long)(valor % 1000));
}

static void redeTraduzirBaseNaoEncontrada(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "volta acabou em %s", redeNomeDoGrau((uint8_t)valor));
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void redeCriar() {
  redeEstado.iniciar();

  logsRegistarTradutor(LOG_AP_NO_AR,            redeTraduzirApNoAr);
  logsRegistarTradutor(LOG_REDE_LIGADA,         redeTraduzirRssi);
  logsRegistarTradutor(LOG_REDE_A_INSISTIR,     redeTraduzirInsistencia);
  logsRegistarTradutor(LOG_REDE_CAIU,           redeTraduzirCaiu);
  logsRegistarTradutor(LOG_REDE_NAO_LIGOU,      redeTraduzirNaoLigou);
  logsRegistarTradutor(LOG_REDE_TROCOU_DE_PONTO, redeTraduzirTrocaDePonto);
  logsRegistarTradutor(LOG_BASE_ENCONTRADA,     redeTraduzirBaseEncontrada);
  logsRegistarTradutor(LOG_BASE_NAO_ENCONTRADA, redeTraduzirBaseNaoEncontrada);

  //  A razão de cada desligar da STA. Corre na arduino_events, não na rede, e
  //  por isso só guarda o byte: nada de logs, de série nem de trancas.
  //
  //  É uma lambda e não uma função static por causa dos protótipos: o IDE
  //  gerava um com os tipos de evento do core no mostrador.ino, que não os
  //  conhece, e não compilava. Dentro de uma função não se gera protótipo.
  //
  //  A razão "saí eu" é o rasto do disconnect(false) que antecede cada begin()
  //  e não diz nada sobre a tentativa; ignora-se.
  WiFi.onEvent(
      [](arduino_event_id_t, arduino_event_info_t info) {
        const uint8_t razao = info.wifi_sta_disconnected.reason;
        if (razao == WIFI_REASON_ASSOC_LEAVE) return;
        redeRazaoDoDesligar = razao;
      },
      ARDUINO_EVENT_WIFI_STA_DISCONNECTED);

  xTaskCreatePinnedToCore(redeTarefa, "rede", PILHA_DA_REDE, nullptr,
                          PRIORIDADE_DA_REDE, &redeHandle, NUCLEO_DA_REDE);
}
