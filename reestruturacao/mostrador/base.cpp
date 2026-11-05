// ============================================================================
//  base.cpp — Transporte para a Base
//
//  PAPEL
//    Comunica com a Base por HTTP SEM INTERPRETAR o que passa. Recebe método,
//    caminho e corpo; devolve código e corpo. Quem monta e quem lê o JSON é o
//    codec_mundo. Aqui é canal.
//
//  LÊ DA REDE o baseAlcancavel e o endereço da Base, da mesma publicação, e
//  mais nada. É a rede que sabe se o caminho até à Base está no ar; a base
//  nunca sabe que existem dois caminhos.
//
//  A TAREFA BLOQUEIA, E É PARA ISSO QUE EXISTE
//    O cliente HTTP prende até segundos quando a Base não responde. Contido
//    aqui, mais ninguém sente.
//
//  MEMÓRIA
//    O corpo da resposta vive num buffer do PRÓPRIO LUGAR, em PSRAM, e a
//    RespostaHttp aponta para lá. Quem colhe lê e chama baseLibertar(); até lá
//    o lugar fica ocupado. A segurança do corpo de um POST abandonado depende
//    de se servir um pedido de cada vez: o lugar só se reocupa depois de a
//    tarefa o largar.
//
//  CADÊNCIA
//    Dorme na caixa, e acorda com um pedido ou ao fim de um segundo, para
//    caducar os lugares que ninguém colheu. Publica em todos os acordares.
// ============================================================================

#include "base.h"
#include "rede.h"
#include "registo.h"
#include "logs.h"
#include "rotas.h"
#include "consola.h"

#include <esp_heap_caps.h>

#include <WiFi.h>

#define LISTA_DADOS     "base_dados.h"
#define ESTADO          EstadoBase
#define NOME_DA_TAREFA  "base"
#define BLOCO_DA_TAREFA BLOCO_DA_BASE
#include "gerar_tabela.h"

static TaskHandle_t baseHandle = nullptr;

// ---------------------------------------------------------------------------
//  Constantes de comportamento
// ---------------------------------------------------------------------------

//  SETE LUGARES. Em funcionamento normal podem estar seis ocupados ao mesmo
//  tempo: dois do codec_mundo (a lista e os dados), um da sondagem_mundo, e um
//  por cada porta que injete um pedido avulso — consola, página local, túnel.
//  O sétimo é folga. Um lugar a mais custa 32 KB de PSRAM, que não é escassa;
//  um lugar a menos é um pedido recusado sem razão.
static const uint8_t BASE_LUGARES = 7;

//  TRINTA E DOIS KB POR LUGAR: o pior caso do contrato, com folga. Trinta
//  entradas, cada uma com uma trama de vinte bytes e a maior resposta que o
//  Modbus permite, dão uns 28 KB de /api/data. As entradas de terceiros
//  contam: o /api/data devolve a lista inteira, não só a do Mostrador.
static const size_t BASE_BYTES_POR_LUGAR = 32768;

static const int64_t BASE_LIMITE_POR_OMISSAO_MS = 4000LL;
static const int64_t BASE_CADUCIDADE_MS         = 30000LL;
static const int64_t BASE_ESPERA_NA_CAIXA_MS    = 1000LL;

//  O setTimeout do HTTPClient leva 16 bits. Um limite acima disto fica no
//  teto, em vez de dar a volta e virar um limite curtíssimo.
static const int64_t BASE_TETO_DO_LIMITE_DO_CLIENTE_MS = 65535LL;

//  "http://" + IP de quinze caracteres + caminho. Um caminho de injeção leva a
//  trama inteira em hexadecimal, e é esse que pode não caber: o tamanho
//  verifica-se em cada pedido.
static const size_t BASE_TAMANHO_DO_URL = 96;

//  O endereço tem o tamanho do enderecoDaBaseApurado da rede.
static const size_t BASE_TAMANHO_DO_ENDERECO =
    sizeof(decltype(EstadoRede::enderecoDaBaseApurado)::Tipo);

