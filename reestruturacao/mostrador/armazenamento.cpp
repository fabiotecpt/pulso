// ============================================================================
//  armazenamento.cpp — A flash, na forma mínima que cumpre o contrato
//
//  Hoje monta o LittleFS no arranque, formata quando a reposição o pede, e lê
//  e grava ficheiros inteiros. Quando a tarefa armazenamento entrar no
//  projeto — os ficheiros de dados, a fila de gravação, as quarentenas — é
//  este ficheiro que é substituído. O armazenamento.h fica.
// ============================================================================

#include "armazenamento.h"
#include "configuracao.h"
#include "logs.h"

#include <LittleFS.h>

//  Escritos no setup(), antes de qualquer tarefa correr; depois só se leem.
static MontagemDaFlash armazenamentoEstadoDaMontagem   = MONTAGEM_POR_FAZER;
static bool            armazenamentoFormatacaoFalhou   = false;

static void armazenamentoTraduzirFormatada(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s", (valor == 0) ? "a pedido" : "a flash não montava");
}

void armazenamentoIniciar() {
  logsRegistarTradutor(LOG_FLASH_FORMATADA,   armazenamentoTraduzirFormatada);
  logsRegistarTradutor(LOG_FORMATACAO_FALHOU, armazenamentoTraduzirFormatada);

  bool formatou = false;

  //  A reposição total: formata-se antes de montar, que é a única altura em
  //  que ninguém tem ficheiros abertos.
  if (configuracaoAmbitoDoArranque() == REPOR_TUDO) {
    if (LittleFS.format()) {
      formatou = true;
      registarLog(LOG_AVISO, LOG_FLASH_FORMATADA, 0);
    } else {
      armazenamentoFormatacaoFalhou = true;
      registarLog(LOG_FALHA, LOG_FORMATACAO_FALHOU, 0);
    }
  }

  bool montou = LittleFS.begin(false);

  //  Uma flash que nunca foi formatada não monta: é o primeiro arranque de um
  //  aparelho novo. Formata-se, e diz-se.
  if (!montou) {
    if (LittleFS.format()) {
      formatou = true;
      registarLog(LOG_AVISO, LOG_FLASH_FORMATADA, 1);
      montou = LittleFS.begin(false);
    } else {
      registarLog(LOG_FALHA, LOG_FORMATACAO_FALHOU, 1);
    }
  }

  if (!montou)        armazenamentoEstadoDaMontagem = MONTAGEM_FALHOU;
  else if (formatou)  armazenamentoEstadoDaMontagem = MONTAGEM_FEITA_DEPOIS_DE_FORMATAR;
  else                armazenamentoEstadoDaMontagem = MONTAGEM_FEITA;
}

MontagemDaFlash armazenamentoMontagem() { return armazenamentoEstadoDaMontagem; }

bool armazenamentoFormatacaoDaReposicaoFalhou() { return armazenamentoFormatacaoFalhou; }

static bool armazenamentoMontada() {
  return armazenamentoEstadoDaMontagem == MONTAGEM_FEITA ||
         armazenamentoEstadoDaMontagem == MONTAGEM_FEITA_DEPOIS_DE_FORMATAR;
}

int32_t armazenamentoTamanhoDoFicheiro(const char* nome) {
  if (!armazenamentoMontada() || !LittleFS.exists(nome)) return -1;
  File ficheiro = LittleFS.open(nome, "r");
  if (!ficheiro) return -1;
  const int32_t tamanho = (int32_t)ficheiro.size();
  ficheiro.close();
  return tamanho;
}

bool armazenamentoLerFicheiro(const char* nome, uint8_t* destino, size_t capacidade,
                              size_t& lidos) {
  lidos = 0;
  if (!armazenamentoMontada() || destino == nullptr) return false;
  File ficheiro = LittleFS.open(nome, "r");
  if (!ficheiro) return false;
  lidos = ficheiro.read(destino, capacidade);
  ficheiro.close();
  return true;
}

bool armazenamentoGravarFicheiro(const char* nome, const uint8_t* dados, size_t tamanho) {
  if (!armazenamentoMontada() || dados == nullptr) return false;

  char temporario[64];
  snprintf(temporario, sizeof(temporario), "%s%s", nome, SUFIXO_DO_TEMPORARIO);

  File ficheiro = LittleFS.open(temporario, "w");
  if (!ficheiro) return false;
  const size_t escritos = ficheiro.write(dados, tamanho);
  ficheiro.close();

  if (escritos != tamanho) {
    LittleFS.remove(temporario);
    return false;
  }
  //  O rename do LittleFS substitui o destino de uma vez.
  return LittleFS.rename(temporario, nome);
}

bool armazenamentoApagarFicheiro(const char* nome) {
  if (!armazenamentoMontada()) return false;
  if (!LittleFS.exists(nome)) return true;
  return LittleFS.remove(nome);
}

// ---------------------------------------------------------------------------
//  Os registos das agregações
// ---------------------------------------------------------------------------
//  >>> AQUI os ficheiros de registos e a fila de gravação entram com a tarefa
//  armazenamento. Até lá, nada se guarda e nada se lê.

bool armazenamentoGuardaRegistos() { return false; }

bool armazenamentoGravarRegisto(FamiliaDeRegisto, int64_t, const uint8_t*, uint8_t) { return false; }

bool armazenamentoLerRegistos(FamiliaDeRegisto, int64_t, uint16_t, uint8_t*, size_t, uint16_t& lidos) {
  lidos = 0;
  return false;
}
