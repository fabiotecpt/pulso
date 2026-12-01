// ============================================================================
//  ligacao_remota.cpp — A porta de entrada remota: o túnel
//
//  PAPEL
//    Abre um WebSocket PARA FORA, para o servidor (wss://), apresenta a chave
//    e mantém-no aberto: um ping de 30 em 30 s, e, se cair, volta a ligar com
//    esperas que dobram de 5 s até 5 min. Os pedidos que descem servem-se pelo
//    registo das rotas, com a origem remota e os canais API_EXTERNA e
//    CFG_REMOTA, e a resposta volta aos pedaços pelo mesmo túnel. Não sabe o
//    que as rotas fazem: só a origem decide o que é permitido.
//
//  SEM CHAVE, SEM ENDEREÇO OU SEM STA, NÃO HÁ TÚNEL. A tarefa nasce na mesma e
//  dorme: o vazio não é caso especial. A chave gera-a o próprio Mostrador, por
//  ordem ("remota ativar", ou a rota /api/remota), e grava-a pelo canal
//  INTERNO; ninguém a escreve à mão. Quem gera e apaga a chave é esta tarefa,
//  a pedido da rota ou da consola, e grava-a sem reiniciar: liga e desliga
//  logo.
//
//  A SUBSCRIÇÃO: a validade desce a cada ligação (o 15) e guarda-se sem
//  reiniciar, só quando muda. Ativa enquanto a hora UTC não passou dela.
//
//  O ENVELOPE: cada mensagem do WebSocket é
//  binária, com uma etiqueta de 5 bytes — o tipo e o id do pedido, em big
//  endian — e o conteúdo tal como é, texto ou binário:
//
//    servidor → Mostrador
//      01 PEDIDO          [id][método 'G'|'P'] endereço \0 corpo
//      10 NAO_ASSOCIADO   [0]   a chave não está associada a nenhuma conta
//      11 ASSOCIADO       [0]   está
//      13 REMOVIDO        [0]   foi removida da conta: apaga-se
//      15 SUBSCRICAO      [0][o último segundo em que vale, em UTC, 8]  0: sem subscrição
//    Mostrador → servidor
//      02 INICIO          [id][código 2][tamanho 8, -1 aos pedaços] tipo \0 ficheiro \0
//      03 PEDACO          [id] bytes
//      04 FIM             [id]
//      05 INTERROMPIDA    [id] a resposta não chegou inteira
//      12 CODIGO          [0][validade em s, 4] os seis caracteres
//      14 DESATIVADO      [0]   desativada em casa: o servidor esquece-a
//
//    O bit 0x80 do tipo fica reservado para a cifra ponta-a-ponta.
//    Uma mensagem de um tipo que não se conhece ignora-se. O servidor não
//    parte as mensagens em fragmentos.
//
//  O PING É UMA MENSAGEM DE TEXTO, "p", e a resposta é "o". O ping do
//  protocolo responde-o a borda da Cloudflare, e o servidor nunca sabia se o
//  Mostrador ainda lá estava; o "p" responde-o o objeto do túnel, que guarda a
//  hora (o porquê: documentação do servidor, 18).
//
//  UM PEDIDO DE CADA VEZ, NESTA TAREFA, e uma fila de 4: o que chega com ela
//  cheia recebe logo o 429. Os buffers são estáticos, na PSRAM.
// ============================================================================

#include "ligacao_remota.h"
#include "rotas.h"
#include "rede.h"
#include "registo.h"
#include "logs.h"
#include "configuracao.h"
#include "consola.h"
#include "escrita.h"
#include "sistema.h"
#include "relogio.h"

#include <esp_heap_caps.h>
#include <esp_random.h>
#include <esp_mac.h>
#include <esp_crt_bundle.h>
#include <esp_transport.h>
#include <esp_transport_ssl.h>
#include <esp_transport_tcp.h>
#include <esp_transport_ws.h>

#define LISTA_DADOS     "ligacao_remota_dados.h"
#define ESTADO          EstadoLigacaoRemota
#define NOME_DA_TAREFA  "ligacao_remota"
#define BLOCO_DA_TAREFA BLOCO_DA_LIGACAO_REMOTA
#include "gerar_tabela.h"

// ---------------------------------------------------------------------------
//  Medidas — só quem programa as muda
// ---------------------------------------------------------------------------

static const int64_t LIGACAO_REMOTA_CADENCIA_SEM_TUNEL_MS = 1000LL;

//  Com o túnel aberto, quanto se espera por uma mensagem em cada passagem.
static const int64_t LIGACAO_REMOTA_CADENCIA_COM_TUNEL_MS = 100LL;

//  A espera depois de uma falha dobra a cada tentativa, entre estes dois.
static const int64_t LIGACAO_REMOTA_ESPERA_MINIMA_MS = 5000LL;
static const int64_t LIGACAO_REMOTA_ESPERA_MAXIMA_MS = 300000LL;

//  Muitos routers fecham ao fim de 60 s a 5 min uma ligação parada. Sem
//  resposta a dois pings seguidos (e uma folga), o túnel dá-se por morto.
static const int64_t LIGACAO_REMOTA_PING_MS     = 30000LL;
static const int64_t LIGACAO_REMOTA_SEM_PING_MS = 75000LL;
static const char    LIGACAO_REMOTA_PING        = 'p';
static const char    LIGACAO_REMOTA_PONG        = 'o';

//  A ligação, um envio, e o resto de uma mensagem já começada.
static const int LIGACAO_REMOTA_LIMITE_MS = 10000;

static const int64_t LIGACAO_REMOTA_VALIDADE_DO_CODIGO_MS = 600000LL;   // 10 min
//  Sem conta ao fim disto, desativa-se sozinho (o emparelhamentoTerminaEmMs).
static const int64_t LIGACAO_REMOTA_PRAZO_DO_EMPARELHAMENTO_MS = 3600000LL;   // 1 h

static const size_t  LIGACAO_REMOTA_ETIQUETA         = 5;      // o tipo e o id
static const size_t  LIGACAO_REMOTA_PEDACO           = 4096;   // como a ligacao_local
static const size_t  LIGACAO_REMOTA_TAMANHO_DO_ENDERECO = 512;
static const size_t  LIGACAO_REMOTA_TAMANHO_DO_CORPO = 4096;   // como o POST da configuração
static const uint8_t LIGACAO_REMOTA_TAMANHO_DA_FILA  = 4;

//  Uma mensagem que desce: a etiqueta, o método, o endereço com o \0 e o corpo.
static const size_t LIGACAO_REMOTA_TAMANHO_DA_RECECAO =
    LIGACAO_REMOTA_ETIQUETA + 1 + LIGACAO_REMOTA_TAMANHO_DO_ENDERECO + 1 + LIGACAO_REMOTA_TAMANHO_DO_CORPO;

//  Trinta caracteres, sem os que se confundem (I, L, O, 0, 1, 5).
static const char   LIGACAO_REMOTA_ALFABETO[] = "ABCDEFGHJKMNPQRSTUVWXYZ2346789";
static_assert(sizeof(LIGACAO_REMOTA_ALFABETO) - 1 == 30, "o alfabeto do código tem 30 caracteres");
static const uint8_t LIGACAO_REMOTA_TAMANHO_DO_CODIGO = 6;

static const uint8_t LIGACAO_REMOTA_BYTES_DA_CHAVE = 32;

// ---------------------------------------------------------------------------
//  O envelope
// ---------------------------------------------------------------------------

static const uint8_t TUNEL_PEDIDO        = 0x01;
static const uint8_t TUNEL_INICIO        = 0x02;
static const uint8_t TUNEL_PEDACO        = 0x03;
static const uint8_t TUNEL_FIM           = 0x04;
static const uint8_t TUNEL_INTERROMPIDA  = 0x05;
static const uint8_t TUNEL_NAO_ASSOCIADO = 0x10;
static const uint8_t TUNEL_ASSOCIADO     = 0x11;
static const uint8_t TUNEL_CODIGO        = 0x12;
static const uint8_t TUNEL_REMOVIDO      = 0x13;
static const uint8_t TUNEL_DESATIVADO    = 0x14;
static const uint8_t TUNEL_SUBSCRICAO    = 0x15;

//  Porque se fechou o túnel: o valor do LOG_TUNEL_FECHADO.
//  As três da receção levam também o erro do socket: o valor do log é
//  razão + 100 × errno (o errno 0 é não haver).
enum RazaoDoFechoDoTunel : int32_t {
  FECHO_SEM_PING        = 1,
  FECHO_ENVIO_FALHOU    = 2,
  FECHO_ESPERA_FALHOU   = 3,   // o poll da leitura devolveu erro
  FECHO_PELO_SERVIDOR   = 4,
  FECHO_SEM_STA         = 5,
  FECHO_A_REINICIAR     = 6,
  FECHO_REMOVIDO        = 7,
  FECHO_LEITURA_FALHOU  = 8,   // a leitura, no início ou a meio de uma mensagem
  FECHO_SOCKET_SEM_NADA = 9,   // pronto a ler, e sem bytes nem controlo: o outro lado fechou
  FECHO_DESATIVADO      = 10,  // desativada em casa
  FECHO_EXPIROU         = 11   // uma hora sem conta: o emparelhamento expirou
};
static const int32_t FECHO_PESO_DO_ERRNO = 100;

// ---------------------------------------------------------------------------
//  O estado
// ---------------------------------------------------------------------------

