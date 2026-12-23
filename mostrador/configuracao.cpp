// ============================================================================
//  configuracao.cpp — A persistência dos parâmetros
//
//  PAPEL
//    Lê o ficheiro de configuração uma vez, no arranque, e guarda-o em
//    memória. Cada dona vem buscar os seus valores pela configuracaoCarregar,
//    na tarefa dela. As gravações passam por aqui e reiniciam.
//
//    Não conhece tarefa nenhuma: trabalha sobre as tabelas descritivas que as
//    donas lhe entregam.
//
//  O FICHEIRO GUARDA SÓ O QUE FOI GRAVADO
//    Os valores de fábrica são código, o valor inicial de cada dado. Um dado
//    que nunca se gravou não está no ficheiro, e fica com o inicial. Repor é
//    apagar chaves; não há ficheiro de fábrica para se corromper.
//
//    Uma chave que nenhuma tabela conhece fica como está: pode ser de uma
//    tarefa que ainda não entrou no projeto, ou de um firmware mais novo.
//
//  A FLASH NÃO É DESTA TAREFA
//    Quem monta e formata é o armazenamento, na tarefa dele. Esta tarefa
//    espera pela montagem, sem prazo, e lê e grava pelas funções de ficheiro
//    dele.
//
//  REPOSIÇÃO
//    A marca vive em memória RTC, que sobrevive a um reinício por software e
//    não toca na flash: o cenário que isto acautela é justamente aquele em que
//    a flash está mal.
//      REPOR_REDE          as chaves dos dados com ambito REPOR_REDE saem do
//                          ficheiro quando a dona os vem carregar
//      REPOR_CONFIGURACAO  o ficheiro apaga-se, menos as chaves dos dados com
//                          ambito REPOR_TUDO (a chave do túnel)
//      REPOR_TUDO          a flash é formatada pelo armazenamento
//
//  INICIALIZA o botão de reposição, porque a escada de âmbitos é desta tarefa.
// ============================================================================

#include "configuracao.h"
#include "armazenamento.h"
#include "logs.h"
#include "sistema.h"
#include "valores.h"
#include "registo.h"
#include "rotas.h"

#include <freertos/event_groups.h>
#include <esp_attr.h>
#include <atomic>

static TaskHandle_t configuracaoHandle = nullptr;

//  O ficheiro em memória. Só se mexe com a tranca.
static JsonDocument      configuracaoDocumento;
static SemaphoreHandle_t configuracaoTranca = nullptr;

//  Levanta-se uma vez, quando o ficheiro está lido — ou quando se sabe que não
//  há ficheiro. As donas esperam por ele na configuracaoCarregar.
static EventGroupHandle_t configuracaoSinais         = nullptr;
static const EventBits_t  CONFIGURACAO_FICHEIRO_LIDO = (1u << 0);

static bool configuracaoFlashMontada = false;

//  As donas inscritas na configuracaoAplicarNovos: quantas gravações dos
//  parâmetros delas houve, e quantas cada uma já aplicou. As gravações sobem
//  na tarefa de quem grava; as aplicadas só a dona as mexe. Uma inscrição
//  escreve-se toda antes de o número subir, e por isso lê-se sem tranca.
struct AvisoDaDona {
  uint16_t              bloco;
  std::atomic<uint32_t> gravacoes;
  uint32_t              aplicadas;
  TaskHandle_t          acordar;   // nullptr: a dona olha na cadência dela
};
static const uint8_t      CONFIGURACAO_MAXIMO_DE_DONAS_AVISADAS = 12;
static AvisoDaDona        configuracaoAvisos[CONFIGURACAO_MAXIMO_DE_DONAS_AVISADAS];
static std::atomic<uint8_t> configuracaoDonasAvisadas{0};

static AvisoDaDona* configuracaoAvisoDe(uint16_t bloco) {
  const uint8_t n = configuracaoDonasAvisadas.load();
  for (uint8_t i = 0; i < n; i++) {
    if (configuracaoAvisos[i].bloco == bloco) return &configuracaoAvisos[i];
  }
  return nullptr;
}

//  Um parâmetro que chega à dona pelo aviso: os INTERNO já estão no estado dela.
static bool configuracaoChegaPeloAviso(const LinhaDado& linha) {
  return linha.p.semReinicio && linha.p.ficheiro == FICHEIRO_CONFIGURACAO && linha.p.escrita != INTERNO;
}

