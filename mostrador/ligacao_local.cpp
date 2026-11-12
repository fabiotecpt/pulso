// ============================================================================
//  ligacao_local.cpp — A porta de entrada local
//
//  PAPEL
//    Atende os pedidos que chegam pelo AP e pela rede de casa, SEM DISTINGUIR
//    por onde vieram: para ela, ambos são locais. Procura o caminho no
//    registo das rotas e serve com a origem local e os canais locais
//    (API_LOCAL, CFG_LOCAL). Não guarda estado por cliente, e não sabe o que
//    as rotas fazem.
//
//  O SERVIDOR: esp_http_server, NUMA TAREFA SÓ DELE
//    O httpd_start cria a tarefa "httpd", com a pilha, a prioridade e o
//    núcleo do servidor (vocabulario.h). É nela que as rotas correm. Esta
//    tarefa só arranca o servidor, o anuncia no mDNS e publica o estado.
//
//  O QUE GARANTE QUE NADA ENCRAVA
//    - As rotas leem os estados por cópia, e os ficheiros aos pedaços, sem
//      segurar trancas enquanto enviam: um envio lento não faz esperar
//      ninguém de quem a gravação precise.
//    - Os envios e as receções têm limite; ao fim dele o socket fecha-se.
//    - Os sockets são poucos, e o mais antigo cede o lugar a uma ligação nova.
//    - Um envio que falha não pára a rota a meio: o resto deita-se fora, e no
//      fim a ligação corta-se em vez de terminar bem.
//
//  UM PEDIDO DE CADA VEZ: o servidor tem uma tarefa só, e por isso o buffer
//  da resposta e o do caminho são estáticos.
//
//  DUAS FORMAS DE RESPONDER
//    - aos pedaços (Transfer-Encoding: chunked), quando não se sabe o tamanho:
//      o JSON das rotas;
//    - com o Content-Length, quando a rota o diz (um ficheiro): os cabeçalhos
//      escrevem-se à mão, e o browser mostra o progresso.
// ============================================================================

#include "ligacao_local.h"
#include "rotas.h"
#include "publicador.h"
#include "rede.h"
#include "registo.h"
#include "logs.h"

#include <ESPmDNS.h>
#include <esp_heap_caps.h>
#include <esp_http_server.h>
#include <lwip/sockets.h>
#include <errno.h>

#define LISTA_DADOS     "ligacao_local_dados.h"
#define ESTADO          EstadoLigacaoLocal
#define NOME_DA_TAREFA  "ligacao_local"
#define BLOCO_DA_TAREFA BLOCO_DA_LIGACAO_LOCAL
#include "gerar_tabela.h"

// ---------------------------------------------------------------------------
//  Medidas — só quem programa as muda
// ---------------------------------------------------------------------------

static const int64_t  LIGACAO_LOCAL_CADENCIA_MS              = 1000LL;
static const int64_t  LIGACAO_LOCAL_ESPERA_ENTRE_TENTATIVAS_MS = 5000LL;
static const uint16_t LIGACAO_LOCAL_PORTO                    = 80;

//  A pilha de rede tem poucos sockets para todos: a Base, o mDNS e a sonda
//  também os usam.
static const uint16_t LIGACAO_LOCAL_MAXIMO_DE_LIGACOES = 4;

//  Quanto se espera por um cliente que não recebe ou não envia. No envio,
//  conta por pedaço da resposta (os cabeçalhos, ou um buffer cheio), desde o
//  início dele, e não por chamada ao socket: um cliente parado ainda aceita
//  parte do pedaço, e com o prazo por chamada prendia o servidor o dobro.
//  Um cliente lento mas vivo nunca chega ao limite: 4 KB em 10 s são 400 B/s.
static const uint16_t LIGACAO_LOCAL_LIMITE_S  = 10;
static const int64_t  LIGACAO_LOCAL_LIMITE_MS = (int64_t)LIGACAO_LOCAL_LIMITE_S * 1000LL;

//  A resposta junta-se aqui e sai aos pedaços deste tamanho. Vive em PSRAM.
static const size_t LIGACAO_LOCAL_TAMANHO_DO_BUFFER = 4096;

//  O caminho com a consulta.
static const size_t LIGACAO_LOCAL_TAMANHO_DO_CAMINHO = 512;

