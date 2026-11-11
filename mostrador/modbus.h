// ============================================================================
//  modbus.h — As tramas Modbus do contador, validadas
//
//  Módulo genérico: só funções puras, sem estado nem tarefa. Serve quem fala
//  com o contador através da Base — a sondagem_mundo e o codec_mundo — e não é
//  de nenhum dos dois.
//
//  Neste contador o campo de quantidade conta OBJETOS, não registos de 16
//  bits: o mesmo "00 01" devolve 2, 4, 6 ou 12 bytes conforme o registo, e o 6
//  nem sequer é par. Não há forma de calcular o comprimento esperado a partir
//  do pedido: o 3.º byte é a única fonte, e a única verificação possível é a
//  coerência entre ele e o total recebido.
// ============================================================================

#pragma once

#include "comum.h"

//  O byte de contagem é um só, portanto 255 é o máximo real. Fica 256 por ser
//  o teto do protocolo e não custar nada.
static const uint16_t TRAMA_MAXIMO_DE_BYTES_DE_DADOS = 256;

//  A exceção que é resposta nas perguntas pela recusa: o registo não existe.
static const uint8_t MODBUS_EXCECAO_ENDERECO_ILEGAL = 0x02;

enum ResultadoDaTrama : uint8_t {
  TRAMA_VALIDA                 = 0,
  TRAMA_EXCECAO                = 1,   // válida; o contador é que recusou
  TRAMA_SEM_TEXTO              = 2,   // "rx" nulo: o contador não respondeu
  TRAMA_HEXADECIMAL_INVALIDO   = 3,
  TRAMA_CURTA                  = 4,
  TRAMA_LONGA                  = 5,
  TRAMA_CRC_INVALIDO           = 6,
  TRAMA_COMPRIMENTO_INCOERENTE = 7,
  TRAMA_ENDERECO_INESPERADO    = 8,
  TRAMA_FUNCAO_INESPERADA      = 9
};

//  Os dados vêm DENTRO da estrutura e não por ponteiro para fora: quem chama
//  declara-a como variável local, e não há regra de posse para ninguém
//  esquecer. São ~264 B de pilha.
struct TramaModbus {
  ResultadoDaTrama resultado;
  uint8_t          endereco;
  uint8_t          funcao;
  uint8_t          codigoDeExcecao;   // só com TRAMA_EXCECAO
  uint16_t         numeroDeBytes;     // bytes úteis em dados[]
  uint8_t          dados[TRAMA_MAXIMO_DE_BYTES_DE_DADOS];
};

//  CRC-16/Modbus: polinómio 0xA001, resto a viajar com o byte baixo primeiro.
//  constexpr: o codec_mundo confere em compilação o CRC das tramas do catálogo.
constexpr uint16_t modbusCrc(const uint8_t* dados, size_t quantidade) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < quantidade; i++) {
    crc ^= (uint16_t)dados[i];
    for (uint8_t bit = 0; bit < 8; bit++) {
      crc = (crc & 1) ? (uint16_t)((crc >> 1) ^ 0xA001) : (uint16_t)(crc >> 1);
    }
  }
  return crc;
}

constexpr int8_t modbusDigitoHexadecimal(char c) {
  if (c >= '0' && c <= '9') return (int8_t)(c - '0');
  if (c >= 'a' && c <= 'f') return (int8_t)(c - 'a' + 10);
  if (c >= 'A' && c <= 'F') return (int8_t)(c - 'A' + 10);
  return -1;
}

//  Lê a trama em hexadecimal, tal como a Base a devolve no "rx", e valida-a.
//
//  O endereço e a função esperados entram como parâmetro de propósito: uma
//  resposta com o endereço certo e a função errada é tão inválida como um CRC
//  mau, e deixar essa comparação para quem chama é garantir que um dia alguém
//  se esquece dela.
inline ResultadoDaTrama modbusValidarTrama(const char* texto, uint8_t enderecoEsperado,
                                           uint8_t funcaoEsperada, TramaModbus& destino) {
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

    const int8_t valor = modbusDigitoHexadecimal(*p);
    if (valor < 0) {
      destino.resultado = TRAMA_HEXADECIMAL_INVALIDO;
      return destino.resultado;
    }

    if (alto < 0) {
      alto = valor;
      continue;
    }

    if (total >= sizeof(bytes)) {
      destino.resultado = TRAMA_LONGA;
      return destino.resultado;
    }
    bytes[total++] = (uint8_t)(((uint8_t)alto << 4) | (uint8_t)valor);
    alto           = -1;
  }

  //  Número ímpar de dígitos.
  if (alto >= 0) {
    destino.resultado = TRAMA_HEXADECIMAL_INVALIDO;
    return destino.resultado;
  }

  //  Cinco bytes é o mínimo que existe: é o tamanho de uma trama de exceção.
  if (total < 5) {
    destino.resultado = TRAMA_CURTA;
    return destino.resultado;
  }

  const uint16_t crcRecebido = (uint16_t)bytes[total - 2] | ((uint16_t)bytes[total - 1] << 8);
  if (modbusCrc(bytes, total - 2) != crcRecebido) {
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

  //  Endereço + função + contagem + dados + CRC: a contagem tem de bater com o
  //  que chegou.
  const uint16_t contagem = bytes[2];
  if ((size_t)contagem + 5 != total) {
    destino.resultado = TRAMA_COMPRIMENTO_INCOERENTE;
    return destino.resultado;
  }

  memcpy(destino.dados, &bytes[3], contagem);
  destino.numeroDeBytes = contagem;
  destino.resultado     = TRAMA_VALIDA;
  return destino.resultado;
}

//  Os nomes, para os tradutores dos logs de quem fala com o contador.
inline const char* modbusNomeDoResultado(int32_t resultado) {
  switch (resultado) {
    case TRAMA_VALIDA:                 return "válida";
    case TRAMA_EXCECAO:                return "exceção";
    case TRAMA_SEM_TEXTO:              return "sem texto";
    case TRAMA_HEXADECIMAL_INVALIDO:   return "hexadecimal inválido";
    case TRAMA_CURTA:                  return "curta";
    case TRAMA_LONGA:                  return "longa";
    case TRAMA_CRC_INVALIDO:           return "CRC inválido";
    case TRAMA_COMPRIMENTO_INCOERENTE: return "comprimento incoerente";
    case TRAMA_ENDERECO_INESPERADO:    return "endereço inesperado";
    case TRAMA_FUNCAO_INESPERADA:      return "função inesperada";
    default:                           return "?";
  }
}

inline const char* modbusNomeDaExcecao(int32_t codigo) {
  switch (codigo) {
    case 0x01: return "função ilegal";
    case 0x02: return "endereço ilegal";
    case 0x03: return "valor ilegal";
    case 0x04: return "falha no escravo";
    case 0x05: return "confirmação";
    case 0x06: return "escravo ocupado";
    case 0x08: return "erro de paridade";
    case 0x0A: return "gateway sem caminho";
    case 0x0B: return "gateway sem resposta";
    default:   return "?";
  }
}
