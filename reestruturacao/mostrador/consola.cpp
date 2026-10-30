// ============================================================================
//  consola.cpp — A porta série
//
//  PAPEL
//    Lê comandos da porta série, um por linha, e responde em texto para quem
//    lê. Não conhece tarefa nenhuma: mostra o que as tabelas registadas dizem,
//    e escreve pelo percurso genérico de escrita, com o canal SERIE.
//
//  O QUE SE VÊ E O QUE SE ALTERA SAI DAS PROPRIEDADES
//    Um dado aparece se tiver SERIE na leitura, e altera-se se tiver SERIE na
//    escrita; sai ofuscado se tiver SERIE no ofuscar. Nenhum comando passa
//    por cima disso.
//
//  CADA DADO, NUMA LINHA
//      4009* nomeDaRede                 : Casa
//      4013  rssi                       : -55 dBm                    há +0000:00:00:00.184
//      4017  proximaTentativaEmMs       : daqui a +0000:00:00:40.000
//    o número e o nome — os dois servem para o alterar —, o valor como se lê,
//    e o tempo quando a linha o pede: a idade, a hora ISO, ou as duas. Com
//    tempo=idade|instante|iso, todas as linhas com tempo saem nessa forma. O "*" a seguir ao número marca os dados
//    que se guardam em ficheiro. Sem valor, sai "—": não se confunde com zero.
//
//  EM PRODUÇÃO os comandos marcados só de desenvolvimento não existem.
// ============================================================================

#include "consola.h"
#include "registo.h"
#include "valores.h"
#include "escrita.h"
#include "configuracao.h"
#include "reiniciar.h"
#include "logs.h"
#include "relogio.h"

#include <esp_heap_caps.h>
#include <string.h>
#include <stdlib.h>

static TaskHandle_t consolaHandle = nullptr;

static const uint16_t CONSOLA_TAMANHO_DA_LINHA      = 256;
static const uint8_t  CONSOLA_MAXIMO_DE_ARGUMENTOS  = 16;
static const uint8_t  CONSOLA_MAXIMO_DE_GRUPOS      = 16;
static const uint8_t  CONSOLA_LARGURA_DO_NUMERO     = 6;
static const uint8_t  CONSOLA_LARGURA_DO_COMANDO    = 14;

//  O que se escreve no lugar de um dado sem valor.
static const char* const CONSOLA_AUSENTE = "—";

static char     consolaLinha[CONSOLA_TAMANHO_DA_LINHA];
static uint16_t consolaOcupacao = 0;

// ============================================================================
//  Escrever
// ============================================================================

//  Alinha por carateres e não por bytes: os rótulos e os valores têm acentos.
static void consolaEscreverAlinhado(const char* texto, size_t largura) {
  Serial.print(texto);
  for (size_t n = carateresDoTexto(texto); n < largura; n++) Serial.write(' ');
}

//  Como se escrevem os tempos das linhas que mostram um: pela tabela (as
//  propriedades de cada linha), ou todas da mesma forma, a pedido.
enum FormaDoTempo : uint8_t {
  TEMPO_PELA_TABELA   = 0,
  TEMPO_PELA_IDADE    = 1,   // "há …", ou "daqui a …" numa coisa marcada para depois
  TEMPO_PELO_INSTANTE = 2,   // o instante cru, na forma da coluna dos logs, para os cruzar
  TEMPO_PELA_HORA_ISO = 3    // a hora legal, ou UTC se a legal não se souber
};

//  O tempo de um instante numa forma. A idade de uma coisa marcada para
//  depois é quanto falta.
static void consolaEscreverTempo(FormaDoTempo forma, int64_t instante, bool marcado) {
  char texto[(LARGURA_DA_DURACAO > TAMANHO_DA_HORA_ISO) ? LARGURA_DA_DURACAO : TAMANHO_DA_HORA_ISO];
  switch (forma) {
    case TEMPO_PELA_HORA_ISO:
      if (relogioFormatarInstanteIso(instante, texto, sizeof(texto))) Serial.print(texto);
      else                                                            Serial.print(CONSOLA_AUSENTE);
      return;
    case TEMPO_PELO_INSTANTE:
      formatarDuracao(instante, texto, sizeof(texto));
      Serial.print(texto);
      return;
    default:
      if (marcado) {
        formatarDuracao(instante - agoraEmMs(), texto, sizeof(texto));
        Serial.print(F("daqui a "));
      } else {
        formatarDuracao(agoraEmMs() - instante, texto, sizeof(texto));
        Serial.print(F("há "));
      }
      Serial.print(texto);
      return;
  }
}

