// ============================================================================
//  rotas.ino — Encaminhamento
//
//  NÃO É TAREFA NEM ESTADO. É uma tabela: cada caminho, a função que responde,
//  a permissão de origem. Consultada pelas tarefas de ligação; não corre nem
//  espera.
//
//  Vive junto das funções de resposta, que leem os estados e montam o que
//  devolvem. Os NOMES das rotas ficam no vocabulario.h — a tabela não pode
//  viver lá, porque teria de conhecer todas as funções e o vocabulário deve ser
//  folha.
//
//  ---------------------------------------------------------------------------
//  O ESCRITOR
//  ---------------------------------------------------------------------------
//  A função de resposta NÃO escreve JSON nem texto: escreve através de um
//  escritor que lhe é entregue. A ligacao_local entrega-lhe um de JSON, a
//  consola entrega-lhe um de texto alinhado, e a função não sabe qual recebeu.
//
//  A informação está definida UMA VEZ, aqui. O formato é da porta de entrada.
//
//  As rotas binárias usam bytes() e simplesmente não vêm declaradas como
//  aceitando origem série — pela porta série não sai binário.
//
//  ---------------------------------------------------------------------------
//  O ESQUECIMENTO FALHA PARA O LADO SEGURO
//  ---------------------------------------------------------------------------
//  Por omissão uma rota NÃO aceita origem remota, e um comando de consola NÃO
//  existe em produção. Quem os quiser expostos tem de o declarar na tabela.
//
//  Aceitam remota apenas os estados e os logs: é precisamente esta
//  informação que permite perceber a distância porque é que um produto se está
//  a comportar mal.
//
//  As rotas de ficheiros são SÓ LOCAIS: escrever dados por túnel é poder a
//  mais. Se um dia se justificar remoto, é declará-lo aqui.
// ============================================================================

#include "tipos.h"
#include <esp_heap_caps.h>

//  Os auxiliares de escrita — escreverTexto, abrirObjeto, mostrarCampo e os
//  outros — vivem no tipos.h: é lá que o nome de cada campo se verifica em
//  compilação, e assim servem todas as tarefas da mesma maneira.

// ---------------------------------------------------------------------------
//  Formatação de durações
// ---------------------------------------------------------------------------
//  UMA duração legível escreve-se de UMA maneira em todo o produto:
//
//      ±dddd:hh:mm:ss.mmm
//
//  Está aqui pela mesma razão que o diagnosticoDaTarefa: é auxiliar de quem
//  mostra, toda a gente o usa e ninguém é dono dele. Duas formas para a mesma
//  grandeza na mesma consola confundem quem lê, e mais cedo ou mais tarde
//  divergem no arredondamento.
//
//  O SINAL SAI SEMPRE, + ou -. Um instante de uma leitura do contador pode ser
//  anterior ao arranque — a Base não reinicia quando o Mostrador reinicia —, e
//  um prazo pode já ter passado. O negativo mostra-se tal como é: num sítio
//  onde não devia aparecer, é ele que denuncia o problema. E com o sinal
//  sempre presente as colunas ficam alinhadas.
//
//  QUATRO DÍGITOS DE DIAS, com largura MÍNIMA e não fixa: passa sozinho a cinco
//  no dia em que precisar, o que só acontece ao fim de 27 anos ligado.
//
//  Recebe milissegundos. Um destino curto trunca sem rebentar; a medida certa
//  é LARGURA_DA_DURACAO.
void formatarDuracao(int64_t duracaoEmMs, char* destino, size_t tamanho) {
  if (destino == nullptr || tamanho == 0) return;

  //  O menor int64_t não tem simétrico. Nunca acontece com tempo real — são
  //  292 milhões de anos —, mas assim o "-" de baixo nunca transborda.
  if (duracaoEmMs == INT64_MIN) duracaoEmMs = INT64_MIN + 1;

  const char    sinal          = (duracaoEmMs < 0) ? '-' : '+';
  const int64_t magnitude      = (duracaoEmMs < 0) ? -duracaoEmMs : duracaoEmMs;
  const int64_t segundosTotais = magnitude / 1000LL;

  snprintf(destino, tamanho, "%c%04lld:%02d:%02d:%02d.%03d",
           sinal,
           (long long)(segundosTotais / 86400LL),
           (int)((segundosTotais / 3600LL) % 24LL),
           (int)((segundosTotais / 60LL) % 60LL),
           (int)(segundosTotais % 60LL),
           (int)(magnitude % 1000LL));
}

// ---------------------------------------------------------------------------
//  Formatação de valores com escala
// ---------------------------------------------------------------------------
//  Um valor publicado é um inteiro, e as casas dizem onde fica a vírgula: 2301
//  com uma casa e "V" escreve-se "230.1 V". Está aqui pela mesma razão do
//  formatarDuracao — é de quem mostra, e escreve-se de uma maneira só. Os
//  tradutores dos logs também podem escrever por ele: é puro.
//
//  O sinal sai só quando é negativo, como num valor medido se espera ler. A
//  unidade pode ser nula ou vazia, e aí não sai nem ela nem o espaço.
void formatarValorEscalado(int64_t valor, uint8_t casas, const char* unidade,
                           char* destino, size_t tamanho) {
  if (destino == nullptr || tamanho == 0) return;

  //  Pela mesma razão do formatarDuracao: o "-" de baixo nunca transborda.
  if (valor == INT64_MIN) valor = INT64_MIN + 1;

  const bool    negativo  = (valor < 0);
  const int64_t magnitude = negativo ? -valor : valor;
  const char*   espaco    = (unidade != nullptr && unidade[0] != '\0') ? " " : "";
  if (unidade == nullptr) unidade = "";

  if (casas == 0) {
    snprintf(destino, tamanho, "%s%lld%s%s", negativo ? "-" : "",
             (long long)magnitude, espaco, unidade);
    return;
  }

  int64_t divisor = 1;
  for (uint8_t i = 0; i < casas; i++) divisor *= 10LL;
  snprintf(destino, tamanho, "%s%lld.%0*lld%s%s", negativo ? "-" : "",
           (long long)(magnitude / divisor), (int)casas,
           (long long)(magnitude % divisor), espaco, unidade);
}

