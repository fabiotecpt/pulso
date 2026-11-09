// ============================================================================
//  rotas.cpp — O registo das rotas e a forma de responder
// ============================================================================

#include "rotas.h"

#include <string.h>

// ============================================================================
//  O pedido
// ============================================================================

const char* PedidoDaRota::parametro(const char* nome) const {
  for (uint8_t i = 0; i < numeroDeParametros; i++) {
    if (strcmp(parametros[i].nome, nome) == 0) return parametros[i].valor;
  }
  return nullptr;
}

static int8_t rotasDigito(char c) {
  if (c >= '0' && c <= '9') return (int8_t)(c - '0');
  if (c >= 'a' && c <= 'f') return (int8_t)(c - 'a' + 10);
  if (c >= 'A' && c <= 'F') return (int8_t)(c - 'A' + 10);
  return -1;
}

//  %XX e "+" no próprio sítio. Um % sem dois algarismos fica como está.
static void rotasDescodificar(char* texto) {
  char* escrita = texto;
  for (const char* p = texto; *p != '\0'; p++) {
    if (*p == '+') {
      *escrita++ = ' ';
      continue;
    }
    if (*p == '%') {
      const int8_t alto  = rotasDigito(p[1]);
      const int8_t baixo = (alto >= 0) ? rotasDigito(p[2]) : -1;
      if (baixo >= 0) {
        *escrita++ = (char)(((uint8_t)alto << 4) | (uint8_t)baixo);
        p += 2;
        continue;
      }
    }
    *escrita++ = *p;
  }
  *escrita = '\0';
}

//  Pares nome=valor separados por "&". Um nome sem "=" fica com o valor vazio.
static void rotasPartirConsulta(char* consulta, PedidoDaRota& pedido) {
  pedido.numeroDeParametros = 0;
  if (consulta == nullptr) return;
  char* guardado = nullptr;
  for (char* peca = strtok_r(consulta, "&", &guardado); peca != nullptr; peca = strtok_r(nullptr, "&", &guardado)) {
    if (pedido.numeroDeParametros >= NUMERO_MAXIMO_DE_PARAMETROS_DA_ROTA) break;
    char* igual = strchr(peca, '=');
    if (igual != nullptr) *igual = '\0';
    rotasDescodificar(peca);
    if (igual != nullptr) rotasDescodificar(igual + 1);
    pedido.parametros[pedido.numeroDeParametros].nome  = peca;
    pedido.parametros[pedido.numeroDeParametros].valor = (igual != nullptr) ? igual + 1 : "";
    pedido.numeroDeParametros++;
  }
}

const char* rotasPrepararEndereco(char* endereco, PedidoDaRota& pedido) {
  char* consulta = strchr(endereco, '?');
  if (consulta != nullptr) *consulta++ = '\0';
  const bool segundoPonto = (consulta != nullptr && strchr(consulta, '?') != nullptr);
  rotasDescodificar(endereco);
  rotasPartirConsulta(segundoPonto ? nullptr : consulta, pedido);
  return segundoPonto ? "um segundo «?» no endereço: depois do primeiro, os argumentos separam-se com «&»"
                      : nullptr;
}

bool rotasLerCorpo(const PedidoDaRota& pedido, char* destino, size_t capacidade, size_t& lidos) {
  lidos = 0;
  if (destino == nullptr || capacidade == 0) return false;
  destino[0] = '\0';
  if (pedido.tamanhoDoCorpo + 1 > capacidade) return false;
  if (pedido.lerCorpo == nullptr) return pedido.tamanhoDoCorpo == 0;

  while (lidos < pedido.tamanhoDoCorpo) {
    const int n = pedido.lerCorpo(pedido.contextoDoCorpo, (uint8_t*)destino + lidos,
                                  pedido.tamanhoDoCorpo - lidos);
    if (n <= 0) return false;
    lidos += (size_t)n;
  }
  destino[lidos] = '\0';
  return true;
}

// ============================================================================
//  A resposta
// ============================================================================

void RespostaDaRota::escreverTexto(const char* texto) {
  if (texto != nullptr) escrever(texto, strlen(texto));
}

void RespostaDaRota::erro(int codigo, const char* descricao) {
  if (comecou()) {
    interromper();
    return;
  }
  comecar(codigo, "application/json; charset=utf-8", -1, nullptr);
  EscritorJson json(*this);
  json.abrirObjeto();
  json.abrirObjeto("erro");
  json.inteiro("codigo", codigo);
  json.texto("descricao", descricao != nullptr ? descricao : "");
  json.fecharObjeto();
  json.fecharObjeto();
}

void RespostaDaRota::erroDoArgumento(const char* nome, const char* valor, const char* aceita) {
  char texto[192];
  if (valor == nullptr) snprintf(texto, sizeof(texto), "%s: %s (não veio)", nome, aceita);
  else                  snprintf(texto, sizeof(texto), "%s: %s (veio «%.48s»)", nome, aceita, valor);
  erro(400, texto);
}

// ============================================================================
//  O JSON aos pedaços
// ============================================================================

