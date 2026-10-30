// ============================================================================
//  ligacao_local.ino — Porta de entrada local
//
//  PAPEL
//    Atende os pedidos que chegam pelo AP e pela STA local, SEM DISTINGUIR por
//    onde vieram: para ela, ambos são locais. Não guarda estado por cliente —
//    alguém ligar-se ou desligar-se não é evento nenhum.
//
//    Quando chega um pedido, procura o caminho na tabela de rotas e chama a
//    função com origem local, o que lhe dá acesso a todas as rotas. Devolve o
//    que a função produzir e esquece o pedido.
//
//    NÃO SABE O QUE AS ROTAS FAZEM. O único estado que lê é o da rede: para
//    saber quando há onde pôr o servidor, e quando há mDNS onde o anunciar.
//
//  ESCREVE   nada. A configuração que a página envia grava-se pela rota dela,
//            que é da configuracao — esta porta só a encaminha.
//
//  ---------------------------------------------------------------------------
//  O SERVIDOR: esp_http_server, NUMA TAREFA SÓ DELE
//  ---------------------------------------------------------------------------
//  O servidor é o do ESP-IDF, que já vem no core. O httpd_start cria-lhe uma
//  tarefa própria, "httpd", com a pilha, a prioridade e o núcleo desta porta:
//  é nela que os pedidos são atendidos e que as funções de resposta correm.
//  A tarefa ligacao_local só arranca o servidor e o vigia.
//
//  O QUE GARANTE QUE NADA ENCRAVA
//    - O servidor nunca faz esperar outra tarefa. As rotas leem os estados por
//      cópia, e a leitura dos ficheiros abre e fecha cada pedaço sem tranca:
//      um envio lento nunca segura nada de que a gravação precise.
//    - Um cliente que deixa de receber não prende o servidor: os envios e as
//      receções têm um limite, e ao fim dele o socket fecha-se.
//    - Os sockets são poucos e contados, e o mais antigo cede o lugar a uma
//      ligação nova: ligações esquecidas pelo browser não fecham a porta.
//    - Um envio que falha não pára a rota a meio, que não o saberia fazer:
//      tudo o que ela escrever daí em diante deita-se fora, e no fim a ligação
//      corta-se em vez de terminar bem.
//
//  O QUE AINDA NÃO É
//    Os pedidos atendem-se UM DE CADA VEZ. Um descarregamento longo faz
//    esperar o pedido seguinte — nunca outra tarefa. Por isso o buffer da
//    resposta e o caminho são estáticos: só há um pedido em curso.
//
//    Só GET. O corpo dos POST — configuração, OTA, substituir ficheiro — fica
//    para quando essas rotas forem feitas.
//
//    O escritor de JSON ainda não escreve grandezas: a função grandeza fica a
//    nulo, e as grandezas simplesmente não saem.
//
//  ---------------------------------------------------------------------------
//  DUAS PRECAUÇÕES DA UNIDADE DE COMPILAÇÃO ÚNICA
//  ---------------------------------------------------------------------------
//  O http_parser, que o servidor inclui, declara HTTP_GET e HTTP_POST num enum
//  global — os mesmos nomes do MetodoHttp do tipos.h. Enquanto o cabeçalho é
//  lido, os dois nomes passam a HTTP_PARSER_GET e HTTP_PARSER_POST; depois
//  desfaz-se, e no resto do projeto HTTP_GET continua a ser o MetodoHttp.
//  Assenta em ninguém incluir o http_parser antes daqui. Se um dia alguém o
//  fizer, a compilação falha — não passa em silêncio.
//
//  O httpd_req_t não entra em assinatura nenhuma: o IDE gera os protótipos num
//  sítio onde o tipo ainda não existe. As funções recebem o pedido sem tipo, e
//  o atendedor que o servidor chama é uma lambda dentro da função que o
//  regista.
// ============================================================================

#include "tipos.h"
#include <ESPmDNS.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <strings.h>

#define HTTP_GET  HTTP_PARSER_GET
#define HTTP_POST HTTP_PARSER_POST
#include <esp_http_server.h>
#undef HTTP_GET
#undef HTTP_POST

static TaskHandle_t ligacaoLocalHandle            = nullptr;
static TaskHandle_t ligacaoLocalHandleDoServidor  = nullptr;
static httpd_handle_t ligacaoLocalServidor        = nullptr;