// ---------------------------------------------------------------------------
//  O que todas as tarefas mostram de si
// ---------------------------------------------------------------------------
//  Os campos que TODAS as tarefas têm, porque vêm do FreeRTOS e não do que a
//  tarefa faz: em que estado de execução está e quanta pilha lhe sobrou.
//
//  A PILHA É A MARCA DE ÁGUA — o mínimo que alguma vez teve livre desde que
//  nasceu, e não o de agora —, ao lado do total do vocabulario.h. É o número
//  que diz se uma tarefa foi mal dimensionada, e o único sítio onde isso se vê
//  antes de rebentar. Só vale depois de a tarefa ter passado pelo caso mais
//  pesado.
//
//  Uma tarefa que ainda não foi criada aparece na mesma, e diz que não foi.

static const char* nomeDoEstadoDeExecucao(eTaskState estado) {
  switch (estado) {
    case eRunning:   return "a correr";
    case eReady:     return "pronta";
    case eBlocked:   return "a dormir";
    case eSuspended: return "suspensa";
    case eDeleted:   return "terminada";
    default:         return "desconhecido";
  }
}

//  Com a pilha total da tarefa, que é o que se quer: "6432 de 8192 B".
void diagnosticoDaTarefa(Escritor& e, TaskHandle_t tarefa, uint32_t pilha) {
  if (tarefa == nullptr) {
    escreverTexto(e, "execucao", "por criar");
    return;
  }
  escreverTexto(e, "execucao", nomeDoEstadoDeExecucao(eTaskGetState(tarefa)));

  const uint32_t livre =
      (uint32_t)(uxTaskGetStackHighWaterMark(tarefa) * sizeof(StackType_t));
  char texto[32];
  snprintf(texto, sizeof(texto), "%lu de %lu B", (unsigned long)livre,
           (unsigned long)pilha);
  escreverTexto(e, "pilha minima livre", texto);
}

// ============================================================================
//  AS TAREFAS QUE SE MOSTRAM
// ============================================================================
//  Uma linha por tarefa, na mesma ordem da criação: o nome e a função de
//  mostrar. É o único sítio que as conhece todas; cada tarefa continua a não
//  conhecer nenhuma outra.
//
//  Uma tarefa nova entra aqui, na tabela de criação do mostrador.ino e no
//  vocabulario.h, com a pilha, a prioridade e o núcleo. A lista dos quatro
//  sítios está escrita lá, ao lado dessa tabela — vale a pena lê-la antes de
//  acrescentar uma linha aqui.
//
//  Falhar esta tabela não parte nada: a tarefa corre e fica invisível.
//
//  A função de cada tarefa, xxxMostrar, escreve primeiro as grandezas, com as
//  marcas da API e do ecrã, e depois os campos de diagnóstico, que só saem com
//  o filtro a zero.

static const EntradaDeTarefa TAREFAS_A_MOSTRAR[] = {
    {"logs",            logsMostrar},
    {"configuracao",    configuracaoMostrar},
    {"rede",            redeMostrar},
    {"base",            baseMostrar},
    {"relogio",         relogioMostrar},
    {"sondagem_mundo",  sondagemMundoMostrar},
    {"codec_mundo",     codecMundoMostrar},
    {"erse",            erseMostrar},
    {"agregacao_energia",  agregacaoEnergiaMostrar},
    {"agregacao_eletrica", agregacaoEletricaMostrar},
    {"armazenamento",   armazenamentoMostrar},
    {"ecra",            ecraMostrar},
    {"ligacao_local",   ligacaoLocalMostrar},
    {"ligacao_remota",  ligacaoRemotaMostrar},
    {"consola",         consolaMostrar},
    {"reiniciar",       reiniciarMostrar},
    {"ota",             otaMostrar}};

static const uint8_t NUMERO_DE_TAREFAS_A_MOSTRAR =
    sizeof(TAREFAS_A_MOSTRAR) / sizeof(TAREFAS_A_MOSTRAR[0]);

// ---------------------------------------------------------------------------
//  Funções de resposta
// ---------------------------------------------------------------------------
//  Cada uma lê os estados de que precisa e monta o que devolve. Nenhuma sabe
//  quem a chamou nem em que formato vai sair.

// --- dados ------------------------------------------------------------------

