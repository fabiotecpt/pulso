// ============================================================================
//  consola.ino — Terceira porta de entrada
//
//  PAPEL
//    Lê comandos da porta série, interpreta-os e chama a função correspondente
//    com ORIGEM SÉRIE. Devolve TEXTO FORMATADO PARA LEITURA HUMANA, não JSON —
//    a informação é a mesma que as rotas servem, o formato é que difere.
//
//    É por isso que a função de resposta escreve através de um escritor: aqui
//    entrega-se-lhe um de texto alinhado, e ela não sabe a diferença.
//
//  EM PRODUÇÃO SÓ EXISTEM OS COMANDOS DECLARADOS COMO SEGUROS
//    Leitura inócua, diagnóstico, ajuda. Nada de configuração, nada de chaves,
//    nada de escrita — o acesso físico ao aparelho não pode ser porta de
//    entrada.
//
//    Em desenvolvimento estão todos disponíveis, incluindo gravar credenciais
//    e endereço da Base. A distinção está na coluna soEmDesenvolvimento da
//    tabela de rotas, e o esquecimento falha para o lado seguro.
//
//  ESCREVE   configurações em flash, SÓ EM DESENVOLVIMENTO
//
//  A AJUDA SAI DA TABELA
//    Não há lista de comandos aqui: percorre-se a tabela de rotas e mostram-se
//    as que aceitam origem série, com a linha de ajuda de cada uma. Uma rota
//    nova aparece na ajuda sem se tocar neste ficheiro.
// ============================================================================

#include "tipos.h"

//  A pilha, a prioridade e o núcleo estão no vocabulario.h, com as das outras
//  portas: as funções de mostrar e de resposta de todas as tarefas correm na
//  pilha de quem pergunta.

static TaskHandle_t consolaHandle = nullptr;

static const uint8_t CONSOLA_TAMANHO_DA_LINHA = 128;

//  OS ":" FICAM SEMPRE NA MESMA COLUNA, qualquer que seja o nível. O nome
//  indenta dois espaços por nível e é preenchido até à coluna. Mais fundo do
//  que os níveis alinhados, ou com um nome feito em execução mais comprido do
//  que o espaço, o nome corta-se com "~" e os ":" continuam no sítio.
//
//  A coluna é a maior de duas medidas:
//    - LARGURA_DO_NOME mais a indentação dos níveis que se alinham;
//    - os tempos de uma linha de log, LARGURA_DOS_TEMPOS_DO_LOG, que a rota dos
//      logs escreve como nome dentro de um objeto — daí os dois a mais.
//  As duas vêm do vocabulario.h: se uma crescer, a coluna acompanha.
static const uint8_t CONSOLA_NIVEIS_ALINHADOS = 4;
static const uint8_t CONSOLA_COLUNA_PELOS_NOMES =
    LARGURA_DO_NOME + 2 * CONSOLA_NIVEIS_ALINHADOS;
static const uint8_t CONSOLA_COLUNA_PELOS_LOGS = LARGURA_DOS_TEMPOS_DO_LOG + 2;
static const uint8_t CONSOLA_COLUNA_DOS_DOIS_PONTOS =
    (CONSOLA_COLUNA_PELOS_NOMES > CONSOLA_COLUNA_PELOS_LOGS) ? CONSOLA_COLUNA_PELOS_NOMES
                                                             : CONSOLA_COLUNA_PELOS_LOGS;

//  A largura do valor de uma grandeza, antes da idade: a de uma hora legal em
//  ISO, que é o valor mais comprido que se mostra, mais um espaço.
static const uint8_t CONSOLA_LARGURA_DO_VALOR = LARGURA_DA_HORA_LEGAL + 1;

//  A largura do nome do comando na ajuda, antes da linha de ajuda dele.
static const uint8_t CONSOLA_LARGURA_DO_COMANDO = 14;

// ---------------------------------------------------------------------------
//  Privado
// ---------------------------------------------------------------------------

static char     consolaLinha[CONSOLA_TAMANHO_DA_LINHA];
static uint8_t  consolaOcupacao          = 0;
static uint32_t consolaComandosAtendidos = 0;

