// ============================================================================
//  tipos.h — FORMAS partilhadas entre tarefas
//  Contador Inteligente · Mostrador ESP32-S3
//
//  Este ficheiro existe por uma razão única e mecânica: o IDE do Arduino junta
//  todos os .ino numa só unidade de compilação e insere os protótipos das
//  funções ANTES das definições. Uma estrutura que apareça numa assinatura tem
//  portanto de estar declarada num .h, senão o protótipo gerado não compila.
//
//  Consequência: aqui vivem FORMAS e mais nada.
//    - estruturas dos estados
//    - estruturas de pedido e resposta das funções assíncronas
//    - enums e tipos de apoio
//    - os dois mecanismos genéricos: Estado<T> e CaixaDePedidos<>
//
//  NÃO vivem aqui:
//    - declarações de funções (o IDE gera-as sozinho)
//    - variáveis de estado, trancas, filas (vivem na tarefa que as escreve)
//    - nomes de rotas e identificadores de grandezas (vocabulario.h)
// ============================================================================

#pragma once

#include <Arduino.h>

//  O IDE gera protótipos para TODAS as funções, incluindo as static, e coloca-os
//  no mostrador.ino. Uma função cuja assinatura mencione um tipo do ArduinoJson
//  faz o protótipo não compilar se o mostrador.ino não conhecer a biblioteca.
//  Por isso ela entra aqui: é a mesma razão mecânica que faz este ficheiro
//  existir, aplicada a um tipo de terceiros.
//
//  INTEIROS DE 64 BITS, declarados e não presumidos. A versão da tabela da ERSE
//  é AAAAMMDDhhmm (202610051837), que não cabe em 32 bits. O valor tem de vir
//  ANTES do #include, e só pega se nenhum .ino incluir a biblioteca antes deste
//  ficheiro — todos começam por "tipos.h", portanto pega. Se um dia falhar, a
//  versão lida sai a zero e a erse diz "tabela invalida" no primeiro
//  arranque: não passa em silêncio.
#ifndef ARDUINOJSON_USE_LONG_LONG
#define ARDUINOJSON_USE_LONG_LONG 1
#endif
#include <ArduinoJson.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

#include <esp_timer.h>

#include "vocabulario.h"

// ============================================================================
//  A BASE DE TEMPO
// ============================================================================
//  SEGUNDA EXCEÇÃO à regra de este ficheiro só ter formas — a primeira é a
//  validarTramaModbus, lá mais abaixo. Está aqui pela mesma razão mecânica: é
//  precisa em todo o lado, é pura, e uma função inline tem de viver num .h.
//
//  ---------------------------------------------------------------------------
//  PORQUE É QUE O millis() NÃO CHEGA
//  ---------------------------------------------------------------------------
//  O millis() devolve 32 bits e dá a volta ao fim de 49,7 dias. Um valor
//  absoluto — a que instante corresponde este evento, há quanto tempo arranquei
//  — passa a mentir a partir daí, num produto que é para ficar ligado anos.
//
//  O agoraEmMs() é a mesma fonte de relógio que o millis() já usa por dentro —
//  não se ganha precisão nenhuma, ganha-se largura. Com sinal e 64 bits chega
//  para 292 milhões de anos. O millis() não se usa em lado nenhum do projeto.
//
//  ---------------------------------------------------------------------------
//  A REGRA: TODO O TEMPO É int64_t
//  ---------------------------------------------------------------------------
//  Instantes, durações, prazos, esperas, UTC, constantes de tempo, parâmetros
//  de funções — em milissegundos ou em segundos, é sempre int64_t. Não há
//  segundo tipo de tempo no projeto, e por isso deixa de haver maneira de
//  misturar com e sem sinal na mesma conta: era o defeito a evitar, porque dava
//  certo em bancada e disparates em campo, em silêncio.
//
//  Custa memória que não era precisa, e é uma troca consciente: quem lê um
//  campo de tempo sabe o tipo sem ir ver.
//
//  ---------------------------------------------------------------------------
//  OS LITERAIS: LL, NUNCA ULL NEM UL
//  ---------------------------------------------------------------------------
//  Com tudo em int64_t, a mistura de sinais passa a entrar pelos literais:
//
//      (agoraEmMs() - instante) / 1000ULL
//
//  converte a conta inteira para uint64_t, e um negativo vira um número
//  gigante, sem aviso nenhum. Por isso as constantes em contas de tempo levam
//  o sufixo LL, ou são declaradas int64_t.
//
//  ---------------------------------------------------------------------------
//  AS EXCEÇÕES, CONVERTIDAS SÓ NO PONTO DE CHAMADA
//  ---------------------------------------------------------------------------
//    - Argumentos de APIs de terceiros que pedem outro tipo (o setTimeout do
//      HTTPClient, por exemplo). O pdMS_TO_TICKS converte sozinho.
//    - O campo valor dos logs, que é int32_t para qualquer código.
//    - Componentes de calendário — ano, mês, dia, hora do dia, minuto — não são
//      quantidades de tempo, são partes de uma data. Ficam no tipo mais curto
//      que lhes sirva, como na HoraLegal e na LeituraDoRelogio. Uma data
//      inteira escrita AAAAMMDD é int32_t, pela mesma razão.
//    - Os segundos de uma casa do anel de quartos, que nunca passam de 900 e
//      vivem num uint16_t para a casa caber em 32 B.
//
//  ---------------------------------------------------------------------------
//  TEMPO PARTILHADO FORA DE UM Estado<T>
//  ---------------------------------------------------------------------------
//  Num núcleo de 32 bits, ler um int64_t são duas instruções, e entre elas o
//  escalonador — ou o outro núcleo — pode entrar e devolver metade velha e
//  metade nova. Dentro de um Estado<T> ou de uma tranca não há problema. Uma
//  variável de tempo escrita por uma tarefa e lida por outra FORA disso lê-se
//  e escreve-se sob um spinlock do FreeRTOS:
//
//      static portMUX_TYPE trancaDoX = portMUX_INITIALIZER_UNLOCKED;
//      portENTER_CRITICAL(&trancaDoX);
//      copia = valorPartilhado;          // só a cópia, mais nada
//      portEXIT_CRITICAL(&trancaDoX);
//
//  No S3 isto impede a entrada do outro núcleo e das interrupções do núcleo
//  local, e a cópia é indivisível. Três condições: a tranca usa-se nos DOIS
//  lados, escrita e leitura; dentro dela não se chama nada — nem logs, nem
//  série; e dura o tempo de copiar.
//
//  ---------------------------------------------------------------------------
//  OS INSTANTES DAS LEITURAS DO CONTADOR PODEM SER NEGATIVOS
//  ---------------------------------------------------------------------------
//  Os instantes que o produto mede são positivos, porque são medidos aqui,
//  depois de arrancar. Os instantes das LEITURAS que o codec_mundo publica
//  (grandezas e relógio do contador) não são: a Base não reinicia quando o
//  Mostrador reinicia, e uma leitura que ela fez antes do arranque cai antes do
//  zero desta escala. Com tudo em int64_t, isso já não pede cuidado nenhum:
//
//      idade = agoraEmMs() - instanteDaLeitura;
//
//  dá a idade verdadeira, e as comparações dão o resultado certo.
inline int64_t agoraEmMs() {
  return esp_timer_get_time() / 1000LL;
}

// ============================================================================
//  MECANISMO 1 — Estados
// ============================================================================
//  Dados que uma tarefa escreve e outras leem. Ninguém notifica ninguém: quem
//  precisa de saber, lê.
//
//  Regras que o mecanismo garante:
//    - publicação atómica: o produtor monta o conjunto completo à parte e
//      publica de uma vez. Um leitor nunca apanha metade novo e metade velho.
//    - o leitor copia e larga: nunca trabalha com a tranca na mão.
//
//  A instância vive no .ino da tarefa que ESCREVE o estado, sempre privada,
//  exposta só por funções nomeadas (ler e publicar, e consultar quando faça
//  falta). Ninguém de fora toca no objeto.
//
//  iniciar() tem de ser chamado no setup(), pela função de criação da tarefa,
//  antes de qualquer tarefa começar a correr.
// ============================================================================

template <typename T>
class Estado {
 public:
  void iniciar() {
    if (tranca == nullptr) tranca = xSemaphoreCreateMutex();
  }

  void publicar(const T& novo) {
    if (tranca == nullptr) return;
    if (xSemaphoreTake(tranca, portMAX_DELAY) == pdTRUE) {
      valor = novo;
      xSemaphoreGive(tranca);
    }
  }

  void ler(T& destino) {
    if (tranca == nullptr) return;
    if (xSemaphoreTake(tranca, portMAX_DELAY) == pdTRUE) {
      destino = valor;
      xSemaphoreGive(tranca);
    }
  }

  //  Para quem só quer PARTE do estado. A função recebe o valor dentro da
  //  tranca e copia o que lhe interessa — e mais nada: a regra de não trabalhar
  //  com a tranca na mão continua a valer, aplicada à cópia de alguns campos em
  //  vez da estrutura inteira. Existe porque há estados grandes — o instantâneo
  //  anda pelos 1,3 KB —, e copiá-los inteiros para tirar um número pesa na
  //  pilha de quem pergunta, que é RAM interna.
  //
  //  Enquanto a tranca for nula a função não é chamada: quem chama prepara os
  //  destinos como se não houvesse valor, pela mesma regra do "= {}".
  template <typename F>
  void consultar(F funcao) {
    if (tranca == nullptr) return;
    if (xSemaphoreTake(tranca, portMAX_DELAY) == pdTRUE) {
      funcao(static_cast<const T&>(valor));
      xSemaphoreGive(tranca);
    }
  }

 private:
  T                 valor{};
  SemaphoreHandle_t tranca = nullptr;
};

// ============================================================================
//  MECANISMO 2 — Funções assíncronas entre tarefas
// ============================================================================
//  Para quando uma tarefa precisa que outra faça algo que só ela pode fazer.
//  Uma chamada entrega o pedido e devolve de imediato; outra vai buscar o
//  resultado quando existir. Nunca se espera dentro da chamada.
//
//  Os pedidos em voo ficam guardados DENTRO da tarefa chamada, invisíveis para
//  quem chama. É isso que esta caixa é.
//
//  Há uma variante SEM retorno (logs, reiniciar): não há resultado nenhum para
//  ir colher, portanto é só uma fila. Não usa esta caixa.
// ============================================================================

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

  // Ocupa um lugar, deixa o pedido na fila e devolve de imediato.
  // BILHETE_RECUSADO significa que não havia lugar; quem chama tenta depois.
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

  // Falso enquanto o resultado não existir. Nunca bloqueia.
  // libertarLugar = false para os casos em que a resposta aponta para memória
  // do próprio lugar (ver base.ino) e quem chama tem de a ler antes de libertar.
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

  //  Obrigatório depois de colher, e também para desistir de um pedido. Um
  //  lugar ainda EM_VOO não se liberta aqui — marca-se, e quem serve larga-o.
  //  Ver a nota do enum Situacao.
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

  // Dorme até chegar pedido ou até esgotar a espera. É aqui que a tarefa
  // servidora acorda.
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

  // Memória do lugar, para respostas grandes que não podem andar em cópias.
  R& respostaDoLugar(uint8_t indiceDoLugar) { return lugares[indiceDoLugar].resposta; }

  //  Se entretanto se desistiu do pedido, o resultado não interessa a ninguém e
  //  o lugar larga-se aqui — é este o outro lado do ABANDONADO.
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

  // Um resultado que ninguém colhe fica a ocupar lugar para sempre. Chamada
  // pela tarefa servidora na sua cadência.
  // >>> A REGRA DE CADUCIDADE É INTERIOR DA TAREFA. <<<
  //
  //  Só caducam lugares RESPONDIDO: um lugar EM_VOO está a ser trabalhado e o
  //  tempo dele é o limite do próprio pedido, não este.
  void caducar(int64_t idadeMaximaEmMs) {
    if (tranca == nullptr) return;
    if (xSemaphoreTake(tranca, portMAX_DELAY) != pdTRUE) return;
    const int64_t agora = agoraEmMs();
    for (uint8_t i = 0; i < N; i++) {
      if (lugares[i].situacao != RESPONDIDO) continue;
      if ((agora - lugares[i].millisDaResposta) >= idadeMaximaEmMs) {
        lugares[i] = Lugar();
      }
    }
    xSemaphoreGive(tranca);
  }

 private:
  //  ABANDONADO existe por causa de uma corrida real: libertar() também serve
  //  para desistir, e se um lugar EM_VOO fosse libertado enquanto a tarefa
  //  servidora ainda o está a trabalhar, um pedir() seguinte reocupava o mesmo
  //  índice — e o servidor escrevia a resposta velha por cima do pedido novo.
  //  Marcar em vez de libertar fecha isso: o lugar não volta a ser oferecido, e
  //  é quem serve que o larga ao responder.
  enum Situacao : uint8_t {
    LIVRE      = 0,
    EM_VOO     = 1,
    RESPONDIDO = 2,
    ABANDONADO = 3
  };

  struct Lugar {
    Bilhete  bilhete          = BILHETE_RECUSADO;
    Situacao situacao         = LIVRE;
    //  Só se lê dentro da tranca, portanto não há leitura partida ao meio a
    //  acautelar.
    int64_t  millisDaResposta = 0;   // instante em que passou a RESPONDIDO
    P        pedido{};
    R        resposta{};
  };

  Lugar             lugares[N];
  QueueHandle_t     entrada        = nullptr;
  SemaphoreHandle_t tranca         = nullptr;
  Bilhete           proximoBilhete = 0;
};

// ============================================================================
//  MECANISMO 3 — Validação de uma trama Modbus recebida
// ============================================================================
//  ISTO É CORPO DE FUNÇÃO NUM FICHEIRO QUE DIZ TER SÓ FORMAS, e a exceção é
//  deliberada. A função é pura: não tem estado, não chama tarefa nenhuma, não
//  guarda nada. É usada pela sondagem_mundo e pelo codec_mundo, que não podem
//  depender um do outro, e a regra "só formas" existe para impedir lógica COM
//  ESTADO aqui dentro — não uma conta sem memória que toda a gente usa e
//  ninguém possui.
//
//  O QUE ELA FAZ
//    Recebe o texto hexadecimal tal como a Base o devolve ("01 04 04 00 00 1A
//    F4 F1 63", com ou sem espaços), converte, confere o CRC e devolve a trama
//    decomposta. Converter e validar é uma função só porque quem precisa de uma
//    precisa sempre da outra.
//
//    O texto chega por dois caminhos, com nomes de campo diferentes:
//      "response"  em cada elemento do values[] do GET /api/data, do contrato,
//                  que é o que o codec_mundo lê;
//      "rx"        na resposta da rota de injeção de comando avulso, que é o que
//                  a sondagem_mundo usa. Essa rota está fora do contrato.
//    Nos dois, null é o contador em silêncio, e cai em TRAMA_SEM_TEXTO.
//
//  UMA EXCEÇÃO NÃO É UMA FALHA
//    "01 84 02 C2 C1" é uma trama perfeitamente válida a dizer "esse endereço
//    não existe", e para a sondagem isso é INFORMAÇÃO: é assim que se sabe que
//    o contador não é trifásico. Sai como TRAMA_EXCECAO, com o código, e é
//    quem chama que decide se aquilo é resposta ou é avaria.
//
//  O COMPRIMENTO NÃO SE PREVÊ
//    Neste contador o campo de quantidade conta OBJETOS, não registos de 16
//    bits: o mesmo "00 01" devolve 2, 4, 6 ou 12 bytes conforme o registo, e o
//    6 nem sequer é par. Não há forma de calcular o comprimento esperado a
//    partir do pedido — o 3.º byte é a única fonte, e a única verificação
//    possível é a coerência entre ele e o total recebido.
// ============================================================================