static bool     ligacaoLocalServidorNoAr          = false;
static bool     ligacaoLocalServicoAnunciado      = false;
static bool     ligacaoLocalServicoAceite         = false;
static uint32_t ligacaoLocalTentativasDeArranque  = 0;

// ---------------------------------------------------------------------------
//  Medidas — só quem programa as muda
// ---------------------------------------------------------------------------

//  A cadência da tarefa. Só vigia: arrancar o servidor e anunciá-lo.
static const int64_t LIGACAO_LOCAL_CADENCIA_EM_MS = 1000LL;

//  Entre duas tentativas de arranque do servidor, se a primeira falhar.
static const int64_t LIGACAO_LOCAL_ESPERA_ENTRE_TENTATIVAS_EM_MS = 5000LL;

static const uint16_t LIGACAO_LOCAL_PORTO = 80;

//  Ligações abertas ao mesmo tempo. A pilha de rede tem poucas para todos, e
//  a Base, o mDNS e a sonda também as usam.
static const uint16_t LIGACAO_LOCAL_MAXIMO_DE_LIGACOES = 4;

//  Quanto se espera por um cliente que não recebe ou não envia. É o que
//  impede um browser fechado a meio de prender o servidor.
static const uint16_t LIGACAO_LOCAL_LIMITE_EM_SEGUNDOS = 10;

//  O JSON junta-se aqui e sai aos pedaços deste tamanho. Vive em PSRAM.
static const size_t LIGACAO_LOCAL_TAMANHO_DO_BUFFER = 4096;

//  Objetos dentro de objetos. As funções de mostrar não passam de quatro.
static const uint8_t LIGACAO_LOCAL_PROFUNDIDADE_MAXIMA = 12;

//  O caminho com a consulta. O servidor recusa sozinho os mais compridos do
//  que o seu máximo, que é este.
static const size_t LIGACAO_LOCAL_TAMANHO_DO_CAMINHO = 512;

//  O cabeçalho que leva o nome do ficheiro anunciado. Os nomes dos ficheiros
//  de dados não passam dos 40 carateres; um maior corta-se.
static const size_t LIGACAO_LOCAL_TAMANHO_DO_CABECALHO_DO_FICHEIRO = 96;

// ---------------------------------------------------------------------------
//  O tipo do conteúdo de um ficheiro, pela extensão do nome anunciado
// ---------------------------------------------------------------------------
//  As rotas binárias não dizem que tipo de conteúdo levam: dizem o nome do
//  ficheiro, e a extensão é que decide. Uma extensão nova é uma linha aqui; o
//  que não estiver na tabela sai como binário genérico, que é o que um
//  ficheiro de dados é. Os textos são literais: o servidor guarda o ponteiro e
//  só o lê ao enviar.
struct LigacaoLocalTipoPorExtensao {
  const char* extensao;
  const char* tipo;
};

static const LigacaoLocalTipoPorExtensao LIGACAO_LOCAL_TIPOS_POR_EXTENSAO[] = {
    {".json", "application/json"}};

static const char* LIGACAO_LOCAL_TIPO_BINARIO = "application/octet-stream";

// ---------------------------------------------------------------------------
//  Contadores — escritos pelo servidor, lidos por quem mostra
// ---------------------------------------------------------------------------

static volatile uint32_t ligacaoLocalPedidosAtendidos     = 0;
static volatile uint32_t ligacaoLocalRespostasInterrompidas = 0;

//  O int64_t passa pelo spinlock nos dois lados: escrito pelo servidor, lido
//  pela tarefa de quem pergunta.
static portMUX_TYPE ligacaoLocalTrancaDoTempo   = portMUX_INITIALIZER_UNLOCKED;
static int64_t      ligacaoLocalUltimoPedidoEmMs = 0;

// ---------------------------------------------------------------------------
//  Buffers do pedido em curso
// ---------------------------------------------------------------------------
//  Estáticos porque só há um pedido em curso de cada vez. Se o servidor um dia
//  atender em paralelo, passam a ser de cada pedido.

static char  ligacaoLocalCaminho[LIGACAO_LOCAL_TAMANHO_DO_CAMINHO + 1];
static char* ligacaoLocalBuffer = nullptr;

// ---------------------------------------------------------------------------
//  A resposta em curso
// ---------------------------------------------------------------------------
//  É o contexto do escritor. O JSON começa pelo objeto raiz, que se abre ao
//  primeiro campo e fecha no fim; cada nível guarda se já escreveu algum
//  elemento, para saber se leva vírgula.
//
//  O CÓDIGO HTTP SÓ MUDA ANTES DE SAIR O PRIMEIRO BYTE. Um erro que chegue
//  depois disso entra no JSON como campo, e o código fica o que já foi.
//
//  O cabeçalho do ficheiro vive aqui, e não na pilha de quem o monta: o
//  servidor guarda o ponteiro e só o lê ao enviar.