void EscritorJson::textoEntreAspas(const char* texto) {
  resposta.escrever("\"", 1);
  //  Junta os carateres que não precisam de escape, para não escrever um a um.
  const char* inicio = texto;
  const char* p      = texto;
  for (; *p != '\0'; p++) {
    const uint8_t c = (uint8_t)*p;
    if (c >= 0x20 && c != '"' && c != '\\') continue;
    if (p > inicio) resposta.escrever(inicio, (size_t)(p - inicio));
    char escape[8];
    switch (c) {
      case '"':  snprintf(escape, sizeof(escape), "\\\""); break;
      case '\\': snprintf(escape, sizeof(escape), "\\\\"); break;
      case '\n': snprintf(escape, sizeof(escape), "\\n");  break;
      case '\r': snprintf(escape, sizeof(escape), "\\r");  break;
      case '\t': snprintf(escape, sizeof(escape), "\\t");  break;
      default:   snprintf(escape, sizeof(escape), "\\u%04x", (unsigned)c); break;
    }
    resposta.escreverTexto(escape);
    inicio = p + 1;
  }
  if (p > inicio) resposta.escrever(inicio, (size_t)(p - inicio));
  resposta.escrever("\"", 1);
}

void EscritorJson::antes(const char* nome) {
  const uint8_t n = (nivel < PROFUNDIDADE_MAXIMA) ? nivel : (uint8_t)(PROFUNDIDADE_MAXIMA - 1);
  if (!primeiro[n]) resposta.escrever(",", 1);
  primeiro[n] = false;
  if (nome != nullptr) {
    textoEntreAspas(nome);
    resposta.escrever(":", 1);
  }
}

void EscritorJson::abrirObjeto(const char* nome) {
  antes(nome);
  resposta.escrever("{", 1);
  nivel++;
  if (nivel < PROFUNDIDADE_MAXIMA) primeiro[nivel] = true;
}

void EscritorJson::fecharObjeto() {
  if (nivel == 0) return;
  resposta.escrever("}", 1);
  nivel--;
}

void EscritorJson::abrirLista(const char* nome) {
  antes(nome);
  resposta.escrever("[", 1);
  nivel++;
  if (nivel < PROFUNDIDADE_MAXIMA) primeiro[nivel] = true;
}

void EscritorJson::fecharLista() {
  if (nivel == 0) return;
  resposta.escrever("]", 1);
  nivel--;
}

void EscritorJson::inteiro(const char* nome, int64_t valor) {
  antes(nome);
  char texto[24];
  snprintf(texto, sizeof(texto), "%lld", (long long)valor);
  resposta.escreverTexto(texto);
}

void EscritorJson::texto(const char* nome, const char* valor) {
  antes(nome);
  if (valor == nullptr) resposta.escrever("null", 4);
  else                  textoEntreAspas(valor);
}

void EscritorJson::booleano(const char* nome, bool valor) {
  antes(nome);
  resposta.escreverTexto(valor ? "true" : "false");
}

void EscritorJson::nulo(const char* nome) {
  antes(nome);
  resposta.escrever("null", 4);
}

void EscritorJson::variante(const char* nome, JsonVariantConst valor) {
  antes(nome);
  //  Um valor de um dado: no máximo uma lista de inteiros ou um texto de
  //  128 B, que com os escapes cabe aqui com folga.
  char texto[1024];
  const size_t n = serializeJson(valor, texto, sizeof(texto));
  if (n == 0 || n >= sizeof(texto) - 1) resposta.escrever("null", 4);
  else                                  resposta.escrever(texto, n);
}

// ============================================================================
//  O registo
// ============================================================================

struct EntradaDeRota {
  const char*            caminho;
  uint8_t                metodos;
  uint8_t                origens;
  FuncaoDaRota           funcao;
  const char*            descricao;
  const ArgumentoDaRota* argumentos;
  uint8_t                numeroDeArgumentos;
};

static EntradaDeRota rotasTabela[NUMERO_MAXIMO_DE_ROTAS];
static uint8_t       rotasNumero = 0;

bool rotasRegistar(const char* caminho, uint8_t metodos, uint8_t origens, bool soEmDesenvolvimento,
                   FuncaoDaRota funcao, const char* descricao, const ArgumentoDaRota* argumentos,
                   uint8_t numeroDeArgumentos) {
  if (caminho == nullptr || funcao == nullptr) return false;
  if (soEmDesenvolvimento && !FIRMWARE_EM_DESENVOLVIMENTO) return true;   // não existe, e não é erro
  if (rotasNumero >= NUMERO_MAXIMO_DE_ROTAS) return false;
  for (uint8_t i = 0; i < rotasNumero; i++) {
    if (strcmp(rotasTabela[i].caminho, caminho) == 0) return false;
  }
  rotasTabela[rotasNumero++] = {caminho, metodos, origens, funcao, descricao, argumentos, numeroDeArgumentos};
  return true;
}