// ---------------------------------------------------------------------------
//  O estado
// ---------------------------------------------------------------------------

static TaskHandle_t   ligacaoLocalHandle   = nullptr;
static httpd_handle_t ligacaoLocalServidor = nullptr;
static EstadoLigacaoLocal ligacaoLocalTrabalho;

void ligacaoLocalLer(EstadoLigacaoLocal& destino) { estadoDaTarefa.ler(destino); }

void ligacaoLocalConsultar(void (*funcao)(const EstadoLigacaoLocal& estado, void* contexto), void* contexto) {
  estadoDaTarefa.consultar([&](const EstadoLigacaoLocal& estado) { funcao(estado, contexto); });
}

//  O que o servidor escreve e esta tarefa copia para o estado, debaixo do
//  spinlock dos dois lados.
struct ContadoresDoServidor {
  uint32_t pedidosAtendidos;
  uint32_t respostasInterrompidas;
  int64_t  ultimoPedidoEmMs;           // 0 = nenhum ainda
  char     caminho[49];
  int16_t  codigo;
  int64_t  duracaoMs;
  int64_t  duracaoMaximaMs;
  uint32_t pilhaMinimaLivre;           // 0 = ainda não atendeu
};

static portMUX_TYPE         ligacaoLocalTranca     = portMUX_INITIALIZER_UNLOCKED;
static ContadoresDoServidor ligacaoLocalContadores = {};

// ---------------------------------------------------------------------------
//  A resposta
// ---------------------------------------------------------------------------

static char* ligacaoLocalBuffer = nullptr;
static char  ligacaoLocalCaminho[LIGACAO_LOCAL_TAMANHO_DO_CAMINHO + 1];

static const char* ligacaoLocalTextoDoCodigo(int codigo) {
  switch (codigo) {
    case 200: return "200 OK";
    case 400: return "400 Bad Request";
    case 403: return "403 Forbidden";
    case 404: return "404 Not Found";
    case 405: return "405 Method Not Allowed";
    case 409: return "409 Conflict";
    case 413: return "413 Payload Too Large";
    case 422: return "422 Unprocessable Entity";
    case 429: return "429 Too Many Requests";
    case 500: return "500 Internal Server Error";
    case 502: return "502 Bad Gateway";
    case 503: return "503 Service Unavailable";
    case 504: return "504 Gateway Timeout";
  }
  if (codigo >= 200 && codigo < 300) return "200 OK";
  return (codigo >= 500) ? "500 Internal Server Error" : "400 Bad Request";
}

//  O fim do prazo do pedaço que está a sair. Só a tarefa do servidor lhe
//  toca: atende um pedido de cada vez.
static int64_t ligacaoLocalPrazoDoPedacoEmMs = 0;

static void ligacaoLocalAbrirPrazoDoPedaco() {
  ligacaoLocalPrazoDoPedacoEmMs = agoraEmMs() + LIGACAO_LOCAL_LIMITE_MS;
}

//  O envio do servidor, com a espera de cada chamada cortada ao que resta do
//  prazo do pedaço. Substitui o de origem em cada sessão, e serve as duas
//  maneiras de responder: à mão e aos pedaços do servidor.
static int ligacaoLocalEnviarComPrazo(httpd_handle_t /*servidor*/, int socket, const char* dados,
                                      size_t quantidade, int opcoes) {
  const int64_t resta = ligacaoLocalPrazoDoPedacoEmMs - agoraEmMs();
  if (resta <= 0) return HTTPD_SOCK_ERR_TIMEOUT;

  struct timeval espera;
  espera.tv_sec  = (time_t)(resta / 1000);
  espera.tv_usec = (suseconds_t)((resta % 1000) * 1000);
  setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, &espera, sizeof(espera));

  const int n = send(socket, dados, quantidade, opcoes);
  if (n >= 0) return n;
  if (errno == EAGAIN || errno == EWOULDBLOCK) return HTTPD_SOCK_ERR_TIMEOUT;
  if (errno == EINTR) return HTTPD_SOCK_ERR_TIMEOUT;
  return HTTPD_SOCK_ERR_FAIL;
}

