// ============================================================================
//  valores.cpp — Os valores dos dados: ler, validar, escrever e formatar
// ============================================================================

#include "valores.h"

#include <string.h>
#include <stdlib.h>

// ============================================================================
//  Formatação partilhada
// ============================================================================

void formatarDuracao(int64_t duracaoEmMs, char* destino, size_t tamanho) {
  if (destino == nullptr || tamanho == 0) return;

  //  O menor int64_t não tem simétrico. Nunca acontece com tempo real, mas
  //  assim o "-" de baixo nunca transborda.
  if (duracaoEmMs == INT64_MIN) duracaoEmMs = INT64_MIN + 1;

  const char    sinal          = (duracaoEmMs < 0) ? '-' : '+';
  const int64_t magnitude      = (duracaoEmMs < 0) ? -duracaoEmMs : duracaoEmMs;
  const int64_t segundosTotais = magnitude / 1000LL;

  snprintf(destino, tamanho, "%c%04lld:%02d:%02d:%02d.%03d", sinal,
           (long long)(segundosTotais / 86400LL),
           (int)((segundosTotais / 3600LL) % 24LL),
           (int)((segundosTotais / 60LL) % 60LL),
           (int)(segundosTotais % 60LL),
           (int)(magnitude % 1000LL));
}

void formatarValorEscalado(int64_t valor, uint8_t casas, const char* unidade, char* destino,
                           size_t tamanho) {
  if (destino == nullptr || tamanho == 0) return;
  if (valor == INT64_MIN) valor = INT64_MIN + 1;

  const bool    negativo  = (valor < 0);
  const int64_t magnitude = negativo ? -valor : valor;
  const char*   espaco    = (unidade != nullptr && unidade[0] != '\0') ? " " : "";
  if (unidade == nullptr) unidade = "";

  if (casas == 0) {
    snprintf(destino, tamanho, "%s%lld%s%s", negativo ? "-" : "", (long long)magnitude,
             espaco, unidade);
    return;
  }

  int64_t divisor = 1;
  for (uint8_t i = 0; i < casas; i++) divisor *= 10LL;
  snprintf(destino, tamanho, "%s%lld.%0*lld%s%s", negativo ? "-" : "",
           (long long)(magnitude / divisor), (int)casas, (long long)(magnitude % divisor),
           espaco, unidade);
}

size_t carateresDoTexto(const char* texto) {
  if (texto == nullptr) return 0;
  size_t n = 0;
  for (size_t i = 0; texto[i] != '\0'; i++) {
    //  Os bytes de continuação do UTF-8 são 10xxxxxx: não começam carater.
    if (((uint8_t)texto[i] & 0xC0) != 0x80) n++;
  }
  return n;
}

// ============================================================================
//  Os bytes do campo
// ============================================================================

int64_t valorLerInteiro(const LinhaDado& linha, const void* campo, uint16_t elemento) {
  const uint8_t* p = static_cast<const uint8_t*>(campo) + (size_t)elemento * linha.tamanhoDoElemento;
  switch (linha.tamanhoDoElemento) {
    case 1: { uint8_t  v; memcpy(&v, p, 1); return linha.comSinal ? (int64_t)(int8_t)v  : (int64_t)v; }
    case 2: { uint16_t v; memcpy(&v, p, 2); return linha.comSinal ? (int64_t)(int16_t)v : (int64_t)v; }
    case 4: { uint32_t v; memcpy(&v, p, 4); return linha.comSinal ? (int64_t)(int32_t)v : (int64_t)v; }
    case 8: { int64_t  v; memcpy(&v, p, 8); return v; }
    default: return 0;
  }
}

void valorEscreverInteiro(const LinhaDado& linha, void* campo, uint16_t elemento, int64_t valor) {
  uint8_t* p = static_cast<uint8_t*>(campo) + (size_t)elemento * linha.tamanhoDoElemento;
  switch (linha.tamanhoDoElemento) {
    case 1: { uint8_t  v = (uint8_t)valor;  memcpy(p, &v, 1); break; }
    case 2: { uint16_t v = (uint16_t)valor; memcpy(p, &v, 2); break; }
    case 4: { uint32_t v = (uint32_t)valor; memcpy(p, &v, 4); break; }
    case 8: { int64_t  v = valor;           memcpy(p, &v, 8); break; }
    default: break;
  }
}