struct LigacaoLocalResposta {
  httpd_req_t* pedido;
  int          codigo;
  size_t       ocupado;
  bool         comecou;        // já saíram os cabeçalhos
  bool         binario;
  bool         interrompida;   // um envio falhou, ou um erro a meio do binário
  bool         abriuRaiz;
  uint8_t      profundidade;   // 0 = dentro do objeto raiz
  bool         primeiro[LIGACAO_LOCAL_PROFUNDIDADE_MAXIMA];

  //  O ficheiro anunciado. Vazio = nenhum.
  char         cabecalhoDoFicheiro[LIGACAO_LOCAL_TAMANHO_DO_CABECALHO_DO_FICHEIRO];

  //  O tipo do conteúdo, tirado da extensão do nome anunciado. Aponta para um
  //  literal da tabela; nulo = nenhum ficheiro anunciado, e sai o binário
  //  genérico.
  const char*  tipoDoFicheiro;

  //  Guardado e ainda não enviado: os pedaços não admitem o tamanho à cabeça.
  //  >>> AQUI: quando a página quiser progresso, escrever os cabeçalhos à mão
  //      com o Content-Length e enviar sem pedaços. <<<
  int64_t      tamanhoDoFicheiro;
};

static const char* ligacaoLocalTextoDoCodigo(int codigo) {
  switch (codigo) {
    case 200: return "200 OK";
    case 400: return "400 Bad Request";
    case 403: return "403 Forbidden";
    case 404: return "404 Not Found";
    case 500: return "500 Internal Server Error";
    case 503: return "503 Service Unavailable";
    case 504: return "504 Gateway Timeout";
  }
  return (codigo >= 500) ? "500 Internal Server Error" : "400 Bad Request";
}

//  A extensão no fim do nome, sem distinguir maiúsculas. Um nome que seja só
//  a extensão não conta: não tem nome.
static const char* ligacaoLocalTipoDoNome(const char* nome) {
  const size_t comprimento = strlen(nome);
  for (const LigacaoLocalTipoPorExtensao& entrada : LIGACAO_LOCAL_TIPOS_POR_EXTENSAO) {
    const size_t n = strlen(entrada.extensao);
    if (comprimento > n && strcasecmp(nome + comprimento - n, entrada.extensao) == 0) {
      return entrada.tipo;
    }
  }
  return LIGACAO_LOCAL_TIPO_BINARIO;
}

//  Os cabeçalhos, uma vez, antes do primeiro byte. Os textos têm de viver até
//  ao envio, e por isso são literais.
static void ligacaoLocalComecar(void* contexto) {
  LigacaoLocalResposta* r = (LigacaoLocalResposta*)contexto;
  if (r->comecou) return;
  httpd_resp_set_status(r->pedido, r->binario ? "200 OK" : ligacaoLocalTextoDoCodigo(r->codigo));

  const char* tipo = "application/json; charset=utf-8";
  if (r->binario) {
    tipo = (r->tipoDoFicheiro != nullptr) ? r->tipoDoFicheiro : LIGACAO_LOCAL_TIPO_BINARIO;
  }
  httpd_resp_set_type(r->pedido, tipo);

  httpd_resp_set_hdr(r->pedido, "Cache-Control", "no-store");
  if (r->binario && r->cabecalhoDoFicheiro[0] != '\0') {
    httpd_resp_set_hdr(r->pedido, "Content-Disposition", r->cabecalhoDoFicheiro);
  }
  r->comecou = true;
}

static void ligacaoLocalEnviar(void* contexto, const char* dados, size_t quantidade) {
  LigacaoLocalResposta* r = (LigacaoLocalResposta*)contexto;
  if (r->interrompida || quantidade == 0) return;
  ligacaoLocalComecar(contexto);
  if (httpd_resp_send_chunk(r->pedido, dados, (ssize_t)quantidade) != ESP_OK) {
    r->interrompida = true;
  }
}

static void ligacaoLocalDescarregarBuffer(void* contexto) {
  LigacaoLocalResposta* r = (LigacaoLocalResposta*)contexto;
  if (r->ocupado == 0) return;
  ligacaoLocalEnviar(contexto, ligacaoLocalBuffer, r->ocupado);
  r->ocupado = 0;
}