// Espaço total e livre, e cada ficheiro com o seu tamanho. O browser deduz daqui
// meses, preenchimento e mono/tri — os nomes e os cabeçalhos já dizem tudo isso.
//
// Quem sabe da flash é o armazenamento, que é o dono dela: esta função só lhe
// entrega o escritor. A flash por montar devolve erro, e não uma lista vazia
// que se confundisse com "não há ficheiros".
static void rotaFicheiros(const PedidoDeRota& /*pedido*/, Escritor& escritor) {
  armazenamentoListarFicheiros(escritor);
}

// Binário cru: n registos de uma família desde um UTC. 0xFF tal como está.
// Quantidades sempre em REGISTOS, nunca em tempo.
// >>> AQUI: pela armazenamentoLerRegistos, que já existe: atravessa os meses
//     sozinha e não lê o futuro. A forma do pedido desenha-se pelo que os
//     gráficos da página pedirem. <<<
static void rotaLer(const PedidoDeRota& /*pedido*/, Escritor& /*escritor*/) {}

// >>> AQUI: os 20 B crus do cabeçalho. <<<
static void rotaCabecalho(const PedidoDeRota& /*pedido*/, Escritor& /*escritor*/) {}

// >>> AQUI: por definir, com o anel de 10 s. <<<
static void rotaGrafico(const PedidoDeRota& /*pedido*/, Escritor& /*escritor*/) {}

// --- estados e logs --------------------------------------------------------

// O registo de eventos, do mais recente para trás.
//
//   logs                      a sessão atual, até às LOGS_MAXIMO_POR_PEDIDO
//                             mais recentes
//   logs quantos=50           as cinquenta mais recentes, de qualquer sessão
//   logs desde=100 quantos=200  da centésima à tricentésima, para trás
//   logs nivel=aviso          só avisos, falhas e eventos
//
// Com desde ou quantos deixa de se olhar à sessão: vai-se para trás pelos
// ficheiros, tão longe quanto houver. Zero é a mais recente, e a contagem faz-se
// depois de fundir as repetições, para bater com o que se vê. O nível só
// esconde: o quantos conta as entradas percorridas, mostradas ou não.
//
// QUEM PERCORRE É A logs, pela logsPercorrer: o anel e os ficheiros, já
// fundidos. Esta função não sabe onde estão as entradas, nem o que é um código
// de log ou como se escreve uma data. Recebe cada linha já formatada, em duas
// metades, e escolhe só a forma de a entregar:
//
//   série     pares nome->valor, os tempos no nome — a coluna pela qual isto
//             se lê
//   o resto   um ficheiro logs.txt, uma linha por entrada, pronto a abrir em
//             qualquer editor sem script nenhum. É o mesmo texto da consola.
//
// Uma porta sem bytes() recebe os pares, como a série.
//
// O LIMITE POR PEDIDO protege a série: trezentas linhas são uns 45 KB, perto de
// quatro segundos a 115200. Quem quiser mais pede aos bocados, ou descarrega os
// ficheiros crus.
//
//  Os buffers da linha medem-se pelo TAMANHO_DOS_TEMPOS_DO_LOG e pelo
//  TAMANHO_DO_TEXTO_DO_LOG do vocabulario.h, que são os mesmos da logs.
//
//  O LIMITE É UMA MACRO, e não uma constante como as outras, porque também
//  entra em textos — a ajuda da tabela e o erro do quantos —, e um literal só
//  se cola a outro no pré-processador. Assim o número está escrito num sítio,
//  e os textos dizem sempre o mesmo que a conta.
#define ROTAS_LOGS_MAXIMO_POR_PEDIDO   300
#define ROTAS_EM_TEXTO_(x)             #x
#define ROTAS_EM_TEXTO(x)              ROTAS_EM_TEXTO_(x)
static const uint16_t LOGS_MAXIMO_POR_PEDIDO = ROTAS_LOGS_MAXIMO_POR_PEDIDO;