//  O que cabe num elemento, pelo tamanho e pelo sinal. Um uint64_t fica-se
//  pelo maior int64_t: os valores andam todos em int64_t.
static void valoresLimitesDoCampo(const LinhaDado& linha, int64_t& minimo, int64_t& maximo) {
  if (linha.tipo == TIPO_BOOLEANO) {
    minimo = 0;
    maximo = 1;
    return;
  }
  const uint8_t bits = (uint8_t)(linha.tamanhoDoElemento * 8);
  if (linha.comSinal) {
    if (bits >= 64) {
      minimo = INT64_MIN;
      maximo = INT64_MAX;
    } else {
      minimo = -(int64_t)(1ULL << (bits - 1));
      maximo = (int64_t)((1ULL << (bits - 1)) - 1ULL);
    }
  } else {
    minimo = 0;
    maximo = (bits >= 64) ? INT64_MAX : (int64_t)((1ULL << bits) - 1ULL);
  }
}

// ============================================================================
//  Validação
// ============================================================================

static void valoresDescreverRecusa(const LinhaDado& linha, RecusaDoValor recusa, char* erro,
                                   size_t tamanhoDoErro) {
  if (erro == nullptr || tamanhoDoErro == 0) return;
  const Restricao& r      = linha.p.restricao;
  const char*      ouVazio = r.aceitaVazio ? ", ou vazio" : "";

  switch (recusa) {
    case RECUSA_CURTO:
      snprintf(erro, tamanhoDoErro, "%s: mínimo %u bytes%s", linha.nome,
               (unsigned)r.comprimentoMinimo, ouVazio);
      break;
    case RECUSA_LONGO: {
      uint16_t maximo = linha.elementos;
      if (r.temComprimento && r.comprimentoMaximo < maximo) maximo = r.comprimentoMaximo;
      snprintf(erro, tamanhoDoErro, "%s: máximo %u bytes%s", linha.nome, (unsigned)maximo,
               ouVazio);
      break;
    }
    case RECUSA_CARATERES:
      snprintf(erro, tamanhoDoErro, "%s: só aceita %s%s", linha.nome, r.permitidos, ouVazio);
      break;
    case RECUSA_FORMATO:
      snprintf(erro, tamanhoDoErro, "%s: não é um endereço IP%s", linha.nome, ouVazio);
      break;
    case RECUSA_INTERVALO: {
      char minimo[24];
      char maximo[24];
      formatarValorEscalado(r.minimo, linha.p.decimais, "", minimo, sizeof(minimo));
      formatarValorEscalado(r.maximo, linha.p.decimais, "", maximo, sizeof(maximo));
      snprintf(erro, tamanhoDoErro, "%s: de %s a %s", linha.nome, minimo, maximo);
      break;
    }
    case RECUSA_OPCAO: {
      int n = snprintf(erro, tamanhoDoErro, "%s: use uma de ", linha.nome);
      for (uint8_t i = 0; linha.opcoes != nullptr && i < linha.opcoes->numero; i++) {
        if (n < 0 || (size_t)n >= tamanhoDoErro) break;
        n += snprintf(erro + n, tamanhoDoErro - n, "%s%s", (i == 0) ? "" : "|",
                      linha.opcoes->opcoes[i].texto);
      }
      break;
    }
    case RECUSA_TIPO: {
      const char* forma = "um valor";
      switch (linha.tipo) {
        case TIPO_BOOLEANO: forma = (linha.elementos == 1) ? "sim ou não" : "uma lista de sim ou não"; break;
        case TIPO_INTEIRO:  forma = (linha.elementos == 1) ? "um número" : "uma lista de números"; break;
        case TIPO_TEXTO:    forma = "um texto"; break;
        case TIPO_OPCAO:    forma = "uma opção"; break;
      }
      if (linha.elementos > 1 && linha.tipo != TIPO_TEXTO) {
        snprintf(erro, tamanhoDoErro, "%s: esperava %s, com %u valores", linha.nome, forma,
                 (unsigned)linha.elementos);
      } else {
        snprintf(erro, tamanhoDoErro, "%s: esperava %s", linha.nome, forma);
      }
      break;
    }
    default:
      snprintf(erro, tamanhoDoErro, "%s: recusado", linha.nome);
      break;
  }
}