//  O byte de contagem é um só, portanto 255 é o máximo real. Fica 256 por ser
//  o teto do protocolo e não custar nada.
static const uint16_t TRAMA_MAXIMO_DE_BYTES_DE_DADOS = 256;

enum ResultadoDaTrama : uint8_t {
  TRAMA_VALIDA                 = 0,
  TRAMA_EXCECAO                = 1,   // válida; o contador é que recusou
  TRAMA_SEM_TEXTO              = 2,   // "rx" nulo — o contador não respondeu
  TRAMA_HEXADECIMAL_INVALIDO   = 3,
  TRAMA_CURTA                  = 4,
  TRAMA_LONGA                  = 5,
  TRAMA_CRC_INVALIDO           = 6,
  TRAMA_COMPRIMENTO_INCOERENTE = 7,
  TRAMA_ENDERECO_INESPERADO    = 8,
  TRAMA_FUNCAO_INESPERADA      = 9
};

//  Os dados vêm DENTRO da estrutura e não por ponteiro para fora: quem chama
//  declara-a como variável local, ela nasce e morre com a função, e não há
//  regra de posse nenhuma para documentar nem para alguém esquecer. São ~264 B
//  de pilha, o que numa tarefa com 6 KB não é assunto.
struct TramaModbus {
  ResultadoDaTrama resultado;
  uint8_t          endereco;
  uint8_t          funcao;
  uint8_t          codigoDeExcecao;   // só com TRAMA_EXCECAO
  uint16_t         numeroDeBytes;     // bytes úteis em dados[]
  uint8_t          dados[TRAMA_MAXIMO_DE_BYTES_DE_DADOS];
};

//  CRC-16/Modbus: polinómio 0xA001, resto a viajar com o byte baixo primeiro.
inline uint16_t tramaCrcModbus(const uint8_t* dados, size_t quantidade) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < quantidade; i++) {
    crc ^= (uint16_t)dados[i];
    for (uint8_t bit = 0; bit < 8; bit++) {
      crc = (crc & 1) ? (uint16_t)((crc >> 1) ^ 0xA001) : (uint16_t)(crc >> 1);
    }
  }
  return crc;
}

inline int8_t tramaDigitoHexadecimal(char c) {
  if (c >= '0' && c <= '9') return (int8_t)(c - '0');
  if (c >= 'a' && c <= 'f') return (int8_t)(c - 'a' + 10);
  if (c >= 'A' && c <= 'F') return (int8_t)(c - 'A' + 10);
  return -1;
}

//  O endereço e a função esperados entram como parâmetro de propósito: uma
//  resposta com o endereço certo e a função errada é tão inválida como um CRC
//  mau, e deixar essa comparação para quem chama é garantir que um dia alguém
//  se esquece dela.
inline ResultadoDaTrama validarTramaModbus(const char* texto,
                                           uint8_t     enderecoEsperado,
                                           uint8_t     funcaoEsperada,
                                           TramaModbus& destino) {
  destino.resultado       = TRAMA_SEM_TEXTO;
  destino.endereco        = 0;
  destino.funcao          = 0;
  destino.codigoDeExcecao = 0;
  destino.numeroDeBytes   = 0;

  if (texto == nullptr || texto[0] == '\0') return destino.resultado;

  //  Trama completa: endereço + função + contagem + dados + CRC.
  uint8_t bytes[TRAMA_MAXIMO_DE_BYTES_DE_DADOS + 5];
  size_t  total = 0;
  int8_t  alto  = -1;

  for (const char* p = texto; *p != '\0'; p++) {
    if (*p == ' ' || *p == '\t' || *p == ':' || *p == '-') continue;

    const int8_t valor = tramaDigitoHexadecimal(*p);
    if (valor < 0) {
      destino.resultado = TRAMA_HEXADECIMAL_INVALIDO;
      return destino.resultado;
    }

    if (alto < 0) { alto = valor; continue; }

    if (total >= sizeof(bytes)) {
      destino.resultado = TRAMA_LONGA;
      return destino.resultado;
    }
    bytes[total++] = (uint8_t)(((uint8_t)alto << 4) | (uint8_t)valor);
    alto = -1;
  }

  //  Número ímpar de dígitos. Foi este o caso que a própria Base já apanhou,
  //  e que ela devolve como "hex invalido".
  if (alto >= 0) {
    destino.resultado = TRAMA_HEXADECIMAL_INVALIDO;
    return destino.resultado;
  }

  //  Cinco bytes é o mínimo que existe: é o tamanho de uma trama de exceção.
  if (total < 5) {
    destino.resultado = TRAMA_CURTA;
    return destino.resultado;
  }

  const uint16_t crcRecebido =
      (uint16_t)bytes[total - 2] | ((uint16_t)bytes[total - 1] << 8);
  if (tramaCrcModbus(bytes, total - 2) != crcRecebido) {
    destino.resultado = TRAMA_CRC_INVALIDO;
    return destino.resultado;
  }

  destino.endereco = bytes[0];
  destino.funcao   = bytes[1];

  if (destino.endereco != enderecoEsperado) {
    destino.resultado = TRAMA_ENDERECO_INESPERADO;
    return destino.resultado;
  }

  //  Exceção: a função vem com o bit alto ligado e o 3.º byte é o código do
  //  erro, não uma contagem de bytes.
  if (destino.funcao == (uint8_t)(funcaoEsperada | 0x80)) {
    if (total != 5) {
      destino.resultado = TRAMA_COMPRIMENTO_INCOERENTE;
      return destino.resultado;
    }
    destino.codigoDeExcecao = bytes[2];
    destino.resultado       = TRAMA_EXCECAO;
    return destino.resultado;
  }

  if (destino.funcao != funcaoEsperada) {
    destino.resultado = TRAMA_FUNCAO_INESPERADA;
    return destino.resultado;
  }

  const uint16_t numeroDeBytes = (uint16_t)bytes[2];
  if ((size_t)numeroDeBytes + 5 != total) {
    destino.resultado = TRAMA_COMPRIMENTO_INCOERENTE;
    return destino.resultado;
  }

  memcpy(destino.dados, bytes + 3, numeroDeBytes);
  destino.numeroDeBytes = numeroDeBytes;
  destino.resultado     = TRAMA_VALIDA;
  return destino.resultado;
}

// ============================================================================
//  ESTADOS — as formas
// ============================================================================

// --- estado_codec_mundo (escrito pelo codec_mundo) --------------------------
//  Tem a forma de TODOS os mundos, não só do ativo, e a posição de cada
//  grandeza no vetor é fixa: é a da tabela das grandezas do codec_mundo. Por
//  grandeza:
//
//    existeNoMundo  false -> não existe neste mundo. Nem se olha para o resto.
//    instanteEmMs   0     -> ainda não aconteceu nada (nunca lida, ou expirou)
//    valor                -> só tem significado com instanteEmMs != 0
//
//  O que se mostra de cada grandeza — chave, rótulo, marcas, escala — não vem
//  aqui: está na tabela do codec_mundo, e sai pela função de mostrar dele, que
//  só dá as que existem neste mundo. É por ela que a página sabe o que o
//  cliente pode escolher para o ecrã.
//
//  A validade nunca é publicada. O que sai é valor ou vazio.
//
//  ---------------------------------------------------------------------------
//  O INSTANTE É O DA LEITURA, EM agoraEmMs(), E NÃO UM UTC
//  ---------------------------------------------------------------------------
//  Foi UTC, e isso criava uma dependência circular: o codec_mundo precisava da
//  hora do relogio para carimbar, e o relogio precisava do codec_mundo para ter
//  hora. Com o zero a significar "sem valor", no arranque nada saía — nem o
//  próprio relógio.
//
//  O agoraEmMs() existe desde o arranque e não depende de ninguém, portanto há
//  valores desde o primeiro ciclo. O UTC passa a ser DERIVADO: quem o quer
//  pede-o ao relogio com relogioUtcDe(instanteEmMs), que devolve zero enquanto
//  não houver hora fidedigna. Uma fonte de tempo só, como manda o agoraEmMs().
//
//  O codec_mundo calcula o instante com o que a Base devolve: o tempo dela no
//  momento da resposta (now) e no momento da leitura do registo (at), ambos em
//  milissegundos. Instante = chegada da resposta - (now - at) - metade da
//  duração do pedido HTTP. O erro fica em metade dessa duração.
//
//  ---------------------------------------------------------------------------
//  E PODE SER NEGATIVO
//  ---------------------------------------------------------------------------
//  A Base não reinicia quando o Mostrador reinicia. Uma leitura que ela fez
//  antes do arranque dá um instante antes do zero desta escala: com o Mostrador
//  ligado há 5 min e uma leitura de há 15, o instante é -600000. E a idade da
//  leitura não tem teto — depende do que estiver definido na Base, incluindo
//  comandos que não são do Mostrador.
//
//      idade = agoraEmMs() - instanteEmMs;
//
//  Lido há 10 s antes do arranque, com o aparelho nos 100 s: 100000 - (-10000)
//  = 110000 ms, que é a idade verdadeira.
//
//  O zero continua a ser "sem valor". Uma leitura que caísse exatamente no
//  milissegundo zero ficava escondida até à seguinte, o que não justifica mais
//  código nenhum.
struct GrandezaDoCodec {
  uint16_t identificador;   // ver vocabulario.h
  bool     existeNoMundo;
  int64_t  valor;           // escala definida pela grandeza, em vocabulario.h
  int64_t  instanteEmMs;    // agoraEmMs() da leitura; PODE SER NEGATIVO. 0 = sem valor
};

// --- a leitura do relógio do contador (dentro do estado_codec_mundo) --------
//  O RELÓGIO NÃO É UMA GRANDEZA, pela mesma regra dos REGISTO_* do vocabulario.h:
//  não mede nada, diz que horas são no contador. Lê-se em ciclo como as
//  grandezas — e expira como elas —, mas vem para este campo próprio e não
//  ocupa lugar no vetor. Quem percorre as grandezas nunca o encontra, e por
//  isso não tem de saber que existe.
//
//  O TRABALHO DIVIDE-SE PELO QUE CADA UM SABE
//    codec_mundo  os bytes: onde está cada campo. PARTE, NÃO JULGA — uma
//                 trama Modbus válida com doze bytes é uma leitura, mesmo com
//                 um campo a 0xFF. Ninguém fora dele vê a trama.
//    relogio      o significado E A VALIDAÇÃO: gamas, "não especificado", dia
//                 coerente com o mês e com o dia da semana, bits de inválido e
//                 duvidoso, verão ou inverno, região, UTC, deriva, saltos.
//
//  Era o codec que conferia as gamas, e recusava a leitura inteira sem dizer
//  porquê: o que o contador mandou perdia-se. Agora chega tudo ao relogio, que
//  diz no log que campo falhou e com que valor, e o diagnóstico do codec_mundo
//  mostra a leitura tal como veio.
//
//  SALVAGUARDA: ESTE CAMPO É CRU E SÓ O relogio O LÊ PARA USAR. Quem quer
//  horas pede-as ao relogio — o estado_tempo, ou as funções dele —, nunca a
//  este campo. O diagnóstico do codec_mundo lê-o também, mas só para o mostrar
//  na bancada.
//
//  É HORA LEGAL, tal como o contador a dá. O byte de estado viaja cru porque é
//  ele que desambigua a hora repetida de outubro — entre a uma e as duas, a
//  hora legal sozinha corresponde a dois UTC — e porque os bits 0 (valor
//  inválido) e 1 (valor duvidoso) dizem ao relogio se pode confiar na leitura.
//  O bit 7 é a hora de verão.
//
//  Os componentes de data e hora são partes de calendário, não quantidades de
//  tempo, e ficam no tipo mais curto que lhes serve. As gamas escritas ao lado
//  são as do catálogo de comandos; um campo fora delas — tipicamente 0xFF, ou
//  0xFFFF no ano — é "não especificado", e chega aqui na mesma.
//
//  O desvio vem 0x8000 (não especificado) e não se usa. Guarda-se cru, tal como
//  o statusControlCru do mundo: é o que permite perceber uma leitura estranha
//  em campo sem lá ir com um portátil. Pela mesma razão se guarda o dia da
//  semana, que o relogio tira da data mas confere contra este.
struct LeituraDoRelogio {
  int64_t  instanteEmMs;   // como nas grandezas: PODE SER NEGATIVO. 0 = sem leitura
  uint16_t ano;            // 2000..2099
  uint8_t  mes;            // 1..12
  uint8_t  dia;            // 1..31
  uint8_t  diaDaSemana;    // 1 = segunda .. 7 = domingo, como o DLMS — NÃO o tm_wday
  uint8_t  hora;           // 0..23, hora LEGAL
  uint8_t  minuto;         // 0..59
  uint8_t  segundo;        // 0..59
  uint8_t  centesimos;     // 0..99
  uint8_t  estadoCru;      // DLMS: bit 7 verão, bit 0 inválido, bit 1 duvidoso
  uint16_t desvioCru;      // 0x8000 = não especificado
};

// --- a lista de parâmetros na Base (dentro do estado_codec_mundo) -----------
//  O codec_mundo garante que a Base lê o que o mundo precisa, pela
//  reconciliação do contrato. Isto diz em que ponto ela está, para
//  o ecrã e a consola dizerem ao utilizador o que se passa.
//
//  ZERO É "AINDA NÃO CORREU", como no tarifário: uma estrutura lida com "= {}"
//  antes de o codec_mundo publicar tem de dizer que não sabe.
enum SituacaoDaListaDaBase : uint8_t {
  LISTA_POR_ARRANCAR      = 0,
  LISTA_A_AGUARDAR_MUNDO  = 1,   // estaApurado ainda falso
  LISTA_MUNDO_SEM_LISTA   = 2,   // mundo ou versão HAN sem lista definida:
                                 // não se toca na Base
  LISTA_A_RECONCILIAR     = 3,   // GET, remove ou upsert em curso
  LISTA_ACERTADA          = 4,   // a Base tem o que o mundo precisa
  LISTA_BASE_CHEIA        = 5,   // too_many_parameters: só um humano resolve,
                                 // mas volta a tentar-se de 5 em 5 min
  LISTA_FALHOU            = 6    // outra falha; volta a tentar-se em 30 s
};

