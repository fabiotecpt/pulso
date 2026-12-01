// ============================================================================
//  rotas.h — O registo das rotas e a forma de responder
//
//  Módulo genérico: não conhece tarefa nenhuma. Cada tarefa regista aqui as
//  suas rotas no Iniciar() dela, e as portas — a ligacao_local, e mais tarde
//  a ligacao_remota — só procuram o caminho e servem. Nenhuma porta sabe o que
//  as rotas fazem; nenhuma rota sabe por que porta chegou o pedido, a não ser
//  pela origem e pelos canais que o pedido traz.
//
//  O ACESSO DIZ-SE NUMA LINHA:
//    um dado          a .leitura e a .escrita da linha DADO dele, pelos canais
//                     que o pedido traz (canalDeConsulta, canalDeConfiguracao);
//    o resto          as origens com que a dona regista a rota (ORIGEM_LOCAL,
//                     ORIGEM_REMOTA). Por omissão nada é remoto: quem quer uma
//                     rota exposta pelo túnel tem de o escrever.
//
//  O REGISTO FAZ-SE NO setup(), antes de alguma porta servir, e não muda
//  depois. Por isso quem procura não precisa de tranca.
//
//  A RESPOSTA SAI AOS PEDAÇOS: quem responde escreve, e a porta envia quando o
//  buffer dela enche. Nada se monta inteiro em memória, e uma resposta pode
//  ser maior do que a RAM. O CÓDIGO HTTP SÓ SE ESCOLHE ANTES DO PRIMEIRO BYTE;
//  um erro a meio corta a ligação, e quem pediu vê a resposta incompleta em
//  vez de uma que parece inteira.
// ============================================================================

#pragma once

#include "comum.h"

// --- origens e métodos -------------------------------------------------------

static constexpr uint8_t ORIGEM_LOCAL  = 1u << 0;   // a ligacao_local: o AP e a rede de casa
static constexpr uint8_t ORIGEM_REMOTA = 1u << 1;   // a ligacao_remota: o túnel

static constexpr uint8_t METODO_DA_ROTA_GET  = 1u << 0;
static constexpr uint8_t METODO_DA_ROTA_POST = 1u << 1;

static const uint8_t NUMERO_MAXIMO_DE_ROTAS              = 20;
static const uint8_t NUMERO_MAXIMO_DE_PARAMETROS_DA_ROTA = 12;

// --- o pedido ----------------------------------------------------------------

struct ParametroDaRota {
  const char* nome;
  const char* valor;
};

//  Os textos apontam para buffers da porta, que vivem até ao fim do pedido.
struct PedidoDaRota {
  uint8_t         origem;                // ORIGEM_LOCAL ou ORIGEM_REMOTA
  uint8_t         metodo;                // METODO_DA_ROTA_GET ou _POST
  uint8_t         canalDeConsulta;       // API_LOCAL ou API_EXTERNA
  uint8_t         canalDeConfiguracao;   // CFG_LOCAL ou CFG_REMOTA
  ParametroDaRota parametros[NUMERO_MAXIMO_DE_PARAMETROS_DA_ROTA];
  uint8_t         numeroDeParametros;

  //  O corpo, que a rota lê aos pedaços: o tamanho anunciado, e a função que
  //  lê até "capacidade" bytes e devolve quantos vieram (0 no fim, negativo
  //  numa falha).
  size_t tamanhoDoCorpo;
  int  (*lerCorpo)(void* contexto, uint8_t* destino, size_t capacidade);
  void*  contextoDoCorpo;

  //  O valor de um parâmetro da consulta, ou nullptr.
  const char* parametro(const char* nome) const;
};

//  O que as portas fazem ao endereço que chega, igual nas duas: parte o
//  caminho da consulta, descodifica os %XX e o "+", e põe os argumentos no
//  pedido (que apontam para dentro do endereço, que tem de viver até ao fim).
//  Devolve nullptr, ou a descrição do erro 400: um segundo "?", visto antes de
//  descodificar, para um %3F (num caminho da Base) continuar a passar.
const char* rotasPrepararEndereco(char* endereco, PedidoDaRota& pedido);

//  O corpo inteiro para um buffer. Falso se não couber ou a leitura falhar;
//  termina o texto com '\0' (a capacidade conta-o).
bool rotasLerCorpo(const PedidoDaRota& pedido, char* destino, size_t capacidade, size_t& lidos);

// --- a resposta --------------------------------------------------------------

//  A porta implementa isto. O tipo é um literal: a porta guarda o ponteiro.
class RespostaDaRota {
 public:
  //  Uma vez, antes do primeiro byte. Com o tamanho (>= 0), a resposta leva o
  //  Content-Length, e quem descarrega vê o progresso; com -1, vai aos
  //  pedaços. Com o nome, o browser guarda-a como ficheiro.
  virtual void comecar(int codigo, const char* tipo, int64_t tamanho, const char* nomeDoFicheiro) = 0;

