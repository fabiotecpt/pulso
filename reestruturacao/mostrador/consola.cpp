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
//      4009* nomeDaRede                  : Casa
//      108   tensaoL1                    : 227.6 V                    há +0000:00:00:08.710
//      4017  proximaTentativaEmMs        : daqui a +0000:00:00:40.000
//    o número e o nome — os dois servem para o alterar —, o valor como se lê,
//    e, nos dados com nascimento, o nascimento à frente, pela forma da linha
//    (.nascimentoComo: a idade, ou a hora legal). Um valor que é tempo sai
//    pela forma da linha (.tempo). Com tempo=idade|instante|iso, os
//    nascimentos — e só eles — saem todos nessa forma. O "*" a seguir ao
//    número marca os dados que se guardam em ficheiro. Sem valor, sai "—":
//    não se confunde com zero.
//
//  EM PRODUÇÃO os comandos marcados só de desenvolvimento não existem.
// ============================================================================

#include "consola.h"
#include "registo.h"
#include "valores.h"
#include "escrita.h"
#include "configuracao.h"
#include "sistema.h"
#include "logs.h"

#include <esp_heap_caps.h>
#include <string.h>
#include <stdlib.h>

static TaskHandle_t consolaHandle = nullptr;

static const uint16_t CONSOLA_TAMANHO_DA_LINHA      = 256;
static const uint8_t  CONSOLA_MAXIMO_DE_ARGUMENTOS  = 16;
static const uint8_t  CONSOLA_MAXIMO_DE_GRUPOS      = 40;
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

//  Como se escrevem os nascimentos: pela forma de cada linha (.nascimentoComo),
//  que é o de omissão, ou todos pela idade, pelo instante cru (na forma da
//  coluna dos logs, para os cruzar), ou pela hora ISO.
enum FormaDoNascimento : uint8_t {
  NASCIMENTO_PELA_IDADE    = 0,
  NASCIMENTO_PELO_INSTANTE = 1,
  NASCIMENTO_PELA_HORA_ISO = 2,
  NASCIMENTO_PELA_LINHA    = 3
};

static void consolaMostrarDado(const LinhaDado& linha, const uint8_t* estado,
                               FormaDoNascimento forma) {
  char numero[8];
  snprintf(numero, sizeof(numero), "%u%s", (unsigned)linha.numero,
           (linha.p.ficheiro != FICHEIRO_NENHUM) ? "*" : "");

  char       valor[TAMANHO_DO_TEXTO_DE_UM_VALOR];
  const bool valorJaExiste = registoValorJaExiste(linha, estado);
  if (valorJaExiste) valorFormatarNoCanal(linha, estado + linha.posicao, SERIE, valor, sizeof(valor));
  else               snprintf(valor, sizeof(valor), "%s", CONSOLA_AUSENTE);

  Serial.print(F("    "));
  consolaEscreverAlinhado(numero, CONSOLA_LARGURA_DO_NUMERO);
  consolaEscreverAlinhado(linha.nome, LARGURA_DO_NOME);
  Serial.print(F(": "));

  if (!linha.p.nascimento || !valorJaExiste) {
    Serial.println(valor);
    return;
  }

  //  O nascimento à frente do valor.
  const int64_t nascimento = registoNascimento(linha, estado);
  char          tempo[TAMANHO_DO_TEXTO_DE_UM_VALOR];
  if (forma == NASCIMENTO_PELA_LINHA) {
    forma = (linha.p.nascimentoComo == TEMPO_ISO) ? NASCIMENTO_PELA_HORA_ISO : NASCIMENTO_PELA_IDADE;
  }
  switch (forma) {
    case NASCIMENTO_PELO_INSTANTE: formatarTempo(TEMPO_DURACAO, nascimento, tempo, sizeof(tempo)); break;
    case NASCIMENTO_PELA_HORA_ISO: formatarTempo(TEMPO_ISO, nascimento, tempo, sizeof(tempo));     break;
    default:                       formatarTempo(TEMPO_IDADE, nascimento, tempo, sizeof(tempo));   break;
  }
  consolaEscreverAlinhado(valor, LARGURA_DO_VALOR);
  Serial.print(' ');
  Serial.println(tempo);
}

//  O que o pedido do estados filtra, para além da leitura de cada linha.
//    ocultar   esconde as linhas que a dona diz que o contador em vigor não
//              tem; por omissão mostra-se tudo
//    grupo     só os grupos cujo nome começa por este texto; nullptr = todos
struct FiltroDosEstados {
  bool        ocultarInexistentes;
  const char* grupo;
};