//  Códigos PRÓPRIOS do codec_mundo para o codigoDaUltimaFalha, nos casos em que
//  a Base respondeu 200 e mesmo assim não serve. Ficam abaixo de -199 para não
//  colidirem com os do HTTPClient (-1 a -11) nem com os da base (-100 a -106).
//
//  Leitura do codigoDaUltimaFalha, por gama:
//     400            invalid_request — erro do Mostrador a montar o pedido
//     500            storage_error — flash da Base
//     -1 a -11       a Base não respondeu
//     -100 a -103    nem se tentou, ou a resposta não coube (tarefa base)
//     -104 a -106    a Base respondeu, mas o corpo não chegou inteiro, ou veio
//                    numa forma que a tarefa base não lê (tarefa base)
//     -201 a -204    os de baixo
//     -211 a -215    o JSON não se analisa, com a causa
//
//  O -200 FICOU LIVRE E NÃO SE REAPROVEITA. Juntava numa causa só três coisas
//  diferentes — o JSON que não se lê, a falta do now e a falta do values —, e
//  um valor antigo num log gravado não pode passar a querer dizer outra coisa.
static const int LISTA_NAO_CONFERE       = -201;  // 200, mas a lista devolvida
                                                  // não é a desejada
static const int LISTA_NAO_COUBE         = -202;  // o corpo do POST não coube
static const int LISTA_SEM_RESPOSTA      = -203;  // a tarefa base não devolveu
                                                  // o pedido dentro do prazo
static const int LISTA_FORMA_INESPERADA  = -204;  // 200, o JSON lê-se, mas falta
                                                  // o que o contrato garante

//  O JSON QUE NÃO SE ANALISA leva a causa no próprio código: este valor menos o
//  código do DeserializationError do ArduinoJson. Com a versão de hoje:
//     -211 vazio, -212 incompleto, -213 inválido, -214 sem memória,
//     -215 demasiado fundo
//  O incompleto era o sintoma de um corpo cortado; desde que a tarefa base o
//  apanha antes, um -212 quer dizer que alguma coisa nova está a cortar.
static const int LISTA_JSON_ILEGIVEL     = -210;

struct EstadoCodecMundo {
  GrandezaDoCodec     grandezas[NUMERO_MAXIMO_DE_GRANDEZAS];
  uint8_t             numeroDeGrandezas;
  LeituraDoRelogio    relogio;

  // --- a lista na Base ---
  SituacaoDaListaDaBase situacaoDaLista;
  int64_t               segundosAteNovaTentativa;   // 0 fora de BASE_CHEIA e FALHOU
  int32_t               codigoDaUltimaFalha;        // 0 = sem falha
};

// --- estado_mundo (escrito pela sondagem_mundo) -----------------------------
//  O retrato do que o contador é. Fonte de verdade, nada disto é configurável.
//
//  NÃO MUDA EM EXECUÇÃO. Uma vez apurado, o retrato fica o mesmo até ao
//  reinício. Se a revisão diária der pelo contador diferente, a sondagem_mundo
//  volta a publicar o estaApurado a falso e pede o reinício; o mundo novo só
//  existe no arranque seguinte.
//
//  Quem lê não tem portanto de tratar uma mudança de mundo: trata só o
//  estaApurado a falso, e isso é sempre PARAR — nada de leituras novas, nada de
//  acumular. O codec_mundo já o faz assim.
enum Ligacao : uint8_t {
  LIGACAO_POR_APURAR = 0,
  LIGACAO_MONOFASICA = 1,
  LIGACAO_TRIFASICA  = 2
};

enum CicloHorario : uint8_t {
  CICLO_POR_APURAR = 0,
  CICLO_SEMANAL    = 1,
  CICLO_DIARIO     = 2
};

struct EstadoMundo {
  bool         estaApurado;        // false até a sondagem concluir
  Ligacao      ligacao;
  bool         temExportacao;
  uint32_t     potenciaContratadaEmVa;
  CicloHorario ciclo;             // derivado do calendarioAtivo: CD/CS

  //  Versão do protocolo HAN, tirada dos bits 5:4 do primeiro octeto do
  //  registo de status control, e guardada CRUA: 0 = V0, 1 = V1. Interessa ao
  //  codec_mundo, porque muda as tramas que ele usa.
  //
  //  O zero NÃO significa "por apurar" — é uma versão legítima. Quem garante
  //  que o valor vale é o estaApurado, como para todos os outros campos.
  uint8_t      versaoHan;

  //  Os dois octetos crus do mesmo registo, guardados de propósito: é o que
  //  permite perceber uma leitura estranha em campo sem lá ir com um portátil.
  uint8_t      statusControlCru[2];

  //  O nome do calendário ativo TAL COMO O CONTADOR O DEVOLVE, com os espaços
  //  incluídos: "CD3T  ", "CS3T  ". Guarda-se cru e interpreta-se por cima —
  //  hoje só o ciclo (CD = diário, CS = semanal); o resto quando fizer falta.
  char         calendarioAtivo[7];

  //  Quando é que este retrato foi tirado. O UTC fica a zero quando ainda não
  //  havia hora fidedigna, o que no arranque é o caso NORMAL e não uma avaria:
  //  o relógio estabelece-se depois de o mundo estar apurado, por construção.
  //  O millis serve para dizer há quanto tempo, mesmo sem hora nenhuma.
  int64_t      apuradoEmUtc;       // 0 = não havia hora
  int64_t      apuradoEmMillis;

  //  O mesmo tempo já escrito pelo formatarDuracao. Um 157601 não se lê, e
  //  quem mostra o estado — consola, página, ecrã — não tem de repetir a conta
  //  cada um à sua maneira. Não envelhece: é a formatação de um número fixo, o
  //  tempo de vida do aparelho no instante em que o retrato foi tirado.
  char         apuradoEmMillisTexto[LARGURA_DA_DURACAO];
};

// --- estado_configuracao (escrito pela configuração) ------------------------
//  ANTES DE OLHAR PARA QUALQUER VALOR, quem lê confere o estaPublicada. Falso
//  significa que a configuração ainda não publicou: o que se leu são os zeros
//  com que o Estado<T> nasce, ou os da própria estrutura de quem chamou (ver o
//  "= {}" do esquema), e nenhum campo tem significado.
//
//  Verdadeiro garante valores válidos, sempre: quem lê nunca sabe se vieram do
//  ficheiro do utilizador ou dos de fábrica. A partir daí não existe estado
//  "por configurar".
//
//  São duas perguntas diferentes, e por isso dois campos:
//    estaPublicada  posso ler valores?         — quem só precisa de parâmetros
//    flashMontada   posso tocar em ficheiros?  — quem usa o LittleFS
//  Com a flash avariada a configuração publica na mesma, de fábrica, com o
//  flashMontada a falso para sempre. Quem esperasse por ele só para ler um
//  parâmetro ficava parado — e a rede, por exemplo, ficava sem AP.
//
//  QUEM MONTA A FLASH É O armazenamento, que é o dono dela. A configuracao
//  espera pela montagem antes de ler o ficheiro e copia o resultado para o
//  flashMontada, que continua a querer dizer o mesmo para quem o lê.
enum CaminhoParaABase : uint8_t {
  BASE_PELA_STA = 0,   // Mostrador e Base na rede do cliente. Precisa do IP.
  BASE_PELO_AP  = 1    // Base cliente do AP do Mostrador (casa sem internet).
                       // O IP não se configura: é o AP que o atribui, e
                       // descobre-se pela lista de clientes associados.
};

enum RegiaoErse : uint8_t {
  REGIAO_CONTINENTE = 0,
  REGIAO_MADEIRA    = 1,
  REGIAO_ACORES     = 2
};

enum OpcaoTarifaria : uint8_t {
  OPCAO_SIMPLES      = 0,
  OPCAO_BI_HORARIA   = 1,
  OPCAO_TRI_HORARIA  = 2
};

//  O método com que a reconstrução preenche as lacunas dos dados, a partir do
//  que ficou na memória permanente.
enum EstimacaoDeLacunas : uint8_t {
  LACUNAS_PERFIL_DE_CONSUMO  = 0,
  LACUNAS_POTENCIA_CONSTANTE = 1
};

//  O que uma reposição apaga. Os âmbitos são cumulativos de cima para baixo, e
//  a mesma escada serve o botão físico, a rota /repor e a consola — há um só
//  executor por âmbito.
//
//  A marca é da configuracao, que a colhe no arranque. A formatação do
//  REPOR_TUDO executa-a o armazenamento, antes de montar; o resto, a
//  configuracao, pelas funções de ficheiro do armazenamento.
enum AmbitoDeReposicao : uint8_t {
  REPOR_NADA         = 0,
  REPOR_REDE         = 1,   // credenciais e caminho até à Base. Não toca em dados.
  REPOR_CONFIGURACAO = 2,   // o ficheiro inteiro. Não toca em dados.
  REPOR_TUDO         = 3    // o LittleFS formatado: configuração e dados
};

struct EstadoConfiguracao {
  bool             estaPublicada;      // false = nada aqui tem significado
  bool             veioDeFabrica;      // não havia ficheiro utilizável
  bool             flashMontada;       // ninguém toca em ficheiros antes disto
  //  As duas maneiras de um parâmetro cair para o de fábrica ao ler o ficheiro.
  //  Contam-se em separado porque têm destinos diferentes: as chaves em falta
  //  acrescentam-se logo ao ficheiro; os valores inválidos ficam lá como estão.
  uint8_t          camposEmFalta;      // chaves que o ficheiro não tinha
  uint8_t          camposInvalidos;    // valores que a tabela recusou

  // --- rede ---
  char             nomeDoAp[33];
  char             passwordDoAp[65];
  char             enderecoDoAp[16];   // 192.168.5.1 — NÃO pode colidir com a Base
  char             nomeMdns[33];       // vazio = sem mDNS

  char             nomeDaRede[33];
  char             passwordDaRede[65];

  CaminhoParaABase caminhoParaABase;
  char             enderecoDaBase[16]; // só tem uso em BASE_PELA_STA
  char             chaveBaseMostrador[13]; // a mesma na Base e no Mostrador;
                                           // vazia = sem chave; senão, doze algarismos

  // --- ecrã ---
  uint8_t          brilho;                    // 0..100

  //  Duração, logo int64_t como todo o tempo. A tabela descritora da
  //  configuracao tem de saber ler e escrever campos de oito bytes.
  int64_t          tempoPorEcraEmSegundos;
  //  As grandezas escolhidas, pelo RESUMO DA CHAVE de cada uma (o
  //  resumoDaChave, mais abaixo): 4 B em vez do texto, porque este estado é
  //  copiado por muitas tarefas. Quem mostra o nome — a página — calcula o
  //  resumo das chaves que conhece e casa-as; o firmware nunca volta atrás.
  uint32_t         chavesDoEcra[NUMERO_MAXIMO_DE_GRANDEZAS_NO_ECRA];
  uint8_t          numeroDeChavesDoEcra;

  // --- OTA ---
  char             urlDoFirmware[97];
  bool             verificacaoAutomatica;
  uint8_t          horaDaVerificacao;         // hora LEGAL do dia, não UTC

  // --- ligação remota ---
  char             chaveDoTunel[33];          // vazia = sem ligação remota
  char             urlDoRelay[97];

  // --- tarifário e consumos ---
  uint8_t          diaDeFaturacao;            // 1..28, para existir em todos os meses
  RegiaoErse       regiao;
  OpcaoTarifaria   opcaoTarifaria;

  //  Preços em CENTÉSIMOS DE CÊNTIMO, quatro casas decimais em euros:
  //  0,1544 €/kWh grava-se 1544. Inteiro e
  //  não vírgula flutuante, para não haver comparações de floats espalhadas
  //  pelo código.
  //
  //  Guardam-se os preços das TRÊS opções, não só os da opção em vigor: mudar
  //  de tarifário não obriga a reintroduzir nada, e a simulação de opções
  //  alternativas no browser passa a ter os números todos.
  uint32_t         custoDaPotenciaContratada;   // por dia
  uint32_t         custoSimples;                // por kWh
  uint32_t         custoBiEmVazio;
  uint32_t         custoBiForaDeVazio;          // cheia e ponta juntas
  uint32_t         custoTriEmVazio;
  uint32_t         custoTriEmCheia;
  uint32_t         custoTriEmPonta;
  uint32_t         receitaDaInjecao;            // por kWh injetado

  //  Verdadeiro: a receita da injeção é descontada ao custo, na mesma fatura.
  //  Falso: é faturada à parte.
  bool             receitaAbateCusto;

  //  precosComIva diz se os preços acima JÁ o incluem. É o que permite ao
  //  cálculo saber se tem de o acrescentar — os preços das comercializadoras
  //  tanto aparecem de uma maneira como da outra.
  uint8_t          taxaDeIva;                   // percentagem
  bool             precosComIva;

  // --- dados ---
  uint8_t          limiarDeAmostras;          // 0 = grava a média com o que houver

  //  A noite, em hora LEGAL e com as duas horas incluídas: 3 e 4 é das 03:00
  //  às 04:59. Um início depois do fim atravessa a meia-noite; iguais são uma
  //  hora só.
  uint8_t          horaInicialDaNoite;        // 0..23
  uint8_t          horaFinalDaNoite;          // 0..23

  // --- reconstrução ---
  EstimacaoDeLacunas estimacaoDeLacunas;

  //  Em DÉCIMAS: 20 é um fator de 2,0. Um salto do totalizador acima do que
  //  este fator vezes a potência contratada consegue no tempo entre as duas
  //  leituras é uma descontinuidade, e não energia.
  uint8_t          limiteDoFatorDeImportacao;   // A+; 10..255 = 1,0..25,5
  uint8_t          limiteDoFatorDeExportacao;   // A-; 10..255 = 1,0..25,5

  // >>> AQUI: o CICLO HORÁRIO (semanal/diário) NÃO está nesta estrutura de
  //     propósito. O EstadoMundo já o tem, apurado do contador. Pô-lo também
  //     aqui criava duas fontes de verdade a poder discordar. Se a sondagem não
  //     conseguir apurá-lo em hardware, então passa a ser configuração e entra
  //     aqui — e sai do EstadoMundo. Decisão a tomar com contador na mão. <<<
};

//  A TABELA DESCRITORA — a forma, que fica aqui; o conteúdo vive no
//  configuracao.ino, que é quem a percorre.
//
//  Está neste ficheiro pela mesma razão mecânica de sempre: aparece nas
//  assinaturas, e o IDE gera protótipos até para as funções static.
//
//  O nome é DescritorDeConfiguracao e não DescritorDeParametro porque este
//  último já existe no codec_mundo.ino — e num projeto de uma só unidade de
//  compilação, dois tipos com o mesmo nome é um erro, não um detalhe.
enum TipoDeParametro : uint8_t {
  PARAMETRO_TEXTO     = 0,
  PARAMETRO_INTEIRO   = 1,
  PARAMETRO_BOOLEANO  = 2,
  PARAMETRO_ENUM      = 3,
  PARAMETRO_GRANDEZAS = 4    // a lista do ecrã, que é dois campos e não um
};

//  O grupo dá a árvore do JSON, os títulos da consola e o âmbito REPOR_REDE.
enum GrupoDeParametro : uint8_t {
  GRUPO_REDE         = 0,
  GRUPO_ECRA         = 1,
  GRUPO_OTA          = 2,
  GRUPO_REMOTO       = 3,
  GRUPO_TARIFARIO    = 4,
  GRUPO_DADOS        = 5,
  GRUPO_RECONSTRUCAO = 6
};

static const uint8_t NUMERO_DE_GRUPOS_DE_PARAMETROS = 7;

