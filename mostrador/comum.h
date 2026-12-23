// ============================================================================
//  comum.h — Infraestrutura partilhada
//  Contador Inteligente · Mostrador ESP32-S3
//
//  O que mais do que uma tarefa usa, e mais nada:
//    - a base de tempo, agoraEmMs();
//    - os dois mecanismos entre tarefas: Estado<T> e CaixaDePedidos<>;
//    - a infraestrutura dos dados: canais, tipos, opções, restrições,
//      propriedades, a linha da tabela descritiva e o registo das tarefas.
//
//  O que só uma tarefa usa vive no .h dessa tarefa. Nomes e números vivem no
//  vocabulario.h.
//
//  A LINHA DADO E AS LISTAS DE DADOS estão explicadas na documentação geral (65). Aqui
//  fica o que é preciso para as ler: os tipos que a coluna tipo aceita, as
//  propriedades com os seus valores por omissão, e as restrições.
// ============================================================================

#pragma once

#include <Arduino.h>

//  INTEIROS DE 64 BITS no ArduinoJson, declarados e não presumidos. O valor
//  tem de vir ANTES do #include, e só pega se ninguém incluir a biblioteca
//  antes deste ficheiro — por isso todos os ficheiros começam por este.
#ifndef ARDUINOJSON_USE_LONG_LONG
#define ARDUINOJSON_USE_LONG_LONG 1
#endif
#include <ArduinoJson.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

#include <esp_timer.h>
#include <esp_heap_caps.h>

#include <new>
#include <stddef.h>
#include <string.h>
#include <type_traits>

#include "vocabulario.h"

// ============================================================================
//  A BASE DE TEMPO
// ============================================================================
//  O millis() devolve 32 bits e dá a volta ao fim de 49,7 dias. O agoraEmMs()
//  é a mesma fonte, com sinal e 64 bits: chega para 292 milhões de anos. O
//  millis() não se usa em lado nenhum do projeto.
//
//  A REGRA: TODO O TEMPO É int64_t. Instantes, durações, prazos, esperas, UTC,
//  constantes de tempo, parâmetros de funções. As constantes em contas de
//  tempo levam o sufixo LL, nunca ULL nem UL: um ULL converte a conta inteira
//  para sem sinal, e um negativo vira um número gigante sem aviso.
//
//  As exceções convertem-se só no ponto de chamada: argumentos de APIs de
//  terceiros que pedem outro tipo, e o valor dos logs, que é int32_t.
//
//  TEMPO PARTILHADO FORA DE UM Estado<T>: num núcleo de 32 bits ler um int64_t
//  são duas instruções, e entre elas o outro núcleo pode escrever. Uma
//  variável de tempo escrita por uma tarefa e lida por outra fora de uma
//  tranca lê-se e escreve-se sob um spinlock (portENTER_CRITICAL), dos dois
//  lados, só para copiar.
inline int64_t agoraEmMs() {
  return esp_timer_get_time() / 1000LL;
}