static void ligacaoLocalPorCaracter(void* contexto, char c) {
  LigacaoLocalResposta* r = (LigacaoLocalResposta*)contexto;
  if (r->interrompida) return;
  if (r->ocupado >= LIGACAO_LOCAL_TAMANHO_DO_BUFFER) ligacaoLocalDescarregarBuffer(contexto);
  ligacaoLocalBuffer[r->ocupado++] = c;
}

static void ligacaoLocalPorTexto(void* contexto, const char* texto) {
  for (const char* p = texto; *p != '\0'; p++) ligacaoLocalPorCaracter(contexto, *p);
}

//  Um texto entre aspas, com o que o JSON obriga a escapar. O UTF-8 dos
//  rótulos passa tal como está.
static void ligacaoLocalPorTextoJson(void* contexto, const char* texto) {
  ligacaoLocalPorCaracter(contexto, '"');
  if (texto != nullptr) {
    for (const char* p = texto; *p != '\0'; p++) {
      const uint8_t c = (uint8_t)*p;
      switch (c) {
        case '"':  ligacaoLocalPorTexto(contexto, "\\\""); break;
        case '\\': ligacaoLocalPorTexto(contexto, "\\\\"); break;
        case '\n': ligacaoLocalPorTexto(contexto, "\\n");  break;
        case '\r': ligacaoLocalPorTexto(contexto, "\\r");  break;
        case '\t': ligacaoLocalPorTexto(contexto, "\\t");  break;
        default:
          if (c < 0x20) {
            char escape[8];
            snprintf(escape, sizeof(escape), "\\u%04x", (unsigned)c);
            ligacaoLocalPorTexto(contexto, escape);
          } else {
            ligacaoLocalPorCaracter(contexto, (char)c);
          }
      }
    }
  }
  ligacaoLocalPorCaracter(contexto, '"');
}

//  A vírgula, se não for o primeiro do nível, e o nome com os dois pontos.
static void ligacaoLocalAntesDoCampo(void* contexto, const char* nome) {
  LigacaoLocalResposta* r = (LigacaoLocalResposta*)contexto;
  if (!r->abriuRaiz) {
    ligacaoLocalPorCaracter(contexto, '{');
    r->abriuRaiz    = true;
    r->profundidade = 0;
    r->primeiro[0]  = true;
  }
  const uint8_t nivel = (r->profundidade < LIGACAO_LOCAL_PROFUNDIDADE_MAXIMA)
                            ? r->profundidade
                            : (uint8_t)(LIGACAO_LOCAL_PROFUNDIDADE_MAXIMA - 1);
  if (!r->primeiro[nivel]) ligacaoLocalPorCaracter(contexto, ',');
  r->primeiro[nivel] = false;
  ligacaoLocalPorTextoJson(contexto, nome != nullptr ? nome : "");
  ligacaoLocalPorCaracter(contexto, ':');
}

// ---------------------------------------------------------------------------
//  Escritor de JSON
// ---------------------------------------------------------------------------
//  O formato é desta porta de entrada; as funções de resposta não o conhecem.
//  As listas saem como objetos, porque todos os campos têm nome.

static void ligacaoLocalJsonAbrirObjeto(void* contexto, const char* nome) {
  LigacaoLocalResposta* r = (LigacaoLocalResposta*)contexto;
  if (r->binario) return;
  ligacaoLocalAntesDoCampo(contexto, nome);
  ligacaoLocalPorCaracter(contexto, '{');
  if (r->profundidade < 255) r->profundidade++;
  if (r->profundidade < LIGACAO_LOCAL_PROFUNDIDADE_MAXIMA) r->primeiro[r->profundidade] = true;
}

static void ligacaoLocalJsonFecharObjeto(void* contexto) {
  LigacaoLocalResposta* r = (LigacaoLocalResposta*)contexto;
  if (r->binario || r->profundidade == 0) return;
  ligacaoLocalPorCaracter(contexto, '}');
  r->profundidade--;
}

static void ligacaoLocalJsonAbrirLista(void* contexto, const char* nome) {
  ligacaoLocalJsonAbrirObjeto(contexto, nome);
}

static void ligacaoLocalJsonFecharLista(void* contexto) { ligacaoLocalJsonFecharObjeto(contexto); }