//  A tabela é o MAPA do estado, não o estado: guarda onde cada parâmetro vive
//  dentro do EstadoConfiguracao. Quem consome continua a escrever c.brilho,
//  com o tipo verificado pelo compilador.
//
//  No texto, as regras sobre o vazio são o minimo e o aceitaVazio: mínimo zero
//  aceita texto vazio (e vazio apaga); mínimo acima de zero recusa-o, a não ser
//  que o aceitaVazio faça do vazio um valor à parte — e aí o mínimo vale só
//  para o texto que não está vazio.
struct DescritorDeConfiguracao {
  const char*      chave;
  GrupoDeParametro grupo;
  TipoDeParametro  tipo;
  uint16_t         deslocamento;    // offsetof no EstadoConfiguracao
  uint16_t         tamanho;         // sizeof do campo
  int32_t          minimo;          // texto: comprimento mínimo; 0 aceita vazio
  int32_t          maximo;          // texto: comprimento máximo
  int32_t          fabricaInteiro;
  const char*      fabricaTexto;    // vazio com derivado = calcula-se do MAC
  bool             segredo;         // nunca sai pela API
  bool             derivado;        // vazio de fábrica significa "calcular"
  const char*      opcoes;          // enum: lista separada por barras
  const char*      permitidos;      // texto: caracteres aceites; nullptr = qualquer
  bool             aceitaVazio;     // texto: vazio aceite mesmo com mínimo acima de zero

  //  O que a página mostra. A página não sabe nada dos parâmetros: tira daqui,
  //  pelo esquema, o nome, a ajuda, a escala, a unidade e os nomes das opções.
  //  nullptr quer dizer "não tem"; vazio é engano, e a verificação recusa-o.
  const char*      rotulo;          // obrigatório; pode ter acentos
  uint8_t          casas;           // inteiro: mostra-se dividido por 10^casas
  const char*      unidade;         // inteiro: nullptr = sem unidade
  const char*      ajuda;           // nullptr = sem ajuda
  const char*      rotulosDasOpcoes;// enum: um rótulo por opção, pela mesma ordem
};

//  A escada do botão de reposição: tempo premido -> âmbito. Mudar o gesto é
//  mexer só na tabela que usa esta forma.
struct PatamarDoBotao {
  int64_t           milissegundosMinimos;
  AmbitoDeReposicao ambito;
  bool              exigeConfirmacao;
};

// --- estado_rede (escrito pela rede) ----------------------------------------
//  A situação da STA é o que o ecrã lê para dizer ao utilizador o que se passa.
//  São quatro e não duas porque "não há credenciais" e "há credenciais e não
//  pega" pedem mensagens diferentes: uma manda configurar, a outra manda
//  esperar. O staLigada continua a existir, derivado desta, para não obrigar
//  ninguém a mudar.
enum SituacaoDaSta : uint8_t {
  STA_SEM_CREDENCIAIS = 0,
  STA_A_LIGAR         = 1,
  STA_LIGADA          = 2,
  STA_A_AGUARDAR      = 3    // falhou; conta o tempo até tentar outra vez
};

//  Por onde está a Base de facto. Não é o CaminhoParaABase da configuração,
//  que só ordena a procura: este apura-se do endereço onde ela foi achada.
//  Zero é "por saber", para um estado lido com "= {}" não afirmar nada.
enum CaminhoDaBaseApurado : uint8_t {
  CAMINHO_DA_BASE_POR_SABER = 0,
  CAMINHO_DA_BASE_PELO_AP   = 1,
  CAMINHO_DA_BASE_PELA_STA  = 2
};

struct EstadoRede {
  bool    apNoAr;
  char    nomeDoAp[33];
  char    ipDoAp[16];

  bool         staLigada;              // == (situacaoDaSta == STA_LIGADA)
  SituacaoDaSta situacaoDaSta;
  char    ipDaSta[16];
  int32_t rssi;
  uint8_t canal;

  uint32_t tentativasFalhadasSeguidas;
  int64_t  segundosAteNovaTentativa;   // 0 quando não está a aguardar

  //  A razão que o Wi-Fi deu na última falha da STA — uma tentativa que
  //  esgotou o prazo, ou a rede que caiu —, nos números do ESP-IDF. Fica
  //  depois de a STA voltar a ligar, para se ver o que se passou. 0 = ainda
  //  não houve falha, ou o Wi-Fi não deu razão.
  uint8_t  razaoDaUltimaFalha;

  //  O ponto de acesso a que a STA está ligada: com extensores, várias redes
  //  têm o mesmo nome, e é o BSSID que diz qual delas é. Zeros sem STA.
  uint8_t  bssid[6];

  //  A sondagem de pontos, que troca de extensor quando o sinal piorou. Como
  //  funciona está no rede.ino; aqui fica só o que o diagnóstico mostra.
  //
  //    referência       o ponto com que se compara uma ligação nova. Vive em
  //                     RAM: depois de um arranque não há nenhuma.
  //    situação         uint8_t e não o enum, que é interior da rede; quem o
  //                     escreve por extenso é a função de mostrar dela.
  //    resultado        o que concluiu a última sondagem; uint8_t pela mesma
  //                     razão da situação.
  //    sem melhoria     sondagens seguidas que não acharam ponto melhor.
  //    sem referência   sondagens seguidas em que o ponto de referência não
  //                     apareceu.
  //  Os dois contadores ficam com o último valor depois de a sondagem desarmar.
  bool     temReferencia;
  uint8_t  bssidDeReferencia[6];
  int32_t  rssiDeReferencia;
  uint8_t  situacaoDaSondagem;
  uint8_t  resultadoDaUltimaSondagem;
  int64_t  segundosAteNovaSondagem;   // 0 fora de armada, ou já em atraso
  uint8_t  sondagensSemMelhoria;
  uint8_t  sondagensSemReferencia;

  bool     mdnsNoAr;                   // a ligacao_local espera por isto para
                                       // anunciar o serviço, que é quem sabe o porto

  //  Onde mora a Base, já resolvida. Quem fala com ela lê este campo e nunca
  //  sabe se veio da configuração ou da descoberta. Vazio = ainda não se sabe,
  //  que é a mesma regra do mDNS e da chave do túnel.
  char     enderecoDaBase[16];

  //  Por onde a Base está de facto, tirado do endereço dela: na sub-rede do AP
  //  está pelo AP, senão está pela STA. Não é a configuração — essa só diz por
  //  onde se procura primeiro. Por saber enquanto não houver endereço.
  CaminhoDaBaseApurado caminhoDaBase;

  //  O sinal com que o AP do Mostrador recebe a Base, em dBm. Só pelo AP: pela
  //  STA, o Mostrador não vê o sinal da Base ao router. 0 = não se sabe.
  int32_t  rssiDaBase;

  //  A descoberta da Base, para o diagnóstico. Os graus são uint8_t e não o
  //  enum, porque o enum é interior da rede: o significado de cada número é
  //  dela, e é ela quem o escreve por extenso na função de mostrar.
  //
  //    grauDaDescoberta    onde vai a procura agora
  //    grauQueAchou        por onde a Base apareceu; o grau "parada" aqui
  //                        significa que não foi achada, foi dada na
  //                        configuração. Só vale com enderecoDaBase preenchido.
  uint8_t  grauDaDescoberta;
  uint8_t  grauQueAchou;

  //  O próximo octeto que o varrimento da sub-rede vai experimentar, de 1 a
  //  254. 0 = não está a varrer.
  uint8_t  proximoDoVarrimento;

  //  Quanto falta para recomeçar a procura, entre duas voltas que acabaram sem
  //  achar a Base. 0 fora dessa pausa. Preso a zero, como o
  //  segundosAteNovaTentativa.
  int64_t  segundosAteNovaDescoberta;

  //  O instante desta publicação, para quem mostra os valores dizer de quando
  //  são.
  int64_t  apuradoEmMs;
};

// --- estado_base (escrito pela base) ----------------------------------------
//  O resultado da ÚLTIMA interação. Base não responder e contador não
//  responder são falhas distintas, e nenhuma delas se apura aqui: aqui só se
//  sabe se a Base falou.
//
//  Três contadores e não dois, porque "não respondeu" e "nem se tentou" são
//  factos diferentes e têm consumidores diferentes. O `falhasSeguidas` é o que
//  faz a rede redescobrir a Base ao fim de cinco; se um pedido sem caminho
//  contasse aí, a base mandava a rede procurar o que a rede já anda a procurar.
struct EstadoBase {
  bool     estaContactavel;

  int64_t  millisDaUltimaResposta;
  int      ultimoCodigoHttp;
  uint32_t pedidosFeitos;         // houve transação, boa ou má
  uint32_t falhasSeguidas;        // seguidas SEM resposta, com caminho no ar
  uint32_t naoTentados;           // nem chegou a haver tentativa
  int64_t  duracaoDoUltimoPedidoEmMs;
};

// --- estado_tempo (escrito pelo relogio) ------------------------------------
//  UMA FONTE SÓ: a leitura do relógio do contador que o codec_mundo publica no
//  estado_codec_mundo. O relogio não fala com a Base — estabelecer a hora e
//  mantê-la são a mesma coisa, feita com a mesma leitura.
//
//  O par (utc, millisDoCarimbo) é o que liga as duas bases: qualquer instante
//  em agoraEmMs() se converte em UTC por utc + (instante - millisDoCarimbo),
//  e a diferença pode ser negativa — uma leitura anterior ao carimbo. É isso
//  que a relogioUtcDe faz, e só ela.
//
//  O CARIMBO É UM INSTANTE DO SISTEMA. A leitura do relógio que o estabelece
//  pode ser anterior ao arranque; o relogio leva-a ao "agora" antes de
//  carimbar — utc da leitura mais os segundos inteiros da idade dela — e
//  carimba com o instante desse segundo, que é um agoraEmMs() de há menos de
//  um segundo. Assim o par fica exato ao milissegundo sem o utc deixar de ser
//  um número inteiro de segundos.
//
//  ---------------------------------------------------------------------------
//  PORQUE É QUE O UTC É EM SEGUNDOS E OS INSTANTES EM MILISSEGUNDOS
//  ---------------------------------------------------------------------------
//  São DUAS escalas, as duas em int64_t, e cada uma tem a unidade do que mede:
//
//    instantes do sistema   agoraEmMs(), em ms desde o arranque. Servem para
//                           medir durações e idades, onde o milissegundo conta.
//    UTC                    segundos desde 1970, a convenção de toda a gente:
//                           o time_t, o gmtime_r, o t0 do cabeçalho dos
//                           ficheiros, a aritmética dos quartos de hora (900),
//                           a revisão das 03:07. A resolução do relógio do
//                           contador é o segundo, e não há mais precisão do
//                           que essa para dar.
//
//  A ponte entre as duas é este par, e só ele. Os nomes dizem a unidade: o que
//  é em ms acaba em Ms ou chama-se millis; o UTC chama-se utc e é segundos.
//
//  ---------------------------------------------------------------------------
//  DUAS PERGUNTAS, DUAS BANDEIRAS
//  ---------------------------------------------------------------------------
//    existeHora     há hora utilizável? Fica verdadeira com a primeira leitura
//                   aceite e NÃO volta a falso em execução: sem leituras, a
//                   hora mantém-se pelo cristal, que deriva menos de um
//                   segundo por dia. É o que os logs, a sondagem, a erse e as
//                   agregações perguntam.
//    estaConfirmada o contador está a confirmá-la AGORA? Verdadeira enquanto o
//                   estado_codec_mundo tiver leitura do relógio e o relogio a
//                   tiver aceitado. Cai quando a leitura expira ou é recusada.
//
//  Quanto tempo a hora anda em roda livre lê-se no millisDaUltimaSincronizacao:
//  é o instante da última leitura aceite, e a idade calcula-se quando se
//  pergunta — um "segundos desde" publicado ficava velho no instante seguinte.
struct EstadoTempo {
  int64_t  utc;                          // segundos desde a época, SEMPRE UTC; 0 = sem hora
  bool     existeHora;
  bool     estaConfirmada;

  //  O logsUtcDoEvento e a relogioUtcDe subtraem-lhe o instante que querem
  //  converter, que vem da mesma fonte.
  int64_t  millisDoCarimbo;              // agoraEmMs() a que o utc corresponde

  //  Instante da última leitura ACEITE. PODE SER NEGATIVO, como os instantes
  //  das leituras do contador. 0 = nunca houve.
  int64_t  millisDaUltimaSincronizacao;
};

//  Uma hora legal decomposta, tal como o relogio a devolve a partir de um UTC.
//  Vive aqui porque anda em assinaturas (relogioParaHoraLegal). A região sai da
//  configuração, lida pelo próprio relogio; quem pede só entrega o UTC.
//
//  São componentes de calendário, não quantidades de tempo: ficam curtos.
struct HoraLegal {
  uint16_t ano;
  uint8_t  mes;            // 1..12
  uint8_t  dia;            // 1..31
  uint8_t  diaDaSemana;    // 0 = domingo .. 6 = sábado, como o tm_wday
  uint8_t  hora;           // 0..23
  uint8_t  minuto;         // 0..59
  uint8_t  segundo;        // 0..59
  bool     eVerao;         // hora legal de verão em vigor nesse instante
};

// --- estado_erse (escrito pela erse) ----------------------------------------
//  O PERÍODO HORÁRIO DE UM QUARTO DE HORA, EM TRÊS RESPOSTAS
//
//    diário      vazio, cheia ou ponta, pela folha tri-horária da região no
//    semanal     ciclo diário e no semanal. Não dependem da opção do cliente,
//                e saem sempre os dois, qualquer que seja o ciclo do contador.
//                É por eles que se acumula: com seis baldes (V/C/P × diário e
//                semanal), o histórico serve qualquer opção nos dois ciclos, a
//                de hoje ou uma simulada.
//
//    aplicável   o que se aplica ao cliente: a opção dele, no ciclo do
//                contador. No tri é o próprio período; no bi é vazio ou fora
//                de vazio; no simples é único.
//
//  O bi deriva-se do tri: vazio fica vazio, cheia e ponta são fora de vazio.
//  Vale porque os vazios do bi e do tri coincidem em todas as regiões e
//  ciclos, e isso não se assume: a erse confere-o no arranque, contra a folha
//  do bi que a tabela ainda traz, e diz no log se deixar de ser verdade.
//
//  OS NÚMEROS SÃO OS DO CONTADOR: o registo do período do contador dá
//  1 = vazio, 2 = ponta, 3 = cheia. Com os mesmos números, comparar o que a
//  ERSE diz com o que o contador publica é uma igualdade, e o nome escreve-se
//  pela mesma função nos dois lados. O contador admite até seis períodos; de 4
//  a 9 fica livre para eles. Os que só existem na aplicação ao cliente ficam a
//  partir de 10, fora do caminho.
enum Periodo : uint8_t {
  PERIODO_POR_APURAR    = 0,
  PERIODO_VAZIO         = 1,
  PERIODO_PONTA         = 2,
  PERIODO_CHEIA         = 3,
  //  4 a 9: reservados para períodos do contador.
  PERIODO_FORA_DE_VAZIO = 10,  // bi-horário: cheia e ponta juntas
  PERIODO_UNICO         = 11   // simples: não há períodos, e isso é resposta
};