// ============================================================================
//  MECANISMO 1 — Estados
// ============================================================================
//  Dados que uma tarefa escreve e outras leem. Ninguém notifica ninguém: quem
//  precisa de saber, lê.
//
//    - publicação atómica: o produtor monta o conjunto completo à parte e
//      publica de uma vez. Um leitor nunca apanha metade novo e metade velho.
//    - o leitor copia e larga: nunca trabalha com a tranca na mão.
//
//  A instância vive no .cpp da tarefa que ESCREVE o estado, sempre privada.
//  iniciar() chama-se no setup(), pelo Iniciar() da tarefa, antes de qualquer
//  tarefa começar a correr.
//  Um objeto na PSRAM, e sem ela na interna, construído no lugar. Para os
//  estados grandes (documentação geral, 65). Chama-se na inicialização
//  estática: a PSRAM já está no heap antes dos construtores
//  (CONFIG_SPIRAM_BOOT_INIT). Sem memória nenhuma não há produto: aborta.
template <typename T>
T& reservarNaPsram() {
  void* memoria = heap_caps_calloc(1, sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (memoria == nullptr) memoria = heap_caps_calloc(1, sizeof(T), MALLOC_CAP_8BIT);
  if (memoria == nullptr) abort();
  return *new (memoria) T();
}

//  NA_PSRAM: a cópia publicada vive na PSRAM (documentação geral, 65).
template <typename T, bool NA_PSRAM = false>
class Estado {
 public:
  void iniciar() {
    if (tranca == nullptr) tranca = xSemaphoreCreateMutex();
  }

  void publicar(const T& novo) {
    if (tranca == nullptr) return;
    if (xSemaphoreTake(tranca, portMAX_DELAY) == pdTRUE) {
      guardado() = novo;
      xSemaphoreGive(tranca);
    }
  }

  void ler(T& destino) {
    if (tranca == nullptr) return;
    if (xSemaphoreTake(tranca, portMAX_DELAY) == pdTRUE) {
      destino = guardado();
      xSemaphoreGive(tranca);
    }
  }

  //  Para quem só quer PARTE do estado: a função recebe o valor dentro da
  //  tranca e copia o que lhe interessa, e mais nada. Enquanto a tranca for
  //  nula a função não é chamada.
  template <typename F>
  void consultar(F funcao) {
    if (tranca == nullptr) return;
    if (xSemaphoreTake(tranca, portMAX_DELAY) == pdTRUE) {
      funcao(static_cast<const T&>(guardado()));
      xSemaphoreGive(tranca);
    }
  }

 private:
  struct NaPsram {
    T& valor = reservarNaPsram<T>();
  };
  struct NaInterna {
    T valor{};
  };
  T& guardado() { return lugar.valor; }

  std::conditional_t<NA_PSRAM, NaPsram, NaInterna> lugar;
  SemaphoreHandle_t                                 tranca = nullptr;
};

// ============================================================================
//  MECANISMO 2 — Funções assíncronas entre tarefas
// ============================================================================
//  Uma chamada entrega o pedido e devolve de imediato; outra vai buscar o
//  resultado quando existir. Nunca se espera dentro da chamada. Os pedidos em
//  voo ficam guardados DENTRO da tarefa chamada.
typedef uint32_t Bilhete;

static const Bilhete BILHETE_RECUSADO = 0;   // caixa cheia

template <typename P, typename R, uint8_t N>
class CaixaDePedidos {
 public:
  void iniciar() {
    if (tranca != nullptr) return;
    tranca  = xSemaphoreCreateMutex();
    entrada = xQueueCreate(N, sizeof(uint8_t));
    for (uint8_t i = 0; i < N; i++) lugares[i] = Lugar();
  }

  // --- lado de quem chama --------------------------------------------------

  //  Ocupa um lugar, deixa o pedido na fila e devolve de imediato.
  Bilhete pedir(const P& pedido) {
    if (tranca == nullptr) return BILHETE_RECUSADO;
    Bilhete bilhete = BILHETE_RECUSADO;
    uint8_t indice  = 0;

    if (xSemaphoreTake(tranca, portMAX_DELAY) != pdTRUE) return BILHETE_RECUSADO;
    for (uint8_t i = 0; i < N; i++) {
      if (lugares[i].situacao == LIVRE) {
        proximoBilhete = (proximoBilhete == 0xFFFFFFFFUL) ? 1 : proximoBilhete + 1;
        lugares[i].bilhete  = proximoBilhete;
        lugares[i].situacao = EM_VOO;
        lugares[i].pedido   = pedido;
        bilhete = proximoBilhete;
        indice  = i;
        break;
      }
    }
    xSemaphoreGive(tranca);

    if (bilhete == BILHETE_RECUSADO) return BILHETE_RECUSADO;
    if (xQueueSend(entrada, &indice, 0) != pdTRUE) {
      libertar(bilhete);
      return BILHETE_RECUSADO;
    }
    return bilhete;
  }

  //  Falso enquanto o resultado não existir. Nunca bloqueia.
  bool colher(Bilhete bilhete, R& destino, bool libertarLugar = true) {
    if (tranca == nullptr || bilhete == BILHETE_RECUSADO) return false;
    bool pronto = false;
    if (xSemaphoreTake(tranca, portMAX_DELAY) != pdTRUE) return false;
    for (uint8_t i = 0; i < N; i++) {
      if (lugares[i].bilhete == bilhete && lugares[i].situacao == RESPONDIDO) {
        destino = lugares[i].resposta;
        if (libertarLugar) lugares[i] = Lugar();
        pronto = true;
        break;
      }
    }
    xSemaphoreGive(tranca);
    return pronto;
  }

  //  Obrigatório depois de colher, e também para desistir. Um lugar ainda
  //  EM_VOO não se liberta aqui — marca-se, e quem serve larga-o.
  void libertar(Bilhete bilhete) {
    if (tranca == nullptr || bilhete == BILHETE_RECUSADO) return;
    if (xSemaphoreTake(tranca, portMAX_DELAY) != pdTRUE) return;
    for (uint8_t i = 0; i < N; i++) {
      if (lugares[i].bilhete != bilhete) continue;
      if (lugares[i].situacao == EM_VOO) {
        lugares[i].situacao = ABANDONADO;
      } else {
        lugares[i] = Lugar();
      }
    }
    xSemaphoreGive(tranca);
  }

  // --- lado de quem serve --------------------------------------------------

  bool receber(P& pedido, uint8_t& indiceDoLugar, TickType_t espera) {
    if (tranca == nullptr) return false;
    uint8_t indice = 0;
    if (xQueueReceive(entrada, &indice, espera) != pdTRUE) return false;
    if (xSemaphoreTake(tranca, portMAX_DELAY) != pdTRUE) return false;
    pedido        = lugares[indice].pedido;
    indiceDoLugar = indice;
    xSemaphoreGive(tranca);
    return true;
  }

  R& respostaDoLugar(uint8_t indiceDoLugar) { return lugares[indiceDoLugar].resposta; }

  void responder(uint8_t indiceDoLugar, const R& resposta) {
    if (tranca == nullptr) return;
    if (xSemaphoreTake(tranca, portMAX_DELAY) != pdTRUE) return;
    if (lugares[indiceDoLugar].situacao == ABANDONADO) {
      lugares[indiceDoLugar] = Lugar();
    } else {
      lugares[indiceDoLugar].resposta         = resposta;
      lugares[indiceDoLugar].situacao         = RESPONDIDO;
      lugares[indiceDoLugar].millisDaResposta = agoraEmMs();
    }
    xSemaphoreGive(tranca);
  }

  void marcarRespondido(uint8_t indiceDoLugar) {
    if (tranca == nullptr) return;
    if (xSemaphoreTake(tranca, portMAX_DELAY) != pdTRUE) return;
    if (lugares[indiceDoLugar].situacao == ABANDONADO) {
      lugares[indiceDoLugar] = Lugar();
    } else {
      lugares[indiceDoLugar].situacao         = RESPONDIDO;
      lugares[indiceDoLugar].millisDaResposta = agoraEmMs();
    }
    xSemaphoreGive(tranca);
  }

  //  Um resultado que ninguém colhe fica a ocupar lugar para sempre. Só
  //  caducam lugares RESPONDIDO.
  void caducar(int64_t idadeMaximaEmMs) {
    if (tranca == nullptr) return;
    if (xSemaphoreTake(tranca, portMAX_DELAY) != pdTRUE) return;
    const int64_t agora = agoraEmMs();
    for (uint8_t i = 0; i < N; i++) {
      if (lugares[i].situacao != RESPONDIDO) continue;
      if ((agora - lugares[i].millisDaResposta) >= idadeMaximaEmMs) lugares[i] = Lugar();
    }
    xSemaphoreGive(tranca);
  }

 private:
  //  ABANDONADO fecha uma corrida real: se um lugar EM_VOO fosse libertado
  //  enquanto quem serve ainda o trabalha, um pedir() seguinte reocupava o
  //  índice e a resposta velha caía por cima do pedido novo.
  enum Situacao : uint8_t { LIVRE = 0, EM_VOO = 1, RESPONDIDO = 2, ABANDONADO = 3 };

  struct Lugar {
    Bilhete  bilhete          = BILHETE_RECUSADO;
    Situacao situacao         = LIVRE;
    int64_t  millisDaResposta = 0;
    P        pedido{};
    R        resposta{};
  };

  Lugar             lugares[N];
  QueueHandle_t     entrada        = nullptr;
  SemaphoreHandle_t tranca         = nullptr;
  Bilhete           proximoBilhete = 0;
};

//  A marca de água da pilha da tarefa que chama: o mínimo que alguma vez
//  teve livre, em bytes. É o dado pilhaMinimaLivre de todas as tarefas.
inline uint32_t pilhaMinimaLivreDestaTarefa() {
  return (uint32_t)(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t));
}