static void ligacaoLocalJsonCampoTexto(void* contexto, const char* nome, const char* valor) {
  LigacaoLocalResposta* r = (LigacaoLocalResposta*)contexto;
  if (r->binario) return;
  ligacaoLocalAntesDoCampo(contexto, nome);
  if (valor == nullptr) {
    ligacaoLocalPorTexto(contexto, "null");
  } else {
    ligacaoLocalPorTextoJson(contexto, valor);
  }
}

static void ligacaoLocalJsonCampoInteiro(void* contexto, const char* nome, int64_t valor) {
  LigacaoLocalResposta* r = (LigacaoLocalResposta*)contexto;
  if (r->binario) return;
  char texto[24];
  snprintf(texto, sizeof(texto), "%lld", (long long)valor);
  ligacaoLocalAntesDoCampo(contexto, nome);
  ligacaoLocalPorTexto(contexto, texto);
}

//  Um real que não é número não existe em JSON: sai null.
static void ligacaoLocalJsonCampoReal(void* contexto, const char* nome, double valor,
                                      uint8_t casas) {
  LigacaoLocalResposta* r = (LigacaoLocalResposta*)contexto;
  if (r->binario) return;
  ligacaoLocalAntesDoCampo(contexto, nome);
  if (isnan(valor) || isinf(valor)) {
    ligacaoLocalPorTexto(contexto, "null");
    return;
  }
  char texto[40];
  snprintf(texto, sizeof(texto), "%.*f", (int)casas, valor);
  ligacaoLocalPorTexto(contexto, texto);
}

static void ligacaoLocalJsonCampoBooleano(void* contexto, const char* nome, bool valor) {
  LigacaoLocalResposta* r = (LigacaoLocalResposta*)contexto;
  if (r->binario) return;
  ligacaoLocalAntesDoCampo(contexto, nome);
  ligacaoLocalPorTexto(contexto, valor ? "true" : "false");
}

//  Ausente é null, nunca zero nem texto vazio.
static void ligacaoLocalJsonCampoAusente(void* contexto, const char* nome) {
  LigacaoLocalResposta* r = (LigacaoLocalResposta*)contexto;
  if (r->binario) return;
  ligacaoLocalAntesDoCampo(contexto, nome);
  ligacaoLocalPorTexto(contexto, "null");
}

//  O nome com que o browser guarda o ficheiro. Sem a barra do início, e com
//  "_" no lugar de tudo o que pudesse partir o cabeçalho — aspas, barras,
//  carateres de controlo, e o que não for ASCII. A extensão do nome limpo dá
//  o tipo do conteúdo. Depois do primeiro byte já não há cabeçalhos a mudar,
//  e o anúncio ignora-se.
static void ligacaoLocalJsonFicheiro(void* contexto, const char* nome, int64_t tamanho) {
  LigacaoLocalResposta* r = (LigacaoLocalResposta*)contexto;
  if (r->comecou || nome == nullptr) return;

  if (nome[0] == '/') nome++;
  char limpo[LIGACAO_LOCAL_TAMANHO_DO_CABECALHO_DO_FICHEIRO];
  size_t n = 0;
  for (const char* p = nome; *p != '\0' && n + 1 < sizeof(limpo); p++) {
    const uint8_t c = (uint8_t)*p;
    const bool serve = (c > 0x20 && c < 0x7F && c != '"' && c != '\\' && c != '/');
    limpo[n++] = serve ? (char)c : '_';
  }
  limpo[n] = '\0';

  if (n > 0) {
    snprintf(r->cabecalhoDoFicheiro, sizeof(r->cabecalhoDoFicheiro),
             "attachment; filename=\"%s\"", limpo);
    r->tipoDoFicheiro = ligacaoLocalTipoDoNome(limpo);
  }
  r->tamanhoDoFicheiro = tamanho;
}

//  O binário só pode ser a resposta inteira. Bytes depois de JSON são um
//  engano da rota: a resposta corta-se, para não sair uma mistura que pareça
//  boa.
static void ligacaoLocalJsonBytes(void* contexto, const uint8_t* dados, size_t quantidade) {
  LigacaoLocalResposta* r = (LigacaoLocalResposta*)contexto;
  if (!r->binario && (r->abriuRaiz || r->ocupado > 0)) {
    r->interrompida = true;
    return;
  }
  r->binario = true;
  ligacaoLocalComecar(contexto);
  ligacaoLocalEnviar(contexto, (const char*)dados, quantidade);
}