class RespostaHttp final : public RespostaDaRota {
 public:
  explicit RespostaHttp(httpd_req_t* pedido) : pedido(pedido) {
    httpd_sess_set_send_override(pedido->handle, httpd_req_to_sockfd(pedido), ligacaoLocalEnviarComPrazo);
    ligacaoLocalAbrirPrazoDoPedaco();   // para o que o servidor envie sem passar por aqui
  }

  void comecar(int codigoPedido, const char* tipo, int64_t tamanho, const char* nomeDoFicheiro) override {
    if (inicio) return;
    inicio = true;
    codigo = codigoPedido;

    char disposicao[112] = "";
    if (nomeDoFicheiro != nullptr) {
      //  Sem a barra do início, e com "_" no lugar do que partisse o cabeçalho.
      if (nomeDoFicheiro[0] == '/') nomeDoFicheiro++;
      char   limpo[64];
      size_t n = 0;
      for (const char* p = nomeDoFicheiro; *p != '\0' && n + 1 < sizeof(limpo); p++) {
        const uint8_t c = (uint8_t)*p;
        limpo[n++] = (c > 0x20 && c < 0x7F && c != '"' && c != '\\' && c != '/') ? (char)c : '_';
      }
      limpo[n] = '\0';
      if (n > 0) snprintf(disposicao, sizeof(disposicao), "attachment; filename=\"%s\"", limpo);
    }

    if (tamanho >= 0) {
      //  À mão: o servidor só sabe pôr o Content-Length numa resposta inteira.
      cru        = true;
      porEnviar  = tamanho;
      char cabecalhos[384];
      int  n = snprintf(cabecalhos, sizeof(cabecalhos),
                        "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %lld\r\nCache-Control: no-store\r\n",
                        ligacaoLocalTextoDoCodigo(codigo), tipo, (long long)tamanho);
      if (disposicao[0] != '\0' && n > 0 && (size_t)n < sizeof(cabecalhos)) {
        n += snprintf(cabecalhos + n, sizeof(cabecalhos) - n, "Content-Disposition: %s\r\n", disposicao);
      }
      if (n > 0 && (size_t)n < sizeof(cabecalhos)) n += snprintf(cabecalhos + n, sizeof(cabecalhos) - n, "\r\n");
      if (n <= 0 || (size_t)n >= sizeof(cabecalhos) || !enviarCru(cabecalhos, (size_t)n)) cortada = true;
      return;
    }

    httpd_resp_set_status(pedido, ligacaoLocalTextoDoCodigo(codigo));
    httpd_resp_set_type(pedido, tipo);
    httpd_resp_set_hdr(pedido, "Cache-Control", "no-store");
    if (disposicao[0] != '\0') {
      //  O servidor guarda o ponteiro e só o lê ao enviar: vive no objeto.
      snprintf(this->disposicao, sizeof(this->disposicao), "%s", disposicao);
      httpd_resp_set_hdr(pedido, "Content-Disposition", this->disposicao);
    }
  }

  void escrever(const void* dados, size_t quantidade) override {
    if (!inicio) comecar(200, "application/json; charset=utf-8", -1, nullptr);
    if (cortada || quantidade == 0) return;
    const char* p = static_cast<const char*>(dados);
    while (quantidade > 0) {
      if (ocupado == LIGACAO_LOCAL_TAMANHO_DO_BUFFER) descarregar();
      if (cortada) return;
      const size_t cabe = LIGACAO_LOCAL_TAMANHO_DO_BUFFER - ocupado;
      const size_t n    = (quantidade < cabe) ? quantidade : cabe;
      memcpy(ligacaoLocalBuffer + ocupado, p, n);
      ocupado += n;
      p += n;
      quantidade -= n;
    }
  }

  void interromper() override { cortada = true; }
  bool comecou() const override { return inicio; }
  bool interrompida() const override { return cortada; }

  //  Envia o que falta e fecha. Falso se não chegou inteira: a ligação corta-se.
  bool concluir() {
    if (!inicio) {
      comecar(200, "application/json; charset=utf-8", -1, nullptr);
      escrever("{}", 2);
    }
    descarregar();
    if (cortada) return false;
    if (cru) return porEnviar == 0;
    ligacaoLocalAbrirPrazoDoPedaco();
    return httpd_resp_send_chunk(pedido, nullptr, 0) == ESP_OK;
  }

  int codigoHttp() const { return codigo; }