static TaskHandle_t        ligacaoRemotaHandle = nullptr;
static EstadoLigacaoRemota ligacaoRemotaTrabalho;

void ligacaoRemotaLer(EstadoLigacaoRemota& destino) { estadoDaTarefa.ler(destino); }

void ligacaoRemotaConsultar(void (*funcao)(const EstadoLigacaoRemota& estado, void* contexto), void* contexto) {
  estadoDaTarefa.consultar([&](const EstadoLigacaoRemota& estado) { funcao(estado, contexto); });
}

//  Só a tarefa os usa.
static esp_transport_handle_t ligacaoRemotaPai   = nullptr;   // o TLS, ou o TCP em desenvolvimento
static esp_transport_handle_t ligacaoRemotaTunel = nullptr;   // o WebSocket por cima dele
static bool    ligacaoRemotaFalhouEnvio = false;
static bool    ligacaoRemotaAssociado   = false;
//  O servidor removeu-a e a chave já se apagou: a situação diz "removido" até
//  se voltar a ativar.
static bool    ligacaoRemotaRemovido    = false;
static int64_t ligacaoRemotaUltimoPingEmMs = 0;

//  A versão e o número de série (o MAC de fábrica), na passagem a WebSocket.
//  O número não prova nada: serve ao servidor para reconhecer o aparelho
//  quando volta a ser emparelhado na mesma conta com uma chave nova.
static char ligacaoRemotaCabecalhos[96] = "";

static uint8_t* ligacaoRemotaRececao = nullptr;   // PSRAM
static uint8_t* ligacaoRemotaEnvio   = nullptr;   // PSRAM: a etiqueta e um pedaço

struct PedidoNaFila {
  uint32_t id;
  uint8_t  metodo;
  char     endereco[LIGACAO_REMOTA_TAMANHO_DO_ENDERECO + 1];
  uint16_t tamanhoDoCorpo;
  uint8_t  corpo[LIGACAO_REMOTA_TAMANHO_DO_CORPO];
};

static PedidoNaFila* ligacaoRemotaFila = nullptr;   // PSRAM
static uint8_t       ligacaoRemotaFilaInicio = 0;
static uint8_t       ligacaoRemotaFilaQuantos = 0;