// ============================================================================
//  A REPOSIÇÃO — os âmbitos
// ============================================================================
//  O que uma reposição apaga, cumulativo de cima para baixo. A mesma escada
//  serve o botão físico e a consola. Cada dado gravado diz, na propriedade
//  ambito, o âmbito MAIS ESTREITO que o repõe.
enum AmbitoDeReposicao : uint8_t {
  REPOR_NADA         = 0,
  REPOR_REDE         = 1,   // os dados com ambito REPOR_REDE
  REPOR_CONFIGURACAO = 2,   // todos os dados gravados
  REPOR_TUDO         = 3    // a flash formatada
};

// ============================================================================
//  OS DADOS — canais
// ============================================================================
//  Por onde um dado pode ser lido (propriedade leitura) ou escrito
//  (propriedade escrita). Combinam-se com |. Um canal novo é mais um bit, e
//  começa sem nenhum dado.
static constexpr uint8_t SERIE       = 1u << 0;   // a consola
static constexpr uint8_t API_LOCAL   = 1u << 1;   // a ligacao_local
static constexpr uint8_t API_EXTERNA = 1u << 2;   // a ligacao_remota (o túnel)
static constexpr uint8_t CFG_LOCAL   = 1u << 3;   // a página de configuração, localmente
static constexpr uint8_t CFG_REMOTA  = 1u << 4;   // a página de configuração, pelo túnel
static constexpr uint8_t ECRA        = 1u << 5;   // o ecrã; só leitura
//  Nenhuma porta o usa: é a própria dona a gravar um parâmetro que ela gera
//  (a chave do túnel, que ninguém escreve à mão). Só faz sentido na .escrita.
static constexpr uint8_t INTERNO     = 1u << 6;

//  As combinações que quase todos os dados usam.
static constexpr uint8_t CANAIS_DE_CONSULTA     = SERIE | API_LOCAL | API_EXTERNA;
static constexpr uint8_t CANAIS_DE_CONFIGURACAO = SERIE | CFG_LOCAL;
//  Onde um parâmetro se lê: onde se configura, e também no /api/estados, para
//  o estado de uma tarefa trazer os parâmetros que a governam. A escrita fica
//  nos CANAIS_DE_CONFIGURACAO. O túnel fica de fora: a configuração por lá só
//  com o papel de dono (pendente na ligacao_remota, 18).
static constexpr uint8_t CANAIS_DE_PARAMETRO    = CANAIS_DE_CONFIGURACAO | API_LOCAL;

// ============================================================================
//  OS DADOS — a coluna tipo
// ============================================================================
//  O que a coluna tipo da linha DADO aceita:
//    bool                      booleano
//    int8_t … int64_t,
//    uint8_t … uint64_t        inteiro; o tempo é sempre int64_t
//    Texto                     texto; a coluna elementos é o tamanho máximo
//    um enum de OPCOES_LISTA   opção
//
//  Com elementos maior do que 1, um booleano ou um inteiro é uma lista de
//  valores.

//  A etiqueta do texto. Não tem valor: só diz à Celula que o campo é um texto.
struct Texto {};

//  A forma do campo no estado: um valor, uma lista, ou um texto com o
//  terminador.
template <typename T, size_t N> struct Celula        { using t = T[N]; };
template <typename T>           struct Celula<T, 1>  { using t = T; };
template <size_t N>             struct Celula<Texto, N> { using t = char[N + 1]; };
template <>                     struct Celula<Texto, 1> { using t = char[2]; };

//  AS PEÇAS DE UM DADO:
//    valor                 o valor;
//    valorJaExiste         se o valor já chegou. Sem ele, a consola mostra "—"
//                          e a API mostrará null. Zero, texto vazio ou "por
//                          saber" são valores, e não querem dizer ausência;
//    naoExisteNoContador   o dado não se aplica ao contador em vigor (a tensão
//                          da fase 2 num monofásico). Não é ausência de valor:
//                          é uma linha que não se aplica. Mostra-se na mesma,
//                          e só se esconde quando quem pede o diz (ocultar=1
//                          na consola);
//    nascimento            o instante, no relógio interno, em que o valor foi
//                          obtido. Só nas linhas com .nascimento = true: nas
//                          outras não existe, e não ocupa nada.
//
//  Na tarefa dona:
//      d.sinalDaSta.definir(WiFi.RSSI());     com valor
//      d.sinalDaSta.semValor();               sem valor
//      d.bssidDaSta.definir(WiFi.BSSID());    uma lista, a partir de um ponteiro
//      d.ipDaSta.definir("192.168.1.2");      um texto, cortado ao tamanho
//      d.tensaoL1.definir(2301, nascimento);  o valor e o nascimento juntos
//      d.tensaoL2.definirExisteNoContador(false);
//  Em quem lê:
//      if (r.sinalDaSta.valorJaExisteFuncao()) ... r.sinalDaSta.valor ...
//
//  O campo valor só tem significado com valor. Sem valor, os bytes ficam a
//  zero, e o nascimento também.
//  Um ponteiro nulo de texto lê-se como vazio.
inline const char* textoOuVazio(const char* texto) { return (texto != nullptr) ? texto : ""; }

//  O lugar do nascimento numa linha sem .nascimento: vazio, e com o
//  [[no_unique_address]] não ocupa nada.
struct SemNascimento {};

template <typename C, bool COM_NASCIMENTO = false>
struct Dado {
  using Tipo = C;

  C    valor;
  bool valorJaExiste;
  bool naoExisteNoContador;
  [[no_unique_address]] std::conditional_t<COM_NASCIMENTO, int64_t, SemNascimento> nascimento;

  //  As funções levam "Funcao" no nome, porque o campo já tem o nome curto.
  bool valorJaExisteFuncao() const { return valorJaExiste; }
  bool existeNoContadorFuncao() const { return !naoExisteNoContador; }
  void definirExisteNoContador(bool sim) { naoExisteNoContador = !sim; }