// A indentação é o único estado do escritor de texto: sobe ao abrir um objeto,
// desce ao fechar. Os objetos aninham até oito níveis; daí para dentro deixa de
// indentar mais, mas continua a escrever.
struct ContextoDeTexto {
  uint8_t profundidade;
};

// Sem dependência de "%lld": o printf reduzido de algumas configurações não o
// suporta, e um totalizador em Wh não cabe em 32 bits.
static void consolaImprimirInteiro(int64_t valor) {
  char     texto[24];
  uint8_t  n = 0;
  bool     negativo = valor < 0;
  uint64_t v = negativo ? (uint64_t)(-(valor + 1)) + 1ULL : (uint64_t)valor;

  do { texto[n++] = (char)('0' + (v % 10ULL)); v /= 10ULL; } while (v != 0 && n < 23);
  if (negativo && n < 23) texto[n++] = '-';
  while (n > 0) Serial.write(texto[--n]);
}

static void consolaIndentar(void* contexto) {
  ContextoDeTexto* c = (ContextoDeTexto*)contexto;
  for (uint8_t i = 0; i < c->profundidade; i++) Serial.print(F("  "));
}

// Um nome nulo não rebenta: escreve-se como vazio. Nenhuma função de resposta o
// deve mandar — todos os campos têm nome —, mas a consola não pode cair por um
// engano de quem chama.
static void consolaNome(void* contexto, const char* nome) {
  if (nome == nullptr) nome = "";
  ContextoDeTexto* c = (ContextoDeTexto*)contexto;
  consolaIndentar(contexto);

  const size_t indentacao = 2u * c->profundidade;
  const size_t espaco     = (indentacao < CONSOLA_COLUNA_DOS_DOIS_PONTOS)
                                ? CONSOLA_COLUNA_DOS_DOIS_PONTOS - indentacao
                                : 1;
  const size_t comprimento = strlen(nome);

  if (comprimento > espaco) {
    for (size_t i = 0; i + 1 < espaco; i++) Serial.write(nome[i]);
    Serial.write('~');
  } else {
    Serial.print(nome);
    for (size_t i = comprimento; i < espaco; i++) Serial.write(' ');
  }
  Serial.print(F(": "));
}

// ---------------------------------------------------------------------------
//  Escritor de texto
// ---------------------------------------------------------------------------
//  O formato é desta porta de entrada. As funções de resposta não o conhecem.
//  Indentação por nível de objeto, e nomes alinhados numa coluna própria.

static void textoAbrirObjeto(void* contexto, const char* nome) {
  ContextoDeTexto* c = (ContextoDeTexto*)contexto;
  consolaIndentar(contexto);
  Serial.println(nome != nullptr ? nome : "");   // nulo não rebenta, como no consolaNome
  if (c->profundidade < 8) c->profundidade++;
}

static void textoFecharObjeto(void* contexto) {
  ContextoDeTexto* c = (ContextoDeTexto*)contexto;
  if (c->profundidade > 0) c->profundidade--;
  if (c->profundidade == 0) Serial.println();
}

static void textoAbrirLista(void* contexto, const char* nome) {
  textoAbrirObjeto(contexto, nome);
}

static void textoFecharLista(void* contexto) { textoFecharObjeto(contexto); }

static void textoCampoTexto(void* contexto, const char* nome, const char* valor) {
  consolaNome(contexto, nome);
  Serial.println(valor != nullptr ? valor : "");
}

static void textoCampoInteiro(void* contexto, const char* nome, int64_t valor) {
  consolaNome(contexto, nome);
  consolaImprimirInteiro(valor);
  Serial.println();
}

static void textoCampoReal(void* contexto, const char* nome, double valor,
                           uint8_t casas) {
  consolaNome(contexto, nome);
  Serial.println(valor, casas);
}

static void textoCampoBooleano(void* contexto, const char* nome, bool valor) {
  consolaNome(contexto, nome);
  Serial.println(valor ? F("sim") : F("nao"));
}

// Ausente NÃO é zero, e tem de se ver a diferença: um valor que expirou e um
// valor a zero são coisas distintas, e a apresentação não as pode confundir.
// Sai EM BRANCO — o nome e nada à frente dos dois pontos —, que não se lê como
// zero nem como valor nenhum.
static void textoCampoAusente(void* contexto, const char* nome) {
  consolaNome(contexto, nome);
  Serial.println();
}