extern const uint8_t ligacaoRemotaCertificadosInicio[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t ligacaoRemotaCertificadosFim[] asm("_binary_x509_crt_bundle_end");

// ---------------------------------------------------------------------------
//  O envio
// ---------------------------------------------------------------------------

static void ligacaoRemotaEtiqueta(uint8_t* m, uint8_t tipo, uint32_t id) {
  m[0] = tipo;
  m[1] = (uint8_t)(id >> 24);
  m[2] = (uint8_t)(id >> 16);
  m[3] = (uint8_t)(id >> 8);
  m[4] = (uint8_t)id;
}

//  Uma mensagem binária inteira. O WebSocket mascara o buffer no próprio
//  sítio e desfaz depois: tem de estar em RAM, nunca em flash.
//  Ao fim do limite, sem o socket aceitar dados, devolve 0 e não negativo. Por
//  isso a falha é não ter ido tudo: de outra maneira, a resposta perdia esse
//  pedaço e esperava outro limite por cada um dos seguintes, com a tarefa
//  parada e sem verificar o ping (medições da ligacao_remota, 18).
static bool ligacaoRemotaEnviar(uint8_t* dados, size_t quantidade) {
  if (ligacaoRemotaTunel == nullptr || ligacaoRemotaFalhouEnvio) return false;
  const int n = esp_transport_ws_send_raw(
      ligacaoRemotaTunel, (ws_transport_opcodes_t)(WS_TRANSPORT_OPCODES_BINARY | WS_TRANSPORT_OPCODES_FIN),
      (const char*)dados, (int)quantidade, LIGACAO_REMOTA_LIMITE_MS);
  if (n != (int)quantidade) ligacaoRemotaFalhouEnvio = true;
  return n == (int)quantidade;
}

static bool ligacaoRemotaEnviarControlo(ws_transport_opcodes_t opcode, uint8_t* dados, size_t quantidade) {
  if (ligacaoRemotaTunel == nullptr || ligacaoRemotaFalhouEnvio) return false;
  const int n = esp_transport_ws_send_raw(ligacaoRemotaTunel,
                                          (ws_transport_opcodes_t)(opcode | WS_TRANSPORT_OPCODES_FIN),
                                          (const char*)dados, (int)quantidade, LIGACAO_REMOTA_LIMITE_MS);
  if (n < 0) ligacaoRemotaFalhouEnvio = true;
  return n >= 0;
}

// ---------------------------------------------------------------------------
//  A resposta pelo túnel
// ---------------------------------------------------------------------------

class RespostaTunel final : public RespostaDaRota {
 public:
  explicit RespostaTunel(uint32_t id) : id(id) {}

  void comecar(int codigoPedido, const char* tipo, int64_t tamanho, const char* nomeDoFicheiro) override {
    if (inicio) return;
    inicio = true;
    codigo = codigoPedido;
    if (tamanho >= 0) {
      comTamanho = true;
      porEnviar  = tamanho;
    }

    //  Ainda não há nada no buffer: o início usa-o.
    uint8_t* m = ligacaoRemotaEnvio;
    ligacaoRemotaEtiqueta(m, TUNEL_INICIO, id);
    size_t n = LIGACAO_REMOTA_ETIQUETA;
    m[n++] = (uint8_t)((uint16_t)codigo >> 8);
    m[n++] = (uint8_t)codigo;
    for (int8_t i = 7; i >= 0; i--) m[n++] = (uint8_t)((uint64_t)tamanho >> (i * 8));
    n += acrescentarTexto(m + n, LIGACAO_REMOTA_PEDACO / 2, tipo);
    n += acrescentarTexto(m + n, LIGACAO_REMOTA_PEDACO / 2, nomeDoFicheiro);
    if (!ligacaoRemotaEnviar(m, n)) cortada = true;
  }

  void escrever(const void* dados, size_t quantidade) override {
    if (!inicio) comecar(200, "application/json; charset=utf-8", -1, nullptr);
    if (cortada || quantidade == 0) return;
    const uint8_t* p = static_cast<const uint8_t*>(dados);
    while (quantidade > 0) {
      if (ocupado == LIGACAO_REMOTA_PEDACO) descarregar();
      if (cortada) return;
      const size_t cabe = LIGACAO_REMOTA_PEDACO - ocupado;
      const size_t n    = (quantidade < cabe) ? quantidade : cabe;
      memcpy(ligacaoRemotaEnvio + LIGACAO_REMOTA_ETIQUETA + ocupado, p, n);
      ocupado += n;
      p += n;
      quantidade -= n;
    }
  }

  void interromper() override { cortada = true; }
  bool comecou() const override { return inicio; }
  bool interrompida() const override { return cortada; }

  //  Envia o que falta e o fim. Falso se não chegou inteira: quem pediu
  //  recebe o INTERROMPIDA, como o corte da ligação no local.
  bool concluir() {
    if (!inicio) {
      comecar(200, "application/json; charset=utf-8", -1, nullptr);
      escrever("{}", 2);
    }
    descarregar();
    if (comTamanho && porEnviar != 0) cortada = true;
    uint8_t fim[LIGACAO_REMOTA_ETIQUETA];
    ligacaoRemotaEtiqueta(fim, cortada ? TUNEL_INTERROMPIDA : TUNEL_FIM, id);
    ligacaoRemotaEnviar(fim, sizeof(fim));
    return !cortada;
  }

  int codigoHttp() const { return codigo; }

 private:
  static size_t acrescentarTexto(uint8_t* destino, size_t capacidade, const char* texto) {
    size_t n = 0;
    if (texto != nullptr) {
      while (texto[n] != '\0' && n + 1 < capacidade) {
        destino[n] = (uint8_t)texto[n];
        n++;
      }
    }
    destino[n++] = '\0';
    return n;
  }

  void descarregar() {
    if (ocupado == 0 || cortada) {
      ocupado = 0;
      return;
    }
    //  Mais do que o anunciado é engano da rota: corta-se.
    if (comTamanho && (int64_t)ocupado > porEnviar) {
      cortada = true;
    } else {
      ligacaoRemotaEtiqueta(ligacaoRemotaEnvio, TUNEL_PEDACO, id);
      if (!ligacaoRemotaEnviar(ligacaoRemotaEnvio, LIGACAO_REMOTA_ETIQUETA + ocupado)) cortada = true;
      else if (comTamanho) porEnviar -= (int64_t)ocupado;
    }
    ocupado = 0;
  }

  uint32_t id;
  size_t   ocupado    = 0;
  bool     inicio     = false;
  bool     cortada    = false;
  bool     comTamanho = false;
  int64_t  porEnviar  = 0;
  int      codigo     = 200;
};

// ---------------------------------------------------------------------------
//  O túnel: abrir e fechar
// ---------------------------------------------------------------------------

struct EnderecoDoServidor {
  bool seguro;
  char anfitriao[96];
  int  porto;
  char caminho[128];
};

//  wss://anfitriao[:porto][/caminho]. O ws:// só em desenvolvimento.
static bool ligacaoRemotaPartirEndereco(const char* texto, EnderecoDoServidor& e) {
  const char* p;
  if (strncmp(texto, "wss://", 6) == 0) {
    e.seguro = true;
    e.porto  = 443;
    p        = texto + 6;
  } else if (FIRMWARE_EM_DESENVOLVIMENTO && strncmp(texto, "ws://", 5) == 0) {
    e.seguro = false;
    e.porto  = 80;
    p        = texto + 5;
  } else {
    return false;
  }
  size_t n = 0;
  while (p[n] != '\0' && p[n] != ':' && p[n] != '/') n++;
  if (n == 0 || n >= sizeof(e.anfitriao)) return false;
  memcpy(e.anfitriao, p, n);
  e.anfitriao[n] = '\0';
  p += n;
  if (*p == ':') {
    char* fim   = nullptr;
    const long porto = strtol(p + 1, &fim, 10);
    if (fim == p + 1 || porto <= 0 || porto > 65535) return false;
    e.porto = (int)porto;
    p       = fim;
  }
  if (*p == '\0') p = "/";
  if (*p != '/' || strlen(p) >= sizeof(e.caminho)) return false;
  snprintf(e.caminho, sizeof(e.caminho), "%s", p);
  return true;
}

static void ligacaoRemotaLibertarTransporte() {
  if (ligacaoRemotaTunel != nullptr) {
    esp_transport_close(ligacaoRemotaTunel);
    esp_transport_destroy(ligacaoRemotaTunel);
  }
  //  O WebSocket não destrói o de baixo.
  if (ligacaoRemotaPai != nullptr) esp_transport_destroy(ligacaoRemotaPai);
  ligacaoRemotaTunel = nullptr;
  ligacaoRemotaPai   = nullptr;
}

//  0 aberto; senão o codigoDaUltimaFalha (18005): o HTTP da recusa, positivo,
//  ou a falha da ligação, negativa.
static int32_t ligacaoRemotaAbrir(const EnderecoDoServidor& e, const char* chave) {
  ligacaoRemotaPai = e.seguro ? esp_transport_ssl_init() : esp_transport_tcp_init();
  if (ligacaoRemotaPai == nullptr) return -(int32_t)ESP_ERR_NO_MEM;
  if (e.seguro) {
    esp_crt_bundle_set(ligacaoRemotaCertificadosInicio,
                       (size_t)(ligacaoRemotaCertificadosFim - ligacaoRemotaCertificadosInicio));
    esp_transport_ssl_crt_bundle_attach(ligacaoRemotaPai, esp_crt_bundle_attach);
  }
  ligacaoRemotaTunel = esp_transport_ws_init(ligacaoRemotaPai);
  if (ligacaoRemotaTunel == nullptr) {
    ligacaoRemotaLibertarTransporte();
    return -(int32_t)ESP_ERR_NO_MEM;
  }

  //  A chave apresenta-se no pedido de passagem a WebSocket, para o servidor
  //  recusar logo uma que não conheça. O transporte guarda uma cópia; esta
  //  apaga-se já.
  char autorizacao[8 + 64 + 1];
  snprintf(autorizacao, sizeof(autorizacao), "Bearer %s", chave);
  esp_transport_ws_config_t configuracao = {};
  configuracao.ws_path                  = e.caminho;
  configuracao.user_agent               = "Mostrador/" VERSAO_DO_FIRMWARE;
  configuracao.headers                  = ligacaoRemotaCabecalhos;
  configuracao.auth                     = autorizacao;
  configuracao.propagate_control_frames = true;   // o ping e o pong são nossos
  const esp_err_t erroDaConfiguracao    = esp_transport_ws_set_config(ligacaoRemotaTunel, &configuracao);
  memset(autorizacao, 0, sizeof(autorizacao));
  if (erroDaConfiguracao != ESP_OK) {
    ligacaoRemotaLibertarTransporte();
    return -(int32_t)erroDaConfiguracao;
  }

  if (esp_transport_connect(ligacaoRemotaTunel, e.anfitriao, e.porto, LIGACAO_REMOTA_LIMITE_MS) < 0) {
    const int estado = esp_transport_ws_get_upgrade_request_status(ligacaoRemotaTunel);
    const int numero = esp_transport_get_errno(ligacaoRemotaTunel);
    ligacaoRemotaLibertarTransporte();
    if (estado > 0 && estado != 101) return (int32_t)estado;
    return (numero > 0) ? -(int32_t)numero : -1;
  }
  ligacaoRemotaFalhouEnvio = false;
  return 0;
}

static void ligacaoRemotaFechar(EstadoLigacaoRemota& d, RazaoDoFechoDoTunel razao, int erroDoSocket = 0) {
  if (ligacaoRemotaTunel == nullptr) return;
  if (razao == FECHO_A_REINICIAR || razao == FECHO_SEM_STA || razao == FECHO_DESATIVADO ||
      razao == FECHO_EXPIROU) {
    uint8_t nada[1] = {0};
    ligacaoRemotaEnviarControlo(WS_TRANSPORT_OPCODES_CLOSE, nada, 0);
  }
  ligacaoRemotaLibertarTransporte();
  ligacaoRemotaFilaInicio  = 0;
  ligacaoRemotaFilaQuantos = 0;
  ligacaoRemotaAssociado   = false;
  d.tunelAbertoDesdeEmMs.semValor();
  d.codigoDeEmparelhamento.semValor();
  d.emparelhamentoValidoAteEmMs.semValor();
  const int32_t erro = (erroDoSocket > 0 && erroDoSocket < 1000000) ? (int32_t)erroDoSocket : 0;
  registarLog(LOG_AVISO, LOG_TUNEL_FECHADO, (int32_t)razao + FECHO_PESO_DO_ERRNO * erro);
}

// ---------------------------------------------------------------------------
//  A receção
// ---------------------------------------------------------------------------

enum ResultadoDaRececao : int8_t { RECECAO_NADA = 0, RECECAO_MENSAGEM = 1, RECECAO_FALHOU = -1 };

//  Porque falhou a receção, e o erro do socket nesse momento: lê-se aqui,
//  antes de o fecho libertar o transporte.
struct FalhaDaRececao {
  RazaoDoFechoDoTunel razao;
  int                 erroDoSocket;
};

static ResultadoDaRececao ligacaoRemotaFalhou(FalhaDaRececao& falha, RazaoDoFechoDoTunel razao) {
  falha.razao        = razao;
  falha.erroDoSocket = esp_transport_get_errno(ligacaoRemotaTunel);
  return RECECAO_FALHOU;
}

//  Uma mensagem inteira, se houver. A que não couber lê-se até ao fim e deita
//  -se fora (grandeDemais).
static ResultadoDaRececao ligacaoRemotaReceber(int esperaMs, size_t& tamanho, ws_transport_opcodes_t& opcode,
                                               bool& grandeDemais, FalhaDaRececao& falha) {
  const int disponivel = esp_transport_poll_read(ligacaoRemotaTunel, esperaMs);
  if (disponivel < 0) return ligacaoRemotaFalhou(falha, FECHO_ESPERA_FALHOU);
  if (disponivel == 0) return RECECAO_NADA;

  const int n = esp_transport_read(ligacaoRemotaTunel, (char*)ligacaoRemotaRececao,
                                   (int)LIGACAO_REMOTA_TAMANHO_DA_RECECAO, LIGACAO_REMOTA_LIMITE_MS);
  if (n < 0) return ligacaoRemotaFalhou(falha, FECHO_LEITURA_FALHOU);
  opcode = (ws_transport_opcodes_t)(esp_transport_ws_get_read_opcode(ligacaoRemotaTunel) & 0x0F);
  const int total = esp_transport_ws_get_read_payload_len(ligacaoRemotaTunel);
  //  Pronto a ler e sem bytes nem controlo: o outro lado fechou o socket.
  if (n == 0 && opcode != WS_TRANSPORT_OPCODES_PING && opcode != WS_TRANSPORT_OPCODES_PONG &&
      opcode != WS_TRANSPORT_OPCODES_CLOSE) {
    return ligacaoRemotaFalhou(falha, FECHO_SOCKET_SEM_NADA);
  }

  tamanho      = (size_t)n;
  grandeDemais = false;
  size_t lidos = (size_t)n;
  while (total > 0 && lidos < (size_t)total) {
    int m;
    if (tamanho < LIGACAO_REMOTA_TAMANHO_DA_RECECAO) {
      m = esp_transport_read(ligacaoRemotaTunel, (char*)ligacaoRemotaRececao + tamanho,
                             (int)(LIGACAO_REMOTA_TAMANHO_DA_RECECAO - tamanho), LIGACAO_REMOTA_LIMITE_MS);
      if (m > 0) tamanho += (size_t)m;
    } else {
      char lixo[64];
      grandeDemais = true;
      m            = esp_transport_read(ligacaoRemotaTunel, lixo, sizeof(lixo), LIGACAO_REMOTA_LIMITE_MS);
    }
    if (m <= 0) return ligacaoRemotaFalhou(falha, FECHO_LEITURA_FALHOU);
    lidos += (size_t)m;
  }
  return RECECAO_MENSAGEM;
}

static uint32_t ligacaoRemotaIdDe(const uint8_t* m) {
  return ((uint32_t)m[1] << 24) | ((uint32_t)m[2] << 16) | ((uint32_t)m[3] << 8) | (uint32_t)m[4];
}

//  Uma resposta só com o erro, fora da fila (o 429, ou um pedido ilegível).
static void ligacaoRemotaResponderErro(uint32_t id, int codigo, const char* descricao) {
  RespostaTunel resposta(id);
  resposta.erro(codigo, descricao);
  resposta.concluir();
}

static void ligacaoRemotaAcolherPedido(EstadoLigacaoRemota& d, size_t tamanho, bool grandeDemais) {
  const uint8_t* m  = ligacaoRemotaRececao;
  const uint32_t id = ligacaoRemotaIdDe(m);
  if (grandeDemais) {
    ligacaoRemotaResponderErro(id, 413, "pedido grande demais para o túnel");
    return;
  }
  if (tamanho < LIGACAO_REMOTA_ETIQUETA + 2 || (m[5] != 'G' && m[5] != 'P')) {
    ligacaoRemotaResponderErro(id, 400, "pedido do túnel ilegível");
    return;
  }
  const char*  endereco = (const char*)m + LIGACAO_REMOTA_ETIQUETA + 1;
  const size_t resto    = tamanho - LIGACAO_REMOTA_ETIQUETA - 1;
  const size_t n        = strnlen(endereco, resto);
  if (n == resto || n > LIGACAO_REMOTA_TAMANHO_DO_ENDERECO) {
    ligacaoRemotaResponderErro(id, 400, "endereço sem fim, ou longo demais");
    return;
  }
  if (ligacaoRemotaFilaQuantos >= LIGACAO_REMOTA_TAMANHO_DA_FILA) {
    ligacaoRemotaResponderErro(id, 429, "a fila do Mostrador está cheia; tente daqui a pouco");
    d.pedidosRecusadosPorFilaCheia.definir(d.pedidosRecusadosPorFilaCheia.valor + 1);
    return;
  }
  PedidoNaFila& p =
      ligacaoRemotaFila[(ligacaoRemotaFilaInicio + ligacaoRemotaFilaQuantos) % LIGACAO_REMOTA_TAMANHO_DA_FILA];
  p.id     = id;
  p.metodo = (m[5] == 'P') ? METODO_DA_ROTA_POST : METODO_DA_ROTA_GET;
  memcpy(p.endereco, endereco, n + 1);
  p.tamanhoDoCorpo = (uint16_t)(resto - n - 1);
  memcpy(p.corpo, endereco + n + 1, p.tamanhoDoCorpo);
  ligacaoRemotaFilaQuantos++;
}

// ---------------------------------------------------------------------------
//  O emparelhamento
// ---------------------------------------------------------------------------

static void ligacaoRemotaNovoCodigo(EstadoLigacaoRemota& d, int64_t agora) {
  char codigo[LIGACAO_REMOTA_TAMANHO_DO_CODIGO + 1];
  for (uint8_t i = 0; i < LIGACAO_REMOTA_TAMANHO_DO_CODIGO; i++) {
    //  Sem viés: os valores do fim, que não enchem um ciclo de 30, rejeitam-se.
    uint32_t r;
    do {
      r = esp_random();
    } while (r >= UINT32_MAX - (UINT32_MAX % 30));
    codigo[i] = LIGACAO_REMOTA_ALFABETO[r % 30];
  }
  codigo[LIGACAO_REMOTA_TAMANHO_DO_CODIGO] = '\0';
  d.codigoDeEmparelhamento.definir(codigo);
  d.emparelhamentoValidoAteEmMs.definir(agora + LIGACAO_REMOTA_VALIDADE_DO_CODIGO_MS);

  uint8_t        m[LIGACAO_REMOTA_ETIQUETA + 4 + LIGACAO_REMOTA_TAMANHO_DO_CODIGO];
  const uint32_t validadeS = (uint32_t)(LIGACAO_REMOTA_VALIDADE_DO_CODIGO_MS / 1000LL);
  ligacaoRemotaEtiqueta(m, TUNEL_CODIGO, 0);
  m[5] = (uint8_t)(validadeS >> 24);
  m[6] = (uint8_t)(validadeS >> 16);
  m[7] = (uint8_t)(validadeS >> 8);
  m[8] = (uint8_t)validadeS;
  memcpy(m + 9, codigo, LIGACAO_REMOTA_TAMANHO_DO_CODIGO);
  ligacaoRemotaEnviar(m, sizeof(m));
}

// ---------------------------------------------------------------------------
//  A remoção
// ---------------------------------------------------------------------------
//  O servidor nunca esquece uma chave removida e responde-lhe sempre 13: se a
//  gravação falhar, ou a luz faltar antes dela, a ligação seguinte repete-o.
//  Gravada a chave vazia, volta ao estado de fábrica, sem reiniciar; voltar a
//  emparelhar é "remota ativar", em casa. O porquê: documentação da
//  ligacao_remota, 18.

static bool ligacaoRemotaGravarChave(EstadoLigacaoRemota& d, const char* chave, char* erro, size_t tamanhoDoErro);

static void ligacaoRemotaEsquecerEmparelhamento(EstadoLigacaoRemota& d) {
  d.codigoDeEmparelhamento.semValor();
  d.emparelhamentoValidoAteEmMs.semValor();
  d.emparelhamentoTerminaEmMs.semValor();
}

//  A da remoção e a do prazo: sem autorização, porque a pediu o dono, no site,
//  ou é o prazo que acabou.
static bool ligacaoRemotaApagarChave(EstadoLigacaoRemota& d) {
  char       erro[128] = "";
  const bool feito     = ligacaoRemotaGravarChave(d, "", erro, sizeof(erro));
  if (feito) registarLog(LOG_NOTA, LOG_CHAVE_DO_TUNEL_APAGADA, 0);
  ligacaoRemotaEsquecerEmparelhamento(d);
  d.proximaTentativaEmMs.semValor();
  d.tentativasFalhadasSeguidas.definir(0);
  return feito;
}

static void ligacaoRemotaRemover(EstadoLigacaoRemota& d) {
  registarLog(LOG_EVENTO, LOG_TUNEL_REMOVIDO, 0);
  ligacaoRemotaFechar(d, FECHO_REMOVIDO);
  ligacaoRemotaRemovido = ligacaoRemotaApagarChave(d);
}

// ---------------------------------------------------------------------------
//  A subscrição
// ---------------------------------------------------------------------------
//  O servidor manda sempre, enquanto associado: uma validade mais curta, ou
//  nenhuma, também se aceita (um reembolso, uma subscrição cancelada). Só se
//  grava quando muda. Se a gravação falhar, fica a antiga, e a ligação
//  seguinte repete-a.

static const int64_t LIGACAO_REMOTA_SEGUNDOS_POR_DIA = 86400LL;

static void ligacaoRemotaGuardarSubscricao(EstadoLigacaoRemota& d, int64_t ate) {
  const bool tinha = d.subscricaoValidaAteEmUtc.valorJaExisteFuncao();
  if (ate <= 0) {
    if (!tinha) return;
  } else if (tinha && d.subscricaoValidaAteEmUtc.valor == ate) {
    return;
  }

  char           erro[128] = "";
  LoteDeEscrita* lote      = escritaNovoLote();
  bool           gravou    = false;
  if (lote != nullptr) {
    char texto[24];
    snprintf(texto, sizeof(texto), "%lld", (long long)ate);
    gravou = (ate <= 0) ? escritaAcrescentarSemValor(*lote, INTERNO, REGISTO_DA_TAREFA.nome,
                                                     "subscricaoValidaAteEmUtc", erro, sizeof(erro))
                        : escritaAcrescentar(*lote, INTERNO, REGISTO_DA_TAREFA.nome, "subscricaoValidaAteEmUtc",
                                             texto, erro, sizeof(erro));
    if (gravou) gravou = escritaAplicar(*lote, erro, sizeof(erro));
    escritaLibertarLote(lote);
  }
  if (!gravou) {
    registarLog(LOG_AVISO, LOG_SUBSCRICAO_NAO_GRAVADA, 0);
    return;
  }
  if (ate <= 0) d.subscricaoValidaAteEmUtc.semValor();
  else          d.subscricaoValidaAteEmUtc.definir(ate);
  registarLog(LOG_NOTA, LOG_SUBSCRICAO_ALTERADA,
              (ate <= 0) ? 0 : (int32_t)(ate / LIGACAO_REMOTA_SEGUNDOS_POR_DIA));
}

//  A cada passagem: a hora anda, e a validade passa sem notícias do servidor.
static void ligacaoRemotaAvaliarSubscricao(EstadoLigacaoRemota& d) {
  if (!d.subscricaoValidaAteEmUtc.valorJaExisteFuncao()) {
    d.subscricaoAtiva.definir(false);
    return;
  }
  int64_t agoraUtc = 0;
  if (relogioAgora(agoraUtc)) d.subscricaoAtiva.definir(agoraUtc <= d.subscricaoValidaAteEmUtc.valor);
  else                        d.subscricaoAtiva.semValor();
}

// ---------------------------------------------------------------------------
//  Servir um pedido da fila
// ---------------------------------------------------------------------------

struct CorpoDoTunel {
  const uint8_t* dados;
  size_t         tamanho;
  size_t         lidos;
};

static int ligacaoRemotaLerCorpo(void* contexto, uint8_t* destino, size_t capacidade) {
  CorpoDoTunel* c = static_cast<CorpoDoTunel*>(contexto);
  const size_t  n = (c->tamanho - c->lidos < capacidade) ? c->tamanho - c->lidos : capacidade;
  memcpy(destino, c->dados + c->lidos, n);
  c->lidos += n;
  return (int)n;
}

static void ligacaoRemotaServir(EstadoLigacaoRemota& d, PedidoNaFila& p) {
  const int64_t comecou = agoraEmMs();

  CorpoDoTunel corpo = {p.corpo, p.tamanhoDoCorpo, 0};
  PedidoDaRota pedido;
  pedido.origem              = ORIGEM_REMOTA;
  pedido.metodo              = p.metodo;
  pedido.canalDeConsulta     = API_EXTERNA;
  pedido.canalDeConfiguracao = CFG_REMOTA;
  pedido.tamanhoDoCorpo      = p.tamanhoDoCorpo;
  pedido.lerCorpo            = ligacaoRemotaLerCorpo;
  pedido.contextoDoCorpo     = &corpo;
  const char* erroDoEndereco = rotasPrepararEndereco(p.endereco, pedido);

  RespostaTunel resposta(p.id);
  if (erroDoEndereco != nullptr) resposta.erro(400, erroDoEndereco);
  else                           rotasServir(p.endereco, pedido, resposta);
  resposta.concluir();

  d.pedidosAtendidos.definir(d.pedidosAtendidos.valor + 1);
  d.ultimoPedidoEmMs.definir(comecou);
  d.caminhoDoUltimoPedido.definir(p.endereco);   // já sem a consulta
  d.codigoDaUltimaResposta.definir((int16_t)resposta.codigoHttp());
}

// ---------------------------------------------------------------------------
//  Uma passagem com o túnel aberto
// ---------------------------------------------------------------------------

static void ligacaoRemotaAtender(EstadoLigacaoRemota& d) {
  //  Tudo o que já chegou, e com a fila vazia espera-se um pouco pelo próximo.
  int espera = (ligacaoRemotaFilaQuantos == 0) ? (int)LIGACAO_REMOTA_CADENCIA_COM_TUNEL_MS : 0;
  for (uint8_t i = 0; i < 2 * LIGACAO_REMOTA_TAMANHO_DA_FILA; i++) {
    size_t                 tamanho      = 0;
    ws_transport_opcodes_t opcode       = WS_TRANSPORT_OPCODES_NONE;
    bool                   grandeDemais = false;
    FalhaDaRececao         falha        = {FECHO_LEITURA_FALHOU, 0};
    const ResultadoDaRececao r = ligacaoRemotaReceber(espera, tamanho, opcode, grandeDemais, falha);
    espera                     = 0;
    if (r == RECECAO_NADA) break;
    if (r == RECECAO_FALHOU) {
      ligacaoRemotaFechar(d, falha.razao, falha.erroDoSocket);
      return;
    }

    const int64_t agora = agoraEmMs();
    if (opcode == WS_TRANSPORT_OPCODES_PING) {
      ligacaoRemotaEnviarControlo(WS_TRANSPORT_OPCODES_PONG, ligacaoRemotaRececao, grandeDemais ? 0 : tamanho);
    } else if (opcode == WS_TRANSPORT_OPCODES_TEXT) {
      if (tamanho == 1 && ligacaoRemotaRececao[0] == (uint8_t)LIGACAO_REMOTA_PONG) {
        d.ultimaRespostaAoPingEmMs.definir(agora);
      }
    } else if (opcode == WS_TRANSPORT_OPCODES_CLOSE) {
      ligacaoRemotaFechar(d, FECHO_PELO_SERVIDOR);
      return;
    } else if (opcode == WS_TRANSPORT_OPCODES_BINARY && tamanho >= LIGACAO_REMOTA_ETIQUETA) {
      const uint8_t tipo = ligacaoRemotaRececao[0];
      if (tipo == TUNEL_PEDIDO) {
        ligacaoRemotaAcolherPedido(d, tamanho, grandeDemais);
      } else if (tipo == TUNEL_NAO_ASSOCIADO) {
        ligacaoRemotaAssociado = false;
        if (!d.emparelhamentoTerminaEmMs.valorJaExisteFuncao()) {
          d.emparelhamentoTerminaEmMs.definir(agora + LIGACAO_REMOTA_PRAZO_DO_EMPARELHAMENTO_MS);
        }
        if (!d.codigoDeEmparelhamento.valorJaExisteFuncao()) ligacaoRemotaNovoCodigo(d, agora);
      } else if (tipo == TUNEL_ASSOCIADO) {
        if (!ligacaoRemotaAssociado) registarLog(LOG_NOTA, LOG_TUNEL_ASSOCIADO, 0);
        ligacaoRemotaAssociado = true;
        ligacaoRemotaEsquecerEmparelhamento(d);
      } else if (tipo == TUNEL_SUBSCRICAO && tamanho >= LIGACAO_REMOTA_ETIQUETA + 8) {
        uint64_t ate = 0;
        for (uint8_t i = 0; i < 8; i++) ate = (ate << 8) | ligacaoRemotaRececao[LIGACAO_REMOTA_ETIQUETA + i];
        ligacaoRemotaGuardarSubscricao(d, (int64_t)ate);
      } else if (tipo == TUNEL_REMOVIDO) {
        ligacaoRemotaRemover(d);
        return;
      }
      //  Outro tipo, ou com o bit da cifra (0x80): ainda não se conhece.
    }
    //  Outra mensagem de texto não faz parte do protocolo: ignora-se.
    if (ligacaoRemotaFalhouEnvio) break;
  }

  if (ligacaoRemotaFalhouEnvio) {
    ligacaoRemotaFechar(d, FECHO_ENVIO_FALHOU);
    return;
  }

  //  Um pedido por passagem: entre dois, lê-se o que entretanto chegou.
  if (ligacaoRemotaFilaQuantos > 0) {
    PedidoNaFila& p = ligacaoRemotaFila[ligacaoRemotaFilaInicio];
    ligacaoRemotaServir(d, p);
    ligacaoRemotaFilaInicio = (uint8_t)((ligacaoRemotaFilaInicio + 1) % LIGACAO_REMOTA_TAMANHO_DA_FILA);
    ligacaoRemotaFilaQuantos--;
    if (ligacaoRemotaFalhouEnvio) {
      ligacaoRemotaFechar(d, FECHO_ENVIO_FALHOU);
      return;
    }
  }

  const int64_t agora = agoraEmMs();
  //  Uma hora sem conta: desativa-se, como o desativar em casa, e volta ao
  //  estado de fábrica. O servidor não guardou nada desta chave: não há a quem
  //  avisar.
  if (!ligacaoRemotaAssociado && d.emparelhamentoTerminaEmMs.valorJaExisteFuncao() &&
      agora >= d.emparelhamentoTerminaEmMs.valor) {
    registarLog(LOG_EVENTO, LOG_EMPARELHAMENTO_EXPIROU, 0);
    ligacaoRemotaFechar(d, FECHO_EXPIROU);
    ligacaoRemotaApagarChave(d);
    return;
  }
  //  O código vale 10 min e serve uma vez: passado o prazo, outro.
  if (!ligacaoRemotaAssociado && d.emparelhamentoValidoAteEmMs.valorJaExisteFuncao() &&
      agora >= d.emparelhamentoValidoAteEmMs.valor) {
    ligacaoRemotaNovoCodigo(d, agora);
  }

  if (agora - ligacaoRemotaUltimoPingEmMs >= LIGACAO_REMOTA_PING_MS) {
    ligacaoRemotaUltimoPingEmMs = agora;
    uint8_t ping[1]             = {(uint8_t)LIGACAO_REMOTA_PING};
    ligacaoRemotaEnviarControlo(WS_TRANSPORT_OPCODES_TEXT, ping, sizeof(ping));
  }
  const int64_t ultimaResposta = d.ultimaRespostaAoPingEmMs.valorJaExisteFuncao()
                                     ? d.ultimaRespostaAoPingEmMs.valor
                                     : d.tunelAbertoDesdeEmMs.valor;
  if (ligacaoRemotaFalhouEnvio) ligacaoRemotaFechar(d, FECHO_ENVIO_FALHOU);
  else if (agora - ultimaResposta > LIGACAO_REMOTA_SEM_PING_MS) ligacaoRemotaFechar(d, FECHO_SEM_PING);
}

// ---------------------------------------------------------------------------
//  Ativar e desativar, nesta tarefa
// ---------------------------------------------------------------------------
//  Só a dona escreve no estado dela: a rota e a consola, noutras tarefas,
//  deixam o pedido e esperam pela resposta. Esta tarefa gera ou apaga a chave,
//  grava-a sem reiniciar (.semReinicio) e só depois a põe no estado: uma
//  gravação que falha não muda nada, e a rota diz porquê.

enum ResultadoDaAtivacao : uint8_t {
  ATIVACAO_FEITA,          // gravada; o túnel liga, ou desligou-se
  ATIVACAO_JA_ESTAVA,      // nada mudou
  ATIVACAO_POR_AUTORIZAR,  // desativar sem autorizado=1
  ATIVACAO_FALHOU          // o erro diz porquê
};

enum PedidoDaChave : uint8_t { PEDIDO_NENHUM = 0, PEDIDO_ATIVAR, PEDIDO_DESATIVAR };

//  Quanto espera quem pede. Com o túnel aberto, a tarefa pode estar a servir
//  uma resposta grande antes de ver o pedido.
static const int64_t LIGACAO_REMOTA_LIMITE_DO_PEDIDO_MS = 30000LL;

static portMUX_TYPE       ligacaoRemotaPedidoTrava = portMUX_INITIALIZER_UNLOCKED;
static PedidoDaChave      ligacaoRemotaPedido      = PEDIDO_NENHUM;   // sob a trava
static SemaphoreHandle_t  ligacaoRemotaUmPedido    = nullptr;   // um pedido de cada vez
static SemaphoreHandle_t  ligacaoRemotaPedidoFeito = nullptr;   // a tarefa acabou-o
static ResultadoDaAtivacao ligacaoRemotaResultadoDoPedido = ATIVACAO_FALHOU;
static char               ligacaoRemotaErroDoPedido[128]  = "";

static bool ligacaoRemotaGravarChave(EstadoLigacaoRemota& d, const char* chave, char* erro, size_t tamanhoDoErro) {
  LoteDeEscrita* lote = escritaNovoLote();
  if (lote == nullptr) {
    snprintf(erro, tamanhoDoErro, "sem memória para o lote");
    return false;
  }
  bool aceite = escritaAcrescentar(*lote, INTERNO, REGISTO_DA_TAREFA.nome, "chaveDoTunel", chave, erro, tamanhoDoErro);
  if (aceite) aceite = escritaAplicar(*lote, erro, tamanhoDoErro);
  escritaLibertarLote(lote);
  if (aceite) d.chaveDoTunel.definir(chave);
  return aceite;
}

static ResultadoDaAtivacao ligacaoRemotaAtivarAqui(EstadoLigacaoRemota& d, char* erro, size_t tamanhoDoErro) {
  if (d.chaveDoTunel.valor[0] != '\0') return ATIVACAO_JA_ESTAVA;

  //  O gerador de hardware é verdadeiramente aleatório com o rádio ligado.
  uint8_t bytes[LIGACAO_REMOTA_BYTES_DA_CHAVE];
  char    chave[2 * LIGACAO_REMOTA_BYTES_DA_CHAVE + 1];
  esp_fill_random(bytes, sizeof(bytes));
  for (uint8_t i = 0; i < sizeof(bytes); i++) snprintf(chave + 2 * i, 3, "%02x", bytes[i]);
  const bool gravou = ligacaoRemotaGravarChave(d, chave, erro, tamanhoDoErro);
  memset(bytes, 0, sizeof(bytes));
  memset(chave, 0, sizeof(chave));
  if (!gravou) return ATIVACAO_FALHOU;

  registarLog(LOG_NOTA, LOG_CHAVE_DO_TUNEL_CRIADA, 0);
  ligacaoRemotaRemovido = false;
  d.tentativasFalhadasSeguidas.definir(0);
  d.proximaTentativaEmMs.semValor();
  return ATIVACAO_FEITA;
}

//  Grava primeiro: se falhar, o túnel continua como estava. Gravada, diz-se
//  ao servidor (o 14), para a conta não ficar com um dispositivo morto; com o
//  túnel fechado, o aviso perde-se, e o dono remove-o no site.
static ResultadoDaAtivacao ligacaoRemotaDesativarAqui(EstadoLigacaoRemota& d, char* erro, size_t tamanhoDoErro) {
  if (d.chaveDoTunel.valor[0] == '\0') return ATIVACAO_JA_ESTAVA;
  if (!ligacaoRemotaGravarChave(d, "", erro, tamanhoDoErro)) return ATIVACAO_FALHOU;
  registarLog(LOG_NOTA, LOG_CHAVE_DO_TUNEL_APAGADA, 0);
  if (ligacaoRemotaTunel != nullptr) {
    uint8_t m[LIGACAO_REMOTA_ETIQUETA];
    ligacaoRemotaEtiqueta(m, TUNEL_DESATIVADO, 0);
    ligacaoRemotaEnviar(m, sizeof(m));
    ligacaoRemotaFechar(d, FECHO_DESATIVADO);
  }
  ligacaoRemotaRemovido = false;
  ligacaoRemotaEsquecerEmparelhamento(d);
  d.tentativasFalhadasSeguidas.definir(0);
  d.proximaTentativaEmMs.semValor();
  return ATIVACAO_FEITA;
}

static void ligacaoRemotaTratarPedido(EstadoLigacaoRemota& d) {
  portENTER_CRITICAL(&ligacaoRemotaPedidoTrava);
  const PedidoDaChave pedido = ligacaoRemotaPedido;
  ligacaoRemotaPedido        = PEDIDO_NENHUM;
  portEXIT_CRITICAL(&ligacaoRemotaPedidoTrava);
  if (pedido == PEDIDO_NENHUM) return;

  char erro[sizeof(ligacaoRemotaErroDoPedido)] = "";
  const ResultadoDaAtivacao r = (pedido == PEDIDO_ATIVAR) ? ligacaoRemotaAtivarAqui(d, erro, sizeof(erro))
                                                          : ligacaoRemotaDesativarAqui(d, erro, sizeof(erro));
  ligacaoRemotaResultadoDoPedido = r;
  snprintf(ligacaoRemotaErroDoPedido, sizeof(ligacaoRemotaErroDoPedido), "%s", erro);
  xSemaphoreGive(ligacaoRemotaPedidoFeito);
}

// ---------------------------------------------------------------------------
//  O corpo
// ---------------------------------------------------------------------------

static void ligacaoRemotaCopiarRede(const EstadoRede& rede, void* contexto) {
  *static_cast<bool*>(contexto) = rede.situacaoDaSta.valorJaExisteFuncao() && rede.situacaoDaSta.valor == STA_LIGADA;
}

static void ligacaoRemotaTarefa(void* /*parametro*/) {
  EstadoLigacaoRemota& d = ligacaoRemotaTrabalho;
  configuracaoCarregar(REGISTO_DA_TAREFA, &ligacaoRemotaTrabalho);

  //  Os parâmetros só mudam com um reinício: leem-se uma vez.
  EnderecoDoServidor servidor     = {};
  const bool         temEndereco  = d.enderecoDoServidorRemoto.valor[0] != '\0' &&
                                    ligacaoRemotaPartirEndereco(d.enderecoDoServidorRemoto.valor, servidor);
  const bool         temMemoria   = ligacaoRemotaRececao != nullptr && ligacaoRemotaEnvio != nullptr &&
                                    ligacaoRemotaFila != nullptr;
  bool               falhaDita    = false;

  for (;;) {
    ligacaoRemotaTratarPedido(d);
    const bool temChave = d.chaveDoTunel.valor[0] != '\0';
    bool staLigada = false;
    redeConsultar(ligacaoRemotaCopiarRede, &staLigada);
    int64_t agora    = agoraEmMs();
    int64_t cadencia = LIGACAO_REMOTA_CADENCIA_SEM_TUNEL_MS;

    if (!temChave) {
      //  Removido pelo servidor: diz-se até se voltar a ativar.
      d.situacaoDoTunel.definir(ligacaoRemotaRemovido ? TUNEL_REMOVIDO_DA_CONTA : TUNEL_SEM_CHAVE);
    } else if (!temEndereco) {
      d.situacaoDoTunel.definir(TUNEL_SEM_ENDERECO);
    } else if (vaiReiniciar()) {
      ligacaoRemotaFechar(d, FECHO_A_REINICIAR);
      d.situacaoDoTunel.definir(TUNEL_A_AGUARDAR);
    } else if (!staLigada) {
      ligacaoRemotaFechar(d, FECHO_SEM_STA);
      d.situacaoDoTunel.definir(TUNEL_SEM_STA);
    } else if (ligacaoRemotaTunel == nullptr) {
      if (!d.proximaTentativaEmMs.valorJaExisteFuncao() || agora >= d.proximaTentativaEmMs.valor) {
        d.situacaoDoTunel.definir(TUNEL_A_LIGAR);
        d.estadoAtualizadoEmMs.definir(agora);
        estadoDaTarefa.publicar(d);

        const int32_t falha = temMemoria ? ligacaoRemotaAbrir(servidor, d.chaveDoTunel.valor)
                                         : -(int32_t)ESP_ERR_NO_MEM;
        agora               = agoraEmMs();
        if (falha == 0) {
          registarLog(LOG_NOTA, LOG_TUNEL_ABERTO, (int32_t)(d.tentativasFalhadasSeguidas.valor + 1));
          d.tentativasFalhadasSeguidas.definir(0);
          d.proximaTentativaEmMs.semValor();
          d.tunelAbertoDesdeEmMs.definir(agora);
          d.ultimaRespostaAoPingEmMs.semValor();
          ligacaoRemotaUltimoPingEmMs = agora;
          ligacaoRemotaAssociado      = false;
          falhaDita                   = false;
        } else {
          const uint32_t tentativas = d.tentativasFalhadasSeguidas.valor + 1;
          d.tentativasFalhadasSeguidas.definir(tentativas);
          d.codigoDaUltimaFalha.definir(falha);
          int64_t espera = LIGACAO_REMOTA_ESPERA_MINIMA_MS;
          for (uint32_t i = 1; i < tentativas && espera < LIGACAO_REMOTA_ESPERA_MAXIMA_MS; i++) espera *= 2;
          if (espera > LIGACAO_REMOTA_ESPERA_MAXIMA_MS) espera = LIGACAO_REMOTA_ESPERA_MAXIMA_MS;
          d.proximaTentativaEmMs.definir(agora + espera);
          if (!falhaDita) registarLog(LOG_AVISO, LOG_TUNEL_FALHOU, falha);
          falhaDita = true;
        }
      }
      if (ligacaoRemotaTunel == nullptr) d.situacaoDoTunel.definir(TUNEL_A_AGUARDAR);
    }

    if (ligacaoRemotaTunel != nullptr) {
      ligacaoRemotaAtender(d);
      cadencia = LIGACAO_REMOTA_CADENCIA_COM_TUNEL_MS;
      if (ligacaoRemotaTunel != nullptr) {
        d.situacaoDoTunel.definir(ligacaoRemotaAssociado ? TUNEL_ABERTO : TUNEL_POR_ASSOCIAR);
      } else if (ligacaoRemotaRemovido) {
        d.situacaoDoTunel.definir(TUNEL_REMOVIDO_DA_CONTA);
      } else {
        //  Acabou de cair: volta a tentar depois da espera mínima.
        d.situacaoDoTunel.definir(TUNEL_A_AGUARDAR);
        d.proximaTentativaEmMs.definir(agoraEmMs() + LIGACAO_REMOTA_ESPERA_MINIMA_MS);
      }
    }

    ligacaoRemotaAvaliarSubscricao(d);
    d.pilhaMinimaLivre.definir(pilhaMinimaLivreDestaTarefa());
    d.cadenciaMs.definir(cadencia);
    d.estadoAtualizadoEmMs.definir(agoraEmMs());
    estadoDaTarefa.publicar(d);

    //  Com o túnel aberto, a espera é a da receção. Sem ele, um pedido de
    //  ativar ou desativar acorda a tarefa antes do fim da espera.
    if (ligacaoRemotaTunel == nullptr) ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(cadencia));
    else                               vTaskDelay(1);
  }
}