// ---------------------------------------------------------------------------
//  O estado
// ---------------------------------------------------------------------------
//  Monta-se aqui e publica-se de uma vez. Só esta tarefa lhe toca.
static EstadoBase baseTrabalho;

void baseLer(EstadoBase& destino) { estadoDaTarefa.ler(destino); }

void baseConsultar(void (*funcao)(const EstadoBase& estado, void* contexto), void* contexto) {
  estadoDaTarefa.consultar([&](const EstadoBase& estado) { funcao(estado, contexto); });
}

// ---------------------------------------------------------------------------
//  A caixa e os buffers
// ---------------------------------------------------------------------------

static CaixaDePedidos<PedidoHttp, RespostaHttp, BASE_LUGARES> baseCaixa;

//  Um buffer por lugar, reservado uma vez em PSRAM. Nunca cresce nem se larga.
static char* baseBuffers[BASE_LUGARES] = {nullptr};

Bilhete basePedir(const PedidoHttp& pedido) { return baseCaixa.pedir(pedido); }

bool baseColher(Bilhete bilhete, RespostaHttp& destino) {
  return baseCaixa.colher(bilhete, destino, false);
}

void baseLibertar(Bilhete bilhete) { baseCaixa.libertar(bilhete); }

// ---------------------------------------------------------------------------
//  O que se lê da rede
// ---------------------------------------------------------------------------

struct CaminhoAteABase {
  bool alcancavel;
  char endereco[BASE_TAMANHO_DO_ENDERECO];
};

//  Os dois da mesma publicação: decidir por um endereço e falar com outro não
//  pode acontecer.
static void baseCopiarCaminho(const EstadoRede& rede, void* contexto) {
  CaminhoAteABase& c = *static_cast<CaminhoAteABase*>(contexto);
  c.alcancavel = rede.baseAlcancavel.valorJaExisteFuncao() && rede.baseAlcancavel.valor &&
                 rede.enderecoDaBaseApurado.valorJaExisteFuncao();
  memcpy(c.endereco, rede.enderecoDaBaseApurado.valor, sizeof(c.endereco));
}

// ---------------------------------------------------------------------------
//  Funções internas
// ---------------------------------------------------------------------------

//  Falso quando o URL não coube. Um URL cortado NÃO se envia.
static bool baseMontarUrl(const char* endereco, const PedidoHttp& pedido, char* destino,
                          size_t capacidade) {
  const int escritos = snprintf(destino, capacidade, "http://%s%s", endereco, pedido.caminho);
  return (escritos > 0 && (size_t)escritos < capacidade);
}

static void baseNaoTentado(RespostaHttp& destino, int codigo) {
  destino.codigo      = codigo;
  destino.corpo       = nullptr;
  destino.tamanho     = 0;
  destino.duracaoEmMs = 0;
  destino.chegadaEmMs = 0;
}