static void rotaLogs(const PedidoDeRota& pedido, Escritor& escritor) {
  long       desde       = 0;
  long       quantos     = LOGS_MAXIMO_POR_PEDIDO;
  bool       soAtual     = true;
  NivelDeLog nivelMinimo = LOG_DETALHE;   // por omissão não se esconde nada

  for (uint8_t i = 0; i < pedido.numeroDeParametros; i++) {
    const char* nome  = pedido.parametros[i].nome;
    const char* valor = pedido.parametros[i].valor;
    if (valor == nullptr) continue;

    if (strcmp(nome, "desde") == 0) {
      desde   = atol(valor);
      soAtual = false;
    } else if (strcmp(nome, "quantos") == 0) {
      quantos = atol(valor);
      soAtual = false;
    } else if (strcmp(nome, "nivel") == 0) {
      if      (strcmp(valor, "detalhe") == 0) nivelMinimo = LOG_DETALHE;
      else if (strcmp(valor, "nota")    == 0) nivelMinimo = LOG_NOTA;
      else if (strcmp(valor, "aviso")   == 0) nivelMinimo = LOG_AVISO;
      else if (strcmp(valor, "falha")   == 0) nivelMinimo = LOG_FALHA;
      else if (strcmp(valor, "evento")  == 0) nivelMinimo = LOG_EVENTO;
      else {
        escreverErro(escritor, 400, "nivel: detalhe|nota|aviso|falha|evento");
        return;
      }
    }
  }

  if (desde < 0 || desde > 0xFFFF) {
    escreverErro(escritor, 400, "desde: 0 ou mais");
    return;
  }
  if (quantos < 1 || quantos > LOGS_MAXIMO_POR_PEDIDO) {
    escreverErro(escritor, 400,
                 "quantos: 1 a " ROTAS_EM_TEXTO(ROTAS_LOGS_MAXIMO_POR_PEDIDO));
    return;
  }

  //  O que o visitante precisa. Vive na pilha desta função, que só sai depois
  //  de o percurso acabar.
  struct Entrega {
    Escritor*  escritor;
    bool       emFicheiro;
    NivelDeLog nivelMinimo;
    uint16_t   escritas;
  };
  Entrega entrega;
  entrega.escritor    = &escritor;
  entrega.emFicheiro  = (pedido.origem != ORIGEM_SERIE && escritor.bytes != nullptr);
  entrega.nivelMinimo = nivelMinimo;
  entrega.escritas    = 0;

  if (entrega.emFicheiro) {
    anunciarFicheiro(escritor, "logs.txt", -1);
  } else {
    abrirObjeto(escritor, "logs");
  }

  //  Sem capturas, para servir de ponteiro de função.
  const VisitanteDeLog visitante = [](void* contexto, const MensagemDeLog& mensagem) -> bool {
    Entrega* entrega = (Entrega*)contexto;
    if (mensagem.nivel < entrega->nivelMinimo) return true;

    char tempos[TAMANHO_DOS_TEMPOS_DO_LOG];
    char texto[TAMANHO_DO_TEXTO_DO_LOG];
    logsFormatarMensagem(mensagem, tempos, sizeof(tempos), texto, sizeof(texto));

    if (entrega->emFicheiro) {
      char linha[TAMANHO_DOS_TEMPOS_DO_LOG + TAMANHO_DO_TEXTO_DO_LOG + 3];
      const int n = snprintf(linha, sizeof(linha), "%s %s\n", tempos, texto);
      if (n > 0) {
        const size_t tamanho = ((size_t)n < sizeof(linha)) ? (size_t)n : sizeof(linha) - 1;
        entrega->escritor->bytes(entrega->escritor->contexto, (const uint8_t*)linha, tamanho);
      }
    } else {
      escreverTexto(*entrega->escritor, tempos, texto);
    }
    entrega->escritas++;
    return true;
  };

  logsPercorrer((uint16_t)desde, (uint16_t)quantos, soAtual, visitante, &entrega);

  // Sem isto, um registo vazio e um filtro que não apanha nada ficavam
  // indistinguíveis de a rota não ter feito nada.
  if (entrega.escritas == 0) {
    if (entrega.emFicheiro) {
      static const char NADA[] = "sem entradas\n";
      escritor.bytes(escritor.contexto, (const uint8_t*)NADA, sizeof(NADA) - 1);
    } else {
      escreverAusente(escritor, "sem entradas");
    }
  }

  if (!entrega.emFicheiro) fecharObjeto(escritor);
}

// O estado de cada tarefa, pela função de mostrar dela.
//
//   estados                 todas as tarefas, tudo
//   estados tarefa=rede     só essa
//   estados ver=api         só as grandezas marcadas para a API, num objeto
//                           plano com a chave de cada uma
//
// Pela série vê-se TUDO por omissão; do outro lado, só o da API, e o
// diagnóstico completo pede-se com ver=tudo — é o apoio a distância.
//
// Esta função não sabe o que nenhuma tarefa vai escrever, e não muda quando
// uma tarefa passar a mostrar mais. O filtro vai no próprio escritor, e são os
// auxiliares do tipos.h que o aplicam: aqui só se escolhe.
//
// A saúde do produto — tempo ligado, arranques, memória — é o estado da
// reiniciar; a versão e a partição em uso são o da ota.
//
// O nome desconhecido devolve a lista dos válidos, tirada desta mesma tabela —
// não há segunda lista de nomes em lado nenhum.
static void rotaEstados(const PedidoDeRota& pedido, Escritor& escritor) {
  const char* pedida = nullptr;
  const char* ver    = nullptr;
  for (uint8_t i = 0; i < pedido.numeroDeParametros; i++) {
    if (strcmp(pedido.parametros[i].nome, "tarefa") == 0) pedida = pedido.parametros[i].valor;
    if (strcmp(pedido.parametros[i].nome, "ver") == 0)    ver    = pedido.parametros[i].valor;
  }
  if (pedida != nullptr && pedida[0] == '\0') pedida = nullptr;

  bool tudo = (pedido.origem == ORIGEM_SERIE);
  if (ver != nullptr) {
    if (strcmp(ver, "tudo") == 0) {
      tudo = true;
    } else if (strcmp(ver, "api") == 0) {
      tudo = false;
    } else {
      escreverErro(escritor, 400, "ver=tudo|api");
      return;
    }
  }

  const uint8_t filtroAnterior = escritor.filtro;
  if (!tudo) escritor.filtro = MOSTRAR_NA_API;

  bool achou = false;
  for (uint8_t i = 0; i < NUMERO_DE_TAREFAS_A_MOSTRAR; i++) {
    const EntradaDeTarefa& entrada = TAREFAS_A_MOSTRAR[i];
    if (pedida != nullptr && strcmp(entrada.nome, pedida) != 0) continue;
    achou = true;
    abrirObjeto(escritor, entrada.nome);
    entrada.mostrar(escritor);
    fecharObjeto(escritor);
  }

  escritor.filtro = filtroAnterior;
  if (achou) return;

  escreverErro(escritor, 404, "tarefa desconhecida");

  char   conhecidas[256];
  size_t ocupacao = 0;
  conhecidas[0] = '\0';
  for (uint8_t i = 0; i < NUMERO_DE_TAREFAS_A_MOSTRAR; i++) {
    int escritos = snprintf(conhecidas + ocupacao, sizeof(conhecidas) - ocupacao,
                            "%s%s", (i == 0 ? "" : ", "), TAREFAS_A_MOSTRAR[i].nome);
    if (escritos <= 0 || (size_t)escritos >= sizeof(conhecidas) - ocupacao) break;
    ocupacao += (size_t)escritos;
  }
  escreverTexto(escritor, "tarefas", conhecidas);
}