static void consolaMostrarDado(const LinhaDado& linha, const uint8_t* estado, FormaDoTempo forma) {
  char numero[8];
  snprintf(numero, sizeof(numero), "%u%s", (unsigned)linha.numero,
           (linha.p.ficheiro != FICHEIRO_NENHUM) ? "*" : "");

  char       valor[TAMANHO_DO_TEXTO_DE_UM_VALOR];
  const bool temValor = registoTemValor(linha, estado);
  if (temValor) valorFormatarNoCanal(linha, estado + linha.posicao, SERIE, valor, sizeof(valor));
  else          snprintf(valor, sizeof(valor), "%s", CONSOLA_AUSENTE);

  Serial.print(F("    "));
  consolaEscreverAlinhado(numero, CONSOLA_LARGURA_DO_NUMERO);
  consolaEscreverAlinhado(linha.nome, LARGURA_DO_NOME);
  Serial.print(F(": "));

  //  Só as linhas que pedem um tempo o mostram, em qualquer forma: as outras
  //  têm a idade da atualização do estado, e repeti-la não diz nada.
  const bool marcado  = linha.p.mostrarFalta;
  const bool comTempo = marcado || linha.p.mostrarIdade || linha.p.mostrarHoraIso;
  if (!comTempo) {
    Serial.println(valor);
    return;
  }

  //  O instante: numa coisa marcada para depois é o próprio valor.
  int64_t instante = 0;
  if (marcado) {
    if (temValor) memcpy(&instante, estado + linha.posicao, sizeof(instante));
  } else if (temValor) {
    instante = registoInstante(linha, estado);
  }
  const bool temInstante = temValor && (marcado || instante != 0);

  //  Um dado que é ele próprio um instante mostra só o tempo, sem o número
  //  cru; os outros, o valor alinhado e o tempo à frente.
  const bool eUmInstante = marcado || linha.p.instante == (int16_t)linha.posicao;
  if (!eUmInstante) {
    if (!temInstante) {
      Serial.println(valor);
      return;
    }
    consolaEscreverAlinhado(valor, LARGURA_DO_VALOR);
    Serial.print(' ');
  } else if (!temInstante) {
    Serial.println(CONSOLA_AUSENTE);
    return;
  }

  if (forma != TEMPO_PELA_TABELA) {
    consolaEscreverTempo(forma, instante, marcado);
  } else {
    //  Pela tabela: a idade (ou quanto falta) e a hora ISO, as que a linha
    //  pedir, por esta ordem.
    const bool idade = marcado || linha.p.mostrarIdade;
    if (idade) consolaEscreverTempo(TEMPO_PELA_IDADE, instante, marcado);
    if (idade && linha.p.mostrarHoraIso) Serial.print(F("  "));
    if (linha.p.mostrarHoraIso) consolaEscreverTempo(TEMPO_PELA_HORA_ISO, instante, marcado);
  }
  Serial.println();
}

//  Uma linha aparece com SERIE na leitura, e, se pedir só quando existir,
//  enquanto a dona não disser que o mundo em vigor não a tem.
static bool consolaMostra(const LinhaDado& linha, const uint8_t* estado) {
  if ((linha.p.leitura & SERIE) == 0) return false;
  if (linha.p.mostrar == MOSTRAR_SO_SE_EXISTIR && !registoExiste(linha, estado)) return false;
  return true;
}