bool valorAceite(const LinhaDado& linha, const void* campo, char* erro, size_t tamanhoDoErro) {
  RecusaDoValor recusa = RECUSA_NENHUMA;

  switch (linha.tipo) {
    case TIPO_TEXTO: {
      const char* texto = static_cast<const char*>(campo);
      if (memchr(texto, '\0', linha.tamanho) == nullptr) {
        recusa = RECUSA_LONGO;
      } else {
        recusa = recusaDoTexto(linha.p.restricao, texto, linha.elementos);
      }
      break;
    }
    case TIPO_OPCAO:
      if (opcaoDoValor(linha.opcoes, valorLerInteiro(linha, campo, 0)) == nullptr) {
        recusa = RECUSA_OPCAO;
      }
      break;
    case TIPO_INTEIRO:
    case TIPO_BOOLEANO: {
      int64_t minimo = 0;
      int64_t maximo = 0;
      valoresLimitesDoCampo(linha, minimo, maximo);
      for (uint16_t e = 0; e < linha.elementos && recusa == RECUSA_NENHUMA; e++) {
        const int64_t v = valorLerInteiro(linha, campo, e);
        if (v < minimo || v > maximo) recusa = RECUSA_TIPO;
        else recusa = recusaDoInteiro(linha.p.restricao, v);
      }
      break;
    }
  }

  if (recusa == RECUSA_NENHUMA) return true;
  valoresDescreverRecusa(linha, recusa, erro, tamanhoDoErro);
  return false;
}

// ============================================================================
//  De texto
// ============================================================================

static bool valoresLerBooleano(const char* texto, int64_t& valor) {
  if (strcmp(texto, "sim") == 0 || strcmp(texto, "1") == 0 || strcmp(texto, "true") == 0) {
    valor = 1;
    return true;
  }
  if (strcmp(texto, "não") == 0 || strcmp(texto, "nao") == 0 || strcmp(texto, "0") == 0 ||
      strcmp(texto, "false") == 0) {
    valor = 0;
    return true;
  }
  return false;
}

static int8_t valoresDigitoHexadecimal(char c) {
  if (c >= '0' && c <= '9') return (int8_t)(c - '0');
  if (c >= 'a' && c <= 'f') return (int8_t)(c - 'a' + 10);
  if (c >= 'A' && c <= 'F') return (int8_t)(c - 'A' + 10);
  return -1;
}

//  Um número em hexadecimal, com ou sem "0x".
static bool valoresLerHexadecimal(const char* texto, int64_t& valor) {
  if (texto[0] == '0' && (texto[1] == 'x' || texto[1] == 'X')) texto += 2;
  if (texto[0] == '\0') return false;
  uint64_t v = 0;
  for (size_t i = 0; texto[i] != '\0'; i++) {
    const int8_t d = valoresDigitoHexadecimal(texto[i]);
    if (d < 0 || i >= 16) return false;
    v = (v << 4) | (uint64_t)d;
  }
  valor = (int64_t)v;
  return true;
}

//  Um número decimal com as casas da linha: "23.5" ou "23,5" com 1 casa é
//  235. Mais casas do que a linha tem é recusado — não se arredonda em
//  silêncio.
static bool valoresLerDecimal(const char* texto, uint8_t casas, int64_t& valor) {
  bool negativo = false;
  if (*texto == '-' || *texto == '+') {
    negativo = (*texto == '-');
    texto++;
  }
  if (*texto == '\0') return false;

  int64_t v              = 0;
  uint8_t casasLidas     = 0;
  bool    depoisDaVirgula = false;
  bool    algumDigito    = false;

  for (; *texto != '\0'; texto++) {
    if (*texto == '.' || *texto == ',') {
      if (depoisDaVirgula || casas == 0) return false;
      depoisDaVirgula = true;
      continue;
    }
    if (*texto < '0' || *texto > '9') return false;
    if (depoisDaVirgula && ++casasLidas > casas) return false;
    if (__builtin_mul_overflow(v, (int64_t)10, &v)) return false;
    if (__builtin_add_overflow(v, (int64_t)(*texto - '0'), &v)) return false;
    algumDigito = true;
  }
  if (!algumDigito) return false;
  for (; casasLidas < casas; casasLidas++) {
    if (__builtin_mul_overflow(v, (int64_t)10, &v)) return false;
  }
  valor = negativo ? -v : v;
  return true;
}

