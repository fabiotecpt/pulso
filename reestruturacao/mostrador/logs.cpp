// ============================================================================
//  logs.cpp — Os logs, na forma mínima que cumpre o contrato
//
//  Hoje as entradas guardam-se num anel em RAM, com as repetições seguidas
//  fundidas, e só se veem quando alguém as pede. Não vão para a flash, e por
//  isso perdem-se num reinício. Cada entrada leva o UTC do evento, se já havia
//  hora, e mostra-se em hora legal. Quando a tarefa logs entrar no projeto —
//  os ficheiros numerados, as sessões — é este ficheiro que é substituído. O
//  logs.h fica.
// ============================================================================

#include "logs.h"
#include "valores.h"
#include "relogio.h"

#include <string.h>

//  Quantas entradas o anel guarda. As mais antigas saem para dar lugar às
//  novas.
static const uint16_t LOGS_TAMANHO_DO_ANEL = 128;

//  OS TRADUTORES NUMA LISTA CURTA, e não numa tabela indexada pelo código: os
//  códigos vão até aos milhares, um bloco de cem por tarefa, e quase todos
//  ficam por usar. Procura-se só ao formatar uma linha, quando alguém pede os
//  logs. Um a mais é recusado no registo.
static const uint8_t LOGS_MAXIMO_DE_TRADUTORES = 64;

struct TradutorDeCodigo {
  uint16_t             codigo;
  TradutorDeValorDeLog tradutor;
};

static TradutorDeCodigo logsTradutores[LOGS_MAXIMO_DE_TRADUTORES];
static uint8_t          logsNumeroDeTradutores = 0;

static TradutorDeValorDeLog logsTradutorDe(uint16_t codigo) {
  for (uint8_t i = 0; i < logsNumeroDeTradutores; i++) {
    if (logsTradutores[i].codigo == codigo) return logsTradutores[i].tradutor;
  }
  return nullptr;
}

static MensagemDeLog     logsAnel[LOGS_TAMANHO_DO_ANEL];
//  Quantas entradas já se escreveram desde o arranque, fundidas contadas como
//  uma. A mais recente está em (escritas - 1) % tamanho.
static uint32_t          logsEscritas = 0;
static SemaphoreHandle_t logsTranca   = nullptr;

static const char* logsNomeDoNivel(NivelDeLog nivel) {
  switch (nivel) {
    case LOG_DETALHE: return "DETALHE";
    case LOG_NOTA:    return "NOTA";
    case LOG_AVISO:   return "AVISO";
    case LOG_FALHA:   return "FALHA";
    case LOG_EVENTO:  return "EVENTO";
  }
  return "?";
}

static const char* logsNomeDoCodigo(uint16_t codigo) {
  for (uint8_t i = 0; i < NUMERO_DE_NOMES_DE_CODIGOS_DE_LOG; i++) {
    if (NOMES_DOS_CODIGOS_DE_LOG[i].codigo == codigo) return NOMES_DOS_CODIGOS_DE_LOG[i].nome;
  }
  return "";
}

void logsIniciar() {
  if (logsTranca == nullptr) logsTranca = xSemaphoreCreateMutex();
}

bool logsRegistarTradutor(uint16_t codigo, TradutorDeValorDeLog tradutor) {
  if (tradutor == nullptr || logsNumeroDeTradutores >= LOGS_MAXIMO_DE_TRADUTORES) return false;
  if (logsTradutorDe(codigo) != nullptr) return false;
  logsTradutores[logsNumeroDeTradutores++] = {codigo, tradutor};
  return true;
}

void registarLog(NivelDeLog nivel, uint16_t codigo, int32_t valor) {
  if (logsTranca == nullptr) return;

  //  O UTC carimba-se agora, fora da tranca: a relogio tem a sua. Sem hora
  //  fica a zero PARA SEMPRE — quando a hora chegar não se volta atrás, porque
  //  não havia hora.
  const int64_t agora = agoraEmMs();
  int64_t       utc   = 0;
  if (!relogioUtcDe(agora, utc) || utc <= 0) utc = 0;

  xSemaphoreTake(logsTranca, portMAX_DELAY);

  //  A mesma entrada outra vez, logo a seguir, funde-se: a linha diz quantas
  //  vezes foi, e quando foi a última.
  if (logsEscritas > 0) {
    MensagemDeLog& ultima = logsAnel[(logsEscritas - 1) % LOGS_TAMANHO_DO_ANEL];
    if (ultima.codigo == codigo && ultima.valor == valor && ultima.nivel == nivel &&
        ultima.repeticoes < 0xFFFF) {
      ultima.repeticoes++;
      ultima.millisDoEvento = agora;
      ultima.utcDoEvento    = utc;
      xSemaphoreGive(logsTranca);
      return;
    }
  }

  MensagemDeLog& nova = logsAnel[logsEscritas % LOGS_TAMANHO_DO_ANEL];
  nova.millisDoEvento = agora;
  nova.utcDoEvento    = utc;
  nova.valor          = valor;
  nova.sessao         = 0;
  nova.codigo         = codigo;
  nova.repeticoes     = 0;
  nova.nivel          = nivel;
  logsEscritas++;

  xSemaphoreGive(logsTranca);
}