// --- ERSE -------------------------------------------------------------------

// A tabela dos períodos horários da ERSE, tal como está no firmware, para os
// simuladores fora do produto. Quem sabe dos dados é a erse; esta função só lhe
// entrega o escritor e a origem — é a origem que decide se o JSON sai cru
// (local, remota) ou dentro de um campo de texto (série). Ver o porquê na
// erseEnviarDados.
static void rotaErse(const PedidoDeRota& pedido, Escritor& escritor) {
  erseEnviarDados(escritor, pedido.origem);
}

// --- proxy para a Base ------------------------------------------------------

// Proxy TRANSPARENTE. Zero interpretação. Limite de tempo curto, que distingue
// "Base offline" de "comando falhou".
//
//  ESTADO DE HOJE: é o INSTRUMENTO DE BANCADA da tarefa base, não ainda o proxy
//  transparente. Faz um GET ao caminho que lhe derem e escreve o que voltou em
//  campos com nome, para se poder ler pela consola. O proxy a sério devolve
//  bytes crus por bytes(), e nessa altura deixa de aceitar origem série — ver a
//  nota no fim desta função.
//
//  Serve para exercitar a tarefa base à mão, fora do ciclo do codec_mundo:
//  pedir um caminho qualquer e ver o que a Base responde, tal e qual.
//
//  Corre na tarefa de quem chamou — consola ou ligacao_local — e é aí que
//  espera. A tarefa base não bloqueia por causa disto.

//  O corpo de um /api/data com dezasseis parâmetros são uns 4 KB, e uma linha
//  dessas na consola não se lê. Corta-se para mostrar, e diz-se que se cortou.
static const size_t PROXY_CORPO_A_MOSTRAR = 1024;

//  Quanto se espera pela tarefa base. Folgado sobre o limite dela (4 s), para
//  que um pedido que lá dentro esgotou o tempo chegue aqui como resposta com
//  código, e não como desistência sem explicação.
static const int64_t PROXY_ESPERA_MAXIMA_MS = 6000;

static void rotaProxyDaBase(const PedidoDeRota& pedido, Escritor& escritor) {
  //  O caminho vai por valor para um buffer NOSSO, e não como ponteiro para o
  //  parâmetro recebido. É a regra de posse do PedidoHttp: a caixa copia a
  //  estrutura, não o texto, e o texto tem de continuar vivo até se colher.
  //  Aqui esta função só sai depois disso, portanto a pilha dela serve.
  char caminho[48];
  snprintf(caminho, sizeof(caminho), "%s", ROTA_DA_BASE_DADOS);

  for (uint8_t i = 0; i < pedido.numeroDeParametros; i++) {
    if (strcmp(pedido.parametros[i].nome, "caminho") == 0 &&
        pedido.parametros[i].valor != nullptr &&
        pedido.parametros[i].valor[0] != '\0') {
      snprintf(caminho, sizeof(caminho), "%s", pedido.parametros[i].valor);
    }
  }

  PedidoHttp aPedir;
  aPedir.metodo         = HTTP_GET;
  aPedir.caminho        = caminho;
  aPedir.corpo          = nullptr;
  aPedir.tamanhoDoCorpo = 0;
  aPedir.limiteEmMs     = 0;   // o da tarefa

  const Bilhete bilhete = basePedir(aPedir);
  if (bilhete == BILHETE_RECUSADO) {
    escreverErro(escritor, 503, "sem lugar na caixa da base");
    return;
  }

  RespostaHttp  resposta;
  bool          chegou  = false;
  const int64_t comecou = agoraEmMs();

  while ((agoraEmMs() - comecou) < PROXY_ESPERA_MAXIMA_MS) {
    if (baseColher(bilhete, resposta)) { chegou = true; break; }
    vTaskDelay(pdMS_TO_TICKS(10));
  }

  if (!chegou) {
    //  Desistir é libertar. A tarefa base pode ainda estar a trabalhar o
    //  pedido; o lugar só se larga quando ela responder.
    baseLibertar(bilhete);
    escreverErro(escritor, 504, "a base nao devolveu a tempo");
    return;
  }

  abrirObjeto(escritor, "base");
  escreverTexto(escritor, "caminho", caminho);
  escreverInteiro(escritor, "codigo", (int64_t)resposta.codigo);
  escreverInteiro(escritor, "duracao (ms)", resposta.duracaoEmMs);
  escreverInteiro(escritor, "tamanho (B)", (int64_t)resposta.tamanho);

  if (resposta.corpo != nullptr && resposta.tamanho > 0) {
    const bool cortado = (resposta.tamanho > PROXY_CORPO_A_MOSTRAR);
    escreverBooleano(escritor, "cortado", cortado);

    if (cortado) {
      char amostra[PROXY_CORPO_A_MOSTRAR + 1];
      memcpy(amostra, resposta.corpo, PROXY_CORPO_A_MOSTRAR);
      amostra[PROXY_CORPO_A_MOSTRAR] = '\0';
      escreverTexto(escritor, "corpo", amostra);
    } else {
      escreverTexto(escritor, "corpo", resposta.corpo);
    }
  } else {
    escreverAusente(escritor, "corpo");
  }
  fecharObjeto(escritor);

  //  O corpo vive na PSRAM da tarefa base, e o lugar fica ocupado até aqui. Ler
  //  primeiro, libertar depois — por esta ordem, sempre.
  baseLibertar(bilhete);
}