static bool valoresLerElemento(const LinhaDado& linha, const char* texto, int64_t& valor) {
  if (linha.tipo == TIPO_BOOLEANO) return valoresLerBooleano(texto, valor);
  if (linha.p.hexadecimal != HEXADECIMAL_NAO) return valoresLerHexadecimal(texto, valor);
  return valoresLerDecimal(texto, linha.p.decimais, valor);
}

bool valorDeTexto(const LinhaDado& linha, const char* texto, void* destino, char* erro,
                  size_t tamanhoDoErro) {
  if (texto == nullptr) texto = "";
  if (linha.tamanho > TAMANHO_MAXIMO_DO_VALOR) {
    valoresDescreverRecusa(linha, RECUSA_TIPO, erro, tamanhoDoErro);
    return false;
  }

  uint8_t novo[TAMANHO_MAXIMO_DO_VALOR];
  memset(novo, 0, sizeof(novo));

  switch (linha.tipo) {
    case TIPO_TEXTO:
      if (strlen(texto) > linha.elementos) {
        valoresDescreverRecusa(linha, RECUSA_LONGO, erro, tamanhoDoErro);
        return false;
      }
      strncpy((char*)novo, texto, linha.tamanho - 1);
      break;

    case TIPO_OPCAO: {
      const Opcao* opcao = opcaoDoTexto(linha.opcoes, texto);
      int64_t      valor = 0;
      if (opcao != nullptr) {
        valor = opcao->valor;
      } else if (!valoresLerDecimal(texto, 0, valor)) {
        valoresDescreverRecusa(linha, RECUSA_OPCAO, erro, tamanhoDoErro);
        return false;
      }
      valorEscreverInteiro(linha, novo, 0, valor);
      break;
    }

    case TIPO_BOOLEANO:
    case TIPO_INTEIRO: {
      //  Os elementos de uma lista separam-se por "," ou ":"; um valor só não
      //  tem separador nenhum.
      char     elemento[32];
      size_t   ocupacao = 0;
      uint16_t lidos    = 0;
      for (const char* p = texto;; p++) {
        const bool fim        = (*p == '\0');
        const bool separador  = (linha.elementos > 1) && (*p == ',' || *p == ':');
        if (!fim && !separador) {
          if (*p == ' ') continue;
          if (ocupacao + 1 >= sizeof(elemento)) {
            valoresDescreverRecusa(linha, RECUSA_TIPO, erro, tamanhoDoErro);
            return false;
          }
          elemento[ocupacao++] = *p;
          continue;
        }
        elemento[ocupacao] = '\0';
        int64_t valor      = 0;
        if (lidos >= linha.elementos || !valoresLerElemento(linha, elemento, valor)) {
          valoresDescreverRecusa(linha, RECUSA_TIPO, erro, tamanhoDoErro);
          return false;
        }
        valorEscreverInteiro(linha, novo, lidos++, valor);
        ocupacao = 0;
        if (fim) break;
      }
      if (lidos != linha.elementos) {
        valoresDescreverRecusa(linha, RECUSA_TIPO, erro, tamanhoDoErro);
        return false;
      }
      break;
    }
  }

  if (!valorAceite(linha, novo, erro, tamanhoDoErro)) return false;
  memcpy(destino, novo, linha.tamanho);
  return true;
}

// ============================================================================
//  Formatar
// ============================================================================

//  Acrescenta ao destino sem passar do fim. Devolve a nova ocupação.
static size_t valoresAcrescentar(char* destino, size_t tamanho, size_t ocupacao,
                                 const char* texto) {
  if (ocupacao >= tamanho) return ocupacao;
  const int n = snprintf(destino + ocupacao, tamanho - ocupacao, "%s", texto);
  if (n < 0) return ocupacao;
  const size_t nova = ocupacao + (size_t)n;
  return (nova < tamanho) ? nova : tamanho - 1;
}