// ---------------------------------------------------------------------------
//  Ativar e desativar, pedidos de fora
// ---------------------------------------------------------------------------
//  A rota e a consola deixam o pedido à tarefa e esperam pela resposta: não
//  há reinício, e o túnel liga ou desliga logo.

static void ligacaoRemotaCopiarTemChave(const EstadoLigacaoRemota& estado, void* contexto) {
  *static_cast<bool*>(contexto) = estado.chaveDoTunel.valor[0] != '\0';
}

static ResultadoDaAtivacao ligacaoRemotaPedir(PedidoDaChave pedido, char* erro, size_t tamanhoDoErro) {
  if (ligacaoRemotaHandle == nullptr || ligacaoRemotaUmPedido == nullptr || ligacaoRemotaPedidoFeito == nullptr) {
    snprintf(erro, tamanhoDoErro, "a tarefa da ligação remota não existe");
    return ATIVACAO_FALHOU;
  }
  if (xSemaphoreTake(ligacaoRemotaUmPedido, pdMS_TO_TICKS(LIGACAO_REMOTA_LIMITE_DO_PEDIDO_MS)) != pdTRUE) {
    snprintf(erro, tamanhoDoErro, "outro pedido de ativar ou desativar ainda não acabou");
    return ATIVACAO_FALHOU;
  }
  xSemaphoreTake(ligacaoRemotaPedidoFeito, 0);   // um "feito" antigo, de um pedido que desistiu
  portENTER_CRITICAL(&ligacaoRemotaPedidoTrava);
  ligacaoRemotaPedido = pedido;
  portEXIT_CRITICAL(&ligacaoRemotaPedidoTrava);
  xTaskNotifyGive(ligacaoRemotaHandle);

  ResultadoDaAtivacao r = ATIVACAO_FALHOU;
  if (xSemaphoreTake(ligacaoRemotaPedidoFeito, pdMS_TO_TICKS(LIGACAO_REMOTA_LIMITE_DO_PEDIDO_MS)) == pdTRUE) {
    r = ligacaoRemotaResultadoDoPedido;
    snprintf(erro, tamanhoDoErro, "%s", ligacaoRemotaErroDoPedido);
  } else {
    //  Se a tarefa ainda não lhe pegou, desiste-se dele.
    portENTER_CRITICAL(&ligacaoRemotaPedidoTrava);
    if (ligacaoRemotaPedido == pedido) ligacaoRemotaPedido = PEDIDO_NENHUM;
    portEXIT_CRITICAL(&ligacaoRemotaPedidoTrava);
    snprintf(erro, tamanhoDoErro, "a ligação remota não respondeu a tempo");
  }
  xSemaphoreGive(ligacaoRemotaUmPedido);
  return r;
}

