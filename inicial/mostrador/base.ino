// ============================================================================
//  base.ino — Transporte para a Base
//
//  PAPEL
//    Comunica com a Base por HTTP SEM INTERPRETAR o que passa: não conhece
//    rotas, não sabe o que é um cmd nem um res. Recebe método, caminho e
//    corpo; devolve código e corpo.
//
//    Quem monta e quem lê o JSON do contrato é o codec_mundo. Aqui é canal.
//
//  ENTRADA
//    Função assíncrona com retorno. Não bloqueia à espera de nada: a
//    correlação é a própria transação HTTP, sem encaminhamento a inventar.
//
//    Serve UM pedido de cada vez, pela ordem de chegada: há uma tarefa só e a
//    fila da caixa é FIFO. A segurança do corpo de um POST abandonado depende
//    disto — o lugar só se reocupa depois de a tarefa o largar.
//
//  ESCREVE   estado_base, atualizado a cada interação
//  LÊ        estado_rede, e mais nada. O enderecoDaBase vem de lá JÁ RESOLVIDO:
//            a rede é que decide se ele veio da configuração ou da descoberta,
//            e esta tarefa nunca sabe que existem dois caminhos até à Base.
//            O mesmo estado diz se há rádio, e evita tentativas condenadas.
//
//  MEMÓRIA
//    O corpo da resposta vive num buffer do PRÓPRIO LUGAR, em PSRAM, e a
//    RespostaHttp aponta para lá. No pior caso do contrato um /api/data passa
//    dos 27 KB, e isso não pode andar em cópias pela pilha das tarefas.
//    Quem colhe lê e chama baseLibertar(). Até lá o lugar fica ocupado.
//
//  A TAREFA BLOQUEIA, E É PARA ISSO QUE EXISTE
//    O cliente HTTP prende até segundos quando a Base não responde. Contido
//    aqui, mais ninguém sente. As tarefas isolam o bloqueio, não o eliminam.
//
//  NOTA
//    Base não responder e contador não responder são falhas distintas. Aqui só
//    se sabe se a Base falou; o resto é do codec_mundo.
// ============================================================================

#include "tipos.h"

#include <WiFi.h>
#include <HTTPClient.h>

static TaskHandle_t baseHandle = nullptr;

//  SETE LUGARES. Em funcionamento normal podem estar seis ocupados ao mesmo
//  tempo: dois do codec_mundo (a lista e os dados), um da sondagem_mundo, e um
//  por cada porta que injete um pedido avulso — consola, página local, túnel.
//  O sétimo é folga para mais do que um utilizador ao mesmo tempo. Um lugar a
//  mais custa 32 KB de PSRAM, que não é escassa; um lugar a menos é um pedido
//  recusado sem razão.
static const uint8_t  BASE_LUGARES              = 7;

//  TRINTA E DOIS KB POR LUGAR: o pior caso do contrato, com folga. Trinta
//  entradas, cada uma com uma trama de vinte bytes e uma resposta com o máximo
//  de dados que o Modbus permite, dão uns 28 KB de /api/data. As entradas de
//  terceiros contam: o /api/data devolve a lista inteira, não só a do
//  Mostrador.
static const size_t   BASE_BYTES_POR_LUGAR      = 32768;   // PSRAM

static const int64_t  BASE_LIMITE_POR_OMISSAO_MS = 4000LL;
static const int64_t  BASE_CADUCIDADE_EM_MS      = 30000LL;

//  O setTimeout do HTTPClient leva 16 bits. Um limite acima disto fica no
//  teto, em vez de dar a volta e virar um limite curtíssimo.
static const int64_t  BASE_TETO_DO_LIMITE_DO_CLIENTE_MS = 65535LL;

//  "http://" + IP de quinze caracteres + caminho. Um caminho de injeção leva a
//  trama inteira em hexadecimal, e é esse que pode não caber — por isso o
//  tamanho é verificado em cada pedido e não presumido.
static const size_t   BASE_TAMANHO_DO_URL       = 96;

// ---------------------------------------------------------------------------
//  O estado que esta tarefa escreve
// ---------------------------------------------------------------------------

static Estado<EstadoBase> baseEstado;

void baseLerEstado(EstadoBase& destino) { baseEstado.ler(destino); }