  void semValor() {
    memset(&valor, 0, sizeof(valor));
    valorJaExiste = false;
    if constexpr (COM_NASCIMENTO) nascimento = 0;
  }

  //  O valor e o nascimento dele, numa linha com .nascimento.
  template <typename V>
  void definir(const V& novo, int64_t quando) {
    static_assert(COM_NASCIMENTO, "o nascimento junto do valor só numa linha com .nascimento");
    definir(novo);
    if constexpr (COM_NASCIMENTO) nascimento = quando;
  }

  template <typename V>
  void definir(const V& novo) {
    if constexpr (std::is_array_v<C> && std::is_same_v<std::remove_extent_t<C>, char>) {
      //  Um texto: cortado ao tamanho do campo, e sempre terminado.
      strncpy(valor, textoOuVazio(novo), sizeof(valor) - 1);
      valor[sizeof(valor) - 1] = '\0';
    } else if constexpr (std::is_array_v<C>) {
      //  Uma lista, a partir de um ponteiro para os elementos.
      memcpy(valor, novo, sizeof(valor));
    } else {
      valor = static_cast<C>(novo);
    }
    valorJaExiste = true;
  }
};

//  O valor inicial de um dado que arranca sem valor.
struct SemValorInicial {};
static constexpr SemValorInicial SEM_VALOR{};

enum TipoDeDado : uint8_t {
  TIPO_BOOLEANO = 0,
  TIPO_INTEIRO  = 1,
  TIPO_TEXTO    = 2,
  TIPO_OPCAO    = 3
};

template <typename T>
constexpr TipoDeDado tipoDoDado() {
  if constexpr (std::is_same_v<T, Texto>) {
    return TIPO_TEXTO;
  } else if constexpr (std::is_same_v<T, bool>) {
    return TIPO_BOOLEANO;
  } else if constexpr (std::is_enum_v<T>) {
    return TIPO_OPCAO;
  } else {
    static_assert(std::is_integral_v<T>,
                  "a coluna tipo aceita bool, inteiros, Texto ou um enum de OPCOES_LISTA");
    return TIPO_INTEIRO;
  }
}

//  O tamanho de UM elemento, em bytes. Um texto conta-se ao byte.
template <typename T>
constexpr uint8_t tamanhoDoElemento() {
  if constexpr (std::is_same_v<T, Texto>) return 1;
  else return (uint8_t)sizeof(T);
}

template <typename T>
constexpr bool comSinal() {
  if constexpr (std::is_same_v<T, Texto> || std::is_same_v<T, bool>) return false;
  else if constexpr (std::is_enum_v<T>) return std::is_signed_v<std::underlying_type_t<T>>;
  else return std::is_signed_v<T>;
}

//  O valor inicial da linha, separado em inteiro e texto. Um literal de texto
//  vai para o texto; tudo o resto — números, enums, booleanos — para o
//  inteiro. A verificação da tabela confere que cada um bate com o tipo.
constexpr int64_t inteiroDe(const char*) { return 0; }
constexpr int64_t inteiroDe(SemValorInicial) { return 0; }
template <typename T> constexpr int64_t inteiroDe(T valor) { return (int64_t)valor; }

constexpr const char* textoDe(const char* texto) { return texto; }
constexpr const char* textoDe(SemValorInicial) { return nullptr; }
template <typename T> constexpr const char* textoDe(T) { return nullptr; }

template <typename T> constexpr bool comValorInicial(T) { return true; }
constexpr bool comValorInicial(SemValorInicial) { return false; }

// ============================================================================
//  OS DADOS — opções
// ============================================================================
//  Uma lista de opções declara-se no ficheiro de dados da tarefa:
//
//    OPCOES_LISTA(CaminhoParaABase,
//                 OPCAO(BASE_PELA_STA, "pela_sta", "Pela rede de casa (STA)"),
//                 OPCAO(BASE_PELO_AP,  "pelo_ap",  "Pela rede do Mostrador (AP)"))
//
//  A mesma lista gera o enum (no gerar_estado.h) e os textos (no
//  gerar_tabela.h): não se desencontram. O enum passa a ser um tipo da coluna
//  tipo, e a linha DADO não precisa de dizer que lista usa.
//
//    texto    o identificador, sem acentos: é o que vai para o JSON e para os
//             ficheiros, para estes continuarem válidos se as opções forem
//             reordenadas;
//    rótulo   o que se lê, com acentos.
//
//  OPCAO_COM_VALOR dá à opção um valor explícito, para códigos que não são
//  seguidos (as razões do Wi-Fi, por exemplo). Um valor guardado que não está
//  na lista mostra-se pelo número.
struct Opcao {
  int32_t     valor;
  const char* texto;
  const char* rotulo;
};

struct ListaDeOpcoes {
  const Opcao* opcoes;
  uint8_t      numero;
};

//  Liga um enum à sua lista. Só os enums de OPCOES_LISTA têm lista; o
//  gerar_tabela.h escreve a especialização de cada um.
template <typename T>
struct OpcoesDe {
  static constexpr const ListaDeOpcoes* lista = nullptr;
};

constexpr bool textosIguais(const char* a, const char* b) {
  if (a == nullptr || b == nullptr) return false;
  size_t i = 0;
  while (a[i] != '\0' && a[i] == b[i]) i++;
  return a[i] == b[i];
}

constexpr const Opcao* opcaoDoValor(const ListaDeOpcoes* lista, int64_t valor) {
  if (lista == nullptr) return nullptr;
  for (uint8_t i = 0; i < lista->numero; i++) {
    if ((int64_t)lista->opcoes[i].valor == valor) return &lista->opcoes[i];
  }
  return nullptr;
}

constexpr const Opcao* opcaoDoTexto(const ListaDeOpcoes* lista, const char* texto) {
  if (lista == nullptr) return nullptr;
  for (uint8_t i = 0; i < lista->numero; i++) {
    if (textosIguais(lista->opcoes[i].texto, texto)) return &lista->opcoes[i];
  }
  return nullptr;
}