//  Em que situação está a erse: pronta, ou o que lhe falta para o estar. ZERO
//  É "AINDA NÃO CORREU" e não "pronta": uma estrutura lida com "= {}" antes de
//  a tarefa publicar tem de dizer que não sabe, nunca que sabe.
//
//  A ordem dos valores é a ordem em que se verificam — a primeira que falhar é
//  a que se diz, porque é a que tem de ser resolvida primeiro. Os três períodos
//  saem juntos ou não sai nenhum: o aplicável precisa do ciclo do contador, e
//  portanto sem mundo não há nenhum. Vale para as três opções: o simples
//  também precisa dos períodos, e portanto do mundo e da tabela.
enum SituacaoDaErse : uint8_t {
  ERSE_POR_ARRANCAR            = 0,
  ERSE_PRONTA                  = 1,
  ERSE_SEM_CONFIGURACAO        = 2,   // estaPublicada ainda falso
  ERSE_MUNDO_POR_APURAR        = 3,   // estaApurado ainda falso
  ERSE_CALENDARIO_DESCONHECIDO = 4,   // mundo apurado, ciclo por apurar
  ERSE_RAMO_INEXISTENTE        = 5,   // região ou opção que a tabela não tem
  ERSE_TABELA_INVALIDA         = 6,   // JSON, versão ou folha estragados
  ERSE_SEM_HORA                = 7,   // UTC a zero: não havia hora
  ERSE_SEM_HORA_LEGAL          = 8    // o relogio não soube converter
};

//  O que a erseClassificarPeriodo devolve. O início do quarto é a chave: quem
//  fecha um quarto às 08:00 pergunta pelo quarto que começou às 07:45, e a
//  resposta diz a que quarto se refere.
//
//  Os desvios das três regiões são horas inteiras, portanto as fronteiras dos
//  quartos em UTC e em hora legal coincidem: inicioDoQuarto = utc - utc % 900.
//
//  Com a situação pronta, os três períodos vêm preenchidos. Sem ela, vêm os
//  três por apurar.
struct ClassificacaoDoPeriodo {
  Periodo        periodoDiario;      // V/C/P no ciclo diário: é por ele que se acumula
  Periodo        periodoSemanal;     // V/C/P no ciclo semanal: idem
  Periodo        periodoAplicavel;   // a opção do cliente, no ciclo do contador
  SituacaoDaErse situacao;
  int64_t        inicioDoQuarto;     // UTC; 0 quando não havia hora
};

//  O "agora", para o ecrã, a consola e quem só quer saber o presente. Para
//  classificar uma medição, chama-se a erseClassificarPeriodo com o UTC dela.
//
//  Republicado a cada passagem da tarefa (no máximo de 30 em 30 s), mesmo sem
//  mudança: o validadoEmMs é o que deixa o leitor saber que não é antigo.
//
//  OS TRÊS PERÍODOS DO AGORA vêm juntos, com o instante da passagem que os
//  classificou. Por apurar enquanto a situação não for pronta.
struct EstadoErse {
  SituacaoDaErse      situacao;
  Periodo             periodoDiario;
  Periodo             periodoSemanal;
  Periodo             periodoAplicavel;
  int64_t             classificadoEmMs;           // 0 = sem períodos

  int64_t             inicioDoQuartoEmVigor;      // UTC; 0 = nenhum
  char                inicioDoQuartoTexto[20];    // "2026-10-05 19:45", hora LEGAL;
                                                  // vazio sem hora legal

  //  Instante da última validação, e o mesmo escrito pelo formatarDuracao.
  //  Só se lê dentro do Estado<T>.
  int64_t             validadoEmMs;
  char                validadoEmMsTexto[LARGURA_DA_DURACAO];

  //  A região e a opção vêm da configuração; o ciclo é o do contador, do
  //  estado_mundo. Por apurar enquanto não houver uma e outro.
  RegiaoErse          regiao;
  OpcaoTarifaria      opcao;
  CicloHorario        ciclo;

  //  AAAAMMDDhhmm, tirado do "v" do dados_erse.h. 0 = não se conseguiu ler.
  //  Não é tempo: é um número de versão que por acaso se escreve como data.
  uint64_t            versaoDaTabela;

  //  O resultado da validação da tabela inteira, feita uma vez no arranque.
  //  Uma discrepância não para a classificação: diz-se no log e segue-se com
  //  o que há, porque sem tabela o produto não funcionava.
  bool                tabelaValidada;             // falso = ainda não correu
  uint8_t             discrepanciasDaTabela;      // 0 = tudo bate certo

  //  A última comparação com o período do contador. Só se compara uma leitura
  //  que caia bem dentro do quarto de hora, longe das transições, em que o
  //  contador chega atrasado.
  //
  //  O instante é o da LEITURA comparada, e pode ser negativo como todas as
  //  leituras do contador. 0 = nunca se comparou.
  int64_t             leituraComparadaEmMs;
  Periodo             periodoDoContador;          // o código cru do registo
  bool                contadorDiverge;
};

// ============================================================================
//  AS AGREGAÇÕES
// ============================================================================
//  Duas tarefas, divididas pelos ficheiros que alimentam:
//
//    agregacao_energia   o A+ e o A− agregados: o ficheiro de energia, os
//                        baldes de hoje e do mês da fatura, o anel de quartos,
//                        a estimativa e a reconstrução no arranque.
//    agregacao_eletrica  a tensão, a aparente e a potência ativa: os ficheiros
//                        elétricos e de extremos, e a potência mínima da noite.
//
//  Partilham as fases, as esperas e a forma dos registos que entregam ao
//  armazenamento. Nenhuma toca na flash.

//  Em que ponto está a tarefa. ZERO É "AINDA NÃO CORREU", como na erse: uma
//  estrutura lida com "= {}" antes de a tarefa publicar não afirma nada.
//
//  É por aqui que o ecrã sabe o que dizer enquanto não há valores.
enum FaseDaAgregacao : uint8_t {
  AGREGACAO_POR_ARRANCAR  = 0,
  AGREGACAO_A_ESPERA      = 1,
  AGREGACAO_A_RECONSTRUIR = 2,   // só a da energia
  AGREGACAO_EM_REGIME     = 3,
  //  O mundo foi despublicado: vem aí um reinício. Não se acumula mais nada, e
  //  só se sai daqui arrancando de novo.
  AGREGACAO_PARADA        = 4
};

//  Do que a tarefa está à espera, pela ordem em que se verifica — a primeira
//  que faltar é a que se diz. A elétrica só espera pelas três primeiras e pela
//  hora.
enum EsperaDaAgregacao : uint8_t {
  AGREGACAO_SEM_ESPERA           = 0,
  AGREGACAO_ESPERA_CONFIGURACAO  = 1,
  AGREGACAO_ESPERA_MUNDO         = 2,
  AGREGACAO_ESPERA_ARMAZENAMENTO = 3,   // a montagem da flash por decidir
  AGREGACAO_ESPERA_HORA          = 4,
  AGREGACAO_ESPERA_ERSE          = 5,
  AGREGACAO_ESPERA_LEITURAS      = 6    // o A+ e, com exportação, o A−
};

//  Os registos tal como vão para os ficheiros. A família diz qual; o utc é a
//  posição — o instante nos totalizadores, o início do intervalo nos outros.
//
//  É também a forma do item da fila de gravação: entrega-se pela
//  armazenamentoGravar, que nunca bloqueia. Os bytes vão para o ficheiro tal
//  como vêm, e o tamanho tem de ser o da família, senão o registo é recusado.
//
//  O NÚMERO DA FAMÍLIA É O TIPO NO CABEÇALHO DOS FICHEIROS: não se renumera.
enum FamiliaDeRegisto : uint8_t {
  FAMILIA_ENERGIA       = 0,
  FAMILIA_TRI_ENERGIA   = 1,
  FAMILIA_MONO_ELETRICO = 2,
  FAMILIA_TRI_ELETRICO  = 3,
  FAMILIA_MONO_EXTREMOS = 4,
  FAMILIA_TRI_EXTREMOS  = 5
};

static const uint8_t NUMERO_DE_FAMILIAS_DE_REGISTO = 6;

//  O maior registo da especificação é o do tri-energia, com 24 B.
static const uint8_t TAMANHO_MAXIMO_DO_REGISTO = 24;

struct RegistoParaGravar {
  int64_t          utc;              // 0 = nenhum
  FamiliaDeRegisto familia;
  uint8_t          tamanho;
  uint8_t          bytes[TAMANHO_MAXIMO_DO_REGISTO];
};

// --- estado_agregacao_energia (escrito pela agregacao_energia) --------------
//  ENERGIAS EM Wh E EM int64_t, COM SINAL. O saldo subtrai (ΔA+ − ΔA−), e em
//  sem sinal um negativo dava a volta em silêncio; com sinal, um negativo que
//  não devia existir vê-se. A mesma razão da regra do tempo.
//
//  AS TRÊS CONTAS do saldo quarto-horário, pelo reconstrucao.md: consumo,
//  excedente e cancelado. É por elas que tudo se guarda — baldes, anel,
//  resumo —, nunca pelo A+ e pelo A−.

//  Os seis baldes: V/C/P em cada um dos dois ciclos da ERSE. Os índices não
//  são os números do enum Periodo — esses saltam (1 vazio, 2 ponta, 3 cheia) —,
//  e por isso há a tradução, no agregacao_energia.ino.
static const uint8_t NUMERO_DE_CICLOS_HORARIOS = 2;
static const uint8_t INDICE_DO_CICLO_DIARIO    = 0;
static const uint8_t INDICE_DO_CICLO_SEMANAL   = 1;

static const uint8_t NUMERO_DE_PERIODOS_TRI    = 3;
static const uint8_t INDICE_DO_VAZIO           = 0;
static const uint8_t INDICE_DA_CHEIA           = 1;
static const uint8_t INDICE_DA_PONTA           = 2;

//  As contas, pela ordem com que se guardam em todo o lado: no resumo, nas
//  casas do anel e no perfil.
static const uint8_t RESUMO_CONSUMO   = 0;
static const uint8_t RESUMO_EXCEDENTE = 1;
static const uint8_t RESUMO_CANCELADO = 2;   // o que o saldo anulou
static const uint8_t NUMERO_DE_CONTAS_DO_RESUMO = 3;

//  Um ciclo: os três períodos, nas três contas.
struct ConsumoDeUmCiclo {
  int64_t consumo[NUMERO_DE_PERIODOS_TRI];
  int64_t cancelado[NUMERO_DE_PERIODOS_TRI];
  int64_t excedente[NUMERO_DE_PERIODOS_TRI];
};

//  Um âmbito: hoje ou o mês da fatura, em hora LEGAL. O início é a meia-noite
//  legal em que o âmbito começa, e não o primeiro quarto com energia: é contra
//  ele que se mede a energia conhecida.
//
//  O bruto (ΔA+) não tem períodos e é o mesmo nos dois ciclos. Em cada ciclo:
//
//      bruto = Σ consumo + Σ cancelado, com o por classificar
//
//  A identidade confere-se no diagnóstico. Se falhar, as contas estão erradas.
//
//  O "por classificar" é a energia de quartos que entraram sem período, porque
//  a ERSE não estava pronta. A energia não se perde: só não se sabe em que
//  período cai.
//
//  Os dois contadores de baixo são os dos indicadores do âmbito.
struct BaldeDeConsumo {
  int64_t          inicioUtc;          // meia-noite legal do início; 0 = nenhum
  int64_t          atualizadoEmMs;     // última energia que entrou; 0 = nenhuma
  int64_t          bruto;
  ConsumoDeUmCiclo porCiclo[NUMERO_DE_CICLOS_HORARIOS];
  int64_t          consumoPorClassificar;
  int64_t          canceladoPorClassificar;
  int64_t          excedentePorClassificar;
  int64_t          segundosConhecidos;      // com energia conhecida
  int64_t          energiaPeriodoIncerto;   // das três contas, com período ou dia incerto
};

//  O quarto em análise: a parte medida do quarto em vigor, mais a última
//  leitura fresca. É o que se mostra como provisório, somado a uma cópia dos
//  baldes; os baldes só recebem o quarto quando ele fecha.
struct QuartoEmCurso {
  int64_t inicioUtc;                 // início do quarto, UTC; 0 = nenhum
  bool    classificado;              // a ERSE estava pronta
  Periodo periodoNoCicloDiario;
  Periodo periodoNoCicloSemanal;
  bool    temProvisorio;
  int64_t importado;                 // ΔA+ medido no quarto até agora, Wh
  int64_t exportado;                 // ΔA− medido no quarto até agora, Wh; 0 sem exportação
  int64_t segundos;                  // medidos no quarto até agora
  int64_t instanteEmMs;              // da leitura mais recente que entrou
};

//  O ANEL DE QUARTOS — hoje e os sete dias anteriores, uma casa por quarto UTC.
//  A casa de um quarto é o número dele (utc / 900) módulo o número de casas;
//  772 = 8 × 96 + 4 cobre os oito dias com o de 100 quartos de outubro.
//
//  A casa não guarda nem a data nem o período: classificam-se ao ler. Também
//  não guarda a identidade do quarto: quem escreve limpa as casas à medida que
//  o tempo avança, e uma casa limpa a zeros é um quarto sem energia conhecida.
//
//  As energias são das TRÊS CONTAS, pela ordem RESUMO_*. Cabem em 32 bits: um
//  quarto não leva mais do que a potência contratada consegue em 15 min.
//
//  Vive em PSRAM, dentro da agregacao_energia, e não sai de lá: não é
//  grandeza. Está aqui por ser uma forma, e pela verificação do tamanho.
static const uint16_t NUMERO_DE_CASAS_DO_ANEL = 772;

struct CasaDoAnel {
  uint32_t energia[NUMERO_DE_CONTAS_DO_RESUMO];              // Wh
  uint32_t energiaHoraIncerta[NUMERO_DE_CONTAS_DO_RESUMO];   // Wh
  uint32_t energiaPeriodoIncerto;                            // Wh, das três contas
  uint16_t segundosConhecidos;                               // 0..900
  uint16_t segundosHoraIncerta;                              // 0..900
};

static_assert(sizeof(CasaDoAnel) == 32, "uma casa do anel de quartos tem de ter 32 B");

//  O RESUMO: o que se mostra e o que as outras tarefas usam, já fechado, no
//  ciclo do contador. Calcula-se na tarefa em cada volta e publica-se com o
//  resto do estado — quem precisa de um valor lê-o daqui, e nada se calcula ao
//  mostrar.
//
//  Por âmbito, as três contas em cinco partes, em Wh: total (com o por
//  classificar), vazio, fora de vazio (cheia + ponta), cheia e ponta.
static const uint8_t PARTE_TOTAL         = 0;
static const uint8_t PARTE_VAZIO         = 1;
static const uint8_t PARTE_FORA_DE_VAZIO = 2;
static const uint8_t PARTE_CHEIA         = 3;
static const uint8_t PARTE_PONTA         = 4;
static const uint8_t NUMERO_DE_PARTES_DO_RESUMO = 5;

//  Os indicadores, em DÉCIMAS de ponto percentual, de 0 a 1000, para se lerem
//  com uma casa: 999 é 99,9 %. Só hoje e o mês da fatura os têm.
//  Vazios sem nada sobre que os calcular.
struct ResumoDeUmAmbito {
  bool    existe;          // falso = sem valor, nunca zero
  int64_t instanteEmMs;    // do valor mais recente que entrou
  int64_t wh[NUMERO_DE_CONTAS_DO_RESUMO][NUMERO_DE_PARTES_DO_RESUMO];