static void basePublicarEstado(const EstadoBase& novo) { baseEstado.publicar(novo); }

// ---------------------------------------------------------------------------
//  Privado
// ---------------------------------------------------------------------------

static CaixaDePedidos<PedidoHttp, RespostaHttp, BASE_LUGARES> baseCaixa;

// Um buffer por lugar, alocado uma vez em PSRAM. Nunca cresce, nunca liberta.
static char* baseBuffers[BASE_LUGARES] = {nullptr};

// ---------------------------------------------------------------------------
//  Contrato assíncrono
// ---------------------------------------------------------------------------

// Entrega o pedido e devolve de imediato. BILHETE_RECUSADO = sem lugar.
//
// O corpo de um POST, e o caminho quando é montado em execução, têm de
// continuar vivos até colher() ou libertar(): a caixa copia a estrutura, não o
// texto para onde ela aponta.
Bilhete basePedir(const PedidoHttp& pedido) { return baseCaixa.pedir(pedido); }

// Falso enquanto a resposta não existir. NÃO liberta o lugar: o corpo aponta
// para memória do lugar e quem colhe tem de o ler antes de libertar.
bool baseColher(Bilhete bilhete, RespostaHttp& destino) {
  return baseCaixa.colher(bilhete, destino, false);
}

// Obrigatório depois de colher, e também para desistir de um pedido.
void baseLibertar(Bilhete bilhete) { baseCaixa.libertar(bilhete); }

// ---------------------------------------------------------------------------
//  Nomes dos códigos negativos
// ---------------------------------------------------------------------------
//  Não é static: o codec_mundo traduz por aqui o codigoDaUltimaFalha da lista,
//  que leva os mesmos números quando a falha veio do transporte. Os códigos
//  estão escritos num sítio só.
//
//  nullptr para um código que não é deste lado — positivo é a Base a falar, e
//  quem mostra escreve o número.
const char* baseNomeDoCodigo(int codigo) {
  switch (codigo) {
    //  Os do HTTPClient: a Base não falou.
    case HTTPC_ERROR_CONNECTION_REFUSED:  return "ligacao recusada";
    case HTTPC_ERROR_SEND_HEADER_FAILED:  return "cabecalho nao enviado";
    case HTTPC_ERROR_SEND_PAYLOAD_FAILED: return "corpo nao enviado";
    case HTTPC_ERROR_NOT_CONNECTED:       return "sem ligacao";
    case HTTPC_ERROR_CONNECTION_LOST:     return "ligacao perdida";
    case HTTPC_ERROR_NO_STREAM:           return "sem fluxo";
    case HTTPC_ERROR_NO_HTTP_SERVER:      return "nao e servidor http";
    case HTTPC_ERROR_TOO_LESS_RAM:        return "sem memoria";
    case HTTPC_ERROR_ENCODING:            return "codificacao";
    case HTTPC_ERROR_STREAM_WRITE:        return "escrita no fluxo";
    case HTTPC_ERROR_READ_TIMEOUT:        return "tempo de leitura esgotado";

    //  Os desta tarefa: nem se tentou, ou a Base falou e o corpo não serve.
    case BASE_NAO_TENTADO:      return "nao tentado";
    case BASE_RESPOSTA_GRANDE:  return "resposta nao coube";
    case BASE_SEM_BUFFER:       return "lugar sem psram";
    case BASE_URL_GRANDE:       return "url nao coube";
    case BASE_CORPO_CORTADO:    return "corpo cortado a meio";
    case BASE_CORPO_PARADO:     return "corpo parado, tempo esgotado";
    case BASE_CORPO_EM_PEDACOS: return "corpo em pedacos (chunked)";
    default:                    return nullptr;
  }
}

// ---------------------------------------------------------------------------
//  Funções internas
// ---------------------------------------------------------------------------

// Falso quando nem vale a pena tentar. Uma tentativa condenada gasta segundos
// por nada, e pior: contava como falha, e cinco falhas seguidas mandam a rede
// redescobrir a Base — exatamente o que ela já está a fazer quando não há
// endereço. O critério é cego aos dois caminhos: chega saber que há endereço e
// que há rádio no ar, seja ele o do AP ou o da STA.
static bool baseValeAPenaTentar(const EstadoRede& rede,
                                const PedidoHttp& pedido) {
  if (pedido.caminho == nullptr || pedido.caminho[0] == '\0') return false;
  if (rede.enderecoDaBase[0] == '\0')                         return false;
  if (!rede.apNoAr && !rede.staLigada)                        return false;
  return true;
}

