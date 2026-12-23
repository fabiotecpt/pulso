// ============================================================================
//  publicador.cpp — Os dados das tarefas em JSON, pelas rotas
//
//  A RESPOSTA SAI AOS PEDAÇOS, dado a dado: a descritiva da agregacao_energia
//  são centenas de KB, mais do que a RAM interna livre. Só o buffer da porta
//  ocupa memória, e as fotografias, que vão para a PSRAM e se largam no fim.
//
//  CADA TAREFA SAI DE UMA FOTOGRAFIA SÓ, como na consola: os valores de uma
//  tarefa vêm todos da mesma publicação. Na compacta, que tem três partes (os
//  valores, os nascimentos e os inexistentes), as fotografias tiram-se todas
//  antes de escrever, para as três partes baterem.
// ============================================================================

#include "publicador.h"
#include "rotas.h"
#include "registo.h"
#include "valores.h"
#include "escrita.h"
#include "relogio.h"
#include "configuracao.h"

#include <esp_heap_caps.h>
#include <stdlib.h>
#include <string.h>

// ============================================================================
//  O pedido
// ============================================================================

static const uint8_t PUBLICADOR_MAXIMO_DE_NUMEROS = 64;

//  O corpo de um POST da configuração: os itens de um lote, a 128 B cada, que
//  dá folga para os textos de 64 B. Na PSRAM.
static const size_t PUBLICADOR_TAMANHO_MAXIMO_DO_CORPO = NUMERO_MAXIMO_DE_ITENS_POR_LOTE * 128;

enum FormaDaPublicacao : uint8_t { FORMA_COMPACTA = 0, FORMA_DESCRITIVA = 1 };

struct FiltroDaPublicacao {
  uint8_t                canal;
  bool                   configuracao;         // a rota da configuração: com o formulário
  FormaDaPublicacao      forma;
  bool                   emTexto;              // formato=texto: o texto da consola
  bool                   tempoIso;             // compacta: os tempos pela hora ISO
  FormaDoNascimento      nascimentos;          // texto: a forma dos nascimentos
  bool                   ocultarInexistentes;
  const char*            grupo;                // prefixo; nullptr = todos
  const RegistoDeTarefa* tarefa;               // nullptr = todas
  uint16_t               numeros[PUBLICADOR_MAXIMO_DE_NUMEROS];
  uint8_t                quantosNumeros;       // 0 = todos
};

static bool publicadorPedeNumero(const FiltroDaPublicacao& f, uint16_t numero) {
  if (f.quantosNumeros == 0) return true;
  for (uint8_t i = 0; i < f.quantosNumeros; i++) {
    if (f.numeros[i] == numero) return true;
  }
  return false;
}

static bool publicadorPedeTarefa(const FiltroDaPublicacao& f, const RegistoDeTarefa& tarefa) {
  if (f.tarefa != nullptr) return f.tarefa == &tarefa;
  if (f.quantosNumeros == 0) return true;
  for (uint8_t i = 0; i < f.quantosNumeros; i++) {
    if (registoPorNumero(f.numeros[i]) == &tarefa) return true;
  }
  return false;
}

static bool publicadorMostra(const FiltroDaPublicacao& f, const LinhaDado& linha, const uint8_t* estado) {
  if (valorSaidaNoCanal(linha, f.canal) == SAIDA_NENHUMA) return false;
  if (!publicadorPedeNumero(f, linha.numero)) return false;
  if (f.ocultarInexistentes && !registoExisteNoContador(linha, estado)) return false;
  if (f.grupo != nullptr && strncmp(linha.p.grupo, f.grupo, strlen(f.grupo)) != 0) return false;
  return true;
}