  bool    temEnergiaConhecida;
  uint16_t energiaConhecida;    // 0..1000, décimas de %
  bool    temPeriodoCerto;
  uint16_t periodoCerto;        // 0..1000, décimas de %
};

struct ResumoDaAgregacao {
  ResumoDeUmAmbito hoje;         // os baldes mais o provisório
  ResumoDeUmAmbito mesFatura;    // idem
  ResumoDeUmAmbito media;        // por dia, dos sete dias completos antes de hoje
  ResumoDeUmAmbito estimativa;   // mês fatura + média × o tempo que falta

  int64_t          segundosConhecidosDaMedia;
  int64_t          segundosAteAoFimDaFatura;   // 0 = sem hora legal
};

//  Como correu a reconstrução no arranque, para o diagnóstico e para o ecrã
//  dizer o que se está a passar enquanto ela corre.
struct ReconstrucaoDaEnergia {
  int64_t  inicioDaJanelaUtc;       // o mais antigo dos dois âmbitos e do anel
  //  O último registo válido ANTES do início da janela, procurado para trás até
  //  ao início do mês UTC anterior. Não é o primeiro registo lido: é o poste de
  //  onde a janela parte, e 0 quer dizer que a janela começa sem ele.
  int64_t  primeiroPosteUtc;        // 0 = não havia nenhum até à janela
  int64_t  desdeUtc;                // o primeiro registo lido
  int64_t  lidoAteUtc;              // o último registo lido, para o progresso
  uint32_t registosLidos;
  int64_t  iniciadaEmMs;
  int64_t  concluidaEmMs;           // 0 = por concluir
  bool     semFlash;                // a montagem falhou: nada a ler
  bool     leituraFalhou;           // a leitura parou a meio
};

//  O que se passou com os postes desde o arranque, reconstrução incluída.
struct MotorDaEnergia {
  int64_t  ultimoPosteUtc;          // 0 = nenhum ainda: sem dados
  bool     lacunaAberta;
  int64_t  lacunaDesdeUtc;          // o poste antes da lacuna aberta
  //  As posições sem dados contam-se em dois sítios, porque não querem dizer o
  //  mesmo. Antes do primeiro poste, a energia nunca foi conhecida e não há
  //  nada a repartir; depois dele, cada uma faz parte de uma interpolação ou de
  //  uma lacuna.
  uint32_t registosSemPoste;        // antes do primeiro poste
  uint32_t registosEmFalta;         // entre postes
  uint32_t quartosMedidos;          // quartos cuja parte medida fechou
  uint32_t interpolacoes;           // intervalos com um registo em falta
  uint32_t lacunas;                 // repartidas
  uint32_t lacunasPorPerfil;
  uint32_t lacunasPorPotenciaConstante;
  uint32_t cortes;
};

struct EstadoAgregacaoEnergia {
  FaseDaAgregacao   fase;
  EsperaDaAgregacao espera;          // só vale com a fase à espera

  //  Fixados ao entrar em regime: a configuração e o mundo não mudam em
  //  execução. Estão aqui para quem lista não ter de ler mais estados.
  OpcaoTarifaria    opcao;
  CicloHorario      ciclo;           // o do contador
  bool              temExportacao;

  BaldeDeConsumo    doDia;
  int32_t           dataDeHoje;      // AAAAMMDD legal; 0 = sem hora legal
  BaldeDeConsumo    daFatura;
  int32_t           inicioDaFatura;  // AAAAMMDD legal do dia em que começou
  QuartoEmCurso     quarto;

  ResumoDaAgregacao resumo;

  ReconstrucaoDaEnergia reconstrucao;
  MotorDaEnergia        motor;

  //  O anel visto de fora, só para o diagnóstico.
  bool              anelExiste;      // falso = não houve memória para ele
  int64_t           anelAteAoQuarto; // o quarto mais recente já limpo; 0 = nenhum
  uint16_t          anelCasasComEnergia;

  //  O último registo de energia entregue ao armazenamento.
  RegistoParaGravar ultimoRegisto;

  // --- contadores desde o arranque ---
  uint32_t          amostrasIgnoradas;     // leituras antigas demais
  uint32_t          descontinuidades;      // descidas e saltos, dos dois totalizadores
  uint32_t          registosMontados;
};

// --- estado_agregacao_eletrica (escrito pela agregacao_eletrica) ------------
//  A tensão e a aparente por fase — uma no monofásico, três no trifásico — e,
//  no trifásico, a aparente agregada para o máximo dos extremos.
static const uint8_t NUMERO_MAXIMO_DE_FASES = 3;

//  A potência ativa mínima, com sinal, entre as horas da noite da
//  configuração. Sobre LEITURAS, para ser uma mínima e não uma média. Não vai
//  para a flash.
//
//  Uma só: acabada a noite, o valor fica até chegar a primeira leitura da
//  noite seguinte, que recomeça a conta.
struct PotenciaMinimaDaNoite {
  bool    existe;
  int64_t valor;                     // W; negativo com uma bateria a injetar
  int64_t instanteEmMs;              // da leitura que a deu
};

//  As janelas abertas da tensão e da aparente: um minuto para as médias, cinco
//  para os extremos. Há até duas de cada, porque um intervalo pode ainda estar
//  à espera de leituras atrasadas quando o seguinte já começou. Início a zero
//  é lugar livre.
//
//  Vivem no estado, e não escondidas na tarefa, para o diagnóstico mostrar o
//  que se está a acumular sem ler variáveis de outra tarefa.
static const uint8_t NUMERO_DE_JANELAS_ABERTAS = 2;

struct JanelaDoMinuto {
  int64_t  inicio;                                             // UTC; 0 = livre
  uint64_t somaDosQuadradosDaTensao[NUMERO_MAXIMO_DE_FASES];   // décimas de V ao quadrado
  uint32_t amostrasDaTensao[NUMERO_MAXIMO_DE_FASES];
  int64_t  somaDaAparente[NUMERO_MAXIMO_DE_FASES];             // VA
  uint32_t amostrasDaAparente[NUMERO_MAXIMO_DE_FASES];
};

struct JanelaDosExtremos {
  int64_t  inicio;                                     // UTC; 0 = livre
  int64_t  tensaoMinima[NUMERO_MAXIMO_DE_FASES];       // décimas de V
  int64_t  tensaoMaxima[NUMERO_MAXIMO_DE_FASES];
  int64_t  aparenteMaxima[NUMERO_MAXIMO_DE_FASES];     // VA
  uint32_t amostrasDaTensao[NUMERO_MAXIMO_DE_FASES];
  uint32_t amostrasDaAparente[NUMERO_MAXIMO_DE_FASES];
  int64_t  aparenteAgregadaMaxima;                     // só trifásico
  uint32_t amostrasDaAparenteAgregada;
};

struct EstadoAgregacaoEletrica {
  FaseDaAgregacao   fase;
  EsperaDaAgregacao espera;          // só vale com a fase à espera

  Ligacao           ligacao;         // fixada ao entrar em regime
  uint8_t           numeroDeFases;   // 1 ou 3

  PotenciaMinimaDaNoite daNoite;

  JanelaDoMinuto    minutos[NUMERO_DE_JANELAS_ABERTAS];
  JanelaDosExtremos extremos[NUMERO_DE_JANELAS_ABERTAS];

  //  O último registo montado de cada família desta tarefa, para se ver na
  //  consola o que vai para os ficheiros. As outras famílias ficam a zeros.
  RegistoParaGravar ultimosRegistos[NUMERO_DE_FAMILIAS_DE_REGISTO];

  // --- contadores desde o arranque ---
  uint32_t          amostrasIgnoradas;     // de janelas já fechadas, ou antigas
  uint32_t          saturacoesDaAparente;  // S fora do uint16
  uint32_t          registosMontados;
};

// --- estado_armazenamento (escrito pelo armazenamento) ----------------------
//  O dono da flash: monta o LittleFS, grava os registos que as agregações
//  entregam e vigia o espaço. Cada registo vai para o ficheiro e fecha-se
//  logo, o que o põe a salvo de um corte de energia — não há cache, nem nada
//  pendente além do que ainda está na fila.
//
//  DUAS PERGUNTAS, COMO NA CONFIGURAÇÃO:
//    montagem   a flash está utilizável? Decide-se uma vez, no arranque, e é
//               por ela que a configuracao e a agregacao_energia esperam.
//    situacao   está a gravar? Muda em execução, e é o que a situação do
//               produto lê.
//
//  ZERO É "AINDA NÃO CORREU" nas duas, para uma estrutura lida com "= {}"
//  antes de a tarefa publicar não afirmar nada.
enum MontagemDaFlash : uint8_t {
  MONTAGEM_POR_FAZER                = 0,
  MONTAGEM_FEITA                    = 1,
  MONTAGEM_FEITA_DEPOIS_DE_FORMATAR = 2,   // não montava: formatou-se, e perdeu-se tudo
  MONTAGEM_FALHOU                   = 3    // nem depois de formatar: sem flash até reiniciar
};

//  Pela ordem de gravidade: quando há mais do que uma, diz-se a primeira.
//
//  Sem registos não é avaria do armazenamento: é ninguém lhe entregar nada —
//  as agregações à espera da hora, a Base calada. Diz-se na mesma, porque quem
//  quer saber se se está a gravar quer saber também que não se está.
enum SituacaoDoArmazenamento : uint8_t {
  ARMAZENAMENTO_POR_ARRANCAR   = 0,
  ARMAZENAMENTO_SEM_FLASH      = 1,   // a montagem falhou
  ARMAZENAMENTO_ESCRITA_FALHOU = 2,   // a última escrita falhou
  ARMAZENAMENTO_SEM_ESPACO     = 3,   // abaixo da reserva, sem nada que se possa apagar
  ARMAZENAMENTO_SEM_REGISTOS   = 4,   // montado, mas nada gravado há demasiado tempo
  ARMAZENAMENTO_A_GRAVAR       = 5
};

//  Uma família, vista do lado da gravação. Uma família que nunca chegou fica
//  a zeros, e não se mostra.
struct GravacaoDaFamilia {
  int64_t  ultimoUtc;          // posição do último registo gravado; 0 = nenhum
  int64_t  gravadoEmMs;        // agoraEmMs() dessa gravação
  uint32_t registos;           // gravados desde o arranque
};

struct EstadoArmazenamento {
  SituacaoDoArmazenamento situacao;
  MontagemDaFlash         montagem;

  //  Só tem significado quando a configuracao colheu um REPOR_TUDO. A
  //  configuracao lê-o para saber se pode dizer que a reposição foi executada.
  bool     formatacaoDaReposicaoFalhou;

  // --- espaço ---
  //  Medido de minuto a minuto: medir percorre o sistema de ficheiros. As
  //  percentagens são em DÉCIMAS de ponto, de 0 a 1000, para se lerem sem
  //  contas de quem mostra. Tudo a zero enquanto não houver medição.
  uint32_t bytesTotais;
  uint32_t bytesOcupados;
  uint32_t bytesLivres;
  uint16_t livreEmDecimasDePercentagem;
  uint16_t ocupadoEmDecimasDePercentagem;
  bool     abaixoDaReserva;
  int64_t  espacoMedidoEmMs;          // 0 = ainda não se mediu

  // --- famílias ---
  GravacaoDaFamilia familias[NUMERO_DE_FAMILIAS_DE_REGISTO];
  int64_t  ultimaGravacaoEmMs;        // a mais recente de todas; 0 = nenhuma

  // --- fila ---
  uint16_t naFila;
  uint16_t maximoNaFila;              // desde o arranque
  uint32_t descartados;               // pela fila cheia, desde o arranque

  // --- contadores desde o arranque ---
  uint32_t ficheirosCriados;
  uint32_t posicoesSemDados;          // preenchidas a 0xFF
  uint32_t rotacoesPorEspaco;
  uint32_t ficheirosExpirados;
  uint32_t recusados;                 // sem hora, família ou tamanho errados
  uint32_t perdidosSemFlash;          // chegaram com a montagem falhada
  uint32_t escritasFalhadas;

  //  A última falha de escrita, no mesmo valor que o log leva: família × 100 +
  //  etapa. 0 = nenhuma.
  int32_t  ultimaFalha;
  int64_t  ultimaFalhaEmMs;
};

// ============================================================================
//  FUNÇÕES ASSÍNCRONAS — as formas dos pedidos e das respostas
// ============================================================================

// --- base -------------------------------------------------------------------
//  A base é transporte puro. Não conhece rotas, não sabe o que é um cmd nem um
//  res: recebe método, caminho e corpo, devolve código e corpo.
//  Quem monta e quem lê o JSON do contrato é o codec_mundo.
enum MetodoHttp : uint8_t { HTTP_GET = 0, HTTP_POST = 1 };

//  POSSE DO CORPO E DO CAMINHO — LER ANTES DE FAZER UM PEDIDO
//  A caixa copia esta ESTRUTURA, não o texto para onde o `corpo` e o `caminho`
//  apontam. A base só lê esse texto mais tarde, quando a tarefa dela acordar.
//  Portanto:
//
//    QUEM FAZ UM POST TEM DE MANTER O BUFFER DO CORPO VIVO ATÉ colher() OU
//    libertar(). Um JSON montado na pilha de quem chama, e largado a seguir,
//    envia lixo — e envia-o em silêncio.
//
//    O MESMO VALE PARA O CAMINHO QUANDO É MONTADO EM EXECUÇÃO, como na injeção
//    de comando avulso (prefixo + trama em hexadecimal). Os caminhos que são
//    #define do vocabulario.h vivem toda a execução e não têm este problema.
//
//  Na prática: pedir e colher na mesma função.
struct PedidoHttp {
  MetodoHttp  metodo;
  const char* caminho;          // ver vocabulario.h, e a nota acima
  const char* corpo;            // nullptr no GET. Ver a nota acima.
  size_t      tamanhoDoCorpo;
  int64_t     limiteEmMs;       // 0 ou negativo = o limite por omissão da tarefa
};

//  Códigos negativos PRÓPRIOS da tarefa base, para os casos em que não há
//  corpo para entregar sem ter sido o HTTPClient a falhar. Ficam abaixo de -99
//  para não colidirem com os negativos do HTTPClient, que ocupam a gama -1 a
//  -11.
//
//  Quem consome distingue pelo sinal e pelo valor: positivo é a Base a falar
//  (mesmo um 400), entre -1 e -11 é a Base a não falar, e daqui para baixo são
//  os do Mostrador — uns em que nem se tentou, outros em que a Base falou e o
//  corpo não serve. O que cada um quer dizer está ao lado dele.
static const int BASE_NAO_TENTADO      = -100;  // sem caminho ou sem endereço
static const int BASE_RESPOSTA_GRANDE  = -101;  // não coube no buffer do lugar
static const int BASE_SEM_BUFFER       = -102;  // a PSRAM do lugar não existe

//  O URL montado não coube. Não se envia cortado: um caminho de injeção de
//  comando truncado levava à Base uma trama diferente da pedida, e ela
//  executava-a sem que ninguém desse por isso.
static const int BASE_URL_GRANDE       = -103;