//  Antes do primeiro byte, o erro dá o código HTTP e sai no JSON. A meio de
//  um binário não há maneira de o dizer: corta-se a ligação, e quem
//  descarrega vê a resposta incompleta em vez de um ficheiro curto que parece
//  inteiro.
static void ligacaoLocalJsonErro(void* contexto, int codigo, const char* descricao) {
  LigacaoLocalResposta* r = (LigacaoLocalResposta*)contexto;
  if (r->binario) {
    r->interrompida = true;
    return;
  }
  if (!r->comecou && r->codigo == 200) r->codigo = codigo;

  ligacaoLocalJsonAbrirObjeto(contexto, "erro");
  ligacaoLocalJsonCampoInteiro(contexto, "codigo", (int64_t)codigo);
  ligacaoLocalJsonCampoTexto(contexto, "descricao", descricao != nullptr ? descricao : "");
  ligacaoLocalJsonFecharObjeto(contexto);
}

static void ligacaoLocalMontarEscritor(Escritor& escritor, void* contexto) {
  escritor.contexto      = contexto;
  escritor.abrirObjeto   = ligacaoLocalJsonAbrirObjeto;
  escritor.fecharObjeto  = ligacaoLocalJsonFecharObjeto;
  escritor.abrirLista    = ligacaoLocalJsonAbrirLista;
  escritor.fecharLista   = ligacaoLocalJsonFecharLista;
  escritor.campoTexto    = ligacaoLocalJsonCampoTexto;
  escritor.campoInteiro  = ligacaoLocalJsonCampoInteiro;
  escritor.campoReal     = ligacaoLocalJsonCampoReal;
  escritor.campoBooleano = ligacaoLocalJsonCampoBooleano;
  escritor.campoAusente  = ligacaoLocalJsonCampoAusente;
  //  >>> AQUI: a função grandeza. Até lá as grandezas não saem pela página. <<<
  escritor.grandeza      = nullptr;
  escritor.ficheiro      = ligacaoLocalJsonFicheiro;
  escritor.bytes         = ligacaoLocalJsonBytes;
  escritor.erro          = ligacaoLocalJsonErro;
}

//  Fecha o que ficou aberto e termina a resposta. Falso se a resposta não
//  chegou inteira — e então a ligação corta-se.
static bool ligacaoLocalConcluir(void* contexto) {
  LigacaoLocalResposta* r = (LigacaoLocalResposta*)contexto;

  if (!r->binario) {
    if (!r->abriuRaiz) {
      ligacaoLocalPorCaracter(contexto, '{');
      r->abriuRaiz = true;
    }
    while (r->profundidade > 0) {
      ligacaoLocalPorCaracter(contexto, '}');
      r->profundidade--;
    }
    ligacaoLocalPorCaracter(contexto, '}');
    ligacaoLocalDescarregarBuffer(contexto);
  }

  if (r->interrompida) return false;
  ligacaoLocalComecar(contexto);
  return httpd_resp_send_chunk(r->pedido, nullptr, 0) == ESP_OK;
}

// ---------------------------------------------------------------------------
//  O pedido
// ---------------------------------------------------------------------------

//  %XX e "+" no próprio sítio. Um % sem dois algarismos fica como está.
static void ligacaoLocalDescodificar(char* texto) {
  char* escrita = texto;
  for (const char* p = texto; *p != '\0'; p++) {
    if (*p == '+') {
      *escrita++ = ' ';
      continue;
    }
    if (*p == '%') {
      const int8_t alto = tramaDigitoHexadecimal(p[1]);
      if (alto >= 0) {
        const int8_t baixo = tramaDigitoHexadecimal(p[2]);
        if (baixo >= 0) {
          *escrita++ = (char)(((uint8_t)alto << 4) | (uint8_t)baixo);
          p += 2;
          continue;
        }
      }
    }
    *escrita++ = *p;
  }
  *escrita = '\0';
}

//  A consulta, como a consola: pares nome=valor, separados por "&". Um nome
//  sem "=" ignora-se. Os textos apontam para dentro do caminho, que vive até
//  ao fim do pedido.
static void ligacaoLocalMontarPedido(char* consulta, PedidoDeRota& pedido) {
  pedido.origem             = ORIGEM_LOCAL;
  pedido.numeroDeParametros = 0;
  pedido.corpo              = nullptr;
  pedido.tamanhoDoCorpo     = 0;
  if (consulta == nullptr) return;

  char* guardado = nullptr;
  for (char* peca = strtok_r(consulta, "&", &guardado); peca != nullptr;
       peca = strtok_r(nullptr, "&", &guardado)) {
    if (pedido.numeroDeParametros >= NUMERO_MAXIMO_DE_PARAMETROS_DE_ROTA) break;
    char* igual = strchr(peca, '=');
    if (igual == nullptr) continue;
    *igual = '\0';
    ligacaoLocalDescodificar(peca);
    ligacaoLocalDescodificar(igual + 1);
    pedido.parametros[pedido.numeroDeParametros].nome  = peca;
    pedido.parametros[pedido.numeroDeParametros].valor = igual + 1;
    pedido.numeroDeParametros++;
  }
}