//  Falso com o erro já escrito na resposta.
static bool publicadorLerFiltro(const PedidoDaRota& pedido, FiltroDaPublicacao& f, RespostaDaRota& resposta) {
  f.forma               = FORMA_DESCRITIVA;
  f.emTexto             = false;
  f.tempoIso            = false;
  f.nascimentos         = NASCIMENTO_PELA_LINHA;
  f.ocultarInexistentes = false;
  f.grupo               = pedido.parametro("grupo");
  f.tarefa              = nullptr;
  f.quantosNumeros      = 0;

  const char* texto = pedido.parametro("formato");
  if (texto != nullptr) {
    if      (strcmp(texto, "texto") == 0) f.emTexto = true;
    else if (strcmp(texto, "json") != 0) {
      resposta.erroDoArgumento("formato", texto, "json|texto");
      return false;
    }
  }

  texto = pedido.parametro("forma");
  if (texto != nullptr) {
    if      (strcmp(texto, "compacta") == 0)   f.forma = FORMA_COMPACTA;
    else if (strcmp(texto, "descritiva") == 0) f.forma = FORMA_DESCRITIVA;
    else {
      resposta.erroDoArgumento("forma", texto, "compacta|descritiva");
      return false;
    }
  }

  //  No JSON, o tempo diz como saem os tempos da compacta; no texto, como na
  //  consola, a forma dos nascimentos.
  texto = pedido.parametro("tempo");
  if (texto != nullptr && f.emTexto) {
    if      (strcmp(texto, "idade") == 0)    f.nascimentos = NASCIMENTO_PELA_IDADE;
    else if (strcmp(texto, "instante") == 0) f.nascimentos = NASCIMENTO_PELO_INSTANTE;
    else if (strcmp(texto, "iso") == 0)      f.nascimentos = NASCIMENTO_PELA_HORA_ISO;
    else {
      resposta.erroDoArgumento("tempo", texto, "no texto, idade|instante|iso");
      return false;
    }
  } else if (texto != nullptr) {
    if      (strcmp(texto, "iso") == 0)      f.tempoIso = true;
    else if (strcmp(texto, "instante") == 0) f.tempoIso = false;
    else {
      resposta.erroDoArgumento("tempo", texto, "instante|iso (no texto, também idade)");
      return false;
    }
  }

  texto = pedido.parametro("ocultar");
  if (texto != nullptr) {
    if      (strcmp(texto, "1") == 0) f.ocultarInexistentes = true;
    else if (strcmp(texto, "0") == 0) f.ocultarInexistentes = false;
    else {
      resposta.erroDoArgumento("ocultar", texto, "0|1");
      return false;
    }
  }

  texto = pedido.parametro("tarefa");
  if (texto != nullptr && texto[0] != '\0') {
    f.tarefa = registoPorNome(texto);
    if (f.tarefa == nullptr) {
      char erro[200];
      size_t n = (size_t)snprintf(erro, sizeof(erro), "tarefa desconhecida; as que há:");
      for (uint8_t i = 0; i < registoQuantas() && n < sizeof(erro); i++) {
        n += (size_t)snprintf(erro + n, sizeof(erro) - n, "%s %s", i == 0 ? "" : ",", registoPorIndice(i)->nome);
      }
      resposta.erro(404, erro);
      return false;
    }
  }

  texto = pedido.parametro("numeros");
  if (texto != nullptr) {
    const char* p = texto;
    while (*p != '\0') {
      char*               fim    = nullptr;
      const unsigned long numero = strtoul(p, &fim, 10);
      if (fim == p || numero > 0xFFFF || (*fim != ',' && *fim != '\0')) {
        resposta.erroDoArgumento("numeros", texto, "uma lista separada por vírgulas, como 4013,4008");
        return false;
      }
      if (f.quantosNumeros >= PUBLICADOR_MAXIMO_DE_NUMEROS) {
        resposta.erro(400, "numeros: no máximo 64 de cada vez");
        return false;
      }
      const RegistoDeTarefa* dona = registoPorNumero((uint16_t)numero);
      if (dona == nullptr || registoLinhaPorNumero(*dona, (uint16_t)numero) == nullptr) {
        char erro[48];
        snprintf(erro, sizeof(erro), "dado desconhecido: %lu", numero);
        resposta.erro(404, erro);
        return false;
      }
      f.numeros[f.quantosNumeros++] = (uint16_t)numero;
      p = (*fim == ',') ? fim + 1 : fim;
    }
  }
  return true;
}

// ============================================================================
//  As fotografias
// ============================================================================