// ============================================================================
//  OS DADOS — restrições
// ============================================================================
//  A validação na escrita, e na leitura dos ficheiros. Escrevem-se pelas
//  funções de baixo e somam-se com +:
//
//    .restricao = intervalo(0, 100)
//    .restricao = comprimentoOuVazio(12, 12) + caracteres("0123456789")
//
//  Uma forma nova acrescenta-se aqui, com valor por omissão, sem mexer nas
//  linhas existentes. As opções não precisam de restrição: o valor tem de
//  estar na lista, sempre.
enum FormatoDeTexto : uint8_t {
  FORMATO_LIVRE = 0,
  FORMATO_IP    = 1    // quatro números de 0 a 255 separados por pontos
};

struct Restricao {
  bool           temIntervalo      = false;
  int64_t        minimo            = 0;
  int64_t        maximo            = 0;
  bool           temComprimento    = false;
  uint16_t       comprimentoMinimo = 0;
  uint16_t       comprimentoMaximo = 0;
  bool           aceitaVazio       = false;   // vazio aceite, à parte das outras regras
  const char*    permitidos        = nullptr; // nullptr = qualquer caracter
  FormatoDeTexto formato           = FORMATO_LIVRE;
  const char*    prefixo           = nullptr; // nullptr = qualquer começo
};

static constexpr Restricao LIVRE{};

constexpr Restricao intervalo(int64_t minimo, int64_t maximo) {
  Restricao r;
  r.temIntervalo = true;
  r.minimo       = minimo;
  r.maximo       = maximo;
  return r;
}

constexpr Restricao comprimento(uint16_t minimo, uint16_t maximo) {
  Restricao r;
  r.temComprimento    = true;
  r.comprimentoMinimo = minimo;
  r.comprimentoMaximo = maximo;
  return r;
}

constexpr Restricao comprimentoOuVazio(uint16_t minimo, uint16_t maximo) {
  Restricao r   = comprimento(minimo, maximo);
  r.aceitaVazio = true;
  return r;
}

constexpr Restricao caracteres(const char* permitidos) {
  Restricao r;
  r.permitidos = permitidos;
  return r;
}

//  O texto tem de começar assim (um endereço "https://").
constexpr Restricao prefixo(const char* comeco) {
  Restricao r;
  r.prefixo = comeco;
  return r;
}

constexpr Restricao ip() {
  Restricao r;
  r.formato = FORMATO_IP;
  return r;
}

constexpr Restricao ipOuVazio() {
  Restricao r   = ip();
  r.aceitaVazio = true;
  return r;
}

//  A soma junta as duas: o que a segunda define, passa para a primeira.
constexpr Restricao operator+(Restricao a, const Restricao& b) {
  if (b.temIntervalo) {
    a.temIntervalo = true;
    a.minimo       = b.minimo;
    a.maximo       = b.maximo;
  }
  if (b.temComprimento) {
    a.temComprimento    = true;
    a.comprimentoMinimo = b.comprimentoMinimo;
    a.comprimentoMaximo = b.comprimentoMaximo;
  }
  if (b.aceitaVazio) a.aceitaVazio = true;
  if (b.permitidos != nullptr) a.permitidos = b.permitidos;
  if (b.formato != FORMATO_LIVRE) a.formato = b.formato;
  if (b.prefixo != nullptr) a.prefixo = b.prefixo;
  return a;
}

//  Porque é que um valor foi recusado. A mensagem escreve-a quem recusa, com
//  os números da restrição.
enum RecusaDoValor : uint8_t {
  RECUSA_NENHUMA   = 0,
  RECUSA_CURTO     = 1,
  RECUSA_LONGO     = 2,
  RECUSA_CARATERES = 3,
  RECUSA_FORMATO   = 4,
  RECUSA_INTERVALO = 5,
  RECUSA_OPCAO     = 6,
  RECUSA_TIPO      = 7,   // não se lê como o tipo do dado, ou não cabe no campo
  RECUSA_PREFIXO   = 8
};

//  Conta BYTES, não carateres: um "ç" são dois. É o que conta para caber no
//  campo, e é o que os limites dizem.
constexpr size_t comprimentoDoTexto(const char* texto) {
  size_t n = 0;
  while (texto[n] != '\0') n++;
  return n;
}

constexpr bool caraterPermitido(char c, const char* permitidos) {
  for (size_t i = 0; permitidos[i] != '\0'; i++) {
    if (permitidos[i] == c) return true;
  }
  return false;
}

constexpr bool ipValido(const char* texto) {
  uint8_t partes = 0;
  int32_t parte  = -1;
  for (size_t i = 0;; i++) {
    const char c = texto[i];
    if (c >= '0' && c <= '9') {
      parte = ((parte < 0) ? 0 : parte) * 10 + (c - '0');
      if (parte > 255) return false;
    } else if (c == '.' || c == '\0') {
      if (parte < 0) return false;
      partes++;
      parte = -1;
      if (c == '\0') break;
    } else {
      return false;
    }
  }
  return partes == 4;
}

//  O maximoDoCampo é o que cabe no campo, sem o terminador.
constexpr RecusaDoValor recusaDoTexto(const Restricao& r, const char* texto,
                                      uint16_t maximoDoCampo) {
  const size_t n = comprimentoDoTexto(texto);
  if (n > maximoDoCampo) return RECUSA_LONGO;
  if (n == 0 && r.aceitaVazio) return RECUSA_NENHUMA;
  if (r.temComprimento) {
    if (n < r.comprimentoMinimo) return RECUSA_CURTO;
    if (n > r.comprimentoMaximo) return RECUSA_LONGO;
  }
  if (r.permitidos != nullptr) {
    for (size_t i = 0; i < n; i++) {
      if (!caraterPermitido(texto[i], r.permitidos)) return RECUSA_CARATERES;
    }
  }
  if (r.formato == FORMATO_IP && !ipValido(texto)) return RECUSA_FORMATO;
  if (r.prefixo != nullptr) {
    for (size_t i = 0; r.prefixo[i] != '\0'; i++) {
      if (texto[i] != r.prefixo[i]) return RECUSA_PREFIXO;
    }
  }
  return RECUSA_NENHUMA;
}

constexpr RecusaDoValor recusaDoInteiro(const Restricao& r, int64_t valor) {
  if (r.temIntervalo && (valor < r.minimo || valor > r.maximo)) return RECUSA_INTERVALO;
  return RECUSA_NENHUMA;
}