 private:
  //  Um pedaço: o prazo conta para o pedaço inteiro, e não para cada chamada.
  bool enviarCru(const char* dados, size_t quantidade) {
    ligacaoLocalAbrirPrazoDoPedaco();
    while (quantidade > 0) {
      const int n = httpd_send(pedido, dados, quantidade);
      if (n <= 0) return false;
      dados += n;
      quantidade -= (size_t)n;
    }
    return true;
  }

  void descarregar() {
    if (ocupado == 0 || cortada) {
      ocupado = 0;
      return;
    }
    if (cru) {
      //  Mais do que o anunciado é engano da rota: corta-se.
      if ((int64_t)ocupado > porEnviar || !enviarCru(ligacaoLocalBuffer, ocupado)) cortada = true;
      else porEnviar -= (int64_t)ocupado;
    } else {
      ligacaoLocalAbrirPrazoDoPedaco();
      if (httpd_resp_send_chunk(pedido, ligacaoLocalBuffer, (ssize_t)ocupado) != ESP_OK) cortada = true;
    }
    ocupado = 0;
  }

  httpd_req_t* pedido;
  size_t       ocupado   = 0;
  bool         inicio    = false;
  bool         cortada   = false;
  bool         cru       = false;
  int64_t      porEnviar = 0;
  int          codigo    = 200;
  char         disposicao[112] = "";
};

// ---------------------------------------------------------------------------
//  O pedido
// ---------------------------------------------------------------------------

//  O corpo, lido do socket aos pedaços. Um limite de receção volta a tentar:
//  o cliente pode estar só lento, e o limite do servidor já é o fim.
static int ligacaoLocalLerCorpo(void* contexto, uint8_t* destino, size_t capacidade) {
  httpd_req_t* pedido = static_cast<httpd_req_t*>(contexto);
  for (uint8_t tentativa = 0; tentativa < 3; tentativa++) {
    const int n = httpd_req_recv(pedido, (char*)destino, capacidade);
    if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
    return n;
  }
  return -1;
}

static esp_err_t ligacaoLocalAtender(httpd_req_t* pedidoHttp) {
  const int64_t comecou = agoraEmMs();

  snprintf(ligacaoLocalCaminho, sizeof(ligacaoLocalCaminho), "%s", pedidoHttp->uri);

  PedidoDaRota pedido;
  pedido.origem              = ORIGEM_LOCAL;
  pedido.metodo              = (pedidoHttp->method == HTTP_POST) ? METODO_DA_ROTA_POST : METODO_DA_ROTA_GET;
  pedido.canalDeConsulta     = API_LOCAL;
  pedido.canalDeConfiguracao = CFG_LOCAL;
  pedido.tamanhoDoCorpo      = pedidoHttp->content_len;
  pedido.lerCorpo            = ligacaoLocalLerCorpo;
  pedido.contextoDoCorpo     = pedidoHttp;
  const char* erroDoEndereco = rotasPrepararEndereco(ligacaoLocalCaminho, pedido);

  RespostaHttp resposta(pedidoHttp);
  if (ligacaoLocalBuffer == nullptr)  resposta.erro(503, "sem memória para a resposta");
  else if (erroDoEndereco != nullptr) resposta.erro(400, erroDoEndereco);
  else                               rotasServir(ligacaoLocalCaminho, pedido, resposta);
  const bool inteira = (ligacaoLocalBuffer != nullptr) && resposta.concluir();

  const int64_t  duracao = agoraEmMs() - comecou;
  const uint32_t pilha   = pilhaMinimaLivreDestaTarefa();
  portENTER_CRITICAL(&ligacaoLocalTranca);
  ContadoresDoServidor& c = ligacaoLocalContadores;
  c.pedidosAtendidos++;
  if (!inteira) c.respostasInterrompidas++;
  c.ultimoPedidoEmMs = comecou;
  strncpy(c.caminho, ligacaoLocalCaminho, sizeof(c.caminho) - 1);
  c.caminho[sizeof(c.caminho) - 1] = '\0';
  c.codigo    = (int16_t)resposta.codigoHttp();
  c.duracaoMs = duracao;
  if (duracao > c.duracaoMaximaMs) c.duracaoMaximaMs = duracao;
  c.pilhaMinimaLivre = pilha;
  portEXIT_CRITICAL(&ligacaoLocalTranca);

  //  ESP_FAIL fecha o socket: é assim que uma resposta incompleta chega como
  //  incompleta a quem pediu.
  return inteira ? ESP_OK : ESP_FAIL;
}