// Uma grandeza: o valor como se lê, e a idade quando a tem. Pela chave, e não
// pelo rótulo — o rótulo é para a página e para o ecrã, e tem acentos.
//
//   tensao l1                           : 237.2 V                    ha +0000:00:00:09.542
//   periodo erse aplicavel              : cheia (3)                  ha +0000:00:00:03.583
static void textoGrandeza(void* contexto, const CampoMostrado& campo) {
  const DescritorDeCampo& d = *campo.descritor;
  consolaNome(contexto, d.chave);
  if (!campo.existe) {
    Serial.println();
    return;
  }

  char valor[48];
  switch (d.forma) {
    case FORMA_CODIGO: {
      char numero[24];
      formatarValorEscalado(campo.valor, 0, "", numero, sizeof(numero));
      snprintf(valor, sizeof(valor), "%s (%s)", campo.texto != nullptr ? campo.texto : "",
               numero);
      break;
    }
    case FORMA_TEXTO:
      snprintf(valor, sizeof(valor), "%s", campo.texto != nullptr ? campo.texto : "");
      break;
    default:
      formatarValorEscalado(campo.valor, d.casas, d.unidade, valor, sizeof(valor));
      break;
  }

  if (campo.instanteEmMs == 0) {
    Serial.println(valor);
    return;
  }

  char idade[LARGURA_DA_DURACAO];
  formatarDuracao(agoraEmMs() - campo.instanteEmMs, idade, sizeof(idade));
  Serial.print(valor);
  for (size_t i = strlen(valor); i < CONSOLA_LARGURA_DO_VALOR; i++) Serial.write(' ');
  Serial.print(F(" ha "));
  Serial.println(idade);
}

// Pela porta série não sai binário. As rotas binárias simplesmente não vêm
// declaradas como aceitando origem série, portanto isto nunca deve ser chamado.
// Se for, diz-se — calar seria pior do que o engano.
static void textoBytes(void* /*contexto*/, const uint8_t* /*dados*/, size_t n) {
  Serial.print(F("  (")); consolaImprimirInteiro((int64_t)n);
  Serial.println(F(" bytes binarios, nao servidos pela serie)"));
}

static void textoErro(void* /*contexto*/, int codigo, const char* descricao) {
  Serial.print(F("erro ")); consolaImprimirInteiro((int64_t)codigo);
  Serial.print(F(": ")); Serial.println(descricao != nullptr ? descricao : "");
}

static void consolaMontarEscritor(Escritor& escritor, void* contexto) {
  escritor.contexto      = contexto;
  escritor.abrirObjeto   = textoAbrirObjeto;
  escritor.fecharObjeto  = textoFecharObjeto;
  escritor.abrirLista    = textoAbrirLista;
  escritor.fecharLista   = textoFecharLista;
  escritor.campoTexto    = textoCampoTexto;
  escritor.campoInteiro  = textoCampoInteiro;
  escritor.campoReal     = textoCampoReal;
  escritor.campoBooleano = textoCampoBooleano;
  escritor.campoAusente  = textoCampoAusente;
  escritor.grandeza      = textoGrandeza;
  escritor.bytes         = textoBytes;
  escritor.erro          = textoErro;
}

// ---------------------------------------------------------------------------
//  Funções internas
// ---------------------------------------------------------------------------

// Lê sem bloquear. Verdadeiro quando houver linha completa.
static bool consolaLerLinha() {
  while (Serial.available() > 0) {
    char c = (char)Serial.read();

    if (c == '\r') continue;
    if (c == '\n') {
      consolaLinha[consolaOcupacao] = '\0';
      consolaOcupacao = 0;
      Serial.println();
      return true;
    }
    if (c == 8 || c == 127) {              // apagar
      if (consolaOcupacao > 0) { consolaOcupacao--; Serial.print(F("\b \b")); }
      continue;
    }
    if (consolaOcupacao < CONSOLA_TAMANHO_DA_LINHA - 1) {
      consolaLinha[consolaOcupacao++] = c;
      Serial.write(c);                     // eco, para se ver o que se escreve
    }
  }
  return false;
}