// ============================================================================
//  A marca da reposição
// ============================================================================
//  RTC_NOINIT vem com lixo ao ligar à corrente — daí a assinatura.
static const uint32_t CONFIGURACAO_ASSINATURA_DA_MARCA = 0x5245504FUL;   // "REPO"

static RTC_NOINIT_ATTR uint32_t configuracaoMarca;
static RTC_NOINIT_ATTR uint32_t configuracaoAmbitoMarcado;

//  Colhido uma vez, no configuracaoIniciar(), ainda no setup(). Quem o lê a
//  seguir nunca o vê mudar.
static AmbitoDeReposicao configuracaoAmbitoColhido = REPOR_NADA;

AmbitoDeReposicao configuracaoAmbitoDoArranque() { return configuracaoAmbitoColhido; }

static AmbitoDeReposicao configuracaoColherMarca() {
  AmbitoDeReposicao ambito = REPOR_NADA;
  if (configuracaoMarca == CONFIGURACAO_ASSINATURA_DA_MARCA &&
      configuracaoAmbitoMarcado <= (uint32_t)REPOR_TUDO) {
    ambito = (AmbitoDeReposicao)configuracaoAmbitoMarcado;
  }
  configuracaoMarca         = 0;
  configuracaoAmbitoMarcado = 0;
  return ambito;
}

const char* configuracaoNomeDoAmbito(uint8_t ambito) {
  switch (ambito) {
    case REPOR_NADA:         return "nada";
    case REPOR_REDE:         return "rede";
    case REPOR_CONFIGURACAO: return "configuracao";
    case REPOR_TUDO:         return "total";
    default:                 return "?";
  }
}

void configuracaoRepor(AmbitoDeReposicao ambito) {
  if (ambito == REPOR_NADA) return;
  configuracaoMarca         = CONFIGURACAO_ASSINATURA_DA_MARCA;
  configuracaoAmbitoMarcado = (uint32_t)ambito;
  registarLog(LOG_AVISO, LOG_REPOSICAO_PEDIDA, (int32_t)ambito);
  pedirReinicio(REINICIO_POR_CONFIGURACAO);
}

// ============================================================================
//  O ficheiro
// ============================================================================
//  O ficheiro passa inteiro por um buffer, que é como o armazenamento lê e
//  grava. São poucos KB, e vão para a PSRAM; sem PSRAM, servem da interna.