void valorFormatar(const LinhaDado& linha, const void* campo, char* destino, size_t tamanho) {
  if (destino == nullptr || tamanho == 0) return;
  destino[0] = '\0';

  switch (linha.tipo) {
    case TIPO_TEXTO:
      snprintf(destino, tamanho, "%.*s", (int)linha.elementos, static_cast<const char*>(campo));
      return;

    case TIPO_OPCAO: {
      const int64_t valor = valorLerInteiro(linha, campo, 0);
      const Opcao*  opcao = opcaoDoValor(linha.opcoes, valor);
      if (opcao != nullptr) {
        snprintf(destino, tamanho, "%s (%lld)", opcao->rotulo, (long long)valor);
      } else {
        snprintf(destino, tamanho, "%lld", (long long)valor);
      }
      return;
    }

    case TIPO_BOOLEANO:
    case TIPO_INTEIRO: {
      size_t ocupacao = 0;
      for (uint16_t e = 0; e < linha.elementos; e++) {
        const int64_t valor = valorLerInteiro(linha, campo, e);
        char          texto[32];

        if (linha.tipo == TIPO_BOOLEANO) {
          snprintf(texto, sizeof(texto), "%s", valor ? "sim" : "não");
        } else if (linha.p.hexadecimal != HEXADECIMAL_NAO) {
          //  Separado, os elementos como num BSSID; junto, com "0x" à frente
          //  do primeiro e os outros colados.
          const int digitos = (int)linha.tamanhoDoElemento * 2;
          const unsigned long long semSinal =
              (linha.tamanhoDoElemento >= 8)
                  ? (unsigned long long)valor
                  : ((unsigned long long)valor & ((1ULL << (linha.tamanhoDoElemento * 8)) - 1ULL));
          const bool comPrefixo = (linha.p.hexadecimal == HEXADECIMAL_JUNTO) && e == 0;
          snprintf(texto, sizeof(texto), comPrefixo ? "0x%0*llX" : "%0*llX", digitos, semSinal);
        } else {
          //  Numa lista, a unidade sai uma vez no fim.
          formatarValorEscalado(valor, linha.p.decimais,
                                (linha.elementos == 1) ? linha.p.unidade : "", texto,
                                sizeof(texto));
        }

        if (e > 0 && linha.p.hexadecimal != HEXADECIMAL_JUNTO) {
          ocupacao = valoresAcrescentar(destino, tamanho, ocupacao,
                                        (linha.p.hexadecimal == HEXADECIMAL_SEPARADO) ? ":" : ", ");
        }
        ocupacao = valoresAcrescentar(destino, tamanho, ocupacao, texto);
      }
      if (linha.elementos > 1 && linha.p.unidade[0] != '\0') {
        ocupacao = valoresAcrescentar(destino, tamanho, ocupacao, " ");
        valoresAcrescentar(destino, tamanho, ocupacao, linha.p.unidade);
      }
      return;
    }
  }
}

void valorFormatarNoCanal(const LinhaDado& linha, const void* campo, uint8_t canal, char* destino,
                          size_t tamanho) {
  if ((linha.p.ofuscar & canal) == 0) {
    valorFormatar(linha, campo, destino, tamanho);
    return;
  }
  if (destino == nullptr || tamanho == 0) return;
  const bool vazio = (linha.tipo == TIPO_TEXTO) && static_cast<const char*>(campo)[0] == '\0';
  snprintf(destino, tamanho, "%s", vazio ? "" : TEXTO_OFUSCADO);
}

// ============================================================================
//  De e para JSON
// ============================================================================

//  Um elemento numérico vindo do JSON: o número cru, já na escala do campo,
//  ou um texto, lido como na consola.
static bool valoresElementoDeJson(const LinhaDado& linha, JsonVariantConst valor,
                                  int64_t& destino) {
  if (linha.tipo == TIPO_BOOLEANO && valor.is<bool>()) {
    destino = valor.as<bool>() ? 1 : 0;
    return true;
  }
  if (valor.is<int64_t>()) {
    destino = valor.as<int64_t>();
    return true;
  }
  if (valor.is<const char*>()) return valoresLerElemento(linha, valor.as<const char*>(), destino);
  return false;
}