//  Um pedido inteiro, na tarefa do servidor. Recebe o httpd_req_t sem tipo.
static bool ligacaoLocalServirPedido(void* pedidoSemTipo) {
  httpd_req_t* pedidoHttp = (httpd_req_t*)pedidoSemTipo;

  portENTER_CRITICAL(&ligacaoLocalTrancaDoTempo);
  ligacaoLocalUltimoPedidoEmMs = agoraEmMs();
  portEXIT_CRITICAL(&ligacaoLocalTrancaDoTempo);

  snprintf(ligacaoLocalCaminho, sizeof(ligacaoLocalCaminho), "%s", pedidoHttp->uri);
  char* consulta = strchr(ligacaoLocalCaminho, '?');
  if (consulta != nullptr) *consulta++ = '\0';
  ligacaoLocalDescodificar(ligacaoLocalCaminho);

  PedidoDeRota pedido;
  ligacaoLocalMontarPedido(consulta, pedido);

  LigacaoLocalResposta resposta = {};
  resposta.pedido            = pedidoHttp;
  resposta.codigo            = 200;
  resposta.tipoDoFicheiro    = nullptr;
  resposta.tamanhoDoFicheiro = -1;

  Escritor escritor;
  ligacaoLocalMontarEscritor(escritor, &resposta);

  rotaServir(ligacaoLocalCaminho, pedido, escritor);

  const bool inteira = ligacaoLocalConcluir(&resposta);
  ligacaoLocalPedidosAtendidos = ligacaoLocalPedidosAtendidos + 1;
  if (!inteira) ligacaoLocalRespostasInterrompidas = ligacaoLocalRespostasInterrompidas + 1;
  return inteira;
}

// ---------------------------------------------------------------------------
//  O servidor
// ---------------------------------------------------------------------------
//  Escuta em todos os endereços, o que serve o AP e a STA com uma só pilha de
//  rede. Um atendedor só, para todos os caminhos: quem escolhe é a tabela de
//  rotas, e não o servidor.