// ---------------------------------------------------------------------------
//  O servidor
// ---------------------------------------------------------------------------
//  Escuta em todos os endereços: serve o AP e a rede de casa com uma pilha de
//  rede só. Um atendedor por método, para todos os caminhos: quem escolhe é
//  o registo das rotas.

static esp_err_t ligacaoLocalIniciarServidor() {
  httpd_config_t configuracao    = HTTPD_DEFAULT_CONFIG();
  configuracao.server_port       = LIGACAO_LOCAL_PORTO;
  configuracao.stack_size        = PILHA_DO_SERVIDOR_LOCAL;
  configuracao.task_priority     = PRIORIDADE_DO_SERVIDOR_LOCAL;
  configuracao.core_id           = NUCLEO_DO_SERVIDOR_LOCAL;
  configuracao.max_open_sockets  = LIGACAO_LOCAL_MAXIMO_DE_LIGACOES;
  configuracao.lru_purge_enable  = true;
  configuracao.recv_wait_timeout = LIGACAO_LOCAL_LIMITE_S;
  configuracao.send_wait_timeout = LIGACAO_LOCAL_LIMITE_S;
  configuracao.max_uri_handlers  = 2;
  configuracao.uri_match_fn      = httpd_uri_match_wildcard;

  httpd_handle_t  servidor = nullptr;
  const esp_err_t erro     = httpd_start(&servidor, &configuracao);
  if (erro != ESP_OK) return erro;

  httpd_uri_t todos = {};
  todos.uri         = "/*";
  todos.handler     = ligacaoLocalAtender;
  todos.method      = HTTP_GET;
  esp_err_t registo = httpd_register_uri_handler(servidor, &todos);
  todos.method      = HTTP_POST;
  if (registo == ESP_OK) registo = httpd_register_uri_handler(servidor, &todos);
  if (registo != ESP_OK) {
    httpd_stop(servidor);
    return registo;
  }
  ligacaoLocalServidor = servidor;
  return ESP_OK;
}

// ---------------------------------------------------------------------------
//  A tarefa
// ---------------------------------------------------------------------------
//  O AP está sempre no ar, por isso o servidor arranca cedo e não volta a
//  parar. O serviço anuncia-se no mDNS quando o mDNS da rede estiver no ar, e
//  de novo se ele cair e voltar: ao voltar, os serviços perderam-se.

struct RedeParaAPorta {
  bool apNoAr;
  bool mdnsNoAr;
};

static void ligacaoLocalCopiarRede(const EstadoRede& rede, void* contexto) {
  RedeParaAPorta* r = static_cast<RedeParaAPorta*>(contexto);
  r->apNoAr   = rede.apNoAr.valorJaExisteFuncao() && rede.apNoAr.valor;
  r->mdnsNoAr = rede.mdnsNoAr.valorJaExisteFuncao() && rede.mdnsNoAr.valor;
}