//  O único sítio do firmware que fala HTTP com a Base.
//
//  O corpo lê-se do fluxo DIRETAMENTE para o buffer do lugar, em PSRAM. Não se
//  usa getString(): montava a resposta inteira numa String em RAM interna.
//
//  UM CORPO SÓ SE ENTREGA INTEIRO. Com Content-Length, inteiro é ter chegado
//  exatamente o que ele anunciou; sem ele, é a Base ter fechado a ligação
//  antes de se esgotar o limite. Uma resposta que não caiba, cortada, parada
//  ou em pedaços sai com o código próprio e sem corpo: JSON truncado não se
//  analisa, e quem o recebesse não saberia porquê.
//
//  A chegada marca-se em todas as saídas em que houve tentativa.
static void baseExecutar(const char* endereco, const PedidoHttp& pedido, char* buffer,
                         size_t capacidade, RespostaHttp& destino) {
  baseNaoTentado(destino, BASE_SEM_BUFFER);
  if (buffer == nullptr || capacidade < 2) return;

  char url[BASE_TAMANHO_DO_URL];
  if (!baseMontarUrl(endereco, pedido, url, sizeof(url))) {
    destino.codigo = BASE_URL_GRANDE;
    return;
  }

  const int64_t inicio = agoraEmMs();
  const int64_t limite = (pedido.limiteEmMs > 0) ? pedido.limiteEmMs : BASE_LIMITE_POR_OMISSAO_MS;

  //  As funções de limite do HTTPClient pedem tipos mais curtos: converte-se
  //  aqui, no ponto de chamada.
  const int64_t limiteDoCliente =
      (limite > BASE_TETO_DO_LIMITE_DO_CLIENTE_MS) ? BASE_TETO_DO_LIMITE_DO_CLIENTE_MS : limite;

  WiFiClient ligacao;
  HTTPClient cliente;

  cliente.setConnectTimeout((int32_t)limiteDoCliente);
  cliente.setTimeout((uint16_t)limiteDoCliente);
  cliente.setReuse(false);

  if (!cliente.begin(ligacao, url)) {
    destino.codigo      = BASE_NAO_TENTADO;
    destino.chegadaEmMs = agoraEmMs();
    destino.duracaoEmMs = destino.chegadaEmMs - inicio;
    return;
  }

  //  O HTTPClient só guarda os cabeçalhos que se lhe pedem antes do pedido. Este
  //  é o único que interessa: diz se o corpo vem em pedaços.
  const char* cabecalhosAGuardar[] = {"Transfer-Encoding"};
  cliente.collectHeaders(cabecalhosAGuardar, 1);

  int codigo;
  if (pedido.metodo == METODO_POST) {
    //  A única semântica que esta tarefa assume: sem ela a Base recusa o corpo.
    cliente.addHeader("Content-Type", "application/json");
    if (pedido.corpo != nullptr && pedido.tamanhoDoCorpo > 0) {
      codigo = cliente.POST((uint8_t*)pedido.corpo, pedido.tamanhoDoCorpo);
    } else {
      codigo = cliente.POST((uint8_t*)nullptr, 0);
    }
  } else {
    codigo = cliente.GET();
  }

  if (codigo <= 0) {
    //  Negativo do próprio HTTPClient: a Base não falou. Passa tal e qual.
    cliente.end();
    destino.codigo      = codigo;
    destino.chegadaEmMs = agoraEmMs();
    destino.duracaoEmMs = destino.chegadaEmMs - inicio;
    return;
  }

  //  Em pedaços: não se lê. O HTTP não distingue maiúsculas neste valor.
  String codificacao = cliente.header("Transfer-Encoding");
  codificacao.toLowerCase();
  if (codificacao.indexOf("chunked") >= 0) {
    destino.chegadaEmMs = agoraEmMs();
    cliente.end();
    destino.duracaoEmMs = destino.chegadaEmMs - inicio;
    destino.codigo      = BASE_CORPO_EM_PEDACOS;
    return;
  }

  //  -1 quando a Base não mandou Content-Length; 0 é um corpo vazio anunciado,
  //  que está completo sem se ler nada.
  const int   declarado = cliente.getSize();
  WiFiClient* fluxo     = cliente.getStreamPtr();

  size_t  escrito    = 0;
  bool    excedeu    = false;
  bool    parou      = false;   // esgotou-se o limite à espera de bytes
  int64_t ultimoByte = agoraEmMs();

  //  Sabe-se pelo cabeçalho, sem gastar rádio a ler.
  if (declarado > 0 && (size_t)declarado >= capacidade) excedeu = true;

  while (!excedeu) {
    if (declarado >= 0 && escrito >= (size_t)declarado) break;

    const int disponivel = fluxo->available();

    if (disponivel > 0) {
      if (escrito + 1 >= capacidade) {
        excedeu = true;
        break;
      }
      //  Nunca para lá do anunciado: o que viesse a mais não é corpo.
      size_t espaco = capacidade - 1 - escrito;
      if (declarado >= 0 && (size_t)declarado - escrito < espaco) {
        espaco = (size_t)declarado - escrito;
      }
      const size_t aLer  = ((size_t)disponivel < espaco) ? (size_t)disponivel : espaco;
      const int    lidos = fluxo->readBytes(buffer + escrito, aLer);
      if (lidos <= 0) break;
      escrito += (size_t)lidos;
      ultimoByte = agoraEmMs();
      continue;
    }

    if (!cliente.connected()) break;
    if ((agoraEmMs() - ultimoByte) > limite) {
      parou = true;
      break;
    }
    vTaskDelay(pdMS_TO_TICKS(2));
  }

  destino.chegadaEmMs = agoraEmMs();
  cliente.end();
  destino.duracaoEmMs = destino.chegadaEmMs - inicio;

  if (excedeu) {
    destino.codigo = BASE_RESPOSTA_GRANDE;
    return;
  }

  //  Inteiro, ou não se entrega. Sem Content-Length, só uma ligação fechada
  //  pela Base garante o fim: esgotar o limite não garante.
  const bool completo = (declarado >= 0) ? (escrito == (size_t)declarado) : !parou;
  if (!completo) {
    destino.codigo = parou ? BASE_CORPO_PARADO : BASE_CORPO_CORTADO;
    return;
  }

  buffer[escrito] = '\0';
  destino.codigo  = codigo;
  destino.corpo   = buffer;
  destino.tamanho = escrito;
}