static ResultadoDaAtivacao ligacaoRemotaAtivar(char* erro, size_t tamanhoDoErro) {
  return ligacaoRemotaPedir(PEDIDO_ATIVAR, erro, tamanhoDoErro);
}

static ResultadoDaAtivacao ligacaoRemotaDesativar(bool autorizado, char* erro, size_t tamanhoDoErro) {
  bool temChave = false;
  ligacaoRemotaConsultar(ligacaoRemotaCopiarTemChave, &temChave);
  if (!temChave) return ATIVACAO_JA_ESTAVA;
  if (!autorizado) return ATIVACAO_POR_AUTORIZAR;
  return ligacaoRemotaPedir(PEDIDO_DESATIVAR, erro, tamanhoDoErro);
}

static const char LIGACAO_REMOTA_AVISO_DE_DESATIVAR[] =
    "a associação ao site perde-se, e voltar obriga a emparelhar de novo com uma chave nova";

// ---------------------------------------------------------------------------
//  A rota /api/remota (só local)
// ---------------------------------------------------------------------------

static const ArgumentoDaRota LIGACAO_REMOTA_ARGUMENTOS[] = {
    {"caminho", "/api/...", "serve esta rota como se viesse pelo túnel; os outros argumentos vão para ela"},
    {"acao", "ativar|desativar", "por POST: ativar gera a chave; desativar apaga-a"},
    {"autorizado", "1", "obrigatório para desativar"}};