static void ligacaoLocalTarefa(void* /*parametro*/) {
  EstadoLigacaoLocal& d = ligacaoLocalTrabalho;
  int64_t ultimaTentativa = 0;
  bool    jaTentou        = false;
  bool    falhaDita       = false;
  bool    servicoTentado  = false;

  for (;;) {
    RedeParaAPorta rede = {};
    redeConsultar(ligacaoLocalCopiarRede, &rede);
    const int64_t agora = agoraEmMs();

    if (ligacaoLocalServidor == nullptr && rede.apNoAr &&
        (!jaTentou || (agora - ultimaTentativa) >= LIGACAO_LOCAL_ESPERA_ENTRE_TENTATIVAS_MS)) {
      jaTentou        = true;
      ultimaTentativa = agora;
      d.tentativasDeArranqueDoServidor.definir(d.tentativasDeArranqueDoServidor.valor + 1);
      const esp_err_t erro = ligacaoLocalIniciarServidor();
      if (erro == ESP_OK) {
        d.situacaoDoServidor.definir(SERVIDOR_NO_AR);
        registarLog(LOG_NOTA, LOG_SERVIDOR_LOCAL_NO_AR, (int32_t)d.tentativasDeArranqueDoServidor.valor);
      } else {
        d.situacaoDoServidor.definir(SERVIDOR_FALHOU);
        if (!falhaDita) registarLog(LOG_AVISO, LOG_SERVIDOR_LOCAL_FALHOU, (int32_t)erro);
        falhaDita = true;
      }
    }

    //  Uma tentativa por subida do mDNS: recusada, não se insiste a cada
    //  segundo, e o estado diz que não foi aceite.
    if (!rede.mdnsNoAr || ligacaoLocalServidor == nullptr) {
      servicoTentado = false;
      d.servicoAceiteNoMdns.semValor();
    } else if (!servicoTentado) {
      servicoTentado = true;
      d.servicoAceiteNoMdns.definir(MDNS.addService("http", "tcp", LIGACAO_LOCAL_PORTO));
    }

    ContadoresDoServidor c;
    portENTER_CRITICAL(&ligacaoLocalTranca);
    c = ligacaoLocalContadores;
    portEXIT_CRITICAL(&ligacaoLocalTranca);

    d.pedidosAtendidos.definir(c.pedidosAtendidos);
    d.respostasInterrompidas.definir(c.respostasInterrompidas);
    if (c.ultimoPedidoEmMs != 0) {
      d.ultimoPedidoEmMs.definir(c.ultimoPedidoEmMs);
      d.caminhoDoUltimoPedido.definir(c.caminho);
      d.codigoDaUltimaResposta.definir(c.codigo);
      d.duracaoDoUltimoPedidoMs.definir(c.duracaoMs);
      d.duracaoMaximaDoPedidoMs.definir(c.duracaoMaximaMs);
      d.pilhaMinimaLivreDoServidor.definir(c.pilhaMinimaLivre);
    }

    d.pilhaMinimaLivre.definir(pilhaMinimaLivreDestaTarefa());
    d.cadenciaMs.definir(LIGACAO_LOCAL_CADENCIA_MS);
    d.estadoAtualizadoEmMs.definir(agoraEmMs());
    estadoDaTarefa.publicar(d);

    vTaskDelay(pdMS_TO_TICKS(LIGACAO_LOCAL_CADENCIA_MS));
  }
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------

static void ligacaoLocalTraduzirTentativas(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "porto %u, à %ld.ª tentativa", (unsigned)LIGACAO_LOCAL_PORTO, (long)valor);
}

static void ligacaoLocalTraduzirErro(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s (0x%lx); tenta de novo de 5 em 5 s", esp_err_to_name((esp_err_t)valor),
           (unsigned long)valor);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------
//  Sem buffer, o servidor arranca na mesma, e cada pedido recebe o 503.

void ligacaoLocalIniciar() {
  estadoDaTarefa.iniciar();
  REGISTO_DA_TAREFA.aplicarIniciais(&ligacaoLocalTrabalho);

  if (!registoRegistar(REGISTO_DA_TAREFA)) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_REGISTADA, (int32_t)BLOCO_DA_LIGACAO_LOCAL);
  }

  LOGS_REGISTAR_TRADUTOR(LOG_SERVIDOR_LOCAL_NO_AR, ligacaoLocalTraduzirTentativas);
  LOGS_REGISTAR_TRADUTOR(LOG_SERVIDOR_LOCAL_FALHOU, ligacaoLocalTraduzirErro);

  publicadorRegistarRotas();

  ligacaoLocalBuffer = (char*)heap_caps_malloc(LIGACAO_LOCAL_TAMANHO_DO_BUFFER, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (ligacaoLocalBuffer == nullptr) ligacaoLocalBuffer = (char*)heap_caps_malloc(LIGACAO_LOCAL_TAMANHO_DO_BUFFER, MALLOC_CAP_8BIT);

  estadoDaTarefa.publicar(ligacaoLocalTrabalho);

  if (xTaskCreatePinnedToCore(ligacaoLocalTarefa, "ligacao_local", PILHA_DA_LIGACAO_LOCAL, nullptr,
                              PRIORIDADE_DA_LIGACAO_LOCAL, &ligacaoLocalHandle, NUCLEO_DA_LIGACAO_LOCAL) != pdPASS) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_CRIADA, (int32_t)BLOCO_DA_LIGACAO_LOCAL);
  }
}