//  O retrato do último pedido, no estado de trabalho.
//
//  O CORPO QUE NÃO SERVE CONTA COMO A BASE A FALAR: a resposta grande, o corpo
//  cortado, o parado e o em pedaços. A Base está lá e no endereço certo, e
//  contá-los como falha mandava a rede redescobri-la. Quem pediu é que sabe o
//  que perdeu, e di-lo ele.
//
//  O URL GRANDE E O LUGAR SEM PSRAM CONTAM COMO NÃO TENTADOS, como a Base não
//  alcançável: ninguém chegou a falar com ela.
static void baseRetratarPedido(const RespostaHttp& resposta) {
  EstadoBase&   d     = baseTrabalho;
  const int64_t agora = agoraEmMs();

  const bool nemSeTentou = (resposta.codigo == BASE_NAO_TENTADO ||
                            resposta.codigo == BASE_SEM_BUFFER  ||
                            resposta.codigo == BASE_URL_GRANDE);
  const bool aBaseFalou  = (resposta.codigo > 0                       ||
                            resposta.codigo == BASE_RESPOSTA_GRANDE   ||
                            resposta.codigo == BASE_CORPO_CORTADO     ||
                            resposta.codigo == BASE_CORPO_PARADO      ||
                            resposta.codigo == BASE_CORPO_EM_PEDACOS);

  d.ultimoPedidoEmMs.definir(agora);
  d.codigoDoUltimoPedido.definir(resposta.codigo);

  if (nemSeTentou) {
    d.pedidosNaoTentados.definir(d.pedidosNaoTentados.valor + 1);
    d.duracaoDoUltimoPedidoMs.semValor();
    return;
  }

  d.pedidosFeitos.definir(d.pedidosFeitos.valor + 1);
  d.duracaoDoUltimoPedidoMs.definir(resposta.duracaoEmMs);

  const bool respondia = d.baseResponde.valorJaExisteFuncao() && d.baseResponde.valor;

  if (aBaseFalou) {
    //  Recuperar é voltar de uma falha. O primeiro contacto de sempre não é
    //  recuperação de nada: que a Base apareceu já o diz a rede.
    if (d.falhasSeguidasDaBase.valor > 0) registarLog(LOG_NOTA, LOG_BASE_RECUPERADA, resposta.codigo);
    d.falhasSeguidasDaBase.definir(0);
    d.ultimaRespostaEmMs.definir(agora);
    d.baseResponde.definir(true);
  } else {
    if (d.falhasSeguidasDaBase.valor < 0xFFFFFFFFUL) d.falhasSeguidasDaBase.definir(d.falhasSeguidasDaBase.valor + 1);
    if (respondia) registarLog(LOG_AVISO, LOG_BASE_SEM_RESPOSTA, resposta.codigo);
    d.baseResponde.definir(false);
  }
}