//  O que faz um pedido parecer vindo do túnel: a origem e os canais remotos.
//  Só tira direitos: o que a origem remota não pode, recusa-se como pelo túnel.
static void ligacaoRemotaComoSeFosseDoTunel(PedidoDaRota& pedido) {
  pedido.origem              = ORIGEM_REMOTA;
  pedido.canalDeConsulta     = API_EXTERNA;
  pedido.canalDeConfiguracao = CFG_REMOTA;
}

static void ligacaoRemotaRota(const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  const char* caminho = pedido.parametro("caminho");
  if (caminho != nullptr) {
    PedidoDaRota remoto = pedido;
    ligacaoRemotaComoSeFosseDoTunel(remoto);
    remoto.numeroDeParametros = 0;
    for (uint8_t i = 0; i < pedido.numeroDeParametros; i++) {
      if (strcmp(pedido.parametros[i].nome, "caminho") == 0) continue;
      remoto.parametros[remoto.numeroDeParametros++] = pedido.parametros[i];
    }
    rotasServir(caminho, remoto, resposta);
    return;
  }
  if (pedido.metodo != METODO_DA_ROTA_POST) {
    resposta.erro(405, "ativar e desativar são por POST; por GET, só com caminho=");
    return;
  }
  const char* acao = pedido.parametro("acao");
  const bool  ativar    = acao != nullptr && strcmp(acao, "ativar") == 0;
  const bool  desativar = acao != nullptr && strcmp(acao, "desativar") == 0;
  if (!ativar && !desativar) {
    resposta.erroDoArgumento("acao", acao, "ativar|desativar");
    return;
  }
  const char* autorizado = pedido.parametro("autorizado");
  char        erro[128]  = "";
  const ResultadoDaAtivacao r =
      ativar ? ligacaoRemotaAtivar(erro, sizeof(erro))
             : ligacaoRemotaDesativar(autorizado != nullptr && strcmp(autorizado, "1") == 0, erro, sizeof(erro));
  if (r == ATIVACAO_FALHOU) {
    resposta.erro(503, erro);
    return;
  }
  if (r == ATIVACAO_POR_AUTORIZAR) {
    char descricao[160];
    snprintf(descricao, sizeof(descricao), "%s: acao=desativar&autorizado=1", LIGACAO_REMOTA_AVISO_DE_DESATIVAR);
    resposta.erro(400, descricao);
    return;
  }
  EscritorJson json(resposta);
  json.abrirObjeto();
  json.texto("acao", ativar ? "ativar" : "desativar");
  if (r == ATIVACAO_JA_ESTAVA) {
    json.texto("nota", ativar ? "já estava ativa" : "já estava desativada");
  } else {
    json.texto("nota", ativar ? "chave criada; o túnel liga a seguir" : "chave apagada; o túnel fechou");
  }
  json.fecharObjeto();
}