// A linha é o comando seguido de pares chave=valor. O comando é o da coluna
// própria da tabela de rotas; os pares tornam-se parâmetros do pedido.
static bool consolaInterpretar(char* linha, PedidoDeRota& pedido, char** comando) {
  pedido.origem             = ORIGEM_SERIE;
  pedido.numeroDeParametros = 0;
  pedido.corpo              = nullptr;
  pedido.tamanhoDoCorpo     = 0;

  char* guardado = nullptr;
  char* peca     = strtok_r(linha, " \t", &guardado);
  if (peca == nullptr) return false;

  *comando = peca;

  while ((peca = strtok_r(nullptr, " \t", &guardado)) != nullptr) {
    if (pedido.numeroDeParametros >= NUMERO_MAXIMO_DE_PARAMETROS_DE_ROTA) break;
    char* igual = strchr(peca, '=');
    if (igual == nullptr) continue;
    *igual = '\0';
    pedido.parametros[pedido.numeroDeParametros].nome  = peca;
    pedido.parametros[pedido.numeroDeParametros].valor = igual + 1;
    pedido.numeroDeParametros++;
  }
  return true;
}

// Uma linha da ajuda: o comando, alinhado, e o que ele faz.
static void consolaLinhaDaAjuda(const char* comando, const char* ajuda) {
  if (comando == nullptr) comando = "";
  Serial.print(F("  "));
  Serial.print(comando);
  for (size_t n = strlen(comando); n < CONSOLA_LARGURA_DO_COMANDO; n++) Serial.write(' ');
  Serial.println(ajuda != nullptr ? ajuda : "");
}

// A ajuda sai da tabela, não de uma lista aqui.
static void consolaMostrarAjuda() {
  Serial.println();
  Serial.println(F("comandos disponiveis:"));
  for (uint8_t i = 0; i < rotaQuantas(); i++) {
    const EntradaDeRota* entrada = rotaPorIndice(i);
    if (entrada == nullptr || !entrada->aceitaSerie) continue;

    consolaLinhaDaAjuda(rotaComando(entrada), entrada->ajuda);
  }
  consolaLinhaDaAjuda("ajuda", "esta lista");
  Serial.println();
}

static void consolaPrompt() { Serial.print(F("> ")); }

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void consolaTarefa(void* /*parametro*/) {
  // Não espera por nada: a porta série existe desde o arranque e é por aqui
  // que se vê o que as outras tarefas estão a fazer enquanto nascem.
  vTaskDelay(pdMS_TO_TICKS(300));
  Serial.println();
  Serial.println(F("Mostrador — consola. Escreva 'ajuda'."));
  consolaPrompt();

  for (;;) {
    if (consolaLerLinha()) {
      char*        comando = nullptr;
      PedidoDeRota pedido;

      if (consolaInterpretar(consolaLinha, pedido, &comando)) {
        consolaComandosAtendidos++;

        if (strcmp(comando, "ajuda") == 0 || strcmp(comando, "?") == 0) {
          consolaMostrarAjuda();
        } else {
          const EntradaDeRota* entrada =
              rotaProcurarPorComando(comando, ORIGEM_SERIE);

          if (entrada == nullptr) {
            Serial.print(F("comando desconhecido: "));
            Serial.println(comando);
            Serial.println(F("escreva 'ajuda'"));
          } else {
            // A travessia é a mesma das outras duas portas. Esta só muda o
            // formato de saída e a origem.
            ContextoDeTexto contexto = {0};
            Escritor        escritor;
            consolaMontarEscritor(escritor, &contexto);

            Serial.println();
            entrada->funcao(pedido, escritor);
          }
        }
      }
      consolaPrompt();
    }

    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

// ---------------------------------------------------------------------------
//  Diagnóstico — o que esta tarefa mostra de si
// ---------------------------------------------------------------------------

void consolaMostrar(Escritor& e) {
  diagnosticoDaTarefa(e, consolaHandle, PILHA_DA_CONSOLA);
  escreverInteiro(e, "comandos atendidos", (int64_t)consolaComandosAtendidos);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void consolaCriar() {
  xTaskCreatePinnedToCore(consolaTarefa, "consola", PILHA_DA_CONSOLA, nullptr,
                          PRIORIDADE_DA_CONSOLA, &consolaHandle, NUCLEO_DA_CONSOLA);
}