static void baseAtualizarTarefa() {
  baseTrabalho.pilhaMinimaLivre.definir(pilhaMinimaLivreDestaTarefa());
  baseTrabalho.pilhaTotal.definir(PILHA_DA_BASE);
  baseTrabalho.cadenciaMs.definir(BASE_ESPERA_NA_CAIXA_MS);
  baseTrabalho.estadoAtualizadoEmMs.definir(agoraEmMs());
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void baseTarefa(void* /*parametro*/) {
  for (;;) {
    PedidoHttp pedido = {};
    uint8_t    lugar  = 0;

    if (baseCaixa.receber(pedido, lugar, pdMS_TO_TICKS(BASE_ESPERA_NA_CAIXA_MS))) {
      RespostaHttp& resposta = baseCaixa.respostaDoLugar(lugar);

      //  Lê-se a rede UMA vez por pedido: quem decide se vale a pena e quem
      //  monta o URL olham para o mesmo retrato.
      CaminhoAteABase caminho = {};
      redeConsultar(baseCopiarCaminho, &caminho);

      const bool comCaminho = (pedido.caminho != nullptr && pedido.caminho[0] != '\0');
      if (caminho.alcancavel && comCaminho) {
        baseExecutar(caminho.endereco, pedido, baseBuffers[lugar], BASE_BYTES_POR_LUGAR, resposta);
      } else {
        baseNaoTentado(resposta, BASE_NAO_TENTADO);
      }

      baseRetratarPedido(resposta);
      baseCaixa.marcarRespondido(lugar);
    }

    baseCaixa.caducar(BASE_CADUCIDADE_MS);

    baseAtualizarTarefa();
    estadoDaTarefa.publicar(baseTrabalho);
  }
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  São puros: só o valor, sem estados nem trancas, porque correm na tarefa de
//  quem pede a lista.

//  O rótulo de um código da lista; nullptr para um que lá não está.
static const char* baseRotuloDoCodigo(int32_t codigo) {
  const Opcao* opcao = opcaoDoValor(OpcoesDe<CodigoDoPedido>::lista, codigo);
  return (opcao != nullptr) ? opcao->rotulo : nullptr;
}

//  O código com que a Base deixou de responder.
static void baseTraduzirCodigo(int32_t valor, char* destino, size_t tamanho) {
  const char* rotulo = baseRotuloDoCodigo(valor);
  if (rotulo != nullptr) snprintf(destino, tamanho, "%s", rotulo);
  else                   snprintf(destino, tamanho, "http %ld", (long)valor);
}

// ---------------------------------------------------------------------------
//  O acesso à Base pelo Mostrador
// ---------------------------------------------------------------------------
//  Um pedido qualquer à Base, devolvido tal como vem, pela rota e pela
//  consola. Corre na tarefa de quem pediu, e é aí que espera: esta tarefa não
//  bloqueia por causa disto, e o pedido entra na fila como os outros.
//
//  >>> AQUI: a Base deve recusar um acesso que não esteja configurado para o
//      fazer (pendência do projeto da Base). <<<

//  Folgada sobre o limite da tarefa (4 s): um pedido que lá dentro esgotou o
//  tempo chega aqui como resposta com código, e não como desistência.
static const int64_t BASE_ESPERA_DO_ACESSO_MS = 6000LL;

//  Um corpo de 4 KB numa linha da consola não se lê: corta-se, e diz-se.
static const size_t BASE_CORPO_A_MOSTRAR_NA_CONSOLA = 1024;

static const size_t BASE_TAMANHO_MAXIMO_DO_CORPO_DO_ACESSO = 4096;

//  Pede e espera. Verdadeiro com a resposta colhida, e o lugar fica por
//  libertar (o corpo vive nele). Falso com o código HTTP da falha: 503 sem
//  lugar na caixa, 504 sem resposta a tempo.
static bool baseAcessar(MetodoHttp metodo, const char* caminho, const char* corpo, size_t tamanho,
                        Bilhete& bilhete, RespostaHttp& resposta, int& falha) {
  PedidoHttp pedido;
  pedido.metodo         = metodo;
  pedido.caminho        = caminho;
  pedido.corpo          = corpo;
  pedido.tamanhoDoCorpo = tamanho;
  pedido.limiteEmMs     = 0;   // o da tarefa

  bilhete = basePedir(pedido);
  if (bilhete == BILHETE_RECUSADO) {
    falha = 503;
    return false;
  }
  const int64_t comecou = agoraEmMs();
  while ((agoraEmMs() - comecou) < BASE_ESPERA_DO_ACESSO_MS) {
    if (baseColher(bilhete, resposta)) return true;
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  //  Desistir é libertar: a tarefa larga o lugar quando responder.
  baseLibertar(bilhete);
  falha = 504;
  return false;
}

static const ArgumentoDaRota BASE_ARGUMENTOS_DO_ACESSO[] = {
    {"caminho", "/api/data", "o caminho na Base; por omissão, /api/data"},
    {"corpo (POST)", "o que a Base espera", "vai tal como chega"}};

static void baseRotaAcesso(const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  //  O caminho vai por valor para um buffer desta função, que só sai depois
  //  de colher: é a regra de posse do PedidoHttp.
  char        caminho[96];
  const char* caminhoPedido = pedido.parametro("caminho");
  snprintf(caminho, sizeof(caminho), "%s",
           (caminhoPedido != nullptr && caminhoPedido[0] != '\0') ? caminhoPedido : ROTA_DA_BASE_DADOS);
  if (caminho[0] != '/') {
    resposta.erro(400, "caminho: começa por /, como /api/data");
    return;
  }

  const bool post  = (pedido.metodo == METODO_DA_ROTA_POST);
  char*      corpo = nullptr;
  size_t     lidos = 0;
  if (post) {
    if (pedido.tamanhoDoCorpo > BASE_TAMANHO_MAXIMO_DO_CORPO_DO_ACESSO) {
      resposta.erro(413, "corpo maior do que 4096 B");
      return;
    }
    corpo = (char*)heap_caps_malloc(BASE_TAMANHO_MAXIMO_DO_CORPO_DO_ACESSO + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (corpo == nullptr) {
      resposta.erro(503, "sem memória para o corpo");
      return;
    }
    if (!rotasLerCorpo(pedido, corpo, BASE_TAMANHO_MAXIMO_DO_CORPO_DO_ACESSO + 1, lidos)) {
      heap_caps_free(corpo);
      resposta.erro(400, "o corpo não chegou inteiro");
      return;
    }
  }

  Bilhete      bilhete = BILHETE_RECUSADO;
  RespostaHttp daBase  = {};
  int          falha   = 0;
  const bool   colheu  = baseAcessar(post ? METODO_POST : METODO_GET, caminho, corpo, lidos, bilhete, daBase, falha);

  if (!colheu) {
    resposta.erro(falha, falha == 503 ? "sem lugar na caixa da base" : "a Base não respondeu a tempo");
  } else if (daBase.codigo <= 0) {
    char        texto[96];
    const char* rotulo = baseRotuloDoCodigo(daBase.codigo);
    snprintf(texto, sizeof(texto), "a Base não respondeu: %s (%d)", rotulo != nullptr ? rotulo : "?", daBase.codigo);
    resposta.erro(502, texto);
  } else {
    //  Tal como veio: o código e os bytes da Base.
    resposta.comecar(daBase.codigo, "application/json; charset=utf-8", (int64_t)daBase.tamanho, nullptr);
    if (daBase.corpo != nullptr && daBase.tamanho > 0) resposta.escrever(daBase.corpo, daBase.tamanho);
  }

  //  Ler primeiro, libertar depois: o corpo da resposta vive no lugar.
  if (colheu) baseLibertar(bilhete);
  if (corpo != nullptr) heap_caps_free(corpo);
}

//  base caminho=/api/data
//  base caminho=/api/parameters metodo=post corpo={"..."}
static void baseComandoAcesso(char** argumentos, uint8_t quantos) {
  const char* texto  = consolaParametro(argumentos, quantos, "caminho");
  const char* metodo = consolaParametro(argumentos, quantos, "metodo");
  const char* corpo  = consolaParametro(argumentos, quantos, "corpo");

  char caminho[96];
  snprintf(caminho, sizeof(caminho), "%s", (texto != nullptr && texto[0] != '\0') ? texto : ROTA_DA_BASE_DADOS);
  const bool post = (metodo != nullptr && strcmp(metodo, "post") == 0);
  if (metodo != nullptr && !post && strcmp(metodo, "get") != 0) {
    Serial.println(F("erro: metodo: get|post"));
    return;
  }

  Bilhete      bilhete = BILHETE_RECUSADO;
  RespostaHttp daBase  = {};
  int          falha   = 0;
  //  O corpo vive nos argumentos da consola até esta função sair.
  if (!baseAcessar(post ? METODO_POST : METODO_GET, caminho, post ? corpo : nullptr,
                   (post && corpo != nullptr) ? strlen(corpo) : 0, bilhete, daBase, falha)) {
    Serial.println(falha == 503 ? F("erro: sem lugar na caixa da base") : F("erro: a Base não respondeu a tempo"));
    return;
  }

  const char* rotulo = baseRotuloDoCodigo(daBase.codigo);
  Serial.printf("  caminho : %s %s\n", post ? "POST" : "GET", caminho);
  if (rotulo != nullptr) Serial.printf("  código  : %s (%d)\n", rotulo, daBase.codigo);
  else                   Serial.printf("  código  : %d\n", daBase.codigo);
  Serial.printf("  duração : %lld ms\n", (long long)daBase.duracaoEmMs);
  Serial.printf("  tamanho : %u B\n", (unsigned)daBase.tamanho);
  if (daBase.corpo != nullptr && daBase.tamanho > 0) {
    const size_t mostrar = (daBase.tamanho > BASE_CORPO_A_MOSTRAR_NA_CONSOLA) ? BASE_CORPO_A_MOSTRAR_NA_CONSOLA
                                                                              : daBase.tamanho;
    Serial.print(F("  corpo   : "));
    Serial.write((const uint8_t*)daBase.corpo, mostrar);
    Serial.println();
    if (mostrar < daBase.tamanho) Serial.printf("  (cortado: mostrados %u de %u B)\n", (unsigned)mostrar, (unsigned)daBase.tamanho);
  }
  baseLibertar(bilhete);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void baseIniciar() {
  estadoDaTarefa.iniciar();
  baseCaixa.iniciar();
  REGISTO_DA_TAREFA.aplicarIniciais(&baseTrabalho);

  if (!registoRegistar(REGISTO_DA_TAREFA)) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_REGISTADA, (int32_t)BLOCO_DA_BASE);
  }

  LOGS_REGISTAR_TRADUTOR(LOG_BASE_SEM_RESPOSTA, baseTraduzirCodigo);
  LOGS_REGISTAR_TRADUTOR(LOG_BASE_RECUPERADA,   baseTraduzirCodigo);

  //  Só local: pelo túnel seria entrar na Base de fora.
  rotasRegistar(ROTA_BASE, METODO_DA_ROTA_GET | METODO_DA_ROTA_POST, ORIGEM_LOCAL, false, baseRotaAcesso,
                "um pedido à Base, devolvido com o código e os bytes dela", BASE_ARGUMENTOS_DO_ACESSO);
  consolaRegistarComando("base", baseComandoAcesso,
                         "um pedido à Base, tal como ela responde\n"
                         "base caminho=/api/data            GET\n"
                         "  metodo=post corpo={...}         POST com este corpo");

  //  Uma reserva falhada não parte nada nem é silenciosa: o buffer fica a
  //  nullptr, e os pedidos que calharem nesse lugar saem com BASE_SEM_BUFFER.
  for (uint8_t i = 0; i < BASE_LUGARES; i++) {
    baseBuffers[i] = (char*)ps_malloc(BASE_BYTES_POR_LUGAR);
  }

  if (xTaskCreatePinnedToCore(baseTarefa, "base", PILHA_DA_BASE, nullptr, PRIORIDADE_DA_BASE,
                              &baseHandle, NUCLEO_DA_BASE) != pdPASS) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_CRIADA, (int32_t)BLOCO_DA_BASE);
  }
}