// >>> AQUI: quando isto passar a ser o proxy transparente, o corpo sai por
//     bytes() em vez de campos com nome, o método vem de quem pede, e a linha
//     da tabela perde o comando de consola e o aceitaSerie — pela porta série
//     não sai binário. <<<

// --- ficheiros --------------------------------------------------------------

// O ficheiro inteiro e cru, por pedaços:
//
//   /descarregar?nome=energia-2026-10.bin
//
// Só ficheiros de dados, as quarentenas deles e os ficheiros dos logs. Quem o
// garante é o armazenamento; esta função confere-o antes só para dar o erro
// certo.
//
// O TAMANHO FIXA-SE NO PRIMEIRO PEDAÇO. O mês corrente cresce enquanto se
// descarrega, e quem descarrega recebe o ficheiro como estava ao começar. É
// esse tamanho, com o nome, que se anuncia antes dos bytes.
//
// Um erro antes do primeiro pedaço sai como resposta de erro. A meio já não
// pode: o escritor corta a resposta, e quem descarrega vê-a incompleta em vez
// de receber um ficheiro curto como se fosse inteiro.
//
// O pedaço vive em PSRAM e só durante o pedido.
static const size_t DESCARREGAR_TAMANHO_DO_PEDACO = 16384;

static void rotaDescarregar(const PedidoDeRota& pedido, Escritor& escritor) {
  if (escritor.bytes == nullptr) {
    escreverErro(escritor, 400, "esta porta nao serve binario");
    return;
  }

  const char* nome = nullptr;
  for (uint8_t i = 0; i < pedido.numeroDeParametros; i++) {
    if (strcmp(pedido.parametros[i].nome, "nome") == 0) nome = pedido.parametros[i].valor;
  }
  if (nome == nullptr || nome[0] == '\0') {
    escreverErro(escritor, 400, "falta nome=ficheiro");
    return;
  }
  if (!armazenamentoEFicheiroDeDados(nome)) {
    escreverErro(escritor, 403, "so ficheiros de dados e de logs");
    return;
  }

  uint8_t* pedaco = (uint8_t*)heap_caps_malloc(DESCARREGAR_TAMANHO_DO_PEDACO,
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (pedaco == nullptr) {
    escreverErro(escritor, 503, "sem memoria para o pedaco");
    return;
  }

  bool     primeiro     = true;
  uint32_t deslocamento = 0;
  uint32_t tamanho      = 0;

  while (primeiro || deslocamento < tamanho) {
    size_t   lidos        = 0;
    uint32_t tamanhoAgora = 0;
    const bool leu = armazenamentoLerPedaco(nome, deslocamento, pedaco,
                                            DESCARREGAR_TAMANHO_DO_PEDACO, lidos, tamanhoAgora);
    if (!leu) {
      if (primeiro) {
        escreverErro(escritor, 404, "ficheiro inexistente, ou flash por montar");
      } else {
        escreverErro(escritor, 500, "leitura falhou a meio");
      }
      break;
    }

    if (primeiro) {
      tamanho  = tamanhoAgora;
      primeiro = false;
      anunciarFicheiro(escritor, nome, (int64_t)tamanho);
    }

    //  O que cresceu depois do primeiro pedaço não se envia.
    const uint32_t emFalta = tamanho - deslocamento;
    if (lidos > emFalta) lidos = emFalta;

    if (lidos == 0) {
      if (deslocamento < tamanho) {
        escreverErro(escritor, 500, "o ficheiro encolheu a meio");
      } else {
        //  Ficheiro vazio: diz-se na mesma que a resposta é binária.
        escritor.bytes(escritor.contexto, pedaco, 0);
      }
      break;
    }

    escritor.bytes(escritor.contexto, pedaco, lidos);
    deslocamento += (uint32_t)lidos;
  }

  heap_caps_free(pedaco);
}

// Para corrigir um ficheiro mal gravado, ou carregar histórico convertido dos
// dados da E-Redes.
// >>> AQUI: escrever por nome temporário e trocar no fim, para que a escrita
//     do armazenamento nunca apanhe um ficheiro a meio de ser trocado. <<<
static void rotaSubstituirFicheiro(const PedidoDeRota& /*pedido*/,
                                   Escritor& /*escritor*/) {}

// --- ações ------------------------------------------------------------------

// A leitura e a gravação da configuração NÃO têm função aqui: vivem no
// configuracao.ino, ao lado da tabela que define os parâmetros. É a mesma razão
// que põe as funções de diagnóstico dentro de cada tarefa — quem sabe do
// assunto responde por ele, e este ficheiro continua a não conhecer um único
// nome de parâmetro. A tabela em baixo aponta para configuracaoRotaLer e
// configuracaoRotaGravar.

// Âmbitos rede / configuracao / total. Esta função SÓ traduz o nome que veio de
// fora: o executor de cada âmbito é o mesmo que o botão físico usa, e vive na
// configuracao. Um âmbito, um executor.
//
// >>> AQUI: a especificação exige password nos âmbitos configuracao e total.
//     Fica por pôr até o esquema de autenticação estar decidido — e até lá esta
//     rota só existe em desenvolvimento, ver a tabela. <<<
static void rotaRepor(const PedidoDeRota& pedido, Escritor& escritor) {
  const char* nomeDoAmbito = nullptr;
  for (uint8_t i = 0; i < pedido.numeroDeParametros; i++) {
    if (strcmp(pedido.parametros[i].nome, "ambito") == 0) {
      nomeDoAmbito = pedido.parametros[i].valor;
    }
  }
  if (nomeDoAmbito == nullptr) {
    escreverErro(escritor, 400, "falta ambito=rede|configuracao|total");
    return;
  }

  AmbitoDeReposicao ambito = REPOR_NADA;
  if      (strcmp(nomeDoAmbito, "rede") == 0)        ambito = REPOR_REDE;
  else if (strcmp(nomeDoAmbito, "configuracao") == 0) ambito = REPOR_CONFIGURACAO;
  else if (strcmp(nomeDoAmbito, "total") == 0)       ambito = REPOR_TUDO;
  else {
    escreverErro(escritor, 400, "ambito desconhecido");
    return;
  }

  // Responde-se PRIMEIRO: a reposição marca e reinicia, e uma resposta que
  // saísse depois disso não chegava a sair.
  abrirObjeto(escritor, "repor");
  escreverTexto(escritor, "ambito", nomeDoAmbito);
  escreverTexto(escritor, "nota", "a reiniciar para aplicar");
  fecharObjeto(escritor);

  configuracaoRepor(ambito);
}

// Entrega à tarefa reiniciar e devolve de imediato. Quem reinicia é ela; esta
// função não espera nem sabe quanto tempo aquilo demora.
//
// EXIGE autorizado=1, no mesmo molde do repor ambito=. Reiniciar um produto em
// serviço interrompe a recolha e deita fora o que ainda não se gravou. Uma
// palavra escrita a mais na consola não pode ter esse efeito, e a
// tabela dá a este comando origem série E origem local, portanto o dedo
// enganado é um cenário real e não uma hipótese.
//
// O MOTIVO SAI DA ORIGEM e não de um parâmetro: quem pede não tem de o
// declarar, e declarado podia ser mentira. É o que faz o arranque seguinte
// dizer "reinicio anterior: consola" em vez de um genérico.
//
// RESPONDE-SE PRIMEIRO, como no repor. A tarefa reiniciar tem prioridade 5 e
// pode cortar isto a meio da linha se a resposta vier depois; o prazo de
// cortesia dela é a outra metade da mesma precaução.
static void rotaReiniciar(const PedidoDeRota& pedido, Escritor& escritor) {
  const char* autorizacao = nullptr;
  for (uint8_t i = 0; i < pedido.numeroDeParametros; i++) {
    if (strcmp(pedido.parametros[i].nome, "autorizado") == 0) {
      autorizacao = pedido.parametros[i].valor;
    }
  }

  if (autorizacao == nullptr || strcmp(autorizacao, "1") != 0) {
    escreverErro(escritor, 400, "falta autorizado=1");
    return;
  }

  const MotivoDoReinicio motivo =
      (pedido.origem == ORIGEM_SERIE) ? REINICIO_POR_CONSOLA : REINICIO_POR_ROTA;

  abrirObjeto(escritor, "reiniciar");
  escreverTexto(escritor, "motivo", reiniciarNomeDoMotivo((uint8_t)motivo));
  escreverTexto(escritor, "nota", "a reiniciar");
  fecharObjeto(escritor);

  pedirReinicio(motivo);
}

// >>> AQUI: entregar a tarefa ota. O corpo é fluxo, não cabe em RAM. <<<
static void rotaOta(const PedidoDeRota& /*pedido*/, Escritor& /*escritor*/) {}

// --- página -----------------------------------------------------------------

// Servida COMPRIMIDA, sem descomprimir e sem gastar RAM. Firmware e página são
// a mesma coisa, atualizados no mesmo ato.
// >>> AQUI. <<<
static void rotaPagina(const PedidoDeRota& /*pedido*/, Escritor& /*escritor*/) {}

// ============================================================================
//  A TABELA
// ============================================================================
//  caminho | comando | função | remota | série | só em desenvolvimento | ajuda

static const EntradaDeRota ROTAS[] = {
    // dados
    {ROTA_FICHEIROS,           "ficheiros",   rotaFicheiros,          false, true,  false, "lista os ficheiros e o espaco da flash"},
    {ROTA_LER,                 nullptr,       rotaLer,                false, false, false, nullptr},
    {ROTA_CABECALHO,           nullptr,       rotaCabecalho,          false, false, false, nullptr},
    {ROTA_GRAFICO,             nullptr,       rotaGrafico,            false, false, false, nullptr},

    // estados e logs — os únicos que aceitam origem remota
    {ROTA_ESTADOS,             "estados",     rotaEstados,            true,  true,  false, "o estado de cada tarefa (tarefa=nome filtra, ver=tudo|api)"},
    {ROTA_LOGS,                "logs",        rotaLogs,               true,  true,  false, "registo de eventos: sessao atual; desde=N quantos=N (ate " ROTAS_EM_TEXTO(ROTAS_LOGS_MAXIMO_POR_PEDIDO) ") vai mais atras; nivel=detalhe|nota|aviso|falha|evento"},

    // ERSE
    {ROTA_ERSE,                "erse",        rotaErse,               false, true,  false, "periodos horarios da ERSE (versao e tabela)"},

    // configuração — a leitura é inócua e não traz segredos. Remota fica a
    // falso porque isto mostra o SSID da casa, o IP da Base e os preços do
    // cliente: é um booleano a mudar se o apoio remoto o justificar.
    {ROTA_CONFIGURAR_LER,      "config",      configuracaoRotaLer,    false, true,  false, "parametros em vigor (esquema=1 traz tipos e limites)"},

    // proxy — hoje é o instrumento de bancada da tarefa base, e por isso serve
    // a série e está marcado como só em desenvolvimento. Quando passar a proxy
    // transparente perde as duas coisas: binário não sai pela porta série.
    {ROTA_PROXY_DA_BASE,       "base",        rotaProxyDaBase,        false, true,  true,  "fala com a base: base caminho=/api/data"},

    // ficheiros — só locais
    {ROTA_DESCARREGAR,         nullptr,       rotaDescarregar,        false, false, false, nullptr},
    {ROTA_SUBSTITUIR_FICHEIRO, nullptr,       rotaSubstituirFicheiro, false, false, false, nullptr},

    // ações
    {ROTA_CONFIGURAR,          "configurar",  configuracaoRotaGravar, false, true,  true,  "grava configuracao: configurar chave=valor"},
    {ROTA_REPOR,               "repor",       rotaRepor,              false, true,  true,  "repoe: repor ambito=rede|configuracao|total"},
    {ROTA_REINICIAR,           "reiniciar",   rotaReiniciar,          false, true,  false, "reinicia o produto: reiniciar autorizado=1"},
    {ROTA_OTA,                 nullptr,       rotaOta,                false, false, false, nullptr},

    // página
    {ROTA_PAGINA,              nullptr,       rotaPagina,             false, false, false, nullptr}};

static const uint8_t NUMERO_DE_ROTAS = sizeof(ROTAS) / sizeof(ROTAS[0]);

// ---------------------------------------------------------------------------
//  A travessia
// ---------------------------------------------------------------------------
//  As três portas de entrada fazem sempre isto e nunca sabem o que estão a
//  servir: recebem, procuram o caminho, chamam a função com a origem, devolvem
//  o que sair.

const EntradaDeRota* rotaProcurar(const char* caminho, Origem origem) {
  for (uint8_t i = 0; i < NUMERO_DE_ROTAS; i++) {
    const EntradaDeRota& entrada = ROTAS[i];
    if (strcmp(entrada.caminho, caminho) != 0) continue;

    // >>> AQUI: em produção, recusar as marcadas soEmDesenvolvimento. <<<

    if (origem == ORIGEM_REMOTA && !entrada.aceitaRemota) return nullptr;
    if (origem == ORIGEM_SERIE  && !entrada.aceitaSerie)  return nullptr;
    return &entrada;
  }
  return nullptr;
}

void rotaServir(const char* caminho, const PedidoDeRota& pedido, Escritor& escritor) {
  const EntradaDeRota* entrada = rotaProcurar(caminho, pedido.origem);
  if (entrada == nullptr) {
    escreverErro(escritor, 404, "rota inexistente ou nao permitida nesta origem");
    return;
  }
  entrada->funcao(pedido, escritor);
}

// Para a ajuda da consola.
const EntradaDeRota* rotaPorIndice(uint8_t indice) {
  return (indice < NUMERO_DE_ROTAS) ? &ROTAS[indice] : nullptr;
}

// O comando da consola é uma COLUNA da tabela, não o último segmento do
// caminho. Continua a não haver segunda lista de nomes — sai da mesma tabela,
// da linha ao lado da função e das permissões. Deduzi-lo do caminho parecia
// mais económico até haver duas rotas para o mesmo assunto: /api/config e
// /config acabam no mesmo segmento, e a segunda ficava inalcançável em
// silêncio.
//
// nullptr significa que a consola não serve esta rota. Devolve-se "" para que
// nenhuma comparação bata certo por acidente.
const char* rotaComando(const EntradaDeRota* entrada) {
  if (entrada == nullptr || entrada->comando == nullptr) return "";
  return entrada->comando;
}

const EntradaDeRota* rotaProcurarPorComando(const char* comando, Origem origem) {
  if (comando == nullptr || comando[0] == '\0') return nullptr;
  for (uint8_t i = 0; i < NUMERO_DE_ROTAS; i++) {
    if (ROTAS[i].comando == nullptr) continue;
    if (strcmp(ROTAS[i].comando, comando) != 0) continue;
    if (origem == ORIGEM_REMOTA && !ROTAS[i].aceitaRemota) return nullptr;
    if (origem == ORIGEM_SERIE  && !ROTAS[i].aceitaSerie)  return nullptr;
    return &ROTAS[i];
  }
  return nullptr;
}

uint8_t rotaQuantas() { return NUMERO_DE_ROTAS; }
