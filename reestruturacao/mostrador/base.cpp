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