static char* configuracaoReservarBuffer(size_t tamanho) {
  void* buffer = heap_caps_malloc(tamanho, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (buffer == nullptr) buffer = heap_caps_malloc(tamanho, MALLOC_CAP_8BIT);
  return static_cast<char*>(buffer);
}

//  Falso se não existir, não se ler, não for JSON ou não for um objeto.
static bool configuracaoLerFicheiro(JsonDocument& documento) {
  const int32_t tamanho = armazenamentoTamanhoDoFicheiro(FICHEIRO_DE_CONFIGURACAO);
  if (tamanho <= 0) return false;

  char* buffer = configuracaoReservarBuffer((size_t)tamanho);
  if (buffer == nullptr) return false;

  size_t     lidos = 0;
  const bool leu   = armazenamentoLerFicheiro(FICHEIRO_DE_CONFIGURACAO, (uint8_t*)buffer,
                                              (size_t)tamanho, lidos);

  //  Como const: o ArduinoJson copia os textos, e o buffer pode largar-se.
  DeserializationError falha = DeserializationError::InvalidInput;
  if (leu) falha = deserializeJson(documento, (const char*)buffer, lidos);
  heap_caps_free(buffer);

  return falha == DeserializationError::Ok && documento.is<JsonObject>();
}

static bool configuracaoGravarFicheiro(const JsonDocument& documento) {
  const size_t tamanho = measureJsonPretty(documento);
  if (tamanho == 0) return false;

  char* buffer = configuracaoReservarBuffer(tamanho + 1);
  if (buffer == nullptr) return false;

  const size_t escritos = serializeJsonPretty(documento, buffer, tamanho + 1);
  const bool   gravou   = (escritos == tamanho) &&
                      armazenamentoGravarFicheiro(FICHEIRO_DE_CONFIGURACAO,
                                                  (const uint8_t*)buffer, tamanho);
  heap_caps_free(buffer);
  return gravou;
}

//  A chave de um dado no ficheiro: o número, em texto.
static void configuracaoChave(const LinhaDado& linha, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%u", (unsigned)linha.numero);
}

//  A reposição da configuração: só ficam as chaves dos dados que só a total
//  repõe. Sem nenhuma, o ficheiro apaga-se, e com ele as chaves órfãs.
static void configuracaoReporConfiguracao() {
  JsonDocument antigo;
  JsonDocument novo;
  novo.to<JsonObject>();
  if (configuracaoLerFicheiro(antigo)) {
    for (uint8_t t = 0; t < registoQuantas(); t++) {
      const RegistoDeTarefa* tarefa = registoPorIndice(t);
      if (tarefa == nullptr) continue;
      for (uint16_t i = 0; i < tarefa->numeroDeDados; i++) {
        const LinhaDado& linha = tarefa->tabela[i];
        if (linha.p.ficheiro != FICHEIRO_CONFIGURACAO || linha.p.ambito <= REPOR_CONFIGURACAO) continue;
        char chave[8];
        configuracaoChave(linha, chave, sizeof(chave));
        if (!antigo[chave].isNull()) novo[chave] = antigo[chave];
      }
    }
  }
  if (novo.as<JsonObjectConst>().size() == 0 || !configuracaoGravarFicheiro(novo)) {
    armazenamentoApagarFicheiro(FICHEIRO_DE_CONFIGURACAO);
  }
}

// ============================================================================
//  Carregar e gravar — correm na tarefa de quem chama
// ============================================================================

uint16_t configuracaoCarregar(const RegistoDeTarefa& tarefa, void* estado) {
  if (configuracaoSinais == nullptr || configuracaoTranca == nullptr) return 0;
  xEventGroupWaitBits(configuracaoSinais, CONFIGURACAO_FICHEIRO_LIDO, pdFALSE, pdTRUE,
                      portMAX_DELAY);

  uint16_t   recusados = 0;
  bool       mudou     = false;
  uint8_t*   base      = static_cast<uint8_t*>(estado);
  const bool reporRede = (configuracaoAmbitoColhido == REPOR_REDE);

  xSemaphoreTake(configuracaoTranca, portMAX_DELAY);

  for (uint16_t i = 0; i < tarefa.numeroDeDados; i++) {
    const LinhaDado& linha = tarefa.tabela[i];
    if (linha.p.ficheiro != FICHEIRO_CONFIGURACAO) continue;

    char chave[8];
    configuracaoChave(linha, chave, sizeof(chave));

    if (reporRede && linha.p.ambito == REPOR_REDE) {
      if (!configuracaoDocumento[chave].isNull()) {
        configuracaoDocumento.remove(chave);
        mudou = true;
      }
      continue;
    }

    JsonVariantConst valor = configuracaoDocumento[chave];
    if (valor.isNull()) continue;

    char erro[96];
    if (valorDeJson(linha, valor, base + linha.posicao, erro, sizeof(erro))) {
      base[linha.posicaoDoValorJaExiste] = 1;
    } else {
      //  Fica no ficheiro como está — pode ser a tabela que está errada — e o
      //  estado fica com o inicial. Diz-se em todos os arranques.
      recusados++;
      registarLog(LOG_AVISO, LOG_CONFIGURACAO_INCOMPLETA, (int32_t)linha.numero);
    }
  }

  if (mudou && configuracaoFlashMontada && configuracaoGravarFicheiro(configuracaoDocumento)) {
    registarLog(LOG_AVISO, LOG_REPOSICAO_EXECUTADA, (int32_t)REPOR_REDE);
  }

  xSemaphoreGive(configuracaoTranca);
  return recusados;
}

bool configuracaoGravar(const ValorAGravar* valores, uint8_t quantos, char* erro,
                        size_t tamanhoDoErro) {
  if (configuracaoTranca == nullptr || configuracaoSinais == nullptr ||
      (xEventGroupGetBits(configuracaoSinais) & CONFIGURACAO_FICHEIRO_LIDO) == 0) {
    snprintf(erro, tamanhoDoErro, "a configuração ainda não leu o ficheiro");
    return false;
  }
  if (!configuracaoFlashMontada) {
    snprintf(erro, tamanhoDoErro, "a flash não está montada");
    return false;
  }

  xSemaphoreTake(configuracaoTranca, portMAX_DELAY);

  //  Sobre uma cópia: se a gravação falhar, o documento em memória continua a
  //  ser o que está no ficheiro.
  JsonDocument copia = configuracaoDocumento;
  for (uint8_t i = 0; i < quantos; i++) {
    char chave[8];
    configuracaoChave(*valores[i].linha, chave, sizeof(chave));
    if (valores[i].valor == nullptr) copia.remove(chave);   // volta o de fábrica
    else valorParaJsonDoFicheiro(*valores[i].linha, valores[i].valor, copia[chave].to<JsonVariant>());
  }

  const bool gravou = configuracaoGravarFicheiro(copia);
  if (gravou) configuracaoDocumento = copia;

  xSemaphoreGive(configuracaoTranca);

  if (gravou) {
    //  As donas avisadas: na passagem seguinte, cada uma aplica os seus.
    for (uint8_t i = 0; i < quantos; i++) {
      if (!configuracaoChegaPeloAviso(*valores[i].linha)) continue;
      const RegistoDeTarefa* dona = registoPorNumero(valores[i].linha->numero);
      AvisoDaDona* aviso = (dona != nullptr) ? configuracaoAvisoDe(dona->bloco) : nullptr;
      if (aviso == nullptr) continue;
      aviso->gravacoes++;
      if (aviso->acordar != nullptr) xTaskNotifyGive(aviso->acordar);
    }
    registarLog(LOG_NOTA, LOG_CONFIGURACAO_GRAVADA, (int32_t)quantos);
  } else {
    registarLog(LOG_AVISO, LOG_CONFIGURACAO_RECUSADA, 0);
    snprintf(erro, tamanhoDoErro, "a gravação do ficheiro falhou");
  }
  return gravou;
}

bool configuracaoDonaRecebeNovos(uint16_t bloco) { return configuracaoAvisoDe(bloco) != nullptr; }

bool configuracaoAplicarNovos(const RegistoDeTarefa& tarefa, void* estado, bool acordar) {
  if (configuracaoTranca == nullptr) return false;
  AvisoDaDona* aviso = configuracaoAvisoDe(tarefa.bloco);
  if (aviso == nullptr) {
    //  A inscrição. O que já estava gravado chegou pelo configuracaoCarregar.
    xSemaphoreTake(configuracaoTranca, portMAX_DELAY);
    const uint8_t n = configuracaoDonasAvisadas.load();
    if (configuracaoAvisoDe(tarefa.bloco) == nullptr && n < CONFIGURACAO_MAXIMO_DE_DONAS_AVISADAS) {
      configuracaoAvisos[n].bloco = tarefa.bloco;
      configuracaoAvisos[n].gravacoes.store(0);
      configuracaoAvisos[n].aplicadas = 0;
      configuracaoAvisos[n].acordar   = acordar ? xTaskGetCurrentTaskHandle() : nullptr;
      configuracaoDonasAvisadas.store(n + 1);
    }
    xSemaphoreGive(configuracaoTranca);
    return false;
  }

  const uint32_t gravacoes = aviso->gravacoes.load();
  if (gravacoes == aviso->aplicadas) return false;
  aviso->aplicadas = gravacoes;

  uint8_t* base = static_cast<uint8_t*>(estado);
  xSemaphoreTake(configuracaoTranca, portMAX_DELAY);
  for (uint16_t i = 0; i < tarefa.numeroDeDados; i++) {
    const LinhaDado& linha = tarefa.tabela[i];
    if (!configuracaoChegaPeloAviso(linha)) continue;

    char chave[8];
    configuracaoChave(linha, chave, sizeof(chave));
    JsonVariantConst valor = configuracaoDocumento[chave];
    if (valor.isNull()) {
      registoAplicarIniciais(&linha, 1, estado);   // saiu do ficheiro: o de fábrica
      continue;
    }
    char erro[96];
    if (valorDeJson(linha, valor, base + linha.posicao, erro, sizeof(erro))) {
      base[linha.posicaoDoValorJaExiste] = 1;
    } else {
      registoAplicarIniciais(&linha, 1, estado);
      registarLog(LOG_AVISO, LOG_CONFIGURACAO_INCOMPLETA, (int32_t)linha.numero);
    }
  }
  xSemaphoreGive(configuracaoTranca);

  registarLog(LOG_NOTA, LOG_CONFIGURACAO_APLICADA, (int32_t)tarefa.bloco);
  return true;
}

// ============================================================================
//  Pelas rotas
// ============================================================================

void configuracaoDescarregar(const char* nome, uint8_t canal, RespostaDaRota& resposta) {
  const int32_t tamanho = armazenamentoTamanhoDoFicheiro(nome);
  if (tamanho < 0) {
    resposta.erro(404, "ficheiro inexistente, ou flash por montar");
    return;
  }
  char* buffer = configuracaoReservarBuffer((size_t)tamanho + 1);
  if (buffer == nullptr) {
    resposta.erro(503, "sem memória para o ficheiro");
    return;
  }
  size_t       lidos = 0;
  JsonDocument documento;
  const bool   leu   = armazenamentoLerFicheiro(nome, (uint8_t*)buffer, (size_t)tamanho, lidos);
  const bool   json  = leu && deserializeJson(documento, (const char*)buffer, lidos) == DeserializationError::Ok &&
                    documento.is<JsonObject>();
  heap_caps_free(buffer);
  if (!json) {
    resposta.erro(422, "o ficheiro não se lê como JSON, e por isso não se pode ofuscar");
    return;
  }

  //  As propriedades mandam, como em todos os canais: uma chave que este canal
  //  não pode ler sai (pelo túnel, hoje, todas), e uma ofuscada sai a
  //  asteriscos, como a consola a mostra. Uma chave que nenhuma tabela
  //  conhece também sai: pode ser um segredo de uma versão antiga.
  JsonDocument visivel;
  visivel.to<JsonObject>();
  for (JsonPairConst par : documento.as<JsonObjectConst>()) {
    const unsigned long    numero = strtoul(par.key().c_str(), nullptr, 10);
    const RegistoDeTarefa* dona   = (numero > 0 && numero <= 0xFFFF) ? registoPorNumero((uint16_t)numero) : nullptr;
    const LinhaDado*       linha  = (dona != nullptr) ? registoLinhaPorNumero(*dona, (uint16_t)numero) : nullptr;
    const SaidaNoCanal saida = (linha != nullptr) ? valorSaidaNoCanal(*linha, canal) : SAIDA_NENHUMA;
    if (saida == SAIDA_NENHUMA) continue;
    const bool vazio = par.value().is<const char*>() && par.value().as<const char*>()[0] == '\0';
    if (saida == SAIDA_OFUSCADA && !vazio) visivel[par.key()] = TEXTO_OFUSCADO;
    else                                   visivel[par.key()] = par.value();
  }

  const size_t n     = measureJsonPretty(visivel);
  char*        saida = configuracaoReservarBuffer(n + 1);
  if (saida == nullptr) {
    resposta.erro(503, "sem memória para o ficheiro");
    return;
  }
  serializeJsonPretty(visivel, saida, n + 1);
  resposta.comecar(200, "application/json; charset=utf-8", (int64_t)n, nome);
  resposta.escrever(saida, n);
  heap_caps_free(saida);
}

//  /api/repor?ambito=rede|configuracao|total, só em desenvolvimento.
//  Sem controlo de acesso ainda (pendente, documentação geral, 65).
static const ArgumentoDaRota CONFIGURACAO_ARGUMENTOS_DE_REPOR[] = {
    {"ambito", "rede|configuracao|total", "as credenciais da rede; a configuração gravada, menos a chave do túnel; a flash formatada"}};

static void configuracaoRotaRepor(const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  const char* nome = pedido.parametro("ambito");
  AmbitoDeReposicao ambito = REPOR_NADA;
  for (uint8_t a = REPOR_REDE; nome != nullptr && a <= REPOR_TUDO; a++) {
    if (strcmp(nome, configuracaoNomeDoAmbito(a)) == 0) ambito = (AmbitoDeReposicao)a;
  }
  if (ambito == REPOR_NADA) {
    resposta.erroDoArgumento("ambito", nome, "rede|configuracao|total");
    return;
  }
  //  Responde-se PRIMEIRO: a reposição marca e reinicia, e a espera mínima do
  //  sistema dá tempo à resposta de sair.
  EscritorJson json(resposta);
  json.abrirObjeto();
  json.texto("ambito", nome);
  json.texto("nota", "a reiniciar para aplicar");
  json.fecharObjeto();
  configuracaoRepor(ambito);
}

// ============================================================================
//  O botão de reposição
// ============================================================================
//  Três peças separadas: o leitor do gesto só sabe de pinos e de tempo; a
//  tabela traduz tempo em âmbito; o executor é o mesmo que a consola usa.
//
//  O pino e a polaridade estão por decidir (pendente na configuracao, 06).
static const int     CONFIGURACAO_PINO_DO_BOTAO             = -1;    // -1 = sem botão
static const bool    CONFIGURACAO_BOTAO_ATIVO_A_ZERO        = true;
static const int64_t CONFIGURACAO_AMOSTRAGEM_MS             = 100;
static const int64_t CONFIGURACAO_JANELA_DE_CONFIRMACAO_MS  = 8000;

struct PatamarDoBotao {
  int64_t           milissegundosMinimos;
  AmbitoDeReposicao ambito;
  bool              exigeConfirmacao;   // apagar anos de dados não é um gesto único
};

//  Por ordem crescente. Escolhe-se o último cujo tempo já foi ultrapassado.
static const PatamarDoBotao CONFIGURACAO_PATAMARES[] = {
    { 3000, REPOR_REDE,         false},
    {10000, REPOR_CONFIGURACAO, false},
    {20000, REPOR_TUDO,         true }};

static const uint8_t CONFIGURACAO_NUMERO_DE_PATAMARES =
    sizeof(CONFIGURACAO_PATAMARES) / sizeof(CONFIGURACAO_PATAMARES[0]);

static int64_t           configuracaoMillisDaPremida       = 0;
static bool              configuracaoBotaoEstavaPremido    = false;
static AmbitoDeReposicao configuracaoAmbitoPorConfirmar    = REPOR_NADA;
static int64_t           configuracaoMillisDaConfirmacao   = 0;

static void configuracaoIniciarBotao() {
  if (CONFIGURACAO_PINO_DO_BOTAO < 0) return;
  pinMode(CONFIGURACAO_PINO_DO_BOTAO,
          CONFIGURACAO_BOTAO_ATIVO_A_ZERO ? INPUT_PULLUP : INPUT_PULLDOWN);
}

static bool configuracaoBotaoPremido() {
  if (CONFIGURACAO_PINO_DO_BOTAO < 0) return false;
  const int nivel = digitalRead(CONFIGURACAO_PINO_DO_BOTAO);
  return CONFIGURACAO_BOTAO_ATIVO_A_ZERO ? (nivel == LOW) : (nivel == HIGH);
}

static const PatamarDoBotao* configuracaoPatamarAtingido(int64_t duracao) {
  const PatamarDoBotao* escolhido = nullptr;
  for (uint8_t i = 0; i < CONFIGURACAO_NUMERO_DE_PATAMARES; i++) {
    if (duracao >= CONFIGURACAO_PATAMARES[i].milissegundosMinimos) {
      escolhido = &CONFIGURACAO_PATAMARES[i];
    }
  }
  return escolhido;
}

//  O ecrã ainda não diz o que acontece se se largar agora (pendente na
//  configuracao, 06).
static void configuracaoVigiarBotao() {
  const int64_t agora   = agoraEmMs();
  const bool    premido = configuracaoBotaoPremido();

  if (premido && !configuracaoBotaoEstavaPremido) configuracaoMillisDaPremida = agora;

  if (!premido && configuracaoBotaoEstavaPremido) {
    const PatamarDoBotao* patamar = configuracaoPatamarAtingido(agora - configuracaoMillisDaPremida);
    if (patamar != nullptr) {
      const bool aConfirmar =
          (configuracaoAmbitoPorConfirmar == patamar->ambito) &&
          ((agora - configuracaoMillisDaConfirmacao) < CONFIGURACAO_JANELA_DE_CONFIRMACAO_MS);

      if (patamar->exigeConfirmacao && !aConfirmar) {
        configuracaoAmbitoPorConfirmar  = patamar->ambito;
        configuracaoMillisDaConfirmacao = agora;
      } else {
        configuracaoAmbitoPorConfirmar = REPOR_NADA;
        configuracaoRepor(patamar->ambito);
      }
    }
  }

  if (configuracaoAmbitoPorConfirmar != REPOR_NADA &&
      (agora - configuracaoMillisDaConfirmacao) >= CONFIGURACAO_JANELA_DE_CONFIRMACAO_MS) {
    configuracaoAmbitoPorConfirmar = REPOR_NADA;
  }

  configuracaoBotaoEstavaPremido = premido;
}

// ============================================================================
//  Corpo
// ============================================================================

static void configuracaoTarefa(void* /*parametro*/) {
  //  Sem prazo: o armazenamento chega sempre a um resultado, e uma formatação
  //  lenta cortada a meio deixava a configuração de fábrica sem razão.
  const MontagemDaFlash montagem = armazenamentoEsperarMontagem();
  configuracaoFlashMontada =
      (montagem == MONTAGEM_FEITA || montagem == MONTAGEM_FEITA_DEPOIS_DE_FORMATAR);

  const AmbitoDeReposicao ambito = configuracaoAmbitoColhido;

  xSemaphoreTake(configuracaoTranca, portMAX_DELAY);

  if (configuracaoFlashMontada) {
    if (ambito == REPOR_CONFIGURACAO) {
      configuracaoReporConfiguracao();
      registarLog(LOG_AVISO, LOG_REPOSICAO_EXECUTADA, (int32_t)ambito);
    } else if (ambito == REPOR_TUDO && !armazenamentoFormatacaoDaReposicaoFalhou()) {
      //  Já correu: foi o armazenamento a formatar, antes de montar.
      registarLog(LOG_AVISO, LOG_REPOSICAO_EXECUTADA, (int32_t)ambito);
    }
  }

  if (!configuracaoFlashMontada || !configuracaoLerFicheiro(configuracaoDocumento)) {
    //  Sem ficheiro utilizável, tudo fica com o valor inicial.
    configuracaoDocumento.clear();
    configuracaoDocumento.to<JsonObject>();
    registarLog(LOG_NOTA, LOG_CONFIGURACAO_DE_FABRICA, 0);
  }

  xSemaphoreGive(configuracaoTranca);

  //  A partir daqui as donas podem carregar.
  xEventGroupSetBits(configuracaoSinais, CONFIGURACAO_FICHEIRO_LIDO);

  configuracaoIniciarBotao();
  for (;;) {
    configuracaoVigiarBotao();
    vTaskDelay(pdMS_TO_TICKS(CONFIGURACAO_AMOSTRAGEM_MS));
  }
}

// ============================================================================
//  Tradutores dos logs desta tarefa
// ============================================================================

static void configuracaoTraduzirAmbito(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s", configuracaoNomeDoAmbito((uint8_t)valor));
}

static void configuracaoTraduzirIncompleta(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "o dado %ld ficou com o valor inicial", (long)valor);
}