  //  Sem comecar() antes, começa como JSON 200, aos pedaços.
  virtual void escrever(const void* dados, size_t quantidade) = 0;

  //  Um erro a meio: o resto deita-se fora e a ligação corta-se no fim.
  virtual void interromper() = 0;

  virtual bool comecou() const     = 0;
  virtual bool interrompida() const = 0;

  //  Antes do primeiro byte: o código e {"erro": {"codigo": …, "descricao": …}}.
  //  Depois dele, interrompe.
  void erro(int codigo, const char* descricao);

  //  Um argumento recusado: 400, com o que se aceita e o que veio, para o
  //  engano se ver logo — "ocultar: 0|1 (veio «1?formato=texto»)". Um valor
  //  nullptr é um argumento que faltou.
  void erroDoArgumento(const char* nome, const char* valor, const char* aceita);

  void escreverTexto(const char* texto);

 protected:
  ~RespostaDaRota() = default;
};

//  A resposta como um Print do Arduino, para o texto: quem escreve na consola
//  (Serial) escreve aqui da mesma maneira, e o texto sai igual nas duas.
class TextoDaRota : public Print {
 public:
  explicit TextoDaRota(RespostaDaRota& resposta) : resposta(resposta) {}
  size_t write(uint8_t c) override {
    resposta.escrever(&c, 1);
    return 1;
  }
  size_t write(const uint8_t* dados, size_t quantidade) override {
    resposta.escrever(dados, quantidade);
    return quantidade;
  }

 private:
  RespostaDaRota& resposta;
};

typedef void (*FuncaoDaRota)(const PedidoDaRota& pedido, RespostaDaRota& resposta);

//  Um argumento que a rota aceita, para o /api o mostrar: o nome, os valores
//  (a forma, ou as opções separadas por "|") e o que faz. Literais.
struct ArgumentoDaRota {
  const char* nome;
  const char* valores;
  const char* descricao;
};

// --- o registo ---------------------------------------------------------------

//  No Iniciar() da tarefa. Falso se o caminho já existir ou não houver lugar.
//  Uma rota "só em desenvolvimento" não existe sem FIRMWARE_EM_DESENVOLVIMENTO.
//  A descrição diz o que a rota faz, e os argumentos o que ela aceita: é o que
//  o /api mostra, e a lista fica ao lado da função que os lê.
bool rotasRegistar(const char* caminho, uint8_t metodos, uint8_t origens, bool soEmDesenvolvimento,
                   FuncaoDaRota funcao, const char* descricao, const ArgumentoDaRota* argumentos,
                   uint8_t numeroDeArgumentos);

template <size_t N>
bool rotasRegistar(const char* caminho, uint8_t metodos, uint8_t origens, bool soEmDesenvolvimento,
                   FuncaoDaRota funcao, const char* descricao, const ArgumentoDaRota (&argumentos)[N]) {
  return rotasRegistar(caminho, metodos, origens, soEmDesenvolvimento, funcao, descricao, argumentos, (uint8_t)N);
}

inline bool rotasRegistar(const char* caminho, uint8_t metodos, uint8_t origens, bool soEmDesenvolvimento,
                          FuncaoDaRota funcao, const char* descricao) {
  return rotasRegistar(caminho, metodos, origens, soEmDesenvolvimento, funcao, descricao, nullptr, 0);
}

//  O que a porta chama: procura, confere o método e a origem, e entrega. O
//  "/api" devolve a lista das rotas que esta origem pode usar; com
//  formato=texto, a mesma lista para ler no browser.
void rotasServir(const char* caminho, const PedidoDaRota& pedido, RespostaDaRota& resposta);

// --- o JSON aos pedaços ------------------------------------------------------
//  Escreve à medida que se chama, sem montar documento nenhum. Cada nível
//  lembra-se se já tem elementos, para pôr a vírgula. O nome é a chave dentro
//  de um objeto, e nullptr dentro de uma lista ou na raiz.
class EscritorJson {
 public:
  explicit EscritorJson(RespostaDaRota& resposta) : resposta(resposta) {}

  void abrirObjeto(const char* nome = nullptr);
  void fecharObjeto();
  void abrirLista(const char* nome = nullptr);
  void fecharLista();

  void inteiro(const char* nome, int64_t valor);
  void texto(const char* nome, const char* valor);   // nullptr sai null
  void booleano(const char* nome, bool valor);
  void nulo(const char* nome);

  //  Um valor do ArduinoJson (o do valorParaJson), tal como ele o escreve.
  void variante(const char* nome, JsonVariantConst valor);

 private:
  static const uint8_t PROFUNDIDADE_MAXIMA = 10;
  void antes(const char* nome);
  void textoEntreAspas(const char* texto);

  RespostaDaRota& resposta;
  uint8_t         nivel = 0;
  bool            primeiro[PROFUNDIDADE_MAXIMA] = {true};
};