bool valorDeJson(const LinhaDado& linha, JsonVariantConst valor, void* destino, char* erro,
                 size_t tamanhoDoErro) {
  if (linha.tamanho > TAMANHO_MAXIMO_DO_VALOR) {
    valoresDescreverRecusa(linha, RECUSA_TIPO, erro, tamanhoDoErro);
    return false;
  }

  uint8_t novo[TAMANHO_MAXIMO_DO_VALOR];
  memset(novo, 0, sizeof(novo));

  switch (linha.tipo) {
    case TIPO_TEXTO: {
      if (!valor.is<const char*>()) {
        valoresDescreverRecusa(linha, RECUSA_TIPO, erro, tamanhoDoErro);
        return false;
      }
      const char* texto = valor.as<const char*>();
      if (strlen(texto) > linha.elementos) {
        valoresDescreverRecusa(linha, RECUSA_LONGO, erro, tamanhoDoErro);
        return false;
      }
      strncpy((char*)novo, texto, linha.tamanho - 1);
      break;
    }

    case TIPO_OPCAO: {
      int64_t v = 0;
      if (valor.is<const char*>()) {
        const Opcao* opcao = opcaoDoTexto(linha.opcoes, valor.as<const char*>());
        if (opcao == nullptr) {
          valoresDescreverRecusa(linha, RECUSA_OPCAO, erro, tamanhoDoErro);
          return false;
        }
        v = opcao->valor;
      } else if (valor.is<int64_t>()) {
        v = valor.as<int64_t>();
      } else {
        valoresDescreverRecusa(linha, RECUSA_OPCAO, erro, tamanhoDoErro);
        return false;
      }
      valorEscreverInteiro(linha, novo, 0, v);
      break;
    }

    case TIPO_BOOLEANO:
    case TIPO_INTEIRO: {
      if (linha.elementos == 1) {
        int64_t v = 0;
        if (!valoresElementoDeJson(linha, valor, v)) {
          valoresDescreverRecusa(linha, RECUSA_TIPO, erro, tamanhoDoErro);
          return false;
        }
        valorEscreverInteiro(linha, novo, 0, v);
        break;
      }
      JsonArrayConst lista = valor.as<JsonArrayConst>();
      if (lista.isNull() || lista.size() != linha.elementos) {
        valoresDescreverRecusa(linha, RECUSA_TIPO, erro, tamanhoDoErro);
        return false;
      }
      uint16_t e = 0;
      for (JsonVariantConst item : lista) {
        int64_t v = 0;
        if (!valoresElementoDeJson(linha, item, v)) {
          valoresDescreverRecusa(linha, RECUSA_TIPO, erro, tamanhoDoErro);
          return false;
        }
        valorEscreverInteiro(linha, novo, e++, v);
      }
      break;
    }
  }

  if (!valorAceite(linha, novo, erro, tamanhoDoErro)) return false;
  memcpy(destino, novo, linha.tamanho);
  return true;
}

void valorParaJson(const LinhaDado& linha, const void* campo, JsonVariant destino) {
  switch (linha.tipo) {
    case TIPO_TEXTO: {
      //  Por cópia: o campo vive num estado de trabalho que vai morrer antes do
      //  documento. Um char* (não const) é o que faz o ArduinoJson copiar.
      char texto[TAMANHO_MAXIMO_DO_VALOR + 1];
      snprintf(texto, sizeof(texto), "%.*s", (int)linha.elementos, static_cast<const char*>(campo));
      destino.set((char*)texto);
      return;
    }

    case TIPO_OPCAO: {
      const int64_t valor = valorLerInteiro(linha, campo, 0);
      const Opcao*  opcao = opcaoDoValor(linha.opcoes, valor);
      if (opcao != nullptr) destino.set(opcao->texto);
      else                  destino.set(valor);
      return;
    }

    case TIPO_BOOLEANO:
    case TIPO_INTEIRO: {
      if (linha.elementos == 1) {
        const int64_t valor = valorLerInteiro(linha, campo, 0);
        if (linha.tipo == TIPO_BOOLEANO) destino.set(valor != 0);
        else                             destino.set(valor);
        return;
      }
      JsonArray lista = destino.to<JsonArray>();
      for (uint16_t e = 0; e < linha.elementos; e++) {
        const int64_t valor = valorLerInteiro(linha, campo, e);
        if (linha.tipo == TIPO_BOOLEANO) lista.add(valor != 0);
        else                             lista.add(valor);
      }
      return;
    }
  }
}