static void configuracaoTraduzirGravada(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%ld dados", (long)valor);
}

static void configuracaoTraduzirAplicada(int32_t valor, char* destino, size_t tamanho) {
  const RegistoDeTarefa* dona = registoPorNumero((uint16_t)valor);
  snprintf(destino, tamanho, "%s, sem reiniciar", dona != nullptr ? dona->nome : "?");
}

// ============================================================================
//  Criação
// ============================================================================

void configuracaoIniciar() {
  if (configuracaoTranca == nullptr) configuracaoTranca = xSemaphoreCreateMutex();
  if (configuracaoSinais == nullptr) configuracaoSinais = xEventGroupCreate();

  LOGS_REGISTAR_TRADUTOR(LOG_REPOSICAO_PEDIDA,        configuracaoTraduzirAmbito);
  LOGS_REGISTAR_TRADUTOR(LOG_REPOSICAO_EXECUTADA,     configuracaoTraduzirAmbito);
  LOGS_REGISTAR_TRADUTOR(LOG_CONFIGURACAO_INCOMPLETA, configuracaoTraduzirIncompleta);
  LOGS_REGISTAR_TRADUTOR(LOG_CONFIGURACAO_GRAVADA,    configuracaoTraduzirGravada);
  LOGS_REGISTAR_TRADUTOR(LOG_CONFIGURACAO_APLICADA,   configuracaoTraduzirAplicada);

  rotasRegistar(ROTA_REPOR, METODO_DA_ROTA_POST, ORIGEM_LOCAL, true, configuracaoRotaRepor,
                "repõe e reinicia (só em desenvolvimento)", CONFIGURACAO_ARGUMENTOS_DE_REPOR);

  //  Aqui e não na tarefa: o armazenamento inicia-se a seguir e precisa de
  //  saber logo se tem de formatar antes de montar.
  configuracaoAmbitoColhido = configuracaoColherMarca();

  xTaskCreatePinnedToCore(configuracaoTarefa, "configuracao", PILHA_DA_CONFIGURACAO, nullptr,
                          PRIORIDADE_DA_CONFIGURACAO, &configuracaoHandle,
                          NUCLEO_DA_CONFIGURACAO);
}