// ============================================================================
//  OS DADOS — propriedades
// ============================================================================
//  Escrevem-se PELO NOME, pela ordem desta estrutura (é uma regra da
//  linguagem), e só quando diferem do valor por omissão.
//
//  ACRESCENTAR UMA PROPRIEDADE é acrescentar um campo NO FIM, sempre com valor
//  por omissão. As linhas existentes ficam com esse valor.

//  O ficheiro onde o dado é guardado. FICHEIRO_NENHUM = não se guarda.
enum Ficheiro : uint8_t {
  FICHEIRO_NENHUM       = 0,
  FICHEIRO_CONFIGURACAO = 1
};

//  Como um inteiro se mostra em hexadecimal. As letras saem sempre em
//  maiúsculas.
//    NAO        em decimal, com as casas e a unidade;
//    SEPARADO   os elementos de uma lista separados por ":" — um BSSID,
//               AA:BB:CC:DD:EE:FF; só em listas;
//    JUNTO      "0x" e os elementos colados, do primeiro ao último: um registo
//               cru, 0x1323, ou os doze bytes do relógio do contador.
enum FormaHexadecimal : uint8_t {
  HEXADECIMAL_NAO      = 0,
  HEXADECIMAL_SEPARADO = 1,
  HEXADECIMAL_JUNTO    = 2
};

//  Como se mostra um dado cujo VALOR é tempo. Só serve a esses dados.
//    NENHUM        o valor mostra-se como qualquer outro;
//    IDADE         um instante do relógio interno, pela distância a agora:
//                  "há x" se já passou, "daqui a x" se ainda não chegou;
//    ISO           um instante do relógio interno, na hora legal ISO
//                  ("2026-10-30T19:03:35+00:00"); sem hora, como a IDADE;
//    ISO_DE_UTC    um valor já em UTC, em segundos desde 1970, na hora legal
//                  ISO; sem região, em UTC com o "Z";
//    DURACAO       uma duração em ms, "+0000:00:00:05.000", sem unidade.
enum FormaDoTempo : uint8_t {
  TEMPO_NENHUM     = 0,
  TEMPO_IDADE      = 1,
  TEMPO_ISO        = 2,
  TEMPO_ISO_DE_UTC = 3,
  TEMPO_DURACAO    = 4
};

//  Em que mundos o dado existe: o contador em vigor, pelos três eixos do
//  retrato da sondagem_mundo. Dentro de um eixo, as opções juntam-se com "ou";
//  entre eixos, com "e":
//      .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1    trifásico, com ou sem
//                                                     exportação, qualquer HAN
//  Um eixo sem nenhuma opção faz o dado nunca existir, e não compila.
//  INDEPENDENTE (o de omissão) é um dado que não depende do contador: existe
//  sempre, numa versão HAN nova também. Um dado do contador que existe em
//  todos os mundos de hoje escreve as seis opções, para ser revisto quando
//  chegar uma opção nova.
static constexpr uint8_t MONO         = 0x01;
static constexpr uint8_t TRI          = 0x02;
static constexpr uint8_t SEXP         = 0x04;
static constexpr uint8_t CEXP         = 0x08;
static constexpr uint8_t HAN0         = 0x10;
static constexpr uint8_t HAN1         = 0x20;
static constexpr uint8_t INDEPENDENTE = 0x40;

static constexpr uint8_t EIXO_DAS_FASES      = MONO | TRI;
static constexpr uint8_t EIXO_DA_EXPORTACAO  = SEXP | CEXP;
static constexpr uint8_t EIXO_DA_VERSAO_HAN  = HAN0 | HAN1;
static constexpr uint8_t OPCOES_DOS_MUNDOS   = EIXO_DAS_FASES | EIXO_DA_EXPORTACAO | EIXO_DA_VERSAO_HAN;

//  O mundo em vigor, com uma opção por eixo. Uma versão HAN que o produto não
//  conhece fica sem opção nesse eixo: nada que dependa da versão existe.
constexpr uint8_t mundoDe(bool trifasico, bool comExportacao, uint8_t versaoHan) {
  return (uint8_t)((trifasico ? TRI : MONO) | (comExportacao ? CEXP : SEXP) |
                   (versaoHan == 0 ? HAN0 : versaoHan == 1 ? HAN1 : 0));
}

constexpr bool existeNoMundo(uint8_t existeSe, uint8_t mundo) {
  if (existeSe & INDEPENDENTE) return true;
  return (existeSe & mundo & EIXO_DAS_FASES) != 0 && (existeSe & mundo & EIXO_DA_EXPORTACAO) != 0 &&
         (existeSe & mundo & EIXO_DA_VERSAO_HAN) != 0;
}

//  Uma máscara que se pode escrever: INDEPENDENTE sozinho, ou pelo menos uma
//  opção em cada eixo, e nada fora deles.
constexpr bool existeSeValido(uint8_t existeSe) {
  if (existeSe == INDEPENDENTE) return true;
  return (existeSe & ~OPCOES_DOS_MUNDOS) == 0 && (existeSe & EIXO_DAS_FASES) != 0 &&
         (existeSe & EIXO_DA_EXPORTACAO) != 0 && (existeSe & EIXO_DA_VERSAO_HAN) != 0;
}

struct Propriedades {
  //  Nome legível, com acentos. nullptr = o nome.
  const char*       rotulo         = nullptr;

  //  Texto escrito depois do valor, em qualquer forma ("dBm", "kWh").
  const char*       unidade        = "";

  //  Casas decimais de um inteiro escalado: 2301 com 1 casa é 230.1.
  uint8_t           decimais       = 0;

  Restricao         restricao      = {};

  //  Canais onde o dado aparece, e por onde pode ser alterado (ECRA não se
  //  aplica à escrita). Começam a zero: um canal novo nunca expõe nada.
  uint8_t           leitura        = 0;
  uint8_t           escrita        = 0;

  Ficheiro          ficheiro       = FICHEIRO_NENHUM;

  //  Secção na consola e na página; independente da tarefa dona.
  const char*       grupo          = "";

  //  Só nos dados cujo valor é tempo: como esse valor se mostra.
  FormaDoTempo      tempo          = TEMPO_NENHUM;