static const char* rotasNomeDosMetodos(uint8_t metodos) {
  if (metodos == (METODO_DA_ROTA_GET | METODO_DA_ROTA_POST)) return "GET, POST";
  return (metodos & METODO_DA_ROTA_POST) ? "POST" : "GET";
}

static const char* rotasNomeDasOrigens(uint8_t origens) {
  if (origens == (ORIGEM_LOCAL | ORIGEM_REMOTA)) return "local, remota";
  return (origens & ORIGEM_REMOTA) ? "remota" : "local";
}

//  A lista do que esta origem pode usar, com o que cada rota faz e aceita.
static void rotasListar(const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  EscritorJson json(resposta);
  json.abrirObjeto();
  json.abrirLista("rotas");
  for (uint8_t i = 0; i < rotasNumero; i++) {
    const EntradaDeRota& rota = rotasTabela[i];
    if ((rota.origens & pedido.origem) == 0) continue;
    json.abrirObjeto();
    json.texto("caminho", rota.caminho);
    json.texto("metodos", rotasNomeDosMetodos(rota.metodos));
    json.texto("origens", rotasNomeDasOrigens(rota.origens));
    json.texto("descricao", rota.descricao != nullptr ? rota.descricao : "");
    json.abrirLista("argumentos");
    for (uint8_t a = 0; a < rota.numeroDeArgumentos; a++) {
      json.abrirObjeto();
      json.texto("nome", rota.argumentos[a].nome);
      json.texto("valores", rota.argumentos[a].valores);
      json.texto("descricao", rota.argumentos[a].descricao);
      json.fecharObjeto();
    }
    json.fecharLista();
    json.fecharObjeto();
  }
  json.fecharLista();
  json.fecharObjeto();
}

//  A mesma lista em texto, para ler no browser: por rota, o caminho, os
//  métodos e as origens; a descrição por baixo; e cada argumento com os
//  valores ao lado do nome e o que faz na linha seguinte, na mesma coluna.
static void rotasListarEmTexto(const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  resposta.comecar(200, "text/plain; charset=utf-8", -1, nullptr);
  TextoDaRota saida(resposta);
  saida.print("rotas para a origem ");
  saida.println(rotasNomeDasOrigens(pedido.origem));
  saida.println();
  for (uint8_t i = 0; i < rotasNumero && !resposta.interrompida(); i++) {
    const EntradaDeRota& rota = rotasTabela[i];
    if ((rota.origens & pedido.origem) == 0) continue;
    saida.print(rota.caminho);
    saida.print("   ");
    saida.print(rotasNomeDosMetodos(rota.metodos));
    saida.print("   ");
    saida.println(rotasNomeDasOrigens(rota.origens));
    if (rota.descricao != nullptr && rota.descricao[0] != '\0') {
      saida.print("  ");
      saida.println(rota.descricao);
    }
    size_t largura = 0;
    for (uint8_t a = 0; a < rota.numeroDeArgumentos; a++) {
      const size_t n = strlen(rota.argumentos[a].nome);
      if (n > largura) largura = n;
    }
    for (uint8_t a = 0; a < rota.numeroDeArgumentos; a++) {
      const ArgumentoDaRota& argumento = rota.argumentos[a];
      saida.print("    ");
      saida.print(argumento.nome);
      for (size_t n = strlen(argumento.nome); n < largura + 2; n++) saida.print(' ');
      saida.println(argumento.valores != nullptr ? argumento.valores : "");
      if (argumento.descricao != nullptr && argumento.descricao[0] != '\0') {
        for (size_t n = 0; n < largura + 6; n++) saida.print(' ');
        saida.println(argumento.descricao);
      }
    }
    saida.println();
  }
}

void rotasServir(const char* caminho, const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  if (strcmp(caminho, "/api") == 0 || strcmp(caminho, "/api/") == 0) {
    //  O /api não é uma rota registada: o formato confere-se aqui, como nas
    //  outras (25.2.6).
    const char* formato = pedido.parametro("formato");
    if (formato != nullptr && strcmp(formato, "texto") == 0) {
      rotasListarEmTexto(pedido, resposta);
    } else if (formato != nullptr && strcmp(formato, "json") != 0) {
      resposta.erroDoArgumento("formato", formato, "json|texto");
    } else {
      rotasListar(pedido, resposta);
    }
    return;
  }
  for (uint8_t i = 0; i < rotasNumero; i++) {
    const EntradaDeRota& rota = rotasTabela[i];
    if (strcmp(rota.caminho, caminho) != 0) continue;
    //  A origem antes do método: a quem não pode usar a rota, não se diz mais.
    if ((rota.origens & pedido.origem) == 0) {
      resposta.erro(403, "rota não permitida nesta origem");
      return;
    }
    if ((rota.metodos & pedido.metodo) == 0) {
      char texto[48];
      snprintf(texto, sizeof(texto), "método não aceite; esta rota aceita %s", rotasNomeDosMetodos(rota.metodos));
      resposta.erro(405, texto);
      return;
    }
    rota.funcao(pedido, resposta);
    return;
  }
  resposta.erro(404, "rota inexistente; a lista está em /api");
}