//  OS TRÊS DE BAIXO SÃO A BASE A FALAR, E O CORPO A NÃO SERVIR. Houve
//  transação — a Base respondeu com cabeçalhos —, mas o corpo não chegou
//  inteiro, ou veio numa forma que a tarefa base não lê. Não se entregam meio
//  corpo nem bytes que não são o corpo: quem recebesse só daria pelo problema
//  como JSON ilegível, sem saber porquê.
//
//  Contam como a BASE_RESPOSTA_GRANDE: pedido feito e Base contactável. A Base
//  está lá e no endereço certo, e contá-los como falha mandava a rede
//  redescobri-la. Quem os diz no log é quem pediu.
//
//    cortado    a ligação caiu a meio do corpo: chegaram menos bytes do que o
//               Content-Length anunciou. É o sintoma de um sinal fraco.
//    parado     os bytes deixaram de chegar e esgotou-se o limite do pedido,
//               com a ligação ainda aberta.
//    em pedaços a resposta veio com Transfer-Encoding: chunked. O fluxo cru
//               traz os tamanhos dos pedaços no meio do corpo, e a tarefa base
//               não os descodifica; o contrato pressupõe Content-Length.
static const int BASE_CORPO_CORTADO    = -104;
static const int BASE_CORPO_PARADO     = -105;
static const int BASE_CORPO_EM_PEDACOS = -106;

//  O corpo da resposta aponta para memória do LUGAR, em PSRAM, e não para uma
//  cópia. Quem colhe lê e chama baseLibertar(). No pior caso do contrato um
//  /api/data passa dos 27 KB, e isso não pode andar em cópias pela pilha.
//
//  A chegada é o instante, em agoraEmMs(), em que acabou de chegar a resposta
//  — e não o instante em que quem pediu a foi colher, que pode ser dezenas de
//  milissegundos depois. É a ponta certa para o codec_mundo datar as leituras.
struct RespostaHttp {
  int         codigo;           // <0 = nem chegou a falar com a Base
  const char* corpo;
  size_t      tamanho;
  int64_t     duracaoEmMs;
  int64_t     chegadaEmMs;      // 0 quando nem se tentou
};

// --- logs (variante SEM retorno) --------------------------------------------
//  Quem escreve entrega e continua. Não há resultado para ir colher, portanto
//  não há caixa: é só uma fila. Se a fila estiver cheia porque os logs estão
//  atrasados, a mensagem é descartada e conta-se o descarte — uma tarefa presa
//  à espera de gravar um log é pior do que um log perdido.
//  Os quatro primeiros falam do PRODUTO, por ordem de gravidade. O EVENTO é de
//  outra natureza: um facto da instalação que tem de sobreviver a um corte de
//  energia — a potência acima da contratada, por exemplo. Não é mais grave do
//  que a FALHA; ficou a seguir para os números de antes não mudarem, que estão
//  gravados nos ficheiros dos logs.
//
//  A FALHA e o EVENTO gravam-se logo; os outros esperam pela cadência da logs.
enum NivelDeLog : uint8_t {
  LOG_DETALHE = 0,
  LOG_NOTA    = 1,
  LOG_AVISO   = 2,
  LOG_FALHA   = 3,
  LOG_EVENTO  = 4
};

//  Os dois tempos à frente, e os campos curtos atrás: com o alinhamento de
//  oito bytes, é assim que a estrutura fica nos 32 B e não cresce mais. A
//  sessão coube no espaço que o alinhamento já deixava vazio.
struct MensagemDeLog {
  int64_t    millisDoEvento;
  int64_t    utcDoEvento;       // 0 se ainda não havia hora fidedigna
  int32_t    valor;

  //  O arranque em que a entrada nasceu, contado nos ficheiros dos logs e por
  //  isso sobrevivente a uma falta de energia. É o que separa as sessões no
  //  histórico, onde os milissegundos recomeçam a cada arranque. Zero = ainda
  //  não se sabe: a flash não estava montada, ou não há flash.
  uint32_t   sessao;
  uint16_t   codigo;            // ver vocabulario.h

  //  Ocorrências ADICIONAIS que a tarefa logs colapsou nesta entrada. Zero é
  //  uma ocorrência só; três significa que aconteceu quatro vezes. A data da
  //  entrada é a da ÚLTIMA ocorrência, não a da primeira — é a que interessa
  //  para saber se aquilo ainda está a acontecer agora.
  uint16_t   repeticoes;
  NivelDeLog nivel;
};

static_assert(sizeof(MensagemDeLog) == 32, "uma mensagem de log tem de ter 32 B");

//  QUEM PERCORRE O HISTÓRICO DOS LOGS recebe as entradas uma a uma, da mais
//  recente para trás, já fundidas como o anel as mostraria. Devolve falso para
//  parar. Corre na tarefa de quem pede; a logs não espera por ele.
typedef bool (*VisitanteDeLog)(void* contexto, const MensagemDeLog& mensagem);

//  O TRADUTOR DO VALOR DE UM CÓDIGO — é a única coisa que uma tarefa tem de
//  conhecer da logs para dar significado aos seus valores.
//
//  Recebe o valor cru e escreve no destino o texto que se mostra ao lado dele,
//  sem acentos, porque sai pela série. Vive no .ino de quem regista o código e
//  regista-se no xxxCriar() dele, pela logsRegistarTradutor.
//
//  TEM DE SER PURO: só o valor, sem ler estados, sem trancas, sem logs. Corre
//  na tarefa de quem pede a lista — a consola ou a página —, e não na do dono.
//  Pode deixar o destino vazio, e aí sai só o número.
typedef void (*TradutorDeValorDeLog)(int32_t valor, char* destino, size_t tamanho);

// --- reiniciar (variante SEM retorno) ---------------------------------------
//  QUEM PEDE REINÍCIOS, E PORQUÊ. Vive aqui e não no reiniciar.ino: a reiniciar
//  não sabe quem lhe pede nem precisa de saber. Acrescentar um motivo é uma
//  linha no enum e uma na tabela dos nomes, logo abaixo — a reiniciar não muda.
//
//    configuração   a configuração foi gravada ou reposta. Publica-se uma vez
//                   por arranque, e é o reinício que a faz valer.
//    ota            imagem nova gravada.
//    consola        o comando de reinício, pela série.
//    rota           a rota de reinício, pela página ou pelo túnel.
//    mundo          a sondagem_mundo deu pelo contador diferente na revisão
//                   diária. O mundo NÃO MUDA EM EXECUÇÃO: a sondagem despublica
//                   o retrato (estaApurado a falso, o que para o codec_mundo e
//                   quem dele depende) e pede o reinício; no arranque seguinte o
//                   mundo apura-se de novo, do princípio.
//    hora           o relógio do contador saltou mais do que o relogio aceita
//                   acertar em execução: a hora interna do contador foi mudada.
//                   Até ao corte fica a hora antiga; no arranque seguinte a
//                   hora estabelece-se de novo, com a leitura nova.
enum MotivoDoReinicio : uint8_t {
  REINICIO_POR_CONFIGURACAO = 0,
  REINICIO_POR_OTA          = 1,
  REINICIO_POR_CONSOLA      = 2,
  REINICIO_POR_ROTA         = 3,
  REINICIO_POR_MUNDO        = 4,
  REINICIO_POR_HORA         = 5
};

//  Os nomes, ao lado dos números, pela mesma razão dos nomes dos códigos de
//  log no vocabulario.h: duas listas em ficheiros diferentes acabam por não
//  bater certo. Não vivem no vocabulario.h porque o enum vive aqui, e o
//  vocabulario.h é folha. A posição na tabela É o número do motivo.
//
//  Sem acentos: isto sai pela porta série.
static const char* const NOMES_DOS_MOTIVOS_DE_REINICIO[] = {
    "configuracao",   // REINICIO_POR_CONFIGURACAO
    "ota",            // REINICIO_POR_OTA
    "consola",        // REINICIO_POR_CONSOLA
    "rota",           // REINICIO_POR_ROTA
    "mundo",          // REINICIO_POR_MUNDO
    "hora"};          // REINICIO_POR_HORA

static const uint8_t NUMERO_DE_MOTIVOS_DE_REINICIO =
    sizeof(NOMES_DOS_MOTIVOS_DE_REINICIO) / sizeof(NOMES_DOS_MOTIVOS_DE_REINICIO[0]);

//  Um motivo novo sem nome não compila: o último do enum tem de ser o último
//  da tabela. Quem acrescentar um motivo muda também o nome aqui.
static_assert(NUMERO_DE_MOTIVOS_DE_REINICIO == REINICIO_POR_HORA + 1,
              "a tabela dos nomes dos motivos de reinicio nao bate com o enum "
              "MotivoDoReinicio");

//  UMA LINHA DE LOG PARA DEPOIS DO REINÍCIO. O anel dos logs vive em RAM e
//  perde-se no reinício, e com ele o porquê de quem pediu. Quem pede pode por
//  isso deixar uma linha — o seu próprio código e o seu valor — que a reiniciar
//  guarda na memória RTC e regista no arranque seguinte, como NOTA e com a hora
//  desse arranque.
//
//  A reiniciar não sabe o que a linha quer dizer: o texto sai pelo tradutor do
//  dono do código, como qualquer outra. Código zero é nenhuma linha.
//
//  Os logs já se gravam na flash, e com isso esta linha deixa de ser precisa.
//  Fica até a gravação dos logs ter corrido em bancada; depois sai.
struct PedidoDeReinicio {
  MotivoDoReinicio motivo;
  uint16_t         codigoDoLog;   // 0 = nenhuma linha a repetir
  int32_t          valorDoLog;
};

// --- estado_reiniciar: a saúde do produto ----------------------------------
//  Tempo ligado, arranques e memória. Chama-se estado como os das outras
//  tarefas, mas NÃO É UM Estado<T>, e a diferença não é de forma mas de
//  natureza. Um Estado<T>
//  existe para publicar um retrato completo de uma vez, para que ninguém apanhe
//  metade novo e metade velho. Aqui não há retrato: há números independentes,
//  cada um verdadeiro por si, que ninguém correlaciona. Um leitor que apanhe a
//  RAM de agora e a marca de água de há um segundo não tira daí conclusão
//  errada nenhuma.
//
//  Por isso não leva a tranca de um Estado<T>. Mas os campos de 64 bits que a
//  reiniciar escreve na tarefa dela e que a reiniciarLer copia na tarefa
//  de quem pergunta passam por um spinlock — a regra está junto do agoraEmMs():
//  um número apanhado a meio de ser escrito não é independente, é lixo.
//
//  QUEM MANTÉM ISTO É A TAREFA reiniciar, e é ela porque é a única que sabe
//  distinguir uma morte anunciada de uma morte suja: quando é ela a ordenar o
//  reinício, deixa marca; se no arranque seguinte a marca não lá estiver, o
//  produto morreu sem ninguém ter pedido.

//  Uma marca de água com carimbo. O valor sozinho diz que aconteceu; sem saber
//  quando, não se distingue um aperto do arranque de um que apareceu esta noite.
struct MarcaDeMemoria {
  uint32_t bytes;
  int64_t  emMs;    // agoraEmMs() do momento em que se observou
  int64_t  emUtc;   // 0 = não havia hora nessa altura, e fica a zero
};

struct EstadoReiniciar {
  // --- tempo ---------------------------------------------------------------
  int64_t  tempoLigadoEmMs;

  // --- arranques -----------------------------------------------------------
  //  Contados NA MEMÓRIA RTC, que é SRAM alimentada pelo domínio RTC: escrever
  //  custa um store, não desgasta nada, e sobrevive a reinício por software, a
  //  watchdog e a pânico. Perde-se quando falta a energia — e é justamente essa
  //  assimetria que se aproveita. Contador a 1 depois de uma noite significa
  //  que faltou a luz; a 4 significa quatro reinícios com o aparelho sempre
  //  alimentado.
  uint32_t arranques;

  //  esp_reset_reason() guardada como uint8_t e não como o enum do sistema: um
  //  enum numa assinatura obriga a que o mostrador.ino o conheça, e
  //  esta estrutura anda em assinaturas.
  uint8_t  razaoDoReset;

  //  Falso = ninguém pediu este reinício. Watchdog, pânico, ou um esp_restart()
  //  disparado de fora da tarefa reiniciar. É o campo que responde à pergunta
  //  "houve reinícios esta noite?".
  bool     mortePedida;
  uint8_t  motivoDaMorte;          // MotivoDoReinicio; só vale com mortePedida

  //  Zero quando não houve arranque anterior conhecido, ou seja, quando a
  //  assinatura da RTC não bateu — que é o caso normal a seguir a um corte de
  //  energia e no primeiro arranque depois de gravar firmware.
  int64_t  vidaDoArranqueAnteriorEmMs;
  bool     houveArranqueAnterior;

  // --- memória interna -----------------------------------------------------
  //  Lida com heap_caps_* e NÃO com esp_get_free_heap_size(): com a PSRAM
  //  ligada, essa soma as duas e um aperto de RAM interna fica escondido atrás
  //  de oito megabytes de folga externa. São heaps diferentes e mostram-se
  //  separados.
  uint32_t heapLivre;

  //  A marca de água do sistema é EXATA — o mínimo verdadeiro desde o arranque,
  //  sem escapar nenhum pico — mas não sabe quando aconteceu. A amostrada sabe
  //  quando e pode falhar um pico entre amostras. Mostram-se as duas: uma diz
  //  quanto, a outra diz quando.
  uint32_t heapMinimoDoSistema;

  //  O número que realmente parte alocações. Pode haver noventa mil bytes
  //  livres e falhar um pedido de vinte mil por fragmentação.
  uint32_t heapMaiorBloco;

  MarcaDeMemoria heapMinimo;
  MarcaDeMemoria heapMaximo;

  // --- PSRAM ---------------------------------------------------------------
  bool     temPsram;
  uint32_t psramLivre;
  uint32_t psramMinimoDoSistema;
  uint32_t psramMaiorBloco;
  MarcaDeMemoria psramMinimo;
  MarcaDeMemoria psramMaximo;
};

// ============================================================================
//  ENCAMINHAMENTO — as formas
// ============================================================================
//  As três portas de entrada fazem sempre o mesmo: recebem, procuram o caminho
//  na tabela, chamam a função com a origem, devolvem o que sair. Nunca sabem o
//  que estão a servir.

enum Origem : uint8_t {
  ORIGEM_LOCAL  = 0,   // AP e STA local. Acesso a todas as rotas.
  ORIGEM_REMOTA = 1,   // túnel
  ORIGEM_SERIE  = 2    // consola
};

static const uint8_t NUMERO_MAXIMO_DE_PARAMETROS_DE_ROTA = 8;

struct ParametroDeRota {
  const char* nome;
  const char* valor;
};

struct PedidoDeRota {
  Origem          origem;
  ParametroDeRota parametros[NUMERO_MAXIMO_DE_PARAMETROS_DE_ROTA];
  uint8_t         numeroDeParametros;
  const uint8_t*  corpo;
  size_t          tamanhoDoCorpo;
};