//  Uma linha aparece com SERIE na leitura, e, com ocultar=1, enquanto a dona
//  não disser que o contador em vigor não a tem.
static bool consolaMostra(const LinhaDado& linha, const uint8_t* estado,
                          const FiltroDosEstados& filtro) {
  if ((linha.p.leitura & SERIE) == 0) return false;
  if (filtro.ocultarInexistentes && !registoExisteNoContador(linha, estado)) return false;
  if (filtro.grupo != nullptr && strncmp(linha.p.grupo, filtro.grupo, strlen(filtro.grupo)) != 0) {
    return false;
  }
  return true;
}

//  Uma tarefa inteira, de uma fotografia só: todos os valores vêm da mesma
//  publicação. A fotografia vai para a PSRAM, para não pesar na pilha.
static void consolaMostrarTarefa(const RegistoDeTarefa& tarefa, FormaDoNascimento forma,
                                 const FiltroDosEstados& filtro) {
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
    if (!consolaMostra(linha, fotografia, filtro)) continue;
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
      if (!consolaMostra(linha, fotografia, filtro)) continue;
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
const char* consolaParametro(char** argumentos, uint8_t quantos, const char* nome) {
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
//  estados ... tempo=iso   os nascimentos todos na mesma forma: idade, instante ou iso
//  estados ... ocultar=1   sem as linhas que o contador em vigor não tem
//  estados ... grupo=hoje  só os grupos cujo nome começa por hoje
static void consolaComandoEstados(char** argumentos, uint8_t quantos) {
  const char* pedida = consolaParametro(argumentos, quantos, "tarefa");
  if (pedida == nullptr && quantos > 0 && strchr(argumentos[0], '=') == nullptr) {
    pedida = argumentos[0];
  }

  FormaDoNascimento forma = NASCIMENTO_PELA_LINHA;
  const char*       tempo = consolaParametro(argumentos, quantos, "tempo");
  if (tempo != nullptr) {
    if      (strcmp(tempo, "idade")    == 0) forma = NASCIMENTO_PELA_IDADE;
    else if (strcmp(tempo, "instante") == 0) forma = NASCIMENTO_PELO_INSTANTE;
    else if (strcmp(tempo, "iso")      == 0) forma = NASCIMENTO_PELA_HORA_ISO;
    else {
      consolaErro("tempo: idade|instante|iso");
      return;
    }
  }

  FiltroDosEstados filtro = {false, consolaParametro(argumentos, quantos, "grupo")};
  const char*      ocultar = consolaParametro(argumentos, quantos, "ocultar");
  if (ocultar != nullptr) {
    if      (strcmp(ocultar, "0") == 0) filtro.ocultarInexistentes = false;
    else if (strcmp(ocultar, "1") == 0) filtro.ocultarInexistentes = true;
    else {
      consolaErro("ocultar: 0|1");
      return;
    }
  }

  if (pedida == nullptr) {
    for (uint8_t i = 0; i < registoQuantas(); i++) {
      consolaMostrarTarefa(*registoPorIndice(i), forma, filtro);
    }
    return;
  }

  const RegistoDeTarefa* tarefa = registoPorNome(pedida);
  if (tarefa != nullptr) {
    consolaMostrarTarefa(*tarefa, forma, filtro);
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
//    logs                         a sessão atual, até ao limite por pedido
//    logs sessao=1                a sessão anterior
//    logs quantos=50              as cinquenta mais recentes, de todas as sessões
//    logs saltar=100 quantos=200  da centésima para trás
//    logs nivel=aviso             só avisos, falhas e eventos
//
//  SEM ARGUMENTOS, SÓ A SESSÃO ATUAL; COM FILTROS, MANDAM OS FILTROS, e sem o
//  sessao= percorrem-se todas as sessões. O saltar e o quantos contam-se
//  depois de fundir as repetições e de aplicar a sessão e o nível. Os filtros
//  são os da logs (FiltroDeLogs), iguais em todos os canais: aqui só se
//  traduzem os argumentos.
//
//  O LIMITE POR PEDIDO protege a série: trezentas linhas são uns 45 KB, perto
//  de quatro segundos a 115200. É o MAXIMO_DE_LOGS_POR_PEDIDO do vocabulário,
//  uma macro, para também entrar no texto da ajuda e do erro: um literal só se
//  cola a outro no pré-processador.
#define CONSOLA_EM_TEXTO_(x)           #x
#define CONSOLA_EM_TEXTO(x)            CONSOLA_EM_TEXTO_(x)

static bool consolaMostrarLog(void* /*contexto*/, const MensagemDeLog& mensagem) {
  char tempos[TAMANHO_DOS_TEMPOS_DO_LOG];
  char texto[TAMANHO_DO_TEXTO_DO_LOG];
  logsFormatarMensagem(mensagem, tempos, sizeof(tempos), texto, sizeof(texto));
  Serial.print(tempos);
  Serial.print(' ');
  Serial.println(texto);
  return true;
}

static void consolaComandoLogs(char** argumentos, uint8_t quantos) {
  FiltroDeLogs filtro;
  long saltar = 0;
  long numero = MAXIMO_DE_LOGS_POR_PEDIDO;
  long sessao = (quantos == 0) ? 0 : TODAS_AS_SESSOES;   // sem argumentos, a atual

  const char* texto = consolaParametro(argumentos, quantos, "saltar");
  if (texto != nullptr) saltar = atol(texto);
  texto = consolaParametro(argumentos, quantos, "quantos");
  if (texto != nullptr) numero = atol(texto);
  texto = consolaParametro(argumentos, quantos, "sessao");
  if (texto != nullptr) {
    sessao = atol(texto);
    if (sessao < 0 || sessao > 0xFFFF) {
      consolaErro("sessao: 0 (a atual) a 65535");
      return;
    }
  }
  texto = consolaParametro(argumentos, quantos, "nivel");
  if (texto != nullptr) {
    if      (strcmp(texto, "detalhe") == 0) filtro.nivelMinimo = LOG_DETALHE;
    else if (strcmp(texto, "nota")    == 0) filtro.nivelMinimo = LOG_NOTA;
    else if (strcmp(texto, "aviso")   == 0) filtro.nivelMinimo = LOG_AVISO;
    else if (strcmp(texto, "falha")   == 0) filtro.nivelMinimo = LOG_FALHA;
    else if (strcmp(texto, "evento")  == 0) filtro.nivelMinimo = LOG_EVENTO;
    else {
      consolaErro("nivel: detalhe|nota|aviso|falha|evento");
      return;
    }
  }
  if (saltar < 0 || saltar > 0xFFFF) {
    consolaErro("saltar: 0 a 65535");
    return;
  }
  if (numero < 1 || numero > MAXIMO_DE_LOGS_POR_PEDIDO) {
    consolaErro("quantos: 1 a " CONSOLA_EM_TEXTO(MAXIMO_DE_LOGS_POR_PEDIDO));
    return;
  }
  filtro.saltar          = (uint16_t)saltar;
  filtro.quantos         = (uint16_t)numero;
  filtro.sessoesParaTras = (int32_t)sessao;

  //  Sem isto, um registo vazio e um filtro que não apanha nada ficavam
  //  indistinguíveis de o comando não ter feito nada.
  if (logsPercorrer(filtro, consolaMostrarLog, nullptr) == 0) Serial.println(F("sem entradas"));
}

//  A AJUDA DE CADA COMANDO: a primeira linha diz o que é; as seguintes, uma
//  por forma ou por argumento, com a explicação numa segunda coluna. Cada "\n"
//  é uma linha nova, e a consola recua-a para debaixo da primeira.
static const ComandoDaConsola CONSOLA_COMANDOS[] = {
    {"ajuda", consolaComandoAjuda, false, "esta lista"},
    {"estados", consolaComandoEstados, false,
     "os dados das tarefas\n"
     "estados                 todas as tarefas\n"
     "estados rede            só uma (ou estados tarefa=rede)\n"
     "  ocultar=1             sem o que o contador em vigor não tem\n"
     "  grupo=hoje            só os grupos cujo nome começa assim\n"
     "  tempo=idade           todos os nascimentos pela idade,\n"
     "        instante        pelo instante cru, como nos logs,\n"
     "        iso             ou pela hora legal; por omissão,\n"
     "                        cada um pela forma da sua linha"},
    {"configurar", consolaComandoConfigurar, true,
     "altera dados\n"
     "configurar rede nomeDaRede=valor ...   pela tarefa e pelo nome\n"
     "configurar 4009=valor ...              pelo número"},
    {"repor", consolaComandoRepor, true,
     "repõe e reinicia\n"
     "repor ambito=rede           as credenciais da rede\n"
     "repor ambito=configuracao   toda a configuração gravada\n"
     "repor ambito=total          formata a flash"},
    {"logs", consolaComandoLogs, false,
     "o registo de eventos, do mais recente para trás\n"
     "logs                    a sessão atual\n"
     "  sessao=N              uma sessão: 0 é a atual, 1 a anterior, ...\n"
     "  nivel=aviso           esse nível e os mais graves:\n"
     "                        detalhe, nota, aviso, falha, evento\n"
     "  quantos=N             quantas, até " CONSOLA_EM_TEXTO(MAXIMO_DE_LOGS_POR_PEDIDO) " (o máximo)\n"
     "  saltar=N              salta as N mais recentes; com o quantos,\n"
     "                        vê-se às páginas: saltar=300 quantos=300\n"
     "com filtros e sem sessao=, todas as sessões"},
    {"reiniciar", consolaComandoReiniciar, false,
     "reinicia o produto\n"
     "reiniciar autorizado=1"}};

static const uint8_t CONSOLA_NUMERO_DE_COMANDOS =
    sizeof(CONSOLA_COMANDOS) / sizeof(CONSOLA_COMANDOS[0]);

static bool consolaComandoExiste(const ComandoDaConsola& comando) {
  return FIRMWARE_EM_DESENVOLVIMENTO || !comando.soEmDesenvolvimento;
}

//  OS COMANDOS DAS TAREFAS: o que só uma tarefa sabe mostrar (o anel da
//  agregacao_energia, por exemplo) entra aqui pela consolaRegistarComando, no
//  Iniciar() da tarefa, antes de alguma tarefa correr. A consola chama-os e
//  não sabe o que fazem.
static const uint8_t CONSOLA_MAXIMO_DE_COMANDOS_DAS_TAREFAS = 8;

struct ComandoDeTarefa {
  const char*             nome;
  FuncaoDeComandoDeTarefa funcao;
  const char*             ajuda;
};

static ComandoDeTarefa consolaComandosDasTarefas[CONSOLA_MAXIMO_DE_COMANDOS_DAS_TAREFAS];
static uint8_t         consolaNumeroDeComandosDasTarefas = 0;

bool consolaRegistarComando(const char* nome, FuncaoDeComandoDeTarefa funcao, const char* ajuda) {
  if (nome == nullptr || funcao == nullptr) return false;
  if (consolaNumeroDeComandosDasTarefas >= CONSOLA_MAXIMO_DE_COMANDOS_DAS_TAREFAS) return false;
  for (uint8_t i = 0; i < CONSOLA_NUMERO_DE_COMANDOS; i++) {
    if (strcmp(CONSOLA_COMANDOS[i].nome, nome) == 0) return false;
  }
  for (uint8_t i = 0; i < consolaNumeroDeComandosDasTarefas; i++) {
    if (strcmp(consolaComandosDasTarefas[i].nome, nome) == 0) return false;
  }
  consolaComandosDasTarefas[consolaNumeroDeComandosDasTarefas++] = {nome, funcao, textoOuVazio(ajuda)};
  return true;
}

//  Um comando da ajuda: o nome na primeira coluna, e o texto ao lado. Cada
//  linha a seguir a um "\n" recua para debaixo da primeira; o comando seguinte
//  vem depois de uma linha em branco, para cada um se ler de uma vez.
static void consolaEscreverAjuda(const char* nome, const char* ajuda) {
  Serial.print(F("  "));
  consolaEscreverAlinhado(nome, CONSOLA_LARGURA_DO_COMANDO);
  for (const char* c = ajuda; *c != '\0'; c++) {
    Serial.write(*c);
    if (*c != '\n') continue;
    Serial.print(F("  "));
    for (uint8_t i = 0; i < CONSOLA_LARGURA_DO_COMANDO; i++) Serial.write(' ');
  }
  Serial.println();
  Serial.println();
}

static void consolaComandoAjuda(char**, uint8_t) {
  Serial.println(F("comandos:"));
  Serial.println();
  for (uint8_t i = 0; i < CONSOLA_NUMERO_DE_COMANDOS; i++) {
    if (!consolaComandoExiste(CONSOLA_COMANDOS[i])) continue;
    consolaEscreverAjuda(CONSOLA_COMANDOS[i].nome, CONSOLA_COMANDOS[i].ajuda);
  }
  for (uint8_t i = 0; i < consolaNumeroDeComandosDasTarefas; i++) {
    consolaEscreverAjuda(consolaComandosDasTarefas[i].nome, consolaComandosDasTarefas[i].ajuda);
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
  for (uint8_t i = 0; i < consolaNumeroDeComandosDasTarefas; i++) {
    if (strcmp(consolaComandosDasTarefas[i].nome, palavras[0]) != 0) continue;
    consolaComandosDasTarefas[i].funcao(palavras + 1, (uint8_t)(quantas - 1));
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