// ---------------------------------------------------------------------------
//  O comando "remota" da consola
// ---------------------------------------------------------------------------

//  A resposta escrita na série: o código e o tipo numa linha, e depois o
//  corpo. Um corpo binário diz-se pelo tamanho.
class RespostaConsola final : public RespostaDaRota {
 public:
  void comecar(int codigo, const char* tipo, int64_t tamanho, const char* nomeDoFicheiro) override {
    if (inicio) return;
    inicio  = true;
    binario = strncmp(tipo, "application/json", 16) != 0 && strncmp(tipo, "text/", 5) != 0;
    Serial.printf("%d %s", codigo, tipo);
    if (tamanho >= 0) Serial.printf(", %lld B", (long long)tamanho);
    if (nomeDoFicheiro != nullptr) Serial.printf(", %s", nomeDoFicheiro);
    Serial.println();
  }
  void escrever(const void* dados, size_t quantidade) override {
    if (!inicio) comecar(200, "application/json; charset=utf-8", -1, nullptr);
    if (binario) bytes += quantidade;
    else         Serial.write(static_cast<const uint8_t*>(dados), quantidade);
  }
  void interromper() override { cortada = true; }
  bool comecou() const override { return inicio; }
  bool interrompida() const override { return cortada; }
  void concluir() {
    if (binario) Serial.printf("(%u bytes binários)", (unsigned)bytes);
    Serial.println();
    if (cortada) Serial.println(F("(interrompida)"));
  }