//  Uma tarefa inteira, de uma fotografia só: todos os valores vêm da mesma
//  publicação. A fotografia vai para a PSRAM, para não pesar na pilha.
static void consolaMostrarTarefa(const RegistoDeTarefa& tarefa, FormaDoTempo forma) {
  uint8_t* fotografia = static_cast<uint8_t*>(
      heap_caps_malloc(tarefa.tamanhoDoEstado, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (fotografia == nullptr) {
    fotografia = static_cast<uint8_t*>(heap_caps_malloc(tarefa.tamanhoDoEstado, MALLOC_CAP_8BIT));
  }
  if (fotografia == nullptr) {
    Serial.print(tarefa.nome);
    Serial.println(F(": sem memória para a fotografia"));
    return;
  }
  memset(fotografia, 0, tarefa.tamanhoDoEstado);
  tarefa.fotografar(fotografia);

  Serial.println(tarefa.nome);

  //  Os grupos pela ordem em que aparecem na lista.
  const char* grupos[CONSOLA_MAXIMO_DE_GRUPOS];
  uint8_t     numeroDeGrupos = 0;
  for (uint16_t i = 0; i < tarefa.numeroDeDados; i++) {
    const LinhaDado& linha = tarefa.tabela[i];
    if (!consolaMostra(linha, fotografia)) continue;
    bool conhecido = false;
    for (uint8_t g = 0; g < numeroDeGrupos; g++) {
      if (strcmp(grupos[g], linha.p.grupo) == 0) conhecido = true;
    }
    if (!conhecido && numeroDeGrupos < CONSOLA_MAXIMO_DE_GRUPOS) grupos[numeroDeGrupos++] = linha.p.grupo;
  }

  for (uint8_t g = 0; g < numeroDeGrupos; g++) {
    if (grupos[g][0] != '\0') {
      Serial.print(F("  "));
      Serial.println(grupos[g]);
    }
    for (uint16_t i = 0; i < tarefa.numeroDeDados; i++) {
      const LinhaDado& linha = tarefa.tabela[i];
      if (!consolaMostra(linha, fotografia)) continue;
      if (strcmp(linha.p.grupo, grupos[g]) != 0) continue;
      consolaMostrarDado(linha, fotografia, forma);
    }
  }
  Serial.println();

  heap_caps_free(fotografia);
}

static void consolaErro(const char* texto) {
  Serial.print(F("erro: "));
  Serial.println(texto);
}

// ============================================================================
//  Ler e partir a linha
// ============================================================================

//  Lê sem bloquear. Verdadeiro quando houver linha completa.
static bool consolaLerLinha() {
  while (Serial.available() > 0) {
    const char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      consolaLinha[consolaOcupacao] = '\0';
      consolaOcupacao = 0;
      Serial.println();
      return true;
    }
    if (c == 8 || c == 127) {   // apagar
      if (consolaOcupacao > 0) {
        consolaOcupacao--;
        Serial.print(F("\b \b"));
      }
      continue;
    }
    if (consolaOcupacao < CONSOLA_TAMANHO_DA_LINHA - 1) {
      consolaLinha[consolaOcupacao++] = c;
      Serial.write(c);   // eco, para se ver o que se escreve
    }
  }
  return false;
}

//  Parte a linha em palavras, no próprio buffer. As aspas juntam espaços numa
//  palavra só e desaparecem: nomeDaRede="A Minha Casa" é uma palavra, e o
//  valor é A Minha Casa.
static uint8_t consolaPartir(char* linha, char** palavras, uint8_t maximo) {
  uint8_t quantas = 0;
  char*   ler     = linha;
  while (*ler != '\0' && quantas < maximo) {
    while (*ler == ' ' || *ler == '\t') ler++;
    if (*ler == '\0') break;

    char* escrever  = ler;
    palavras[quantas++] = ler;
    bool  entreAspas = false;
    for (; *ler != '\0'; ler++) {
      if (*ler == '"') {
        entreAspas = !entreAspas;
        continue;
      }
      if (!entreAspas && (*ler == ' ' || *ler == '\t')) {
        ler++;
        break;
      }
      *escrever++ = *ler;
    }
    *escrever = '\0';
  }
  return quantas;
}

//  O valor de um parâmetro nome=valor, ou nullptr.
static const char* consolaParametro(char** argumentos, uint8_t quantos, const char* nome) {
  const size_t n = strlen(nome);
  for (uint8_t i = 0; i < quantos; i++) {
    if (strncmp(argumentos[i], nome, n) == 0 && argumentos[i][n] == '=') return argumentos[i] + n + 1;
  }
  return nullptr;
}

// ============================================================================
//  Os comandos
// ============================================================================

typedef void (*FuncaoDeComando)(char** argumentos, uint8_t quantos);

struct ComandoDaConsola {
  const char*     nome;
  FuncaoDeComando funcao;
  bool            soEmDesenvolvimento;
  const char*     ajuda;
};

static void consolaComandoAjuda(char**, uint8_t);

//  estados                 todas as tarefas
//  estados tarefa=rede     só essa (ou: estados rede)
//  estados ... tempo=iso   os tempos todos na mesma forma: idade, instante ou iso
static void consolaComandoEstados(char** argumentos, uint8_t quantos) {
  const char* pedida = consolaParametro(argumentos, quantos, "tarefa");
  if (pedida == nullptr && quantos > 0 && strchr(argumentos[0], '=') == nullptr) {
    pedida = argumentos[0];
  }

  FormaDoTempo forma = TEMPO_PELA_TABELA;
  const char*  tempo = consolaParametro(argumentos, quantos, "tempo");
  if (tempo != nullptr) {
    if      (strcmp(tempo, "idade")    == 0) forma = TEMPO_PELA_IDADE;
    else if (strcmp(tempo, "instante") == 0) forma = TEMPO_PELO_INSTANTE;
    else if (strcmp(tempo, "iso")      == 0) forma = TEMPO_PELA_HORA_ISO;
    else {
      consolaErro("tempo: idade|instante|iso");
      return;
    }
  }

  if (pedida == nullptr) {
    for (uint8_t i = 0; i < registoQuantas(); i++) consolaMostrarTarefa(*registoPorIndice(i), forma);
    return;
  }

  const RegistoDeTarefa* tarefa = registoPorNome(pedida);
  if (tarefa != nullptr) {
    consolaMostrarTarefa(*tarefa, forma);
    return;
  }

  Serial.print(F("erro: tarefa desconhecida; as que há: "));
  for (uint8_t i = 0; i < registoQuantas(); i++) {
    if (i > 0) Serial.print(F(", "));
    Serial.print(registoPorIndice(i)->nome);
  }
  Serial.println();
}

//  configurar rede nomeDaRede=Casa passwordDaRede="a minha password"
//  configurar 4009=Casa
static void consolaComandoConfigurar(char** argumentos, uint8_t quantos) {
  const char* tarefa = nullptr;
  uint8_t     inicio = 0;
  if (quantos > 0 && strchr(argumentos[0], '=') == nullptr) {
    tarefa = argumentos[0];
    inicio = 1;
  }

  LoteDeEscrita lote;
  escritaComecar(lote);
  char erro[128];

  for (uint8_t i = inicio; i < quantos; i++) {
    char* igual = strchr(argumentos[i], '=');
    if (igual == nullptr) {
      snprintf(erro, sizeof(erro), "esperava nome=valor ou número=valor: %s", argumentos[i]);
      consolaErro(erro);
      return;
    }
    *igual = '\0';
    if (!escritaAcrescentar(lote, SERIE, tarefa, argumentos[i], igual + 1, erro, sizeof(erro))) {
      consolaErro(erro);
      return;
    }
  }

  if (!escritaAplicar(lote, erro, sizeof(erro))) {
    consolaErro(erro);
    return;
  }
  Serial.print(F("gravado: "));
  Serial.print(lote.numero);
  Serial.println(F(" dados. A reiniciar para aplicar."));
}

static void consolaComandoRepor(char** argumentos, uint8_t quantos) {
  const char* nome = consolaParametro(argumentos, quantos, "ambito");
  if (nome == nullptr) {
    consolaErro("falta ambito=rede|configuracao|total");
    return;
  }
  AmbitoDeReposicao ambito = REPOR_NADA;
  for (uint8_t a = REPOR_REDE; a <= REPOR_TUDO; a++) {
    if (strcmp(nome, configuracaoNomeDoAmbito(a)) == 0) ambito = (AmbitoDeReposicao)a;
  }
  if (ambito == REPOR_NADA) {
    consolaErro("âmbito desconhecido: rede|configuracao|total");
    return;
  }
  //  Responde-se PRIMEIRO: a reposição marca e reinicia.
  Serial.print(F("a repor "));
  Serial.print(nome);
  Serial.println(F(". A reiniciar para aplicar."));
  configuracaoRepor(ambito);
}

//  Exige autorizado=1: uma palavra a mais na consola não pode interromper um
//  produto em serviço.
static void consolaComandoReiniciar(char** argumentos, uint8_t quantos) {
  const char* autorizado = consolaParametro(argumentos, quantos, "autorizado");
  if (autorizado == nullptr || strcmp(autorizado, "1") != 0) {
    consolaErro("falta autorizado=1");
    return;
  }
  Serial.println(F("a reiniciar"));
  pedirReinicio(REINICIO_POR_CONSOLA);
}

//  O registo de eventos, do mais recente para trás:
//
//    logs                         as mais recentes, até ao limite por pedido
//    logs quantos=50              as cinquenta mais recentes
//    logs desde=100 quantos=200   da centésima para trás
//    logs nivel=aviso             só avisos, falhas e eventos
//
//  Zero é a mais recente, e conta-se depois de fundir as repetições, para
//  bater com o que se vê. O nível só esconde: o quantos conta as entradas
//  percorridas, mostradas ou não.
//
//  O LIMITE POR PEDIDO protege a série: trezentas linhas são uns 45 KB, perto
//  de quatro segundos a 115200. É uma macro, e não uma constante, porque
//  também entra no texto do erro, e um literal só se cola a outro no
//  pré-processador: assim o número está escrito num sítio só.
#define CONSOLA_LOGS_MAXIMO_POR_PEDIDO 300
#define CONSOLA_EM_TEXTO_(x)           #x
#define CONSOLA_EM_TEXTO(x)            CONSOLA_EM_TEXTO_(x)

struct EntregaDosLogs {
  NivelDeLog nivelMinimo;
  uint16_t   mostradas;
};

static bool consolaMostrarLog(void* contexto, const MensagemDeLog& mensagem) {
  EntregaDosLogs* entrega = static_cast<EntregaDosLogs*>(contexto);
  if (mensagem.nivel < entrega->nivelMinimo) return true;

  char tempos[TAMANHO_DOS_TEMPOS_DO_LOG];
  char texto[TAMANHO_DO_TEXTO_DO_LOG];
  logsFormatarMensagem(mensagem, tempos, sizeof(tempos), texto, sizeof(texto));
  Serial.print(tempos);
  Serial.print(' ');
  Serial.println(texto);
  entrega->mostradas++;
  return true;
}

static void consolaComandoLogs(char** argumentos, uint8_t quantos) {
  long       desde       = 0;
  long       numero      = CONSOLA_LOGS_MAXIMO_POR_PEDIDO;
  NivelDeLog nivelMinimo = LOG_DETALHE;   // por omissão não se esconde nada

  const char* texto = consolaParametro(argumentos, quantos, "desde");
  if (texto != nullptr) desde = atol(texto);
  texto = consolaParametro(argumentos, quantos, "quantos");
  if (texto != nullptr) numero = atol(texto);
  texto = consolaParametro(argumentos, quantos, "nivel");
  if (texto != nullptr) {
    if      (strcmp(texto, "detalhe") == 0) nivelMinimo = LOG_DETALHE;
    else if (strcmp(texto, "nota")    == 0) nivelMinimo = LOG_NOTA;
    else if (strcmp(texto, "aviso")   == 0) nivelMinimo = LOG_AVISO;
    else if (strcmp(texto, "falha")   == 0) nivelMinimo = LOG_FALHA;
    else if (strcmp(texto, "evento")  == 0) nivelMinimo = LOG_EVENTO;
    else {
      consolaErro("nivel: detalhe|nota|aviso|falha|evento");
      return;
    }
  }
  if (desde < 0 || desde > 0xFFFF) {
    consolaErro("desde: 0 ou mais");
    return;
  }
  if (numero < 1 || numero > CONSOLA_LOGS_MAXIMO_POR_PEDIDO) {
    consolaErro("quantos: 1 a " CONSOLA_EM_TEXTO(CONSOLA_LOGS_MAXIMO_POR_PEDIDO));
    return;
  }

  EntregaDosLogs entrega = {nivelMinimo, 0};
  logsPercorrer((uint16_t)desde, (uint16_t)numero, true, consolaMostrarLog, &entrega);

  //  Sem isto, um registo vazio e um filtro que não apanha nada ficavam
  //  indistinguíveis de o comando não ter feito nada.
  if (entrega.mostradas == 0) Serial.println(F("sem entradas"));
}

static void consolaComandoVersao(char**, uint8_t) {
  Serial.print(F("Mostrador "));
  Serial.print(F(VERSAO_DO_FIRMWARE));
  Serial.print(F(", compilado a "));
  Serial.println(F(DATA_DA_COMPILACAO));
}

static const ComandoDaConsola CONSOLA_COMANDOS[] = {
    {"ajuda",      consolaComandoAjuda,      false, "esta lista"},
    {"estados",    consolaComandoEstados,    false, "os dados de cada tarefa (estados rede, ou estados tarefa=rede); tempo=idade|instante|iso"},
    {"configurar", consolaComandoConfigurar, true,  "altera dados: configurar rede nome=valor ..., ou número=valor"},
    {"repor",      consolaComandoRepor,      true,  "repõe: repor ambito=rede|configuracao|total"},
    {"logs",       consolaComandoLogs,       false, "registo de eventos, do mais recente para trás: desde=N quantos=N (até " CONSOLA_EM_TEXTO(CONSOLA_LOGS_MAXIMO_POR_PEDIDO) ") nivel=detalhe|nota|aviso|falha|evento"},
    {"reiniciar",  consolaComandoReiniciar,  false, "reinicia o produto: reiniciar autorizado=1"},
    {"versao",     consolaComandoVersao,     false, "a versão do firmware"}};

static const uint8_t CONSOLA_NUMERO_DE_COMANDOS =
    sizeof(CONSOLA_COMANDOS) / sizeof(CONSOLA_COMANDOS[0]);

static bool consolaComandoExiste(const ComandoDaConsola& comando) {
  return FIRMWARE_EM_DESENVOLVIMENTO || !comando.soEmDesenvolvimento;
}

static void consolaComandoAjuda(char**, uint8_t) {
  Serial.println(F("comandos:"));
  for (uint8_t i = 0; i < CONSOLA_NUMERO_DE_COMANDOS; i++) {
    if (!consolaComandoExiste(CONSOLA_COMANDOS[i])) continue;
    Serial.print(F("  "));
    consolaEscreverAlinhado(CONSOLA_COMANDOS[i].nome, CONSOLA_LARGURA_DO_COMANDO);
    Serial.println(CONSOLA_COMANDOS[i].ajuda);
  }
  Serial.println(F("Um valor com espaços vai entre aspas: nomeDaRede=\"A Minha Casa\"."));
  Serial.println(F("Em estados, o * a seguir ao número marca os dados guardados em ficheiro."));
}

static void consolaAtender(char* linha) {
  char*         palavras[CONSOLA_MAXIMO_DE_ARGUMENTOS];
  const uint8_t quantas = consolaPartir(linha, palavras, CONSOLA_MAXIMO_DE_ARGUMENTOS);
  if (quantas == 0) return;

  for (uint8_t i = 0; i < CONSOLA_NUMERO_DE_COMANDOS; i++) {
    const ComandoDaConsola& comando = CONSOLA_COMANDOS[i];
    if (!consolaComandoExiste(comando) || strcmp(comando.nome, palavras[0]) != 0) continue;
    comando.funcao(palavras + 1, (uint8_t)(quantas - 1));
    return;
  }
  Serial.print(F("comando desconhecido: "));
  Serial.println(palavras[0]);
  Serial.println(F("escreva 'ajuda'"));
}

static void consolaPrompt() { Serial.print(F("> ")); }

// ============================================================================
//  Corpo
// ============================================================================

static void consolaTarefa(void* /*parametro*/) {
  //  Não espera por nada: é por aqui que se vê o que as outras tarefas estão a
  //  fazer enquanto nascem.
  vTaskDelay(pdMS_TO_TICKS(300));
  Serial.println();
  Serial.println(F("Mostrador — consola. Escreva 'ajuda'."));
  consolaPrompt();

  for (;;) {
    if (consolaLerLinha()) {
      consolaAtender(consolaLinha);
      consolaPrompt();
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

void consolaIniciar() {
  xTaskCreatePinnedToCore(consolaTarefa, "consola", PILHA_DA_CONSOLA, nullptr,
                          PRIORIDADE_DA_CONSOLA, &consolaHandle, NUCLEO_DA_CONSOLA);
}