  //  Valor inicial vazio quer dizer "a dona calcula-o no arranque", quando o
  //  ficheiro não o traz. Gravado vazio, vale vazio.
  bool              derivado       = false;

  //  O âmbito de reposição mais estreito que repõe este dado.
  AmbitoDeReposicao ambito         = REPOR_CONFIGURACAO;

  //  Texto de ajuda na página.
  const char*       ajuda          = "";

  //  Mostra o inteiro em hexadecimal (ver FormaHexadecimal).
  FormaHexadecimal  hexadecimal    = HEXADECIMAL_NAO;

  //  O dado sai OFUSCADO em todos os canais onde se lê: diz-se se tem valor,
  //  e não qual é. Não há canais à escolha, de propósito: um canal novo, ou um
  //  caminho que se esqueça da leitura, nunca o deixa à vista. Só a dona o
  //  lê às claras, pela fotografia. Ver TEXTO_OFUSCADO.
  bool              ofuscar        = false;

  //  O dado guarda o seu nascimento: o instante em que o valor foi obtido. Só
  //  quando nenhum outro dado da tarefa o diz (as grandezas do contador, que
  //  a Base leu cada uma no seu instante).
  bool              nascimento     = false;

  //  Como o nascimento se mostra, numa linha com .nascimento: pela idade (o
  //  de omissão), que diz se o valor está vivo, ou TEMPO_ISO, na hora legal,
  //  que diz quando aconteceu (um extremo, uma mínima). Quem pede pode
  //  mandar mostrar todos os nascimentos numa forma só.
  FormaDoTempo      nascimentoComo = TEMPO_IDADE;

  //  Em que mundos o dado existe (ver MONO a HAN1). A dona marca-o com a
  //  marcarExistenciaNoMundo quando o mundo fica apurado.
  uint8_t           existeSe       = INDEPENDENTE;

  //  Mudá-lo não obriga a reiniciar o produto. Só num dado guardado em
  //  ficheiro. Num que só a dona escreve (.escrita = INTERNO), o valor já está
  //  no estado dela e falta só o ficheiro; esse pode arrancar sem valor, e a
  //  dona apaga-o do ficheiro quando o perde. Num que se escreve de fora, a
  //  dona recebe-o pela configuracaoAplicarNovos (configuracao.h), no seu
  //  ciclo; uma dona que nunca a chamou recebe-o pelo reinício, como os outros.
  bool              semReinicio    = false;
};

// ============================================================================
//  OS DADOS — a linha da tabela descritiva
// ============================================================================
//  Uma por dado, gerada pelo gerar_tabela.h a partir da lista. Vive em flash.
struct LinhaDado {
  uint16_t             numero;
  const char*          nome;
  TipoDeDado           tipo;
  uint8_t              tamanhoDoElemento;   // bytes de um elemento
  bool                 comSinal;
  uint16_t             elementos;           // num texto, o tamanho máximo
  uint16_t             posicao;             // offsetof do valor no estado
  uint16_t             posicaoDoValorJaExiste;        // offsetof do "valorJaExiste" no estado
  uint16_t             posicaoDoNaoExisteNoContador;  // offsetof do "naoExisteNoContador"
  uint16_t             posicaoDoNascimento;           // offsetof do nascimento; só com .nascimento
  uint16_t             tamanho;             // sizeof do valor
  const ListaDeOpcoes* opcoes;              // só nas opções
  bool                 inicialComValor;     // falso = arranca sem valor
  int64_t              inicialInteiro;
  const char*          inicialTexto;        // só nos textos
  Propriedades         p;
};

//  O maior campo que se pode escrever ou guardar. É o tamanho do buffer de
//  um valor a caminho de um estado.
static constexpr uint16_t TAMANHO_MAXIMO_DO_VALOR = 128;

//  O rótulo de uma linha: o da propriedade, ou o nome.
inline const char* rotuloDaLinha(const LinhaDado& linha) {
  return (linha.p.rotulo != nullptr) ? linha.p.rotulo : linha.nome;
}

//  A marca naoExisteNoContador de cada linha da tabela, no estado dado, pelo
//  .existeSe dela e pelo mundo em vigor (mundoDe). A dona chama-a uma vez,
//  quando o mundo fica apurado: o mundo não muda até ao reinício seguinte.
inline void marcarExistenciaNoMundo(const LinhaDado* tabela, uint16_t numeroDeDados, void* estado,
                                    uint8_t mundo) {
  uint8_t* base = static_cast<uint8_t*>(estado);
  for (uint16_t i = 0; i < numeroDeDados; i++) {
    const LinhaDado& l = tabela[i];
    base[l.posicaoDoNaoExisteNoContador] = existeNoMundo(l.p.existeSe, mundo) ? 0 : 1;
  }
}

// ============================================================================
//  OS DADOS — a verificação da tabela, em compilação
// ============================================================================
//  O gerar_tabela.h chama isto sobre a tabela de cada tarefa. Uma linha
//  incoerente não compila, e o erro diz qual e porquê, num número só:
//
//      linha × 100 + motivo       "DadosDaTarefa<1205>" é a linha 12, motivo 5
//
//  A linha conta-se a partir do zero, pela ordem da lista. Os motivos:
//     1  o número está fora dos blocos da tarefa
//     2  (deixou de existir)
//     3  um enum sem OPCOES_LISTA, ou uma opção em lista
//     4  o valor inicial é recusado pela restrição, ou não está nas opções
//     5  o valor inicial não é do tipo do dado (texto num número, ou ao
//        contrário)
//     6  ECRA na escrita: o ecrã não escreve
//     7  dado que se escreve ou se guarda, maior do que TAMANHO_MAXIMO_DO_VALOR
//     8  restrição que não serve ao tipo (comprimento num número, intervalo
//        num texto)
//     9  rótulo vazio: nullptr é que quer dizer "o nome"
//    10  hexadecimal ou decimais fora de um inteiro
//    11  (deixou de existir: o ofuscar vale em todos os canais)
//    12  .tempo que não serve ao tipo: IDADE e ISO só num int64_t simples;
//        ISO_DE_UTC e DURACAO só num inteiro
//    13  um dado guardado em ficheiro sem valor inicial: é o valor de fábrica
//        (menos com .semReinicio num dado que só a dona escreve, INTERNO)
//    14  (deixou de existir)
//    15  HEXADECIMAL_SEPARADO num dado de um só elemento: não há o que separar
//    16  .nascimentoComo numa linha sem .nascimento, ou noutra forma que não
//        TEMPO_IDADE ou TEMPO_ISO
//    17  .existeSe com um eixo sem nenhuma opção (o dado nunca existiria), ou
//        INDEPENDENTE junto com opções
//    18  .existeSe num dado guardado em ficheiro: um parâmetro vê-se e
//        configura-se em qualquer mundo
//    19  (deixou de existir, pela mesma razão)
//    20  .semReinicio num dado sem ficheiro: o aviso à dona sai do ficheiro
static constexpr int32_t TABELA_COERENTE = -1;