 private:
  bool   inicio  = false;
  bool   binario = false;
  bool   cortada = false;
  size_t bytes   = 0;
};

static void ligacaoRemotaComando(char** argumentos, uint8_t quantos) {
  const char* acao = (quantos > 0) ? argumentos[0] : "";
  char        erro[128] = "";

  if (strcmp(acao, "ativar") == 0 || strcmp(acao, "desativar") == 0) {
    const bool ativar = acao[0] == 'a';
    const char* autorizado = consolaParametro(argumentos, quantos, "autorizado");
    const ResultadoDaAtivacao r =
        ativar ? ligacaoRemotaAtivar(erro, sizeof(erro))
               : ligacaoRemotaDesativar(autorizado != nullptr && strcmp(autorizado, "1") == 0, erro, sizeof(erro));
    if (r == ATIVACAO_FEITA) {
      Serial.println(ativar ? F("chave criada. Com o túnel aberto, o código de emparelhamento sai em «estados ligacao_remota»")
                            : F("chave apagada. O túnel fechou"));
    } else if (r == ATIVACAO_JA_ESTAVA) {
      Serial.println(ativar ? F("já estava ativa: nada mudou") : F("já estava desativada: nada mudou"));
    } else if (r == ATIVACAO_POR_AUTORIZAR) {
      Serial.printf("%s: remota desativar autorizado=1\n", LIGACAO_REMOTA_AVISO_DE_DESATIVAR);
    } else {
      Serial.printf("erro: %s\n", erro);
    }
    return;
  }

  //  Uma rota como se tivesse descido pelo túnel: a origem e os canais remotos.
  const char* caminho = consolaParametro(argumentos, quantos, "caminho");
  if (caminho == nullptr) {
    Serial.println(F("erro: remota ativar | remota desativar autorizado=1 | remota caminho=/api/... [argumentos]"));
    return;
  }
  PedidoDaRota pedido;
  ligacaoRemotaComoSeFosseDoTunel(pedido);
  pedido.metodo             = METODO_DA_ROTA_GET;
  pedido.tamanhoDoCorpo     = 0;
  pedido.lerCorpo           = nullptr;
  pedido.contextoDoCorpo    = nullptr;
  pedido.numeroDeParametros = 0;
  for (uint8_t i = 0; i < quantos && pedido.numeroDeParametros < NUMERO_MAXIMO_DE_PARAMETROS_DA_ROTA; i++) {
    char* igual = strchr(argumentos[i], '=');
    if (igual == nullptr || strncmp(argumentos[i], "caminho=", 8) == 0) continue;
    *igual = '\0';
    pedido.parametros[pedido.numeroDeParametros].nome  = argumentos[i];
    pedido.parametros[pedido.numeroDeParametros].valor = igual + 1;
    pedido.numeroDeParametros++;
  }
  RespostaConsola resposta;
  rotasServir(caminho, pedido, resposta);
  resposta.concluir();
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------

static void ligacaoRemotaTraduzirTentativas(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "à %ld.ª tentativa", (long)valor);
}

static void ligacaoRemotaTraduzirFalha(int32_t valor, char* destino, size_t tamanho) {
  if (valor > 0)            snprintf(destino, tamanho, "o servidor recusou com o HTTP %ld", (long)valor);
  else if (-valor >= 0x100) snprintf(destino, tamanho, "%s", esp_err_to_name((esp_err_t)-valor));
  else if (valor == -1)     snprintf(destino, tamanho, "a ligação falhou, sem mais detalhe (o nome, ou o porto fechado)");
  else                      snprintf(destino, tamanho, "a ligação falhou (errno %ld)", (long)-valor);
}

static void ligacaoRemotaTraduzirFecho(int32_t valor, char* destino, size_t tamanho) {
  const int32_t razao = valor % FECHO_PESO_DO_ERRNO;
  const int32_t erro  = valor / FECHO_PESO_DO_ERRNO;
  const char* texto = "razão desconhecida";
  switch (razao) {
    case FECHO_SEM_PING:        texto = "o servidor não respondeu ao ping"; break;
    case FECHO_ENVIO_FALHOU:    texto = "um envio falhou"; break;
    case FECHO_ESPERA_FALHOU:   texto = "a espera pela leitura falhou"; break;
    case FECHO_PELO_SERVIDOR:   texto = "o servidor fechou"; break;
    case FECHO_SEM_STA:         texto = "a rede de casa caiu"; break;
    case FECHO_A_REINICIAR:     texto = "o produto vai reiniciar"; break;
    case FECHO_REMOVIDO:        texto = "o servidor removeu-o da conta"; break;
    case FECHO_LEITURA_FALHOU:  texto = "a leitura falhou"; break;
    case FECHO_SOCKET_SEM_NADA: texto = "o socket ficou pronto sem trazer nada: o outro lado fechou"; break;
    case FECHO_DESATIVADO:      texto = "a ligação remota foi desativada em casa"; break;
    case FECHO_EXPIROU:         texto = "o emparelhamento expirou"; break;
  }
  if (erro > 0) snprintf(destino, tamanho, "%s (errno %ld, %s)", texto, (long)erro, strerror((int)erro));
  else          snprintf(destino, tamanho, "%s", texto);
}

//  O dia vem da relogio: só ela converte horas.
static void ligacaoRemotaTraduzirSubscricao(int32_t valor, char* destino, size_t tamanho) {
  char iso[32] = "";
  if (valor <= 0) snprintf(destino, tamanho, "sem subscrição");
  else if (relogioFormatarIsoUtc((int64_t)valor * LIGACAO_REMOTA_SEGUNDOS_POR_DIA, iso, sizeof(iso)))
    snprintf(destino, tamanho, "válida até %.10s (UTC)", iso);
  else snprintf(destino, tamanho, "válida até ao dia %ld desde 1970", (long)valor);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

static void* ligacaoRemotaReservar(size_t tamanho) {
  void* p = heap_caps_malloc(tamanho, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return (p != nullptr) ? p : heap_caps_malloc(tamanho, MALLOC_CAP_8BIT);
}

void ligacaoRemotaIniciar() {
  estadoDaTarefa.iniciar();
  REGISTO_DA_TAREFA.aplicarIniciais(&ligacaoRemotaTrabalho);

  if (!registoRegistar(REGISTO_DA_TAREFA)) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_REGISTADA, (int32_t)BLOCO_DA_LIGACAO_REMOTA);
  }

  LOGS_REGISTAR_TRADUTOR(LOG_TUNEL_ABERTO,  ligacaoRemotaTraduzirTentativas);
  LOGS_REGISTAR_TRADUTOR(LOG_TUNEL_FALHOU,  ligacaoRemotaTraduzirFalha);
  LOGS_REGISTAR_TRADUTOR(LOG_TUNEL_FECHADO, ligacaoRemotaTraduzirFecho);
  LOGS_REGISTAR_TRADUTOR(LOG_SUBSCRICAO_ALTERADA, ligacaoRemotaTraduzirSubscricao);

  rotasRegistar(ROTA_REMOTA, METODO_DA_ROTA_GET | METODO_DA_ROTA_POST, ORIGEM_LOCAL, false, ligacaoRemotaRota,
                "serve uma rota como se viesse pelo túnel; por POST, ativa ou desativa a ligação remota",
                LIGACAO_REMOTA_ARGUMENTOS);
  consolaRegistarComando("remota", ligacaoRemotaComando,
                         "a ligação remota\n"
                         "remota ativar                     gera a chave do túnel, e liga\n"
                         "remota desativar autorizado=1     apaga a chave: obriga a emparelhar de novo\n"
                         "remota caminho=/api/estados ...   uma rota como se viesse pelo túnel");

  //  Sem memória, a tarefa nasce na mesma e diz-se na falha da ligação.
  ligacaoRemotaRececao = (uint8_t*)ligacaoRemotaReservar(LIGACAO_REMOTA_TAMANHO_DA_RECECAO);
  ligacaoRemotaEnvio   = (uint8_t*)ligacaoRemotaReservar(LIGACAO_REMOTA_ETIQUETA + LIGACAO_REMOTA_PEDACO);
  ligacaoRemotaFila    = (PedidoNaFila*)ligacaoRemotaReservar(sizeof(PedidoNaFila) * LIGACAO_REMOTA_TAMANHO_DA_FILA);

  ligacaoRemotaUmPedido    = xSemaphoreCreateMutex();
  ligacaoRemotaPedidoFeito = xSemaphoreCreateBinary();

  uint8_t mac[6] = {};
  esp_efuse_mac_get_default(mac);
  snprintf(ligacaoRemotaCabecalhos, sizeof(ligacaoRemotaCabecalhos),
           "X-Mostrador-Versao: " VERSAO_DO_FIRMWARE "\r\nX-Mostrador-Serie: %02x%02x%02x%02x%02x%02x\r\n",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

  estadoDaTarefa.publicar(ligacaoRemotaTrabalho);

  if (xTaskCreatePinnedToCore(ligacaoRemotaTarefa, "ligacao_remota", PILHA_DA_LIGACAO_REMOTA, nullptr,
                              PRIORIDADE_DA_LIGACAO_REMOTA, &ligacaoRemotaHandle, NUCLEO_DA_LIGACAO_REMOTA) != pdPASS) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_CRIADA, (int32_t)BLOCO_DA_LIGACAO_REMOTA);
  }
}