// O endereço vem já resolvido; o caminho vem de quem pede. Quase sempre é um
// #define do vocabulario.h, mas na injeção de comando é montado em execução e
// leva a trama inteira — e é aí que o URL pode não caber.
//
// Falso quando não coube. Um URL cortado NÃO se envia: num caminho de injeção
// isso levava à Base uma trama diferente da pedida, e ela executava-a sem que
// ninguém desse por isso.
static bool baseMontarUrl(const EstadoRede& rede, const PedidoHttp& pedido,
                          char* destino, size_t capacidade) {
  const int escritos = snprintf(destino, capacidade, "http://%s%s",
                                rede.enderecoDaBase, pedido.caminho);
  return (escritos > 0 && (size_t)escritos < capacidade);
}

// O único sítio do firmware que fala HTTP.
//
// O corpo lê-se do fluxo DIRETAMENTE para o buffer do lugar, que está em PSRAM.
// Não se usa getString(): essa função monta a resposta inteira numa String em
// RAM interna antes de a entregar, e no pior caso isso eram quase 30 KB de RAM
// interna a mais — que é precisamente o que ter os buffers em PSRAM existe
// para evitar.
//
// Uma resposta que não caiba NÃO se trunca: JSON truncado não se analisa, e
// quem o recebesse só descobriria o problema como erro de leitura, sem saber
// porquê. Devolve-se código próprio e corpo nenhum.
//
// PELA MESMA RAZÃO, UM CORPO SÓ SE ENTREGA INTEIRO. Com Content-Length, inteiro
// é ter chegado exatamente o que ele anunciou; sem ele, é a Base ter fechado a
// ligação antes de se esgotar o limite. Tudo o resto sai com código próprio e
// corpo nenhum — cortado a meio, ou parado — em vez de um 200 com meio JSON,
// que era o que acontecia com o sinal fraco.
//
// Uma resposta em pedaços (chunked) também não se entrega: o fluxo cru traz os
// tamanhos dos pedaços no meio do corpo. O contrato pressupõe Content-Length, e
// se a Base alguma vez o deixar de mandar, diz-se pelo código e não por um JSON
// que nunca se lê.
//
// A chegada marca-se em todas as saídas em que houve tentativa: é o instante a
// que a resposta — ou a falta dela — ficou conhecida.
static void baseExecutar(const EstadoRede& rede, const PedidoHttp& pedido,
                         char* buffer, size_t capacidade,
                         RespostaHttp& destino) {
  destino.codigo      = BASE_SEM_BUFFER;
  destino.corpo       = nullptr;
  destino.tamanho     = 0;
  destino.duracaoEmMs = 0;
  destino.chegadaEmMs = 0;

  if (buffer == nullptr || capacidade < 2) return;

  char url[BASE_TAMANHO_DO_URL];
  if (!baseMontarUrl(rede, pedido, url, sizeof(url))) {
    destino.codigo = BASE_URL_GRANDE;
    return;
  }

  //  Cronómetro do pedido, em int64_t como todo o tempo.
  const int64_t inicio = agoraEmMs();
  const int64_t limite =
      (pedido.limiteEmMs > 0) ? pedido.limiteEmMs : BASE_LIMITE_POR_OMISSAO_MS;

  //  As funções de limite do HTTPClient pedem tipos mais curtos. É uma das
  //  exceções da regra do tempo, e converte-se aqui, no ponto de chamada.
  const int64_t limiteDoCliente = (limite > BASE_TETO_DO_LIMITE_DO_CLIENTE_MS)
                                      ? BASE_TETO_DO_LIMITE_DO_CLIENTE_MS
                                      : limite;

  WiFiClient  ligacao;
  HTTPClient  cliente;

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
  if (pedido.metodo == HTTP_POST) {
    // A única semântica que esta tarefa assume, e assume-a porque sem ela a
    // Base recusa o corpo. Não olha para dentro dele.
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
    // Negativo do próprio HTTPClient: a Base não falou. Passa tal e qual.
    cliente.end();
    destino.codigo      = codigo;
    destino.chegadaEmMs = agoraEmMs();
    destino.duracaoEmMs = destino.chegadaEmMs - inicio;
    return;
  }

  // --- em pedaços: não se lê -------------------------------------------------
  //  Compara-se sem olhar a maiúsculas: o HTTP não as distingue nos valores
  //  deste cabeçalho.
  String codificacao = cliente.header("Transfer-Encoding");
  codificacao.toLowerCase();
  if (codificacao.indexOf("chunked") >= 0) {
    destino.chegadaEmMs = agoraEmMs();
    cliente.end();
    destino.duracaoEmMs = destino.chegadaEmMs - inicio;
    destino.codigo      = BASE_CORPO_EM_PEDACOS;
    return;
  }

  // --- corpo, aos pedaços, direto para a PSRAM ------------------------------
  //  -1 quando a Base não mandou Content-Length; 0 é um corpo vazio anunciado,
  //  que está completo sem se ler nada.
  const int   declarado = cliente.getSize();
  WiFiClient* fluxo     = cliente.getStreamPtr();

  size_t  escrito    = 0;
  bool    excedeu    = false;
  bool    parou      = false;   // esgotou-se o limite à espera de bytes
  int64_t ultimoByte = agoraEmMs();

  if (declarado > 0 && (size_t)declarado >= capacidade) {
    excedeu = true;   // sabe-se pelo cabeçalho, sem gastar rádio a ler
  }

  while (!excedeu) {
    if (declarado >= 0 && escrito >= (size_t)declarado) break;

    const int disponivel = fluxo->available();

    if (disponivel > 0) {
      if (escrito + 1 >= capacidade) { excedeu = true; break; }
      //  Nunca para lá do anunciado: o que viesse a mais não é corpo, e a conta
      //  do "inteiro" passava a enganar-se.
      size_t espaco = capacidade - 1 - escrito;
      if (declarado >= 0 && (size_t)declarado - escrito < espaco) {
        espaco = (size_t)declarado - escrito;
      }
      const size_t aLer   = ((size_t)disponivel < espaco) ? (size_t)disponivel
                                                          : espaco;
      const int lidos = fluxo->readBytes(buffer + escrito, aLer);
      if (lidos <= 0) break;
      escrito += (size_t)lidos;
      ultimoByte = agoraEmMs();
      continue;
    }

    if (!cliente.connected()) break;
    if ((agoraEmMs() - ultimoByte) > limite) { parou = true; break; }
    vTaskDelay(pdMS_TO_TICKS(2));
  }

  destino.chegadaEmMs = agoraEmMs();
  cliente.end();
  destino.duracaoEmMs = destino.chegadaEmMs - inicio;

  if (excedeu) {
    destino.codigo = BASE_RESPOSTA_GRANDE;
    return;
  }

  //  Inteiro, ou não se entrega. Com Content-Length, conta-se; sem ele, só uma
  //  ligação fechada pela Base garante o fim — esgotar o limite não garante.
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

// O retrato da última interação, montado à parte e publicado de uma vez.
//
// A BASE_RESPOSTA_GRANDE conta como pedido feito e como Base contactável: ela
// respondeu, e o que não serve é o corpo. Tratá-la como falha mandava a rede
// redescobrir uma Base que está viva e a falar. O corpo cortado, o parado e o
// em pedaços contam da mesma maneira, pela mesma razão, e não se dizem aqui:
// quem pediu é que sabe o que perdeu, e di-lo ele.
//
// A BASE_URL_GRANDE conta como nem tentado, pela mesma razão do endereço em
// falta: o defeito é de quem pediu, e contá-lo como falha mandava a rede
// redescobrir uma Base que ninguém chegou a contactar.
static void baseAtualizarEstado(const RespostaHttp& resposta) {
  //  "= {}" mesmo sendo o próprio estado: se a tranca ainda for nula, o ler()
  //  não escreve nada, e um falhasSeguidas apanhado do lixo da pilha seria
  //  publicado e lido pela rede como motivo para redescobrir a Base.
  EstadoBase estado = {};
  baseLerEstado(estado);

  estado.ultimoCodigoHttp          = resposta.codigo;
  estado.duracaoDoUltimoPedidoEmMs = resposta.duracaoEmMs;

  const bool nemSeTentou = (resposta.codigo == BASE_NAO_TENTADO ||
                            resposta.codigo == BASE_SEM_BUFFER  ||
                            resposta.codigo == BASE_URL_GRANDE);
  const bool aBaseFalou  = (resposta.codigo > 0 ||
                            resposta.codigo == BASE_RESPOSTA_GRANDE ||
                            resposta.codigo == BASE_CORPO_CORTADO   ||
                            resposta.codigo == BASE_CORPO_PARADO    ||
                            resposta.codigo == BASE_CORPO_EM_PEDACOS);

  if (nemSeTentou) {
    estado.naoTentados++;
  } else {
    estado.pedidosFeitos++;

    if (aBaseFalou) {
      //  O zero do campo está reservado ao "nunca respondeu", e um instante
      //  do agoraEmMs() nunca vale zero a esta altura: esta tarefa só fala com
      //  a Base muito depois do arranque.
      const int64_t agora = agoraEmMs();

      //  Recuperar é voltar de uma falha. No arranque o estaContactavel é falso
      //  porque ainda não houve nada, e sem esta condição o primeiro contacto
      //  de sempre registava uma recuperação de uma avaria que nunca existiu.
      //  Que a Base apareceu já o diz o LOG_BASE_ENCONTRADA, da rede.
      const bool vinhaDeFalhar = (estado.falhasSeguidas > 0);

      estado.millisDaUltimaResposta = agora;
      estado.falhasSeguidas         = 0;

      if (!estado.estaContactavel) {
        estado.estaContactavel = true;
        if (vinhaDeFalhar) {
          registarLog(LOG_NOTA, LOG_BASE_RECUPERADA, resposta.codigo);
        }
      }
    } else {
      if (estado.falhasSeguidas < 0xFFFFFFFFUL) estado.falhasSeguidas++;
      if (estado.estaContactavel) {
        estado.estaContactavel = false;
        registarLog(LOG_AVISO, LOG_BASE_SEM_RESPOSTA, resposta.codigo);
      }
    }
  }

  basePublicarEstado(estado);
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void baseTarefa(void* /*parametro*/) {
  for (;;) {
    PedidoHttp pedido = {};
    uint8_t    lugar  = 0;

    // Dorme na caixa. Acorda com pedido, ou por tempo para caducar lugares
    // que ninguém foi colher.
    if (baseCaixa.receber(pedido, lugar, pdMS_TO_TICKS(1000))) {
      RespostaHttp& resposta = baseCaixa.respostaDoLugar(lugar);

      // Lê-se o estado da rede UMA vez por pedido: quem decide se vale a pena e
      // quem monta o URL têm de olhar para o mesmo retrato, ou decidia-se por
      // um endereço e falava-se com outro.
      //
      // "= {}" porque esta tarefa pode correr antes de a rede existir. Sem ele,
      // o enderecoDaBase vinha com lixo da pilha, passava o vale-a-pena-tentar
      // e montava-se um URL com esse lixo. Com ele, lê-se vazio e não se tenta.
      EstadoRede rede = {};
      redeLer(rede);

      if (baseValeAPenaTentar(rede, pedido)) {
        baseExecutar(rede, pedido, baseBuffers[lugar], BASE_BYTES_POR_LUGAR,
                     resposta);
      } else {
        resposta.codigo      = BASE_NAO_TENTADO;
        resposta.corpo       = nullptr;
        resposta.tamanho     = 0;
        resposta.duracaoEmMs = 0;
        resposta.chegadaEmMs = 0;
      }

      baseAtualizarEstado(resposta);
      baseCaixa.marcarRespondido(lugar);
    }

    baseCaixa.caducar(BASE_CADUCIDADE_EM_MS);
  }
}

// ---------------------------------------------------------------------------
//  Diagnóstico — o que esta tarefa mostra de si
// ---------------------------------------------------------------------------

void baseMostrar(Escritor& e) {
  diagnosticoDaTarefa(e, baseHandle, PILHA_DA_BASE);

  EstadoBase b = {};
  baseLerEstado(b);
  //  "Nunca se falou com a Base" e "falou-se e ela não respondeu" saíam ambos
  //  como "nao", e são coisas opostas: uma é o arranque normal, a outra é
  //  avaria. Sem interação nenhuma não há nada a afirmar, e diz-se isso.
  if (b.pedidosFeitos != 0) {
    escreverBooleano(e, "contactavel", b.estaContactavel);
  } else {
    escreverAusente(e, "contactavel");
  }

  escreverInteiro(e, "pedidos feitos", (int64_t)b.pedidosFeitos);
  escreverInteiro(e, "falhas seguidas", (int64_t)b.falhasSeguidas);
  escreverInteiro(e, "nem tentados", (int64_t)b.naoTentados);

  //  O código sai assim que tenha havido UMA interação, e não só depois de a
  //  Base ter falado alguma vez. Era ao contrário, e escondia exatamente o caso
  //  em que ele mais interessa: uma Base que nunca respondeu, com um -100 a
  //  dizer que nem se chegou a tentar, ou um -1 a dizer que se tentou e não
  //  atendeu ninguém. São diagnósticos opostos e ambos ficavam invisíveis.
  //
  //  A duração do último pedido fica em milissegundos crus: é curta e tem teto
  //  no limite do próprio pedido, e é assim que se compara com esse limite.
  if (b.ultimoCodigoHttp != 0) {
    escreverInteiro(e, "ultimo codigo", (int64_t)b.ultimoCodigoHttp);
    escreverInteiro(e, "ultimo pedido (ms)", b.duracaoDoUltimoPedidoEmMs);
  } else {
    escreverAusente(e, "ultimo codigo");
    escreverAusente(e, "ultimo pedido (ms)");
  }

  //  Este tempo cresce sem teto — horas, dias — e escreve-se na forma única de
  //  durações do produto, pelo formatarDuracao. As duas pontas da subtração vêm
  //  do agoraEmMs(), como manda o tipos.h.
  if (b.millisDaUltimaResposta != 0) {
    char texto[LARGURA_DA_DURACAO];
    formatarDuracao(agoraEmMs() - b.millisDaUltimaResposta, texto,
                    sizeof(texto));
    escreverTexto(e, "sem resposta ha", texto);
  } else {
    escreverAusente(e, "sem resposta ha");
  }
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  O texto que a logs mostra ao lado do valor cru. Registam-se no criar, mais
//  abaixo. São puros: só o valor, sem estados nem trancas, porque correm na
//  tarefa de quem pede a lista. Sem acentos, que isto sai pela série.

//  O código com que a Base deixou de responder.
static void baseTraduzirSemResposta(int32_t valor, char* destino, size_t tamanho) {
  const char* nome = baseNomeDoCodigo((int)valor);
  if (nome != nullptr) snprintf(destino, tamanho, "%s", nome);
}

//  O código com que voltou: é sempre a Base a falar, mas pode ser com um corpo
//  que não serviu — um negativo desta tarefa, escrito pelo nome.
static void baseTraduzirRecuperada(int32_t valor, char* destino, size_t tamanho) {
  const char* nome = (valor < 0) ? baseNomeDoCodigo((int)valor) : nullptr;
  if (nome != nullptr) snprintf(destino, tamanho, "%s", nome);
  else                 snprintf(destino, tamanho, "http %ld", (long)valor);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void baseCriar() {
  baseEstado.iniciar();
  baseCaixa.iniciar();

  logsRegistarTradutor(LOG_BASE_SEM_RESPOSTA, baseTraduzirSemResposta);
  logsRegistarTradutor(LOG_BASE_RECUPERADA,   baseTraduzirRecuperada);

  //  Uma alocação falhada não parte nada nem é silenciosa: o buffer fica a
  //  nullptr, os pedidos que calharem nesse lugar saem com BASE_SEM_BUFFER, e
  //  o diagnóstico mostra o -102. Continuar sem lugares seria pior.
  for (uint8_t i = 0; i < BASE_LUGARES; i++) {
    baseBuffers[i] = (char*)ps_malloc(BASE_BYTES_POR_LUGAR);
  }

  xTaskCreatePinnedToCore(baseTarefa, "base", PILHA_DA_BASE, nullptr,
                          PRIORIDADE_DA_BASE, &baseHandle, NUCLEO_DA_BASE);
}