static uint8_t* publicadorFotografar(const RegistoDeTarefa& tarefa) {
  uint8_t* fotografia =
      (uint8_t*)heap_caps_malloc(tarefa.tamanhoDoEstado, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (fotografia == nullptr) fotografia = (uint8_t*)heap_caps_malloc(tarefa.tamanhoDoEstado, MALLOC_CAP_8BIT);
  if (fotografia == nullptr) return nullptr;
  memset(fotografia, 0, tarefa.tamanhoDoEstado);
  tarefa.fotografar(fotografia);
  return fotografia;
}

// ============================================================================
//  Os valores
// ============================================================================

//  Um instante do relógio interno: os dados com .tempo de idade ou ISO.
static bool publicadorEInstante(const LinhaDado& linha) {
  return linha.p.tempo == TEMPO_IDADE || linha.p.tempo == TEMPO_ISO;
}

//  A hora ISO de um valor de tempo, ou falso sem hora legal nem UTC.
static bool publicadorIsoDoValor(const LinhaDado& linha, int64_t valor, char* destino, size_t tamanho) {
  if (publicadorEInstante(linha)) return relogioFormatarInstanteIso(valor, destino, tamanho);
  if (linha.p.tempo == TEMPO_ISO_DE_UTC) {
    return relogioFormatarIsoLegal(valor, destino, tamanho) || relogioFormatarIsoUtc(valor, destino, tamanho);
  }
  return false;
}

static bool publicadorTemIso(const LinhaDado& linha) {
  return publicadorEInstante(linha) || linha.p.tempo == TEMPO_ISO_DE_UTC;
}

//  O valor em JSON, com a ofuscação do canal; null sem valor.
static void publicadorValor(EscritorJson& json, const char* nome, const LinhaDado& linha, const uint8_t* estado,
                            uint8_t canal) {
  if (!registoValorJaExiste(linha, estado)) {
    json.nulo(nome);
    return;
  }
  JsonDocument documento;
  valorParaJsonNoCanal(linha, estado + linha.posicao, canal, documento.to<JsonVariant>());
  json.variante(nome, documento.as<JsonVariantConst>());
}

//  Um tempo pela hora ISO, ou null sem ela.
static void publicadorIso(EscritorJson& json, const char* nome, bool comIso, const LinhaDado& linha,
                          int64_t valor) {
  char iso[TAMANHO_DA_HORA_ISO];
  if (comIso && publicadorIsoDoValor(linha, valor, iso, sizeof(iso))) json.texto(nome, iso);
  else                                                                json.nulo(nome);
}

static const char* publicadorNomeDoTipo(TipoDeDado tipo) {
  switch (tipo) {
    case TIPO_BOOLEANO: return "booleano";
    case TIPO_TEXTO:    return "texto";
    case TIPO_OPCAO:    return "opcao";
    default:            return "inteiro";
  }
}

static const char* publicadorNomeDoTempo(FormaDoTempo forma) {
  switch (forma) {
    case TEMPO_IDADE:      return "idade";
    case TEMPO_ISO:        return "iso";
    case TEMPO_ISO_DE_UTC: return "iso_de_utc";
    case TEMPO_DURACAO:    return "duracao";
    default:               return nullptr;
  }
}

static void publicadorAgora(EscritorJson& json) {
  const int64_t agora = agoraEmMs();
  json.inteiro("agoraEmMs", agora);
  char iso[TAMANHO_DA_HORA_ISO];
  if (relogioFormatarInstanteIso(agora, iso, sizeof(iso))) json.texto("agoraIso", iso);
  else                                                      json.nulo("agoraIso");
}

// ============================================================================
//  A descritiva
// ============================================================================

//  O que a página precisa para montar o campo: a restrição, as opções, a
//  ajuda e o âmbito da reposição.
static void publicadorFormulario(EscritorJson& json, const LinhaDado& linha, uint8_t canal) {
  json.booleano("alteravel", (linha.p.escrita & canal) != 0);
  json.booleano("guardado", linha.p.ficheiro != FICHEIRO_NENHUM);
  if (linha.p.ficheiro != FICHEIRO_NENHUM) json.texto("ambito", configuracaoNomeDoAmbito(linha.p.ambito));
  //  Se gravá-lo reinicia o produto: a página diz-o antes de gravar.
  if (linha.p.ficheiro != FICHEIRO_NENHUM) json.booleano("reinicia", !linha.p.semReinicio);
  if (linha.p.ajuda[0] != '\0') json.texto("ajuda", linha.p.ajuda);

  const Restricao& r = linha.p.restricao;
  if (r.temIntervalo || r.temComprimento || r.aceitaVazio || r.permitidos != nullptr || r.formato != FORMATO_LIVRE ||
      r.prefixo != nullptr) {
    json.abrirObjeto("restricao");
    if (r.temIntervalo) {
      json.inteiro("minimo", r.minimo);
      json.inteiro("maximo", r.maximo);
    }
    if (r.temComprimento) {
      json.inteiro("comprimentoMinimo", r.comprimentoMinimo);
      json.inteiro("comprimentoMaximo", r.comprimentoMaximo);
    }
    if (r.aceitaVazio) json.booleano("aceitaVazio", true);
    if (r.permitidos != nullptr) json.texto("caracteres", r.permitidos);
    if (r.formato == FORMATO_IP) json.texto("formato", "ip");
    if (r.prefixo != nullptr) json.texto("prefixo", r.prefixo);
    json.fecharObjeto();
  }

  if (linha.tipo == TIPO_OPCAO && linha.opcoes != nullptr) {
    json.abrirLista("opcoes");
    for (uint8_t i = 0; i < linha.opcoes->numero; i++) {
      json.abrirObjeto();
      json.texto("texto", linha.opcoes->opcoes[i].texto);
      json.texto("rotulo", linha.opcoes->opcoes[i].rotulo);
      json.fecharObjeto();
    }
    json.fecharLista();
  }
}

static void publicadorDescreverDado(EscritorJson& json, const RegistoDeTarefa& tarefa, const LinhaDado& linha,
                                    const uint8_t* estado, const FiltroDaPublicacao& f) {
  const bool comValor = registoValorJaExiste(linha, estado);

  json.abrirObjeto();
  json.inteiro("numero", linha.numero);
  json.texto("nome", linha.nome);
  json.texto("tarefa", tarefa.nome);
  json.texto("rotulo", rotuloDaLinha(linha));
  json.texto("grupo", linha.p.grupo);
  json.texto("tipo", publicadorNomeDoTipo(linha.tipo));
  if (linha.elementos > 1) json.inteiro("elementos", linha.elementos);
  if (linha.p.unidade[0] != '\0') json.texto("unidade", linha.p.unidade);
  if (linha.p.decimais > 0) json.inteiro("decimais", linha.p.decimais);
  if (valorSaidaNoCanal(linha, f.canal) == SAIDA_OFUSCADA) json.booleano("ofuscado", true);
  json.booleano("existe", registoExisteNoContador(linha, estado));

  publicadorValor(json, "valor", linha, estado, f.canal);

  //  O valor como a consola o escreve: com as casas, a unidade, o rótulo da
  //  opção. Um tempo sai pela forma da linha.
  if (comValor) {
    char texto[TAMANHO_DO_TEXTO_DE_UM_VALOR];
    valorFormatarNoCanal(linha, estado + linha.posicao, f.canal, texto, sizeof(texto));
    json.texto("texto", texto);
  } else {
    json.nulo("texto");
  }

  const char* tempo = publicadorNomeDoTempo(linha.p.tempo);
  if (tempo != nullptr) {
    json.texto("tempo", tempo);
    if (publicadorTemIso(linha)) {
      publicadorIso(json, "valorIso", comValor, linha, comValor ? valorLerInteiro(linha, estado + linha.posicao, 0) : 0);
    }
  }

  if (linha.p.nascimento) {
    const int64_t nascimento = registoNascimento(linha, estado);
    if (comValor) json.inteiro("nascimentoEmMs", nascimento);
    else          json.nulo("nascimentoEmMs");
    char iso[TAMANHO_DA_HORA_ISO];
    if (comValor && relogioFormatarInstanteIso(nascimento, iso, sizeof(iso))) json.texto("nascimentoIso", iso);
    else                                                                      json.nulo("nascimentoIso");
  }

  if (f.configuracao) publicadorFormulario(json, linha, f.canal);
  json.fecharObjeto();
}

static void publicadorDescritiva(RespostaDaRota& resposta, const FiltroDaPublicacao& f) {
  EscritorJson json(resposta);
  json.abrirObjeto();
  publicadorAgora(json);
  json.abrirLista("dados");

  for (uint8_t t = 0; t < registoQuantas() && !resposta.interrompida(); t++) {
    const RegistoDeTarefa& tarefa = *registoPorIndice(t);
    if (!publicadorPedeTarefa(f, tarefa)) continue;
    uint8_t* fotografia = publicadorFotografar(tarefa);
    if (fotografia == nullptr) {
      resposta.interromper();   // uma resposta sem uma tarefa parecia inteira
      break;
    }
    for (uint16_t i = 0; i < tarefa.numeroDeDados && !resposta.interrompida(); i++) {
      const LinhaDado& linha = tarefa.tabela[i];
      if (publicadorMostra(f, linha, fotografia)) publicadorDescreverDado(json, tarefa, linha, fotografia, f);
    }
    heap_caps_free(fotografia);
  }

  json.fecharLista();
  json.fecharObjeto();
}

// ============================================================================
//  A compacta
// ============================================================================

enum ParteDaCompacta : uint8_t { PARTE_VALORES = 0, PARTE_NASCIMENTOS = 1, PARTE_INEXISTENTES = 2 };

static void publicadorParte(EscritorJson& json, ParteDaCompacta parte, uint8_t* const* fotografias,
                            const FiltroDaPublicacao& f) {
  for (uint8_t t = 0; t < registoQuantas(); t++) {
    if (fotografias[t] == nullptr) continue;
    const RegistoDeTarefa& tarefa = *registoPorIndice(t);
    const uint8_t*         estado = fotografias[t];

    for (uint16_t i = 0; i < tarefa.numeroDeDados; i++) {
      const LinhaDado& linha = tarefa.tabela[i];
      if (!publicadorMostra(f, linha, estado)) continue;
      char chave[8];
      snprintf(chave, sizeof(chave), "%u", (unsigned)linha.numero);
      const bool comValor = registoValorJaExiste(linha, estado);

      switch (parte) {
        case PARTE_VALORES:
          if (f.tempoIso && comValor && publicadorTemIso(linha)) {
            publicadorIso(json, chave, true, linha, valorLerInteiro(linha, estado + linha.posicao, 0));
          } else {
            publicadorValor(json, chave, linha, estado, f.canal);
          }
          break;

        case PARTE_NASCIMENTOS:
          if (linha.p.nascimento && comValor) {
            const int64_t nascimento = registoNascimento(linha, estado);
            char          iso[TAMANHO_DA_HORA_ISO];
            if (!f.tempoIso)                                              json.inteiro(chave, nascimento);
            else if (relogioFormatarInstanteIso(nascimento, iso, sizeof(iso))) json.texto(chave, iso);
            else                                                          json.nulo(chave);
          }
          break;

        case PARTE_INEXISTENTES:
          if (!registoExisteNoContador(linha, estado)) json.inteiro(nullptr, linha.numero);
          break;
      }
    }
  }
}

static void publicadorCompacta(RespostaDaRota& resposta, const FiltroDaPublicacao& f) {
  uint8_t* fotografias[NUMERO_MAXIMO_DE_TAREFAS_REGISTADAS] = {};
  bool     semMemoria = false;
  for (uint8_t t = 0; t < registoQuantas(); t++) {
    const RegistoDeTarefa& tarefa = *registoPorIndice(t);
    if (!publicadorPedeTarefa(f, tarefa)) continue;
    fotografias[t] = publicadorFotografar(tarefa);
    if (fotografias[t] == nullptr) semMemoria = true;
  }

  if (semMemoria) {
    resposta.erro(503, "sem memória para as fotografias");
  } else {
    EscritorJson json(resposta);
    json.abrirObjeto();
    publicadorAgora(json);
    json.abrirObjeto("valores");
    publicadorParte(json, PARTE_VALORES, fotografias, f);
    json.fecharObjeto();
    json.abrirObjeto("nascimentos");
    publicadorParte(json, PARTE_NASCIMENTOS, fotografias, f);
    json.fecharObjeto();
    json.abrirLista("inexistentes");
    publicadorParte(json, PARTE_INEXISTENTES, fotografias, f);
    json.fecharLista();
    json.fecharObjeto();
  }

  for (uint8_t t = 0; t < NUMERO_MAXIMO_DE_TAREFAS_REGISTADAS; t++) {
    if (fotografias[t] != nullptr) heap_caps_free(fotografias[t]);
  }
}

// ============================================================================
//  O texto: o estados da consola
// ============================================================================
//  O mesmo texto na consola e na rota (formato=texto): uma tarefa por bloco,
//  os grupos pela ordem em que aparecem na lista, e cada dado numa linha:
//      4009* nomeDaRede                  : Casa
//      108   tensaoL1                    : 227.6 V                    há +0000:00:00:08.710
//  o número (com "*" nos que se guardam), o nome, o valor no canal, e nos
//  dados com nascimento o nascimento à frente. Sem valor sai "—".

static const uint8_t     PUBLICADOR_LARGURA_DO_NUMERO = 6;
static const uint8_t     PUBLICADOR_MAXIMO_DE_GRUPOS  = 40;
static const char* const PUBLICADOR_AUSENTE           = "—";

static void publicadorAlinhado(Print& saida, const char* texto, size_t largura) {
  saida.print(texto);
  for (size_t n = carateresDoTexto(texto); n < largura; n++) saida.write(' ');
}

static void publicadorLinhaEmTexto(Print& saida, const LinhaDado& linha, const uint8_t* estado, uint8_t canal,
                                   FormaDoNascimento forma) {
  char numero[8];
  snprintf(numero, sizeof(numero), "%u%s", (unsigned)linha.numero, (linha.p.ficheiro != FICHEIRO_NENHUM) ? "*" : "");

  char       valor[TAMANHO_DO_TEXTO_DE_UM_VALOR];
  const bool comValor = registoValorJaExiste(linha, estado);
  if (comValor) valorFormatarNoCanal(linha, estado + linha.posicao, canal, valor, sizeof(valor));
  else          snprintf(valor, sizeof(valor), "%s", PUBLICADOR_AUSENTE);

  saida.print("    ");
  publicadorAlinhado(saida, numero, PUBLICADOR_LARGURA_DO_NUMERO);
  publicadorAlinhado(saida, linha.nome, LARGURA_DO_NOME);
  saida.print(": ");

  if (!linha.p.nascimento || !comValor) {
    saida.println(valor);
    return;
  }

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
  publicadorAlinhado(saida, valor, LARGURA_DO_VALOR);
  saida.print(' ');
  saida.println(tempo);
}

//  Uma tarefa inteira, de uma fotografia só, na PSRAM. Falso sem memória.
static bool publicadorTarefaEmTexto(Print& saida, const RegistoDeTarefa& tarefa, const FiltroDaPublicacao& f) {
  uint8_t* fotografia = publicadorFotografar(tarefa);
  if (fotografia == nullptr) {
    saida.print(tarefa.nome);
    saida.println(": sem memória para a fotografia");
    return false;
  }

  saida.println(tarefa.nome);

  const char* grupos[PUBLICADOR_MAXIMO_DE_GRUPOS];
  uint8_t     numeroDeGrupos = 0;
  for (uint16_t i = 0; i < tarefa.numeroDeDados; i++) {
    const LinhaDado& linha = tarefa.tabela[i];
    if (!publicadorMostra(f, linha, fotografia)) continue;
    bool conhecido = false;
    for (uint8_t g = 0; g < numeroDeGrupos; g++) {
      if (strcmp(grupos[g], linha.p.grupo) == 0) conhecido = true;
    }
    if (!conhecido && numeroDeGrupos < PUBLICADOR_MAXIMO_DE_GRUPOS) grupos[numeroDeGrupos++] = linha.p.grupo;
  }

  for (uint8_t g = 0; g < numeroDeGrupos; g++) {
    if (grupos[g][0] != '\0') {
      saida.print("  ");
      saida.println(grupos[g]);
    }
    for (uint16_t i = 0; i < tarefa.numeroDeDados; i++) {
      const LinhaDado& linha = tarefa.tabela[i];
      if (!publicadorMostra(f, linha, fotografia)) continue;
      if (strcmp(linha.p.grupo, grupos[g]) != 0) continue;
      publicadorLinhaEmTexto(saida, linha, fotografia, f.canal, f.nascimentos);
    }
  }
  saida.println();

  heap_caps_free(fotografia);
  return true;
}

void publicadorEscreverTarefaEmTexto(Print& saida, const RegistoDeTarefa& tarefa, uint8_t canal,
                                     FormaDoNascimento forma, bool ocultarInexistentes, const char* grupo) {
  FiltroDaPublicacao f;
  f.canal               = canal;
  f.configuracao        = false;
  f.forma               = FORMA_DESCRITIVA;
  f.emTexto             = true;
  f.tempoIso            = false;
  f.nascimentos         = forma;
  f.ocultarInexistentes = ocultarInexistentes;
  f.grupo               = grupo;
  f.tarefa              = &tarefa;
  f.quantosNumeros      = 0;
  publicadorTarefaEmTexto(saida, tarefa, f);
}

static void publicadorTexto(RespostaDaRota& resposta, const FiltroDaPublicacao& f) {
  resposta.comecar(200, "text/plain; charset=utf-8", -1, nullptr);
  TextoDaRota saida(resposta);
  for (uint8_t t = 0; t < registoQuantas() && !resposta.interrompida(); t++) {
    const RegistoDeTarefa& tarefa = *registoPorIndice(t);
    if (!publicadorPedeTarefa(f, tarefa)) continue;
    if (!publicadorTarefaEmTexto(saida, tarefa, f)) {
      resposta.interromper();
      break;
    }
  }
}

// ============================================================================
//  As rotas
// ============================================================================

static void publicadorPublicar(const PedidoDaRota& pedido, RespostaDaRota& resposta, uint8_t canal,
                               bool configuracao) {
  FiltroDaPublicacao f;
  f.canal        = canal;
  f.configuracao = configuracao;
  if (!publicadorLerFiltro(pedido, f, resposta)) return;
  if (f.emTexto)                      publicadorTexto(resposta, f);
  else if (f.forma == FORMA_COMPACTA) publicadorCompacta(resposta, f);
  else                           publicadorDescritiva(resposta, f);
}

static void publicadorRotaEstados(const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  publicadorPublicar(pedido, resposta, pedido.canalDeConsulta, false);
}

//  O POST: {"4009": "Casa", "4010": "********"} — os valores na forma da
//  compacta, um lote só, tudo ou nada.
static void publicadorGravar(const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  if (pedido.tamanhoDoCorpo == 0) {
    resposta.erro(400, "falta o corpo: {\"número\": valor, ...}");
    return;
  }
  if (pedido.tamanhoDoCorpo > PUBLICADOR_TAMANHO_MAXIMO_DO_CORPO) {
    resposta.erro(413, "corpo maior do que 4096 B");
    return;
  }

  char* corpo = (char*)heap_caps_malloc(PUBLICADOR_TAMANHO_MAXIMO_DO_CORPO + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  LoteDeEscrita* lote = escritaNovoLote();
  if (corpo == nullptr || lote == nullptr) {
    if (corpo != nullptr) heap_caps_free(corpo);
    escritaLibertarLote(lote);
    resposta.erro(503, "sem memória para o pedido");
    return;
  }

  char   erro[128] = "";
  int    codigo    = 0;
  size_t lidos     = 0;
  JsonDocument documento;

  if (!rotasLerCorpo(pedido, corpo, PUBLICADOR_TAMANHO_MAXIMO_DO_CORPO + 1, lidos)) {
    codigo = 400;
    snprintf(erro, sizeof(erro), "o corpo não chegou inteiro");
  } else if (deserializeJson(documento, (const char*)corpo, lidos) != DeserializationError::Ok ||
             !documento.is<JsonObjectConst>()) {
    codigo = 400;
    snprintf(erro, sizeof(erro), "o corpo não é um objeto JSON");
  } else {
    for (JsonPairConst par : documento.as<JsonObjectConst>()) {
      if (!escritaAcrescentarJson(*lote, pedido.canalDeConfiguracao, par.key().c_str(), par.value(), erro,
                                  sizeof(erro))) {
        codigo = 400;
        break;
      }
    }
  }

  const uint8_t gravados = lote->numero;
  bool          reinicia = false;
  if (codigo == 0 && gravados > 0 && !escritaAplicar(*lote, erro, sizeof(erro), &reinicia)) codigo = 500;

  heap_caps_free(corpo);
  escritaLibertarLote(lote);

  if (codigo != 0) {
    resposta.erro(codigo, erro);
    return;
  }
  EscritorJson json(resposta);
  json.abrirObjeto();
  json.inteiro("gravados", gravados);
  json.booleano("reinicia", reinicia);
  json.texto("nota", gravados == 0 ? "nada mudou" : reinicia ? "a reiniciar para aplicar" : "aplicado sem reiniciar");
  json.fecharObjeto();
}

static void publicadorRotaConfiguracao(const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  if (pedido.metodo == METODO_DA_ROTA_POST) publicadorGravar(pedido, resposta);
  else                                      publicadorPublicar(pedido, resposta, pedido.canalDeConfiguracao, true);
}

//  Os argumentos que o /api mostra. Os do filtro servem as duas rotas.
#define PUBLICADOR_ARGUMENTOS_DO_FILTRO                                                                          \
  {"tarefa", "nome de uma tarefa", "só essa tarefa; sem ele, todas"},                                          \
  {"numeros", "4013,4008", "só estes dados, até 64"},                                                          \
  {"formato", "json|texto", "json (por omissão), ou o texto da consola, para ler no browser"},               \
  {"forma", "compacta|descritiva", "no JSON: a compacta é número e valor; a descritiva, tudo (por omissão)"},   \
  {"ocultar", "0|1", "1 esconde o que o contador em vigor não tem"},                                           \
  {"grupo", "texto", "só os grupos cujo nome começa assim"},                                                   \
  {"tempo", "instante|iso, ou idade|instante|iso no texto",                                                    \
   "na compacta, os tempos pelo instante cru (por omissão) ou pela hora ISO; no texto, como na consola, "      \
   "todos os nascimentos numa forma (por omissão, cada um pela da sua linha)"}

static const ArgumentoDaRota PUBLICADOR_ARGUMENTOS_DOS_ESTADOS[] = {PUBLICADOR_ARGUMENTOS_DO_FILTRO};

static const ArgumentoDaRota PUBLICADOR_ARGUMENTOS_DA_CONFIGURACAO[] = {
    PUBLICADOR_ARGUMENTOS_DO_FILTRO,
    {"corpo (POST)", "{\"4009\": \"Casa\", ...}",
     "grava um lote, tudo ou nada, e reinicia; ******** mantém o valor gravado"}};

void publicadorRegistarRotas() {
  //  Os estados aceitam o túnel, como os logs: é o que deixa perceber a
  //  distância porque é que um produto se comporta mal. A configuração mostra
  //  a rede de casa e os parâmetros do cliente, e por isso não.
  rotasRegistar(ROTA_ESTADOS, METODO_DA_ROTA_GET, ORIGEM_LOCAL | ORIGEM_REMOTA, false, publicadorRotaEstados,
                "os dados das tarefas, pelo canal de consulta", PUBLICADOR_ARGUMENTOS_DOS_ESTADOS);
  rotasRegistar(ROTA_CONFIGURACAO, METODO_DA_ROTA_GET | METODO_DA_ROTA_POST, ORIGEM_LOCAL, false,
                publicadorRotaConfiguracao, "os parâmetros, pelo canal de configuração; o POST grava-os",
                PUBLICADOR_ARGUMENTOS_DA_CONFIGURACAO);
}