static bool ligacaoLocalIniciarServidor() {
  if (ligacaoLocalBuffer == nullptr) return false;

  httpd_config_t configuracao    = HTTPD_DEFAULT_CONFIG();
  configuracao.server_port       = LIGACAO_LOCAL_PORTO;
  configuracao.stack_size        = PILHA_DA_LIGACAO_LOCAL;
  configuracao.task_priority     = PRIORIDADE_DA_LIGACAO_LOCAL;
  configuracao.core_id           = NUCLEO_DA_LIGACAO_LOCAL;
  configuracao.max_open_sockets  = LIGACAO_LOCAL_MAXIMO_DE_LIGACOES;
  configuracao.lru_purge_enable  = true;
  configuracao.recv_wait_timeout = LIGACAO_LOCAL_LIMITE_EM_SEGUNDOS;
  configuracao.send_wait_timeout = LIGACAO_LOCAL_LIMITE_EM_SEGUNDOS;
  configuracao.max_uri_handlers  = 1;
  configuracao.uri_match_fn      = httpd_uri_match_wildcard;

  httpd_handle_t servidor = nullptr;
  if (httpd_start(&servidor, &configuracao) != ESP_OK) return false;

  httpd_uri_t todos = {};
  todos.uri         = "/*";
  todos.method      = HTTP_PARSER_GET;
  todos.handler     = [](httpd_req_t* pedidoHttp) -> esp_err_t {
    //  ESP_FAIL faz o servidor fechar o socket: é assim que uma resposta
    //  incompleta chega a quem pediu como incompleta.
    return ligacaoLocalServirPedido(pedidoHttp) ? ESP_OK : ESP_FAIL;
  };
  todos.user_ctx    = nullptr;

  if (httpd_register_uri_handler(servidor, &todos) != ESP_OK) {
    httpd_stop(servidor);
    return false;
  }

  ligacaoLocalServidor         = servidor;
  ligacaoLocalHandleDoServidor = xTaskGetHandle("httpd");
  return true;
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------
//  O AP está sempre no ar, portanto o servidor arranca cedo e não volta a
//  parar. O serviço anuncia-se no mDNS quando o mDNS estiver no ar, e de novo
//  se ele cair e voltar — ao voltar, os serviços anunciados perderam-se.

static void ligacaoLocalTarefa(void* /*parametro*/) {
  int64_t ultimaTentativa = 0;
  bool    jaTentou        = false;

  for (;;) {
    EstadoRede rede = {};
    redeLer(rede);

    if (!ligacaoLocalServidorNoAr && rede.apNoAr) {
      const int64_t agora = agoraEmMs();
      if (!jaTentou || (agora - ultimaTentativa) >= LIGACAO_LOCAL_ESPERA_ENTRE_TENTATIVAS_EM_MS) {
        jaTentou        = true;
        ultimaTentativa = agora;
        ligacaoLocalTentativasDeArranque++;
        ligacaoLocalServidorNoAr = ligacaoLocalIniciarServidor();
      }
    }

    //  Uma tentativa por subida do mDNS: se for recusada, não se insiste a
    //  cada segundo, e o diagnóstico diz que não foi aceite.
    if (!rede.mdnsNoAr) {
      ligacaoLocalServicoAnunciado = false;
      ligacaoLocalServicoAceite    = false;
    } else if (ligacaoLocalServidorNoAr && !ligacaoLocalServicoAnunciado) {
      ligacaoLocalServicoAceite    = MDNS.addService("http", "tcp", LIGACAO_LOCAL_PORTO);
      ligacaoLocalServicoAnunciado = true;
    }

    vTaskDelay(pdMS_TO_TICKS(LIGACAO_LOCAL_CADENCIA_EM_MS));
  }
}

// ---------------------------------------------------------------------------
//  Diagnóstico — o que esta tarefa mostra de si
// ---------------------------------------------------------------------------
//  A pilha que interessa é a do servidor: é lá que as rotas correm.

void ligacaoLocalMostrar(Escritor& e) {
  diagnosticoDaTarefa(e, ligacaoLocalHandle, PILHA_DA_LIGACAO_LOCAL);
  escreverBooleano(e, "servidor no ar", ligacaoLocalServidorNoAr);
  escreverInteiro(e, "tentativas de arranque", (int64_t)ligacaoLocalTentativasDeArranque);
  escreverBooleano(e, "servico mdns anunciado", ligacaoLocalServicoAnunciado && ligacaoLocalServicoAceite);

  abrirObjeto(e, "servidor");
  diagnosticoDaTarefa(e, ligacaoLocalHandleDoServidor, PILHA_DA_LIGACAO_LOCAL);
  escreverInteiro(e, "porto", (int64_t)LIGACAO_LOCAL_PORTO);
  escreverInteiro(e, "pedidos atendidos", (int64_t)ligacaoLocalPedidosAtendidos);
  escreverInteiro(e, "respostas interrompidas", (int64_t)ligacaoLocalRespostasInterrompidas);

  portENTER_CRITICAL(&ligacaoLocalTrancaDoTempo);
  const int64_t ultimo = ligacaoLocalUltimoPedidoEmMs;
  portEXIT_CRITICAL(&ligacaoLocalTrancaDoTempo);

  if (ultimo == 0) {
    escreverAusente(e, "ultimo pedido ha");
  } else {
    char texto[LARGURA_DA_DURACAO];
    formatarDuracao(agoraEmMs() - ultimo, texto, sizeof(texto));
    escreverTexto(e, "ultimo pedido ha", texto);
  }
  fecharObjeto(e);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------
//  Sem buffer, o servidor não arranca, e o diagnóstico mostra-o fora do ar.

void ligacaoLocalCriar() {
  ligacaoLocalBuffer = (char*)heap_caps_malloc(LIGACAO_LOCAL_TAMANHO_DO_BUFFER,
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (ligacaoLocalBuffer == nullptr) {
    ligacaoLocalBuffer = (char*)malloc(LIGACAO_LOCAL_TAMANHO_DO_BUFFER);
  }

  xTaskCreatePinnedToCore(ligacaoLocalTarefa, "ligacao_local", PILHA_DA_LIGACAO_LOCAL,
                          nullptr, PRIORIDADE_DA_LIGACAO_LOCAL, &ligacaoLocalHandle,
                          NUCLEO_DA_LIGACAO_LOCAL);
}