void logsPercorrer(uint16_t desde, uint16_t quantos, bool /*soAtual*/, VisitanteDeLog visitante,
                   void* contexto) {
  //  O anel só tem o arranque atual, portanto o soAtual não muda nada.
  if (logsTranca == nullptr || visitante == nullptr) return;

  //  A posição de cada entrada conta-se pelo número dela desde o arranque, e
  //  não pela casa no anel: uma entrada nova a meio do percurso não baralha
  //  as que faltam, e uma que entretanto foi escrita por cima acaba o
  //  percurso em vez de sair trocada.
  xSemaphoreTake(logsTranca, portMAX_DELAY);
  const uint32_t escritasNoInicio = logsEscritas;
  xSemaphoreGive(logsTranca);

  for (uint32_t k = desde; k < (uint32_t)desde + quantos; k++) {
    if (k >= escritasNoInicio || k >= LOGS_TAMANHO_DO_ANEL) return;
    const uint32_t numero = escritasNoInicio - 1 - k;

    MensagemDeLog copia;
    bool          valida = false;
    xSemaphoreTake(logsTranca, portMAX_DELAY);
    if (logsEscritas - numero <= LOGS_TAMANHO_DO_ANEL) {
      copia  = logsAnel[numero % LOGS_TAMANHO_DO_ANEL];
      valida = true;
    }
    xSemaphoreGive(logsTranca);

    //  O visitante corre fora da tranca: pode demorar, e quem regista não
    //  pode ficar à espera dele.
    if (!valida || !visitante(contexto, copia)) return;
  }
}

//  A tradução sai sempre com a primeira letra em maiúscula, seja qual for o
//  tradutor: a regra vive aqui, num sítio só. Cobre as minúsculas ASCII e as
//  acentuadas do português em UTF-8 (à, á, â, ã, ç, é, ê, í, ó, ô, õ, ú).
static void logsMaiusculaInicial(char* texto) {
  unsigned char* u = reinterpret_cast<unsigned char*>(texto);
  if (u[0] >= 'a' && u[0] <= 'z') {
    u[0] = (unsigned char)(u[0] - ('a' - 'A'));
  } else if (u[0] == 0xC3 && u[1] >= 0xA0 && u[1] <= 0xBE && u[1] != 0xB7) {
    u[1] = (unsigned char)(u[1] - 0x20);
  }
}

void logsFormatarMensagem(const MensagemDeLog& mensagem, char* tempos, size_t tamanhoDosTempos,
                          char* texto, size_t tamanhoDoTexto) {
  //  A hora legal do evento, com o desvio; sem região, a UTC com o "Z", e sem
  //  hora, em branco. Completa-se com espaços até LARGURA_DA_HORA_LEGAL, para
  //  as colunas ficarem alinhadas. Não leva milissegundos: o UTC é em segundos,
  //  e os milissegundos verdadeiros estão na duração.
  if (tempos != nullptr && tamanhoDosTempos > 0) {
    char hora[TAMANHO_DA_HORA_ISO] = "";
    if (mensagem.utcDoEvento != 0 &&
        !relogioFormatarIsoLegal(mensagem.utcDoEvento, hora, sizeof(hora))) {
      relogioFormatarIsoUtc(mensagem.utcDoEvento, hora, sizeof(hora));
    }
    char duracao[LARGURA_DA_DURACAO];
    formatarDuracao(mensagem.millisDoEvento, duracao, sizeof(duracao));
    snprintf(tempos, tamanhoDosTempos, "[%-*s] [%s]", (int)LARGURA_DA_HORA_LEGAL, hora, duracao);
  }

  if (texto == nullptr || tamanhoDoTexto == 0) return;

  char traducao[96] = "";
  const TradutorDeValorDeLog tradutor = logsTradutorDe(mensagem.codigo);
  if (tradutor != nullptr) tradutor(mensagem.valor, traducao, sizeof(traducao));
  logsMaiusculaInicial(traducao);

  char repeticoes[16] = "";
  if (mensagem.repeticoes > 0) {
    snprintf(repeticoes, sizeof(repeticoes), " (×%u)", (unsigned)mensagem.repeticoes + 1u);
  }

  //  Com tradução, sai só a tradução: o valor cru repetia o mesmo que ela diz.
  //  Sem tradutor, ou com a tradução vazia, sai o valor cru; e um código sem
  //  tradutor com o valor a zero é um código sem valor, e sai só o nome.
  if (traducao[0] != '\0') {
    snprintf(texto, tamanhoDoTexto, "%-7s %4u %s — %s%s", logsNomeDoNivel(mensagem.nivel),
             (unsigned)mensagem.codigo, logsNomeDoCodigo(mensagem.codigo), traducao, repeticoes);
  } else if (tradutor == nullptr && mensagem.valor == 0) {
    snprintf(texto, tamanhoDoTexto, "%-7s %4u %s%s", logsNomeDoNivel(mensagem.nivel),
             (unsigned)mensagem.codigo, logsNomeDoCodigo(mensagem.codigo), repeticoes);
  } else {
    snprintf(texto, tamanhoDoTexto, "%-7s %4u %s: %ld%s", logsNomeDoNivel(mensagem.nivel),
             (unsigned)mensagem.codigo, logsNomeDoCodigo(mensagem.codigo), (long)mensagem.valor,
             repeticoes);
  }
}