// --- Mostrar: o que cada tarefa dá a ver -----------------------------------
//  CADA TAREFA MOSTRA O SEU ESTADO NUMA FUNÇÃO SÓ, que escreve através do
//  Escritor. Quem lê decide o que quer pelo FILTRO do escritor:
//
//    consola        tudo, por níveis
//    API            só as grandezas marcadas para a API, num objeto plano com a
//                   chave de cada uma — os objetos e o diagnóstico não saem
//    ecrã           só as marcadas para o ecrã, apanhadas pela chave
//
//  O que se mostra tem de estar no estado: a função não calcula valores que
//  outra tarefa não consiga ler.
//
//  DOIS TIPOS DE CAMPO
//    diagnóstico    os escrever* de baixo: só com o filtro a zero — consola e
//                   diagnóstico remoto. Sem marcas, sem rótulo.
//    grandeza       o mostrarCampo, com um DescritorDeCampo: chave, rótulo,
//                   marcas, forma, casas e unidade. É o único que pode ir para
//                   a API e para o ecrã.
//
//  OS NOMES TÊM LIMITE, o LARGURA_DO_NOME do vocabulario.h, para a consola
//  alinhar. Um nome escrito diretamente no código verifica-se em compilação; as
//  tabelas de DescritorDeCampo verificam-se com o nomesCabem. Um nome feito em
//  execução — uma data, um ficheiro — não se pode verificar, e a consola corta-o
//  com "~".
//
//  SEGREDOS NUNCA SE ESCREVEM, em lado nenhum. Não há marca que os esconda:
//  simplesmente não passam pelo escritor.

//  As marcas de uma grandeza: onde mais pode aparecer, além do diagnóstico.
static const uint8_t MOSTRAR_SO_NO_DIAGNOSTICO = 0;
static const uint8_t MOSTRAR_NA_API            = 1;
static const uint8_t MOSTRAR_NO_ECRA           = 2;
static const uint8_t MOSTRAR_NA_API_E_NO_ECRA  = MOSTRAR_NA_API | MOSTRAR_NO_ECRA;

//  A FORMA diz como se mostra o valor:
//    número   o valor dividido por 10^casas, com a unidade: "237.2 V"
//    código   o texto, com o número ao lado na consola: "cheia (3)"
//    texto    só o texto: "192.168.5.2", "2026-10-10T19:27:03+01:00"
enum FormaDaGrandeza : uint8_t {
  FORMA_NUMERO = 0,
  FORMA_CODIGO = 1,
  FORMA_TEXTO  = 2
};

//  O que é constante numa grandeza, numa tabela do dono. Só literais, para a
//  tabela poder ser constexpr e os nomes se verificarem em compilação.
//
//    chave    técnica, sem acentos: sai pela série, é a chave na API e o que a
//             configuração guarda. Única em todo o produto.
//    rotulo   o nome bonito, com acentos, para a página e para o ecrã.
struct DescritorDeCampo {
  const char*     chave;
  const char*     rotulo;
  uint8_t         marcas;
  FormaDaGrandeza forma;
  uint8_t         casas;
  const char*     unidade;   // "" quando não tem
};

//  Uma grandeza a caminho do escritor: o descritor mais o valor de agora. O
//  instante é o do valor, em agoraEmMs(), e pode ser negativo como o das
//  leituras do contador; zero quando o valor não tem idade.
struct CampoMostrado {
  const DescritorDeCampo* descritor;
  bool                    existe;   // falso = vazio, nunca zero
  int64_t                 valor;
  const char*             texto;    // código e texto; nullptr no número
  int64_t                 instanteEmMs;
};

//  O RESUMO DE UMA CHAVE: FNV-1a de 32 bits, com o "_" lido como espaço, para
//  a consola poder escrever "hoje_consumo" sem espaços na linha. É o que a
//  configuração guarda e o que o ecrã compara. Com umas centenas de chaves, a
//  probabilidade de dois resumos iguais é da ordem de um em dez mil.
constexpr uint32_t resumoDaChave(const char* chave) {
  uint32_t resumo = 2166136261UL;
  for (size_t i = 0; chave[i] != '\0'; i++) {
    const char c = (chave[i] == '_') ? ' ' : chave[i];
    resumo ^= (uint8_t)c;
    resumo *= 16777619UL;
  }
  return resumo;
}

constexpr size_t comprimentoDoNome(const char* nome) {
  size_t n = 0;
  while (nome[n] != '\0') n++;
  return n;
}

//  Para um static_assert ao lado de cada tabela de DescritorDeCampo.
template <size_t N>
constexpr bool nomesCabem(const DescritorDeCampo (&tabela)[N]) {
  for (size_t i = 0; i < N; i++) {
    if (comprimentoDoNome(tabela[i].chave) > LARGURA_DO_NOME) return false;
  }
  return true;
}

// --- O escritor -------------------------------------------------------------
//  A função de resposta não escreve JSON nem texto: escreve ATRAVÉS de um
//  escritor que lhe é entregue. A ligacao_local entrega-lhe um escritor de
//  JSON, a consola entrega-lhe um de texto alinhado, e a função não sabe qual
//  recebeu. A informação está definida uma vez; o formato é da porta de entrada.
//
//  As rotas binárias (leitura posicional, descarregamento) usam bytes(), e
//  simplesmente não vêm declaradas como aceitando origem série. Antes do
//  primeiro bytes() anunciam o ficheiro, pela anunciarFicheiro: o nome com que
//  quem recebe o guarda, e o tamanho. É a porta que decide o que fazer com
//  eles — a de HTTP põe-nos nos cabeçalhos; a consola não os recebe.
//
//  OS OBJETOS ANINHAM, E TODOS OS CAMPOS TÊM NOME. A consola indenta por nível.
//  Um conjunto de elementos com vários campos cada escreve-se como objeto de
//  objetos, com o nome de cada elemento por chave.
//
//  Tudo começa a nulo e o filtro a zero: um escritor montado sem uma das
//  funções simplesmente não escreve esse tipo de campo.
struct Escritor {
  void* contexto = nullptr;

  //  O que passa. Zero é tudo; MOSTRAR_NA_API ou MOSTRAR_NO_ECRA deixam passar
  //  só as grandezas com essa marca, sem objetos nem campos de diagnóstico.
  uint8_t filtro = 0;

  void (*abrirObjeto)(void* contexto, const char* nome)                            = nullptr;
  void (*fecharObjeto)(void* contexto)                                              = nullptr;
  void (*abrirLista)(void* contexto, const char* nome)                              = nullptr;
  void (*fecharLista)(void* contexto)                                               = nullptr;

  void (*campoTexto)(void* contexto, const char* nome, const char* valor)            = nullptr;
  void (*campoInteiro)(void* contexto, const char* nome, int64_t valor)              = nullptr;
  void (*campoReal)(void* contexto, const char* nome, double valor, uint8_t casas)  = nullptr;
  void (*campoBooleano)(void* contexto, const char* nome, bool valor)                = nullptr;
  void (*campoAusente)(void* contexto, const char* nome)                             = nullptr;   // null / vazio

  void (*grandeza)(void* contexto, const CampoMostrado& campo)                       = nullptr;

  //  Uma vez, antes do primeiro bytes(). O tamanho é o total em bytes, ou -1
  //  quando não se sabe.
  void (*ficheiro)(void* contexto, const char* nome, int64_t tamanho)               = nullptr;
  void (*bytes)(void* contexto, const uint8_t* dados, size_t quantidade)             = nullptr;
  void (*erro)(void* contexto, int codigo, const char* descricao)                   = nullptr;
};

//  OS AUXILIARES DE ESCRITA. Poupam quem escreve de verificar ponteiros, e é
//  aqui que se aplicam o filtro e o limite dos nomes. Vivem aqui, e não no
//  rotas.ino, porque é aqui que se pode verificar o nome em compilação.
//
//  Três formas por função, e o compilador escolhe pelo nome que recebe:
//    literal ("tensao l1")      verificado: mais comprido do que
//                               LARGURA_DO_NOME não compila
//    buffer (char nome[24])     nome feito em execução: não se verifica
//    ponteiro (const char*)     de uma tabela ou de uma função: não se verifica
//
//  Os campos de diagnóstico e os objetos só saem com o filtro a zero.

inline bool escritorMostraTudo(const Escritor& e) { return e.filtro == 0; }

#define MOSTRADOR_ESCRITA_COM_NOME(funcao, membro, PARAMETROS, ARGUMENTOS)           \
  template <size_t N>                                                               \
  inline void funcao(Escritor& e, const char (&nome)[N] PARAMETROS) {               \
    static_assert(N - 1 <= LARGURA_DO_NOME,                                         \
                  "nome mais comprido do que LARGURA_DO_NOME (vocabulario.h)");     \
    if (escritorMostraTudo(e) && e.membro) e.membro(e.contexto, nome ARGUMENTOS);   \
  }                                                                                 \
  template <size_t N>                                                               \
  inline void funcao(Escritor& e, char (&nome)[N] PARAMETROS) {                     \
    if (escritorMostraTudo(e) && e.membro) e.membro(e.contexto, nome ARGUMENTOS);   \
  }                                                                                 \
  template <typename T>                                                             \
  inline void funcao(Escritor& e, const T& nome PARAMETROS) {                       \
    if (escritorMostraTudo(e) && e.membro) e.membro(e.contexto, nome ARGUMENTOS);   \
  }

#define MOSTRADOR_VIRGULA ,
MOSTRADOR_ESCRITA_COM_NOME(escreverTexto,    campoTexto,    MOSTRADOR_VIRGULA const char* valor, MOSTRADOR_VIRGULA valor)
MOSTRADOR_ESCRITA_COM_NOME(escreverInteiro,  campoInteiro,  MOSTRADOR_VIRGULA int64_t valor,     MOSTRADOR_VIRGULA valor)
MOSTRADOR_ESCRITA_COM_NOME(escreverBooleano, campoBooleano, MOSTRADOR_VIRGULA bool valor,        MOSTRADOR_VIRGULA valor)
MOSTRADOR_ESCRITA_COM_NOME(escreverAusente,  campoAusente,  ,                                    )
#undef MOSTRADOR_VIRGULA
#undef MOSTRADOR_ESCRITA_COM_NOME

//  O real leva dois argumentos depois do nome, e fica escrito à mão.
template <size_t N>
inline void escreverReal(Escritor& e, const char (&nome)[N], double valor, uint8_t casas) {
  static_assert(N - 1 <= LARGURA_DO_NOME,
                "nome mais comprido do que LARGURA_DO_NOME (vocabulario.h)");
  if (escritorMostraTudo(e) && e.campoReal) e.campoReal(e.contexto, nome, valor, casas);
}
template <size_t N>
inline void escreverReal(Escritor& e, char (&nome)[N], double valor, uint8_t casas) {
  if (escritorMostraTudo(e) && e.campoReal) e.campoReal(e.contexto, nome, valor, casas);
}
template <typename T>
inline void escreverReal(Escritor& e, const T& nome, double valor, uint8_t casas) {
  if (escritorMostraTudo(e) && e.campoReal) e.campoReal(e.contexto, nome, valor, casas);
}

//  Os objetos não têm limite de nome: saem numa linha sozinhos, sem coluna.
inline void abrirObjeto(Escritor& e, const char* nome) {
  if (escritorMostraTudo(e) && e.abrirObjeto) e.abrirObjeto(e.contexto, nome);
}
inline void fecharObjeto(Escritor& e) {
  if (escritorMostraTudo(e) && e.fecharObjeto) e.fecharObjeto(e.contexto);
}

//  Um erro sai sempre, qualquer que seja o filtro.
inline void escreverErro(Escritor& e, int codigo, const char* descricao) {
  if (e.erro) e.erro(e.contexto, codigo, descricao);
}

//  O ficheiro que os bytes() a seguir vão levar. Como o erro, não passa pelo
//  filtro. Uma porta que não saiba o que fazer com ele deixa a função a nulo,
//  e o anúncio perde-se sem mal nenhum.
inline void anunciarFicheiro(Escritor& e, const char* nome, int64_t tamanho) {
  if (e.ficheiro) e.ficheiro(e.contexto, nome, tamanho);
}

//  Uma grandeza: sai se as marcas dela cobrirem o filtro. O instante só conta
//  quando há valor.
inline void mostrarCampo(Escritor& e, const DescritorDeCampo& descritor, bool existe,
                         int64_t valor, const char* texto, int64_t instanteEmMs) {
  if ((descritor.marcas & e.filtro) != e.filtro) return;
  if (e.grandeza == nullptr) return;
  CampoMostrado campo;
  campo.descritor    = &descritor;
  campo.existe       = existe;
  campo.valor        = valor;
  campo.texto        = texto;
  campo.instanteEmMs = existe ? instanteEmMs : 0;
  e.grandeza(e.contexto, campo);
}

typedef void (*FuncaoDeRota)(const PedidoDeRota& pedido, Escritor& escritor);

// --- A função de mostrar de cada tarefa ------------------------------------
//  Vive no .ino da tarefa, ao lado do estado — nada sai de casa. Quem as junta
//  é a tabela TAREFAS_A_MOSTRAR do rotas.ino; a tarefa não sabe o seu próprio
//  nome nem para onde vai o que escreve.
//
//  Uma tarefa cujo interior ainda está vazio aparece na mesma. Isso é
//  informação: vê-se que a caixa existe e ainda não faz nada.
typedef void (*FuncaoDeMostrar)(Escritor& escritor);

//  O texto de uma grandeza que leva texto — um código, uma hora. Cabe a hora
//  legal em ISO, de LARGURA_DA_HORA_LEGAL (vocabulario.h), com folga.
static const uint8_t TAMANHO_DO_TEXTO_DA_GRANDEZA = 32;

static_assert(TAMANHO_DO_TEXTO_DA_GRANDEZA >= LARGURA_DA_HORA_LEGAL + 1,
              "a hora legal em ISO nao cabe no TAMANHO_DO_TEXTO_DA_GRANDEZA");

//  Uma linha da tabela das tarefas que se mostram, no rotas.ino.
struct EntradaDeTarefa {
  const char*     nome;
  FuncaoDeMostrar mostrar;
};

//  O esquecimento falha para o lado seguro: por omissão uma rota não aceita
//  origem remota, e um comando de consola não existe em produção. Quem os
//  quiser expostos tem de o declarar.
struct EntradaDeRota {
  const char*  caminho;         // ver vocabulario.h

  //  O nome pelo qual a consola conhece esta rota. Foi coluna e não dedução do
  //  último segmento do caminho porque duas rotas do mesmo assunto acabam com o
  //  mesmo segmento — /api/config e /config dariam ambas "config", e a segunda
  //  ficava inalcançável pela série sem erro nenhum. O caminho deixa de estar
  //  amarrado ao nome do comando.
  //  nullptr = rota que a consola não serve.
  const char*  comando;

  FuncaoDeRota funcao;
  bool         aceitaRemota;
  bool         aceitaSerie;
  bool         soEmDesenvolvimento;
  const char*  ajuda;           // linha de ajuda da consola
};

// ============================================================================
//  CRIAÇÃO DAS TAREFAS
// ============================================================================
//  A tabela vive no mostrador.ino e é só uma lista ordenada. A pilha, a
//  prioridade e o núcleo de cada tarefa estão todos juntos no vocabulario.h,
//  para se dimensionarem num sítio só; a cadência é interior da caixa — não é
//  fronteira.
struct DescritorDeTarefa {
  const char* nome;
  void (*criar)();
};