constexpr bool instanteSimples(const LinhaDado& l) {
  return l.tipo == TIPO_INTEIRO && l.tamanhoDoElemento == 8 && l.comSinal && l.elementos == 1;
}

constexpr int32_t primeiraLinhaDoente(const LinhaDado* tabela, uint16_t numero,
                                      uint16_t bloco, uint8_t blocos) {
  for (uint16_t i = 0; i < numero; i++) {
    const LinhaDado& l = tabela[i];
    const int32_t    e = (int32_t)i * 100;

    if (l.numero < bloco || l.numero >= (uint32_t)bloco + (uint32_t)blocos * TAMANHO_DO_BLOCO) {
      return e + 1;
    }

    const Restricao& r = l.p.restricao;
    if (l.tipo == TIPO_TEXTO) {
      if (l.inicialComValor && l.inicialTexto == nullptr) return e + 5;
      if (r.temIntervalo) return e + 8;
      const bool porCalcular = l.p.derivado && l.inicialTexto != nullptr && l.inicialTexto[0] == '\0';
      if (l.inicialComValor && !porCalcular &&
          recusaDoTexto(r, l.inicialTexto, l.elementos) != RECUSA_NENHUMA) {
        return e + 4;
      }
    } else {
      if (l.inicialTexto != nullptr) return e + 5;
      if (r.temComprimento || r.aceitaVazio || r.permitidos != nullptr ||
          r.formato != FORMATO_LIVRE) {
        return e + 8;
      }
      if (l.tipo == TIPO_OPCAO) {
        if (l.opcoes == nullptr || l.elementos != 1) return e + 3;
        if (r.temIntervalo) return e + 8;
        if (l.inicialComValor && opcaoDoValor(l.opcoes, l.inicialInteiro) == nullptr) return e + 4;
      } else if (l.tipo == TIPO_BOOLEANO) {
        if (r.temIntervalo) return e + 8;
      } else if (l.inicialComValor && recusaDoInteiro(r, l.inicialInteiro) != RECUSA_NENHUMA) {
        return e + 4;
      }
    }

    if ((l.p.escrita & ECRA) != 0) return e + 6;
    if ((l.p.escrita != 0 || l.p.ficheiro != FICHEIRO_NENHUM) &&
        l.tamanho > TAMANHO_MAXIMO_DO_VALOR) {
      return e + 7;
    }
    if (l.p.rotulo != nullptr && l.p.rotulo[0] == '\0') return e + 9;
    if ((l.p.hexadecimal != HEXADECIMAL_NAO || l.p.decimais != 0) && l.tipo != TIPO_INTEIRO) {
      return e + 10;
    }
    if ((l.p.tempo == TEMPO_IDADE || l.p.tempo == TEMPO_ISO) && !instanteSimples(l)) return e + 12;
    if ((l.p.tempo == TEMPO_ISO_DE_UTC || l.p.tempo == TEMPO_DURACAO) &&
        (l.tipo != TIPO_INTEIRO || l.elementos != 1)) {
      return e + 12;
    }
    if (l.p.ficheiro != FICHEIRO_NENHUM && !l.inicialComValor &&
        !(l.p.semReinicio && l.p.escrita == INTERNO)) {
      return e + 13;
    }
    if (l.p.semReinicio && l.p.ficheiro == FICHEIRO_NENHUM) return e + 20;
    if (l.p.hexadecimal == HEXADECIMAL_SEPARADO && l.elementos == 1) return e + 15;
    if (l.p.nascimentoComo != TEMPO_IDADE && (!l.p.nascimento || l.p.nascimentoComo != TEMPO_ISO)) {
      return e + 16;
    }
    if (!existeSeValido(l.p.existeSe)) return e + 17;
    if (l.p.ficheiro != FICHEIRO_NENHUM && l.p.existeSe != INDEPENDENTE) return e + 18;
  }
  return TABELA_COERENTE;
}

//  O static_assert de dentro mostra o número no erro: o compilador escreve o
//  argumento do modelo quando o instancia.
template <int32_t LINHA_E_MOTIVO>
struct DadosDaTarefa {
  static_assert(LINHA_E_MOTIVO == TABELA_COERENTE,
                "linha DADO incoerente: o número entre <> é linha x 100 + motivo "
                "(ver a verificação da tabela no comum.h)");
  static constexpr bool coerentes = true;
};

// ============================================================================
//  O REGISTO DAS TAREFAS
// ============================================================================
//  O que os módulos genéricos sabem de cada tarefa: a tabela e como se lê o
//  estado. Gerado pelo gerar_tabela.h; a tarefa entrega-o no seu Iniciar(),
//  pela registoRegistar (registo.h).
struct RegistoDeTarefa {
  const char*      nome;
  uint16_t         bloco;            // o primeiro
  uint8_t          numeroDeBlocos;   // seguidos, a partir do primeiro
  const LinhaDado* tabela;
  uint16_t         numeroDeDados;
  uint16_t         tamanhoDoEstado;

  //  A fotografia: copia o estado inteiro para o destino, que tem o tamanho
  //  tamanhoDoEstado.
  void (*fotografar)(void* destino);

  //  A leitura parcial: chama a função com o estado, debaixo da tranca. A
  //  função copia o que precisa, e mais nada.
  void (*consultar)(void (*funcao)(const void* estado, void* contexto), void* contexto);

  //  Escreve os valores iniciais num estado de trabalho da tarefa.
  void (*aplicarIniciais)(void* estado);
};

// ============================================================================
//  As listas de opções partilhadas entre tarefas
// ============================================================================
#include "opcoes_partilhadas.h"
