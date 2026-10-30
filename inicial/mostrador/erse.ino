// ============================================================================
//  erse.ino — Períodos horários da ERSE
//
//  PAPEL
//    Diz em que período horário cai um instante. Três respostas, porque são
//    três perguntas diferentes:
//
//      período diário      vazio, cheia ou ponta, pela folha tri-horária da
//      período semanal     região em cada um dos dois ciclos. Não dependem da
//                          opção do cliente nem do ciclo do contador: saem
//                          sempre os dois. É por eles que a agregacao acumula:
//                          com seis baldes (V/C/P × diário e semanal), o
//                          histórico serve qualquer opção nos dois ciclos, a de
//                          hoje ou uma simulada, tal como o contador totaliza
//                          por período e o simples é a soma de todos.
//
//      período aplicável   o que se aplica ao cliente: a opção dele, no ciclo
//                          do contador. No tri é o próprio período; no bi é
//                          vazio ou fora de vazio; no simples é único.
//
//    O BI DERIVA-SE DO TRI: vazio fica vazio, cheia e ponta são fora de vazio.
//    Vale porque os vazios do bi e do tri coincidem em todas as regiões e
//    ciclos — e isso não se assume, confere-se no arranque contra a folha do
//    bi que a tabela ainda traz (ver a validação).
//
//  ESCREVE   estado_erse (o "agora": os três períodos e a situação)
//  LÊ        estado_configuracao (região e opção — depois do estaPublicada)
//            estado_mundo (o ciclo do contador)
//            estado_tempo (pela relogioAgora e pela relogioUtcDe)
//            estado_codec_mundo (só o período do contador, pela
//            codecMundoObter, para a comparação)
//  CHAMA     relogioParaHoraLegal (a conversão de horas é do relogio)
//
//  NÃO USA FLASH de dados. Não há ficheiro, não há override.
//
//  ---------------------------------------------------------------------------
//  TRÊS PORTAS PARA A MESMA RESPOSTA
//  ---------------------------------------------------------------------------
//  1. erseClassificarPeriodo(utc) — para quem precisa dos períodos de um
//     instante QUALQUER. É o que a agregacao vai usar: quem fecha às 08:00 o
//     quarto que acumulou desde as 07:45 pergunta pelo UTC da MEDIÇÃO, não
//     pelo "agora", e o problema da fronteira desaparece. É o que a
//     reconstrução vai usar para quartos de há meses.
//
//     Corre na tarefa de QUEM CHAMA, mesmo com esta a dormir: lê as folhas já
//     extraídas sob a tranca do ramo e mais nada. Não toca no JSON.
//
//  2. estado_erse — o presente, republicado a cada passagem, com os três
//     períodos do agora, a situação quando não está pronta e o instante da
//     última validação. A função de mostrar dá-os como grandezas.
//
//  As duas saem da MESMA função: o estado é só a classificação do agora.
//
//  ---------------------------------------------------------------------------
//  A TABELA
//  ---------------------------------------------------------------------------
//  Fonte única: o JSON da ERSE em texto, no dados_erse.h. É o mesmo texto que
//  se classifica e que a rota /api/erse serve aos simuladores, byte a byte — o
//  que se audita contra o PDF é exatamente o que corre.
//
//  Hierarquia: região -> ciclo -> opção -> época -> dia -> folha.
//  A folha tem 96 carateres, um por quarto de hora, indexada pelo INÍCIO do
//  quarto em hora LEGAL: slot = hora * 4 + minuto / 15. A apresentação etiqueta
//  pelo FIM, como a E-Redes, e essa conversão vive só na apresentação.
//
//  Da região extraem-se as folhas do tri dos DOIS ciclos — até 6 por ciclo:
//  inverno/verão × úteis/sábado/domingo; o diário usa 2. O resto do JSON
//  larga-se. O ArduinoJson analisa com FILTRO, portanto o documento em memória
//  é só o que se pediu, e vive o tempo da extração. O bi não se extrai: deriva-
//  -se do tri.
//
//  A ÉPOCA TIRA-SE DO NOME DA CHAVE, e é isto que segue as ilhas sem as
//  escrever à mão:
//    verao_legal / inverno_legal  -> pela hora legal de verão em vigor
//    verao_meses / inverno_meses  -> pelo mês local, contra "epocas"
//  Cada ciclo segue a regra da sua própria chave: nas ilhas o diário vai pela
//  hora legal e o semanal pelos meses.
//
//  Feriados ficam fora do formato: em BTN contam como o dia da semana
//  respetivo.
//
//  A extração repete-se quando muda o que a determina: configuração publicada,
//  região ou opção — e as duas só mudam com reinício. O ciclo do contador já
//  não obriga a extrair: os dois ciclos estão sempre cá. Quando ele muda, na
//  revisão diária da sondagem_mundo, muda só o que se aplica ao cliente.
//
//  ---------------------------------------------------------------------------
//  A VALIDAÇÃO, UMA VEZ NO ARRANQUE
//  ---------------------------------------------------------------------------
//  Antes do primeiro ciclo, e sem esperar pela configuração nem pelo mundo,
//  confere-se a tabela INTEIRA: o cabeçalho; para cada região e cada ciclo, se
//  o ramo tri e o bi existem e têm folhas válidas; e se os vazios do bi batem
//  com os do tri, quarto a quarto. Ver isto no arranque é mais simples do que
//  esperar que o funcionamento normal tropece num ramo que o cliente não usa.
//
//  É esta conferência que garante a derivação do bi: se os vazios divergirem,
//  sai "bi diverge do tri" no log, e o bi derivado deixa de bater com a folha
//  da ERSE nesse quarto.
//
//  Tudo bem: uma nota no log. Discrepância: um log por causa, e SEGUE-SE com o
//  que há — sem tabela o produto não funcionava.
//
//  ---------------------------------------------------------------------------
//  A COMPARAÇÃO COM O CONTADOR
//  ---------------------------------------------------------------------------
//  O contador publica o período em que diz estar, com os mesmos números do
//  enum Periodo. Compara-se o período que a ERSE dá no CICLO DO CONTADOR para o
//  INSTANTE DA LEITURA com o que o contador disse nela — nunca com o "agora",
//  que pode já ser outro quarto.
//
//  Só se compara uma leitura bem dentro do quarto de hora, a pelo menos 60 s
//  das duas fronteiras: o contador chega atrasado nas transições, e isso não é
//  um contador mal registado. O que se quer apanhar é um contador com os
//  períodos trocados. Só as transições vão ao log.
//
//  ---------------------------------------------------------------------------
//  CADÊNCIA
//  ---------------------------------------------------------------------------
//  Pronta, dorme até à fronteira do quarto seguinte, mas nunca mais de 30 s de
//  cada vez: um salto do relógio ou uma mudança de ciclo não podem esperar
//  quinze minutos para ser vistos. Por apurar, volta a olhar a cada segundo —
//  quando a hora ou o mundo aparecem, classifica logo.
//
//  ---------------------------------------------------------------------------
//  NÃO SE CLASSIFICA PELO PERÍODO QUE O CONTADOR PUBLICA
//  ---------------------------------------------------------------------------
//  O registo do contador lê-se de tempos a tempos e chega atrasado nas
//  transições. Serve para o ecrã e para a comparação, não para classificar.
//  Os baldes V/C/P só ficam corretos com esta tabela.
// ============================================================================

#include "tipos.h"
#include "dados_erse.h"

//  A pilha (vocabulario.h) leva 6 KB: a extração e a validação analisam JSON,
//  e a passagem normal lê o estado_configuracao inteiro. As folhas não vão para
//  a pilha — vão para as folhas novas, que são estáticas. A extração passou a
//  ter os dois ciclos do tri num documento só: confirmar com a marca de água
//  depois do arranque.

static TaskHandle_t erseHandle = nullptr;

static const int64_t ERSE_SEGUNDOS_POR_QUARTO = 900;
static const uint8_t ERSE_QUARTOS_POR_DIA     = 96;

//  O teto do sono quando está pronta, e a espera quando ainda não está.
static const int64_t ERSE_TETO_DA_ESPERA_MS   = 30000;
static const int64_t ERSE_ESPERA_POR_APURAR_MS = 1000;

//  Seis folhas por ciclo: época (0 inverno, 1 verão) × dia (0 úteis, 1 sábado,
//  2 domingo). O ciclo diário só usa o dia 0 de cada época.
static const uint8_t ERSE_NUMERO_DE_FOLHAS = 6;

//  Os dois ciclos, como índices nas folhas. NÃO são os valores do
//  CicloHorario — esses servem o estado_mundo e os logs.
static const uint8_t ERSE_NUMERO_DE_CICLOS = 2;
static const uint8_t ERSE_INDICE_DIARIO    = 0;
static const uint8_t ERSE_INDICE_SEMANAL   = 1;

//  A distância mínima de uma leitura do contador às fronteiras do quarto para
//  entrar na comparação. Em segundos, como o UTC.
static const int64_t ERSE_MARGEM_DA_COMPARACAO_S = 60;

//  O quarto que, no log do bi a divergir do tri, diz que as épocas dos dois
//  seguem regras diferentes. Não há quarto 96 numa folha.
static const int32_t ERSE_QUARTO_DAS_EPOCAS = 96;

//  O nome com que a tabela servida se guarda do outro lado. Cabe "erse-",
//  os doze algarismos da versão e o ".json", com folga.
static const size_t ERSE_TAMANHO_DO_NOME_DO_FICHEIRO = 32;

// ---------------------------------------------------------------------------
//  As grandezas desta tarefa
// ---------------------------------------------------------------------------
//  Os três períodos do agora são códigos: o número do enum Periodo e o nome
//  dele. Vão os três para a API; para o ecrã, só o aplicável, que é o que
//  interessa no dia a dia — o diário e o semanal servem para acumular e para
//  comparar tarifários.
static constexpr DescritorDeCampo ERSE_CAMPOS[] = {
    {"periodo erse diario",    "Período ERSE (ciclo diário)",  MOSTRAR_NA_API,           FORMA_CODIGO, 0, ""},
    {"periodo erse semanal",   "Período ERSE (ciclo semanal)", MOSTRAR_NA_API,           FORMA_CODIGO, 0, ""},
    {"periodo erse aplicavel", "Período horário em vigor",     MOSTRAR_NA_API_E_NO_ECRA, FORMA_CODIGO, 0, ""}};

static_assert(nomesCabem(ERSE_CAMPOS),
              "uma chave da erse passa do LARGURA_DO_NOME (vocabulario.h)");

// ---------------------------------------------------------------------------
//  O estado que esta tarefa escreve
// ---------------------------------------------------------------------------

static Estado<EstadoErse> erseEstado;

void erseLer(EstadoErse& destino) { erseEstado.ler(destino); }

static void ersePublicar(const EstadoErse& novo) { erseEstado.publicar(novo); }

// ---------------------------------------------------------------------------
//  Privado — o ramo extraído e o ciclo do contador
// ---------------------------------------------------------------------------
//  Escrito SÓ pela tarefa, e lido pela erseClassificarPeriodo em qualquer
//  tarefa. Tudo o que a classificação lê está sob esta tranca e é trocado de
//  uma vez: ninguém classifica com folhas novas e época velha.
//
//  A própria tarefa lê estas variáveis sem tranca, porque é a única que as
//  escreve — um leitor não se atropela a si mesmo.

static SemaphoreHandle_t erseTrancaDoRamo = nullptr;

//  O que a extração apurou: pronta, ou porque não. Só diz respeito à
//  configuração e à tabela — o mundo e a hora juntam-se na classificação.
static SituacaoDaErse erseSituacaoDoRamo = ERSE_POR_ARRANCAR;
static RegiaoErse     erseRegiao         = REGIAO_CONTINENTE;
static OpcaoTarifaria erseOpcao          = OPCAO_SIMPLES;
static bool           erseTriPorMeses[ERSE_NUMERO_DE_CICLOS] = {false, false};
static uint16_t       erseMesesDeVerao   = 0;   // bit m = mês m é verão

//  O ciclo do contador, do estado_mundo. Atualiza-se quando muda, sem extrair.
static bool           erseMundoApurado   = false;
static CicloHorario   erseCiclo          = CICLO_POR_APURAR;

//  As folhas do tri dos dois ciclos: [ciclo][época × 3 + dia][quarto].
static char erseFolhas[ERSE_NUMERO_DE_CICLOS][ERSE_NUMERO_DE_FOLHAS]
                      [ERSE_QUARTOS_POR_DIA + 1];

//  Onde a extração e a validação montam as folhas antes de as trocar. São da
//  tarefa e só dela, e estáticas para não pesarem na pilha. Na extração, uma
//  linha por ciclo; na validação, a primeira leva o tri e a segunda o bi do
//  ramo que se confere.
static char erseNovas[ERSE_NUMERO_DE_CICLOS][ERSE_NUMERO_DE_FOLHAS]
                     [ERSE_QUARTOS_POR_DIA + 1];

//  Lida uma vez, no arranque da tarefa. Não é tempo: é um número de versão que
//  por acaso se escreve como data, e fica sem sinal como o JSON o dá. Só a
//  tarefa a escreve e só ela a lê — quem está de fora vê-a no estado publicado.
static uint64_t erseVersao = 0;

// ---------------------------------------------------------------------------
//  Privado — a validação e a comparação
// ---------------------------------------------------------------------------
//  Escritas e lidas só pela tarefa; quem está de fora vê-as no estado
//  publicado.

static bool    erseTabelaValidada = false;
static uint8_t erseDiscrepancias  = 0;

static int64_t erseLeituraComparadaEmMs = 0;   // pode ser negativo; 0 = nunca
static Periodo ersePeriodoDoContador    = PERIODO_POR_APURAR;
static bool    erseContadorDiverge      = false;

// ---------------------------------------------------------------------------
//  Nomes — para o diagnóstico, a consola e o ecrã
// ---------------------------------------------------------------------------
//  Os dois primeiros não são static: o ecrã vai precisar de escrever "vazio" e
//  não "1", e o codec_mundo escreve por aqui o nome do período do contador —
//  os períodos estão escritos num sítio só. Sem acentos, porque saem pela
//  série.

const char* erseNomeDoPeriodo(Periodo periodo) {
  switch (periodo) {
    case PERIODO_POR_APURAR:    return "por apurar";
    case PERIODO_VAZIO:         return "vazio";
    case PERIODO_PONTA:         return "ponta";
    case PERIODO_CHEIA:         return "cheia";
    case PERIODO_FORA_DE_VAZIO: return "fora de vazio";
    case PERIODO_UNICO:         return "unico";
    default:                    return "desconhecido";
  }
}

const char* erseNomeDaSituacao(SituacaoDaErse situacao) {
  switch (situacao) {
    case ERSE_PRONTA:                  return "pronta";
    case ERSE_SEM_CONFIGURACAO:        return "configuracao por publicar";
    case ERSE_MUNDO_POR_APURAR:        return "mundo por apurar";
    case ERSE_CALENDARIO_DESCONHECIDO: return "calendario desconhecido";
    case ERSE_RAMO_INEXISTENTE:        return "ramo inexistente na tabela";
    case ERSE_TABELA_INVALIDA:         return "tabela invalida";
    case ERSE_SEM_HORA:                return "sem hora";
    case ERSE_SEM_HORA_LEGAL:          return "sem hora legal";
    default:                           return "por arrancar";
  }
}

static const char* erseNomeDaRegiao(RegiaoErse regiao) {
  switch (regiao) {
    case REGIAO_CONTINENTE: return "continente";
    case REGIAO_MADEIRA:    return "madeira";
    case REGIAO_ACORES:     return "acores";
  }
  return nullptr;
}

static const char* erseNomeDaOpcao(OpcaoTarifaria opcao) {
  switch (opcao) {
    case OPCAO_SIMPLES:     return "simples";
    case OPCAO_BI_HORARIA:  return "bi-horaria";
    case OPCAO_TRI_HORARIA: return "tri-horaria";
  }
  return "?";
}

static const char* erseNomeDoCiclo(CicloHorario ciclo) {
  switch (ciclo) {
    case CICLO_DIARIO:  return "diario";
    case CICLO_SEMANAL: return "semanal";
    default:            return "por apurar";
  }
}

// ---------------------------------------------------------------------------
//  Chaves do JSON
// ---------------------------------------------------------------------------
//  Os nomes das regiões e dos ciclos no JSON coincidem com os do diagnóstico,
//  e por isso saem das mesmas funções. Os das opções não: no JSON são "bi" e
//  "tri", e só essas duas têm folhas.

static const char* ERSE_CHAVE_DO_TRI = "tri";
static const char* ERSE_CHAVE_DO_BI  = "bi";

//  As letras que cada opção pode ter numa folha.
static const char* ERSE_LETRAS_DO_TRI = "VCP";
static const char* ERSE_LETRAS_DO_BI  = "VF";

static const char* erseChaveDoCiclo(CicloHorario ciclo) {
  switch (ciclo) {
    case CICLO_DIARIO:  return "diario";
    case CICLO_SEMANAL: return "semanal";
    default:            return nullptr;
  }
}

//  O ciclo de cada índice das folhas.
static CicloHorario erseCicloDoIndice(uint8_t indice) {
  return (indice == ERSE_INDICE_SEMANAL) ? CICLO_SEMANAL : CICLO_DIARIO;
}

// ---------------------------------------------------------------------------
//  Leitura das folhas
// ---------------------------------------------------------------------------

//  Uma folha só serve se tiver os 96 quartos e só as letras desta opção. Um
//  'P' numa folha bi-horária é tão errado como uma folha curta: classificava
//  ponta a quem não a tem no contrato.
static bool erseCopiarFolha(JsonVariantConst valor, const char* permitidas,
                            char* destino) {
  if (!valor.is<const char*>()) return false;
  const char* folha = valor.as<const char*>();
  if (folha == nullptr || strlen(folha) != ERSE_QUARTOS_POR_DIA) return false;

  for (uint8_t i = 0; i < ERSE_QUARTOS_POR_DIA; i++) {
    if (strchr(permitidas, folha[i]) == nullptr) return false;
  }
  memcpy(destino, folha, ERSE_QUARTOS_POR_DIA);
  destino[ERSE_QUARTOS_POR_DIA] = '\0';
  return true;
}

//  Uma época: no diário é a própria folha; no semanal é um objeto com os três
//  dias. Escreve nas posições época*3 + dia.
//
//  As folhas entram como char* corrido e não como char[][97]: o IDE gera o
//  protótipo desta função no mostrador.ino, onde as constantes deste ficheiro
//  não existem, e uma dimensão escrita com elas não compilava.
static bool erseCopiarEpoca(JsonVariantConst epoca, bool semanal,
                            const char* permitidas, uint8_t indiceDaEpoca,
                            char* folhas) {
  const size_t passo = ERSE_QUARTOS_POR_DIA + 1;
  char*        base  = folhas + (size_t)indiceDaEpoca * 3 * passo;
  if (!semanal) return erseCopiarFolha(epoca, permitidas, base);

  return erseCopiarFolha(epoca["uteis"],   permitidas, base + 0 * passo) &&
         erseCopiarFolha(epoca["sabado"],  permitidas, base + 1 * passo) &&
         erseCopiarFolha(epoca["domingo"], permitidas, base + 2 * passo);
}

//  Os meses de verão, para as épocas por meses. Cada mês tem de estar numa e
//  só numa das duas listas: um mês em falta ficava sem época, e um repetido
//  era a tabela a contradizer-se.
static bool erseLerMeses(JsonVariantConst epocas, uint16_t& mascaraDeVerao) {
  JsonArrayConst verao   = epocas["verao_meses"].as<JsonArrayConst>();
  JsonArrayConst inverno = epocas["inverno_meses"].as<JsonArrayConst>();
  if (verao.isNull() || inverno.isNull()) return false;

  uint16_t vistos  = 0;
  uint16_t doVerao = 0;

  for (JsonVariantConst mes : verao) {
    const int m = mes | 0;
    if (m < 1 || m > 12 || (vistos & (1u << m))) return false;
    vistos  |= (uint16_t)(1u << m);
    doVerao |= (uint16_t)(1u << m);
  }
  for (JsonVariantConst mes : inverno) {
    const int m = mes | 0;
    if (m < 1 || m > 12 || (vistos & (1u << m))) return false;
    vistos |= (uint16_t)(1u << m);
  }

  //  Bits 1..12 todos acesos.
  if (vistos != 0x1FFE) return false;
  mascaraDeVerao = doVerao;
  return true;
}

//  Uma opção de um ramo — o objeto "tri" ou "bi" de uma região e de um ciclo.
//  Escreve as folhas, diz se a época vai pelos meses e, nesse caso, lê a
//  máscara dos meses de verão. Serve a extração e a validação, que assim
//  aceitam e recusam exatamente o mesmo.
//
//  Devolve a situação: pronta, ramo inexistente ou tabela inválida.
static SituacaoDaErse erseLerOpcao(JsonVariantConst ramo, JsonVariantConst epocas,
                                   bool semanal, const char* permitidas,
                                   char* folhas, bool& porMeses,
                                   uint16_t& mesesDeVerao) {
  if (ramo.isNull()) return ERSE_RAMO_INEXISTENTE;

  if (!ramo["verao_legal"].isNull() && !ramo["inverno_legal"].isNull()) {
    porMeses = false;
    if (!erseCopiarEpoca(ramo["inverno_legal"], semanal, permitidas, 0, folhas) ||
        !erseCopiarEpoca(ramo["verao_legal"],   semanal, permitidas, 1, folhas)) {
      return ERSE_TABELA_INVALIDA;
    }
    return ERSE_PRONTA;
  }

  if (!ramo["verao_meses"].isNull() && !ramo["inverno_meses"].isNull()) {
    porMeses = true;
    if (!erseLerMeses(epocas, mesesDeVerao) ||
        !erseCopiarEpoca(ramo["inverno_meses"], semanal, permitidas, 0, folhas) ||
        !erseCopiarEpoca(ramo["verao_meses"],   semanal, permitidas, 1, folhas)) {
      return ERSE_TABELA_INVALIDA;
    }
    return ERSE_PRONTA;
  }

  //  O ramo existe mas não tem as duas épocas de nenhuma das regras.
  return ERSE_TABELA_INVALIDA;
}

//  As folhas só se leem como 96 quartos de hora legal. Outra coisa aqui é
//  outra tabela, e não se adivinha como se lê.
static bool erseCabecalhoValido(JsonVariantConst documento) {
  return strcmp(documento["hora"] | "", "legal") == 0 &&
         (documento["resolucao_min"] | 0) == 15;
}

//  A versão, lida uma vez no arranque. Se o ArduinoJson não tiver inteiros de
//  64 bits ligados, o número não cabe e isto devolve zero — que é o sinal de
//  tabela inválida, e não um zero confundível com uma versão.
static uint64_t erseLerVersao() {
  JsonDocument filtro;
  filtro["v"] = true;

  JsonDocument documento;
  if (deserializeJson(documento, DADOS_ERSE,
                      DeserializationOption::Filter(filtro))) {
    return 0;
  }
  if (!documento["v"].is<uint64_t>()) return 0;
  return documento["v"].as<uint64_t>();
}

// ---------------------------------------------------------------------------
//  A validação da tabela inteira — uma vez, no arranque da tarefa
// ---------------------------------------------------------------------------

static void erseDiscrepancia(NivelDeLog nivel, uint16_t codigo, int32_t valor) {
  registarLog(nivel, codigo, valor);
  if (erseDiscrepancias < 0xFF) erseDiscrepancias++;
}

//  Os vazios do bi contra os do tri, quarto a quarto, nas folhas que o ciclo
//  usa. Diz só a primeira diferença: chega para saber que divergem e onde ir
//  ver. As folhas entram corridas, pela mesma razão da erseCopiarEpoca.
static void erseCompararBiComTri(const char* tri, const char* bi, bool semanal,
                                 bool triPorMeses, bool biPorMeses, int32_t ramo) {
  if (triPorMeses != biPorMeses) {
    erseDiscrepancia(LOG_AVISO, LOG_ERSE_BI_DIVERGE_DO_TRI,
                     ramo * 1000 + ERSE_QUARTO_DAS_EPOCAS);
    return;
  }

  const size_t  passo = ERSE_QUARTOS_POR_DIA + 1;
  const uint8_t dias  = semanal ? 3 : 1;
  for (uint8_t epoca = 0; epoca < 2; epoca++) {
    for (uint8_t dia = 0; dia < dias; dia++) {
      const size_t folha = (size_t)(epoca * 3 + dia) * passo;
      for (uint8_t quarto = 0; quarto < ERSE_QUARTOS_POR_DIA; quarto++) {
        const bool vazioNoTri = (tri[folha + quarto] == 'V');
        const bool vazioNoBi  = (bi[folha + quarto] == 'V');
        if (vazioNoTri == vazioNoBi) continue;
        erseDiscrepancia(LOG_AVISO, LOG_ERSE_BI_DIVERGE_DO_TRI,
                         ramo * 1000 + (int32_t)quarto);
        return;
      }
    }
  }
}

//  Todas as regiões, os dois ciclos, o tri e o bi de cada. Analisa uma região e
//  um ciclo de cada vez, com filtro, para nunca ter a tabela inteira em
//  memória. Não toca nas folhas em uso: escreve só nas novas, e a extração
//  corre a seguir.
static void erseValidarTabela() {
  erseDiscrepancias = 0;

  //  O cabeçalho primeiro: sem versão ou sem hora legal em quartos de 15 min,
  //  não há folha que se leia, e não vale a pena descer.
  bool cabecalhoBom = (erseVersao != 0);
  if (cabecalhoBom) {
    JsonDocument filtro;
    filtro["hora"]          = true;
    filtro["resolucao_min"] = true;

    JsonDocument documento;
    cabecalhoBom = !deserializeJson(documento, DADOS_ERSE,
                                    DeserializationOption::Filter(filtro)) &&
                   erseCabecalhoValido(documento.as<JsonVariantConst>());
  }
  if (!cabecalhoBom) {
    erseDiscrepancia(LOG_FALHA, LOG_ERSE_FOLHA_INVALIDA, 0);
    erseTabelaValidada = true;
    return;
  }

  static const RegiaoErse regioes[] = {REGIAO_CONTINENTE, REGIAO_MADEIRA, REGIAO_ACORES};

  char* tri = &erseNovas[0][0][0];
  char* bi  = &erseNovas[1][0][0];

  for (uint8_t r = 0; r < 3; r++) {
    for (uint8_t c = 0; c < ERSE_NUMERO_DE_CICLOS; c++) {
      const RegiaoErse   regiao        = regioes[r];
      const CicloHorario ciclo         = erseCicloDoIndice(c);
      const char*        chaveDaRegiao = erseNomeDaRegiao(regiao);
      const char*        chaveDoCiclo  = erseChaveDoCiclo(ciclo);
      const bool         semanal       = (ciclo == CICLO_SEMANAL);
      const int32_t      ramo          = (int32_t)regiao * 10 + (int32_t)ciclo;

      JsonDocument filtro;
      filtro["epocas"]                    = true;
      filtro[chaveDaRegiao][chaveDoCiclo] = true;

      JsonDocument documento;
      if (deserializeJson(documento, DADOS_ERSE,
                          DeserializationOption::Filter(filtro))) {
        erseDiscrepancia(LOG_FALHA, LOG_ERSE_FOLHA_INVALIDA, 0);
        continue;
      }
      JsonVariantConst raiz    = documento.as<JsonVariantConst>();
      JsonVariantConst doCiclo = raiz[chaveDaRegiao][chaveDoCiclo];
      JsonVariantConst epocas  = raiz["epocas"];

      memset(erseNovas, 0, sizeof(erseNovas));

      bool     triPorMeses = false, biPorMeses = false;
      uint16_t meses       = 0;

      const SituacaoDaErse doTri =
          erseLerOpcao(doCiclo[ERSE_CHAVE_DO_TRI], epocas, semanal,
                       ERSE_LETRAS_DO_TRI, tri, triPorMeses, meses);
      const SituacaoDaErse doBi =
          erseLerOpcao(doCiclo[ERSE_CHAVE_DO_BI], epocas, semanal,
                       ERSE_LETRAS_DO_BI, bi, biPorMeses, meses);

      if (doTri != ERSE_PRONTA) {
        erseDiscrepancia(LOG_FALHA,
                         doTri == ERSE_RAMO_INEXISTENTE ? LOG_ERSE_RAMO_EM_FALTA
                                                        : LOG_ERSE_FOLHA_INVALIDA,
                         (int32_t)OPCAO_TRI_HORARIA * 100 + ramo);
      }
      if (doBi != ERSE_PRONTA) {
        erseDiscrepancia(LOG_FALHA,
                         doBi == ERSE_RAMO_INEXISTENTE ? LOG_ERSE_RAMO_EM_FALTA
                                                       : LOG_ERSE_FOLHA_INVALIDA,
                         (int32_t)OPCAO_BI_HORARIA * 100 + ramo);
      }
      if (doTri == ERSE_PRONTA && doBi == ERSE_PRONTA) {
        erseCompararBiComTri(tri, bi, semanal, triPorMeses, biPorMeses, ramo);
      }
    }
  }

  if (erseDiscrepancias == 0) {
    registarLog(LOG_NOTA, LOG_ERSE_TABELA_VALIDADA, 0);
  }
  erseTabelaValidada = true;
}

// ---------------------------------------------------------------------------
//  A extração do ramo em uso
// ---------------------------------------------------------------------------
//  Extrai as folhas do tri dos dois ciclos da região, e troca tudo de uma vez
//  sob a tranca. Corre só na tarefa.
//
//  A ordem das verificações é a ordem do enum SituacaoDaErse: diz-se a
//  primeira que falhar. O mundo não entra aqui — entra na classificação, que
//  junta as duas coisas pela mesma ordem. O simples passa pelos mesmos passos
//  que os outros: também precisa dos períodos.
static void erseExtrairRamo(const EstadoConfiguracao& configuracao) {
  SituacaoDaErse situacao     = ERSE_PRONTA;
  bool           porMeses[ERSE_NUMERO_DE_CICLOS] = {false, false};
  uint16_t       mesesDeVerao = 0;
  memset(erseNovas, 0, sizeof(erseNovas));

  const RegiaoErse     regiao = configuracao.regiao;
  const OpcaoTarifaria opcao  = configuracao.opcaoTarifaria;

  if (!configuracao.estaPublicada) {
    situacao = ERSE_SEM_CONFIGURACAO;
  } else if (erseNomeDaRegiao(regiao) == nullptr || opcao > OPCAO_TRI_HORARIA) {
    situacao = ERSE_RAMO_INEXISTENTE;
  } else if (erseVersao == 0) {
    situacao = ERSE_TABELA_INVALIDA;
  } else {
    const char* chaveDaRegiao = erseNomeDaRegiao(regiao);

    //  Só o tri dos dois ciclos da região e as regras gerais entram no
    //  documento.
    JsonDocument filtro;
    filtro["hora"]          = true;
    filtro["resolucao_min"] = true;
    filtro["epocas"]        = true;
    for (uint8_t c = 0; c < ERSE_NUMERO_DE_CICLOS; c++) {
      filtro[chaveDaRegiao][erseChaveDoCiclo(erseCicloDoIndice(c))][ERSE_CHAVE_DO_TRI] =
          true;
    }

    JsonDocument documento;
    if (deserializeJson(documento, DADOS_ERSE,
                        DeserializationOption::Filter(filtro))) {
      situacao = ERSE_TABELA_INVALIDA;
    } else if (!erseCabecalhoValido(documento.as<JsonVariantConst>())) {
      situacao = ERSE_TABELA_INVALIDA;
    } else {
      JsonVariantConst raiz   = documento.as<JsonVariantConst>();
      JsonVariantConst epocas = raiz["epocas"];

      for (uint8_t c = 0; c < ERSE_NUMERO_DE_CICLOS && situacao == ERSE_PRONTA; c++) {
        const CicloHorario ciclo = erseCicloDoIndice(c);
        situacao = erseLerOpcao(raiz[chaveDaRegiao][erseChaveDoCiclo(ciclo)]
                                    [ERSE_CHAVE_DO_TRI],
                                epocas, ciclo == CICLO_SEMANAL, ERSE_LETRAS_DO_TRI,
                                &erseNovas[c][0][0], porMeses[c], mesesDeVerao);
      }
    }
  }

  if (erseTrancaDoRamo == nullptr) return;
  if (xSemaphoreTake(erseTrancaDoRamo, portMAX_DELAY) != pdTRUE) return;
  erseSituacaoDoRamo = situacao;
  erseRegiao         = regiao;
  erseOpcao          = opcao;
  for (uint8_t c = 0; c < ERSE_NUMERO_DE_CICLOS; c++) erseTriPorMeses[c] = porMeses[c];
  erseMesesDeVerao   = mesesDeVerao;
  memcpy(erseFolhas, erseNovas, sizeof(erseFolhas));
  xSemaphoreGive(erseTrancaDoRamo);
}

//  O ciclo do contador, quando o estado_mundo o muda. Não extrai nada: as
//  folhas dos dois ciclos já estão cá.
static void erseAtualizarMundo(const EstadoMundo& mundo) {
  if (erseTrancaDoRamo == nullptr) return;
  if (xSemaphoreTake(erseTrancaDoRamo, portMAX_DELAY) != pdTRUE) return;
  erseMundoApurado = mundo.estaApurado;
  erseCiclo        = mundo.ciclo;
  xSemaphoreGive(erseTrancaDoRamo);
}

// ---------------------------------------------------------------------------
//  A classificação — para qualquer tarefa
// ---------------------------------------------------------------------------

//  A letra de uma folha para uma hora legal. Lê a máscara dos meses, portanto
//  só se chama com a tranca na mão. '\0' quando a hora legal é impossível.
//
//  As folhas entram como char* corrido, pela mesma razão da erseCopiarEpoca.
static char erseLetra(const char* folhas, bool semanal, bool porMeses,
                      const HoraLegal& hora) {
  const bool eVerao = porMeses ? ((erseMesesDeVerao >> hora.mes) & 1u) != 0
                               : hora.eVerao;

  uint8_t dia = 0;   // úteis, e o único dia do ciclo diário
  if (semanal) {
    if (hora.diaDaSemana == 6)      dia = 1;   // sábado
    else if (hora.diaDaSemana == 0) dia = 2;   // domingo
  }

  const uint8_t quarto = (uint8_t)(hora.hora * 4 + hora.minuto / 15);
  if (quarto >= ERSE_QUARTOS_POR_DIA) return '\0';

  const size_t folha = (size_t)((eVerao ? 3 : 0) + dia);
  return folhas[folha * (ERSE_QUARTOS_POR_DIA + 1) + quarto];
}

static Periodo ersePeriodoDaLetra(char letra) {
  switch (letra) {
    case 'V': return PERIODO_VAZIO;
    case 'C': return PERIODO_CHEIA;
    case 'P': return PERIODO_PONTA;
    default:  return PERIODO_POR_APURAR;
  }
}

//  O que se aplica ao cliente, a partir do período do tri no ciclo do contador.
//  O bi deriva-se do tri: os vazios são os mesmos — conferido no arranque —, e
//  tudo o resto é fora de vazio.
static Periodo ersePeriodoAplicavel(OpcaoTarifaria opcao, Periodo doTri) {
  if (doTri == PERIODO_POR_APURAR) return PERIODO_POR_APURAR;
  switch (opcao) {
    case OPCAO_TRI_HORARIA: return doTri;
    case OPCAO_BI_HORARIA:  return (doTri == PERIODO_VAZIO) ? PERIODO_VAZIO
                                                            : PERIODO_FORA_DE_VAZIO;
    case OPCAO_SIMPLES:     return PERIODO_UNICO;
  }
  return PERIODO_POR_APURAR;
}

//  Recebe o UTC de um instante e devolve os três períodos desse instante.
//  Corre na tarefa de quem chama e não espera por nada: a hora legal pede-se
//  ao relogio FORA da tranca, e dentro dela só se leem dois carateres.
//
//  A ordem é a do enum: a configuração, o mundo, o calendário, o ramo e a
//  tabela, a hora. Os três períodos saem juntos ou não sai nenhum.
ClassificacaoDoPeriodo erseClassificarPeriodo(int64_t utc) {
  ClassificacaoDoPeriodo resultado;
  resultado.periodoDiario    = PERIODO_POR_APURAR;
  resultado.periodoSemanal   = PERIODO_POR_APURAR;
  resultado.periodoAplicavel = PERIODO_POR_APURAR;
  resultado.situacao         = ERSE_POR_ARRANCAR;
  resultado.inicioDoQuarto   = (utc == 0) ? 0 : utc - (utc % ERSE_SEGUNDOS_POR_QUARTO);

  HoraLegal  hora         = {};
  const bool temHoraLegal = (utc != 0) && relogioParaHoraLegal(utc, hora);

  if (erseTrancaDoRamo == nullptr) return resultado;
  if (xSemaphoreTake(erseTrancaDoRamo, portMAX_DELAY) != pdTRUE) return resultado;

  const bool cicloConhecido = (erseCiclo == CICLO_DIARIO || erseCiclo == CICLO_SEMANAL);

  if (erseSituacaoDoRamo == ERSE_POR_ARRANCAR ||
      erseSituacaoDoRamo == ERSE_SEM_CONFIGURACAO) {
    resultado.situacao = erseSituacaoDoRamo;
  } else if (!erseMundoApurado) {
    resultado.situacao = ERSE_MUNDO_POR_APURAR;
  } else if (!cicloConhecido) {
    resultado.situacao = ERSE_CALENDARIO_DESCONHECIDO;
  } else if (erseSituacaoDoRamo != ERSE_PRONTA) {
    resultado.situacao = erseSituacaoDoRamo;
  } else if (utc == 0) {
    resultado.situacao = ERSE_SEM_HORA;
  } else if (!temHoraLegal) {
    resultado.situacao = ERSE_SEM_HORA_LEGAL;
  } else {
    const Periodo diario = ersePeriodoDaLetra(
        erseLetra(&erseFolhas[ERSE_INDICE_DIARIO][0][0], false,
                  erseTriPorMeses[ERSE_INDICE_DIARIO], hora));
    const Periodo semanal = ersePeriodoDaLetra(
        erseLetra(&erseFolhas[ERSE_INDICE_SEMANAL][0][0], true,
                  erseTriPorMeses[ERSE_INDICE_SEMANAL], hora));
    const Periodo doContador = (erseCiclo == CICLO_SEMANAL) ? semanal : diario;
    const Periodo aplicavel  = ersePeriodoAplicavel(erseOpcao, doContador);

    //  As folhas foram validadas na extração, portanto uma letra fora daqui só
    //  sai de uma hora legal impossível. Diz-se, em vez de classificar mal.
    if (diario == PERIODO_POR_APURAR || semanal == PERIODO_POR_APURAR ||
        aplicavel == PERIODO_POR_APURAR) {
      resultado.situacao = ERSE_SEM_HORA_LEGAL;
    } else {
      resultado.periodoDiario    = diario;
      resultado.periodoSemanal   = semanal;
      resultado.periodoAplicavel = aplicavel;
      resultado.situacao         = ERSE_PRONTA;
    }
  }

  xSemaphoreGive(erseTrancaDoRamo);
  return resultado;
}

// ---------------------------------------------------------------------------
//  Os dados servidos
// ---------------------------------------------------------------------------
//  O JSON tal e qual, para os simuladores fora do produto.
//
//  PELA ORIGEM, e não por preferência: local e remota recebem os bytes crus,
//  que é JSON pronto a usar. Metê-lo num campo de texto do escritor de JSON
//  escaparia as aspas todas e entregava uma string em vez de um objeto. Pela
//  série é o contrário — o escritor da consola não escreve bytes() (diz só
//  quantos eram), mas escreve texto sem escapar nada, e o JSON lê-se.
//
//  Os bytes vão anunciados como ficheiro: "erse-<versão>.json", com o
//  tamanho. O nome diz que tabela se descarregou, e a extensão diz à porta
//  que aquilo é JSON. A versão sai do estado publicado — a variável da tarefa
//  tem 64 bits e não se lê de outra tarefa sem tranca. Sem versão, porque a
//  tabela não a tem ou a tarefa ainda não publicou, o nome é só "erse.json":
//  ausência é vazio, não um zero que parecesse uma versão.
void erseEnviarDados(Escritor& escritor, Origem origem) {
  const size_t tamanho = sizeof(DADOS_ERSE) - 1;

  EstadoErse estado = {};
  erseLer(estado);

  if (origem == ORIGEM_SERIE) {
    escreverInteiro(escritor, "versao", (int64_t)estado.versaoDaTabela);
    escreverInteiro(escritor, "tamanho (B)", (int64_t)tamanho);
    escreverTexto(escritor, "dados", DADOS_ERSE);
    return;
  }

  char nome[ERSE_TAMANHO_DO_NOME_DO_FICHEIRO];
  if (estado.versaoDaTabela == 0) {
    snprintf(nome, sizeof(nome), "erse.json");
  } else {
    snprintf(nome, sizeof(nome), "erse-%llu.json",
             (unsigned long long)estado.versaoDaTabela);
  }
  anunciarFicheiro(escritor, nome, (int64_t)tamanho);

  if (escritor.bytes) {
    escritor.bytes(escritor.contexto, (const uint8_t*)DADOS_ERSE, tamanho);
  }
}

// ---------------------------------------------------------------------------
//  Funções internas da tarefa
// ---------------------------------------------------------------------------

//  "2026-10-05 19:45", em hora legal. Vazio quando o relogio não sabe
//  converter — não se escreve uma hora UTC no lugar de uma legal.
static void erseFormatarHoraLegal(int64_t utc, char* destino, size_t tamanho) {
  if (destino == nullptr || tamanho == 0) return;
  destino[0] = '\0';
  if (utc == 0) return;

  HoraLegal hora = {};
  if (!relogioParaHoraLegal(utc, hora)) return;
  snprintf(destino, tamanho, "%04u-%02u-%02u %02u:%02u",
           (unsigned)hora.ano, (unsigned)hora.mes, (unsigned)hora.dia,
           (unsigned)hora.hora, (unsigned)hora.minuto);
}

//  Esperas de arranque não são avisos: é normal o mundo e a hora chegarem
//  depois desta tarefa. Perder uma situação pronta que já se tinha é aviso, e
//  um defeito da tabela ou do calendário é falha — não se resolve sozinho.
static NivelDeLog erseNivelDaMudanca(SituacaoDaErse anterior, SituacaoDaErse nova) {
  if (nova == ERSE_PRONTA) return LOG_NOTA;
  if (nova == ERSE_TABELA_INVALIDA || nova == ERSE_RAMO_INEXISTENTE ||
      nova == ERSE_CALENDARIO_DESCONHECIDO) {
    return LOG_FALHA;
  }
  return (anterior == ERSE_PRONTA) ? LOG_AVISO : LOG_DETALHE;
}

//  O período do contador contra o da ERSE, no ciclo do contador, para o
//  instante dessa mesma leitura. Uma leitura compara-se uma vez; uma que caia
//  perto de uma fronteira não se compara, e espera-se pela seguinte.
//
//  O UTC das leituras é positivo — há hora —, portanto o resto da divisão dá
//  os segundos dentro do quarto.
static void erseCompararComContador() {
  int64_t valor = 0, instante = 0;
  if (!codecMundoObter(GRANDEZA_PERIODO_CONTADOR, valor, instante)) return;
  if (instante == erseLeituraComparadaEmMs) return;

  const int64_t utc = relogioUtcDe(instante);
  if (utc <= 0) return;

  const int64_t noQuarto = utc % ERSE_SEGUNDOS_POR_QUARTO;
  if (noQuarto < ERSE_MARGEM_DA_COMPARACAO_S ||
      noQuarto > ERSE_SEGUNDOS_POR_QUARTO - ERSE_MARGEM_DA_COMPARACAO_S) {
    return;
  }

  const ClassificacaoDoPeriodo classificacao = erseClassificarPeriodo(utc);
  if (classificacao.situacao != ERSE_PRONTA) return;

  //  O ciclo lê-se sem tranca: é esta tarefa que o escreve. Com a situação
  //  pronta, é diário ou semanal.
  const Periodo daErse = (erseCiclo == CICLO_SEMANAL) ? classificacao.periodoSemanal
                                                      : classificacao.periodoDiario;

  //  O registo tem um byte: o corte para uint8_t não perde nada.
  const uint8_t codigo  = (uint8_t)valor;
  const bool    diverge = ((Periodo)codigo != daErse);
  const int32_t paraLog = (int32_t)daErse * 10 + (int32_t)codigo;

  if (diverge && !erseContadorDiverge) {
    registarLog(LOG_AVISO, LOG_PERIODO_DO_CONTADOR_DIVERGE, paraLog);
  } else if (!diverge && erseContadorDiverge) {
    registarLog(LOG_NOTA, LOG_PERIODO_DO_CONTADOR_VOLTA, paraLog);
  }

  erseLeituraComparadaEmMs = instante;
  ersePeriodoDoContador    = (Periodo)codigo;
  erseContadorDiverge      = diverge;
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void erseTarefa(void* /*parametro*/) {
  erseVersao = erseLerVersao();

  //  A primeira coisa: a tabela inteira, antes de haver configuração ou mundo.
  erseValidarTabela();

  //  O que determina a extração, e o que determina o ciclo do contador, cada
  //  um numa palavra só. Começam impossíveis para a primeira passagem tratar
  //  sempre os dois. Não é tempo: são bandeiras empacotadas.
  uint32_t       chaveDaConfiguracao = 0xFFFFFFFFUL;
  uint32_t       chaveDoMundo        = 0xFFFFFFFFUL;
  SituacaoDaErse situacaoAnterior    = ERSE_POR_ARRANCAR;

  for (;;) {
    EstadoConfiguracao configuracao = {};
    EstadoMundo        mundo        = {};
    configuracaoLer(configuracao);
    mundoLer(mundo);

    const uint32_t chaveNova = (configuracao.estaPublicada ? 1UL : 0UL) |
                               ((uint32_t)configuracao.regiao         << 8) |
                               ((uint32_t)configuracao.opcaoTarifaria << 16);
    if (chaveNova != chaveDaConfiguracao) {
      erseExtrairRamo(configuracao);
      chaveDaConfiguracao = chaveNova;
    }

    const uint32_t mundoNovo = (mundo.estaApurado ? 1UL : 0UL) |
                               ((uint32_t)mundo.ciclo << 8);
    if (mundoNovo != chaveDoMundo) {
      erseAtualizarMundo(mundo);
      chaveDoMundo = mundoNovo;
    }

    const int64_t                agora         = relogioAgora();   // 0 = sem hora
    const ClassificacaoDoPeriodo classificacao = erseClassificarPeriodo(agora);
    const int64_t                instante      = agoraEmMs();

    erseCompararComContador();

    EstadoErse novo = {};
    novo.situacao = classificacao.situacao;
    if (classificacao.situacao == ERSE_PRONTA) {
      novo.periodoDiario    = classificacao.periodoDiario;
      novo.periodoSemanal   = classificacao.periodoSemanal;
      novo.periodoAplicavel = classificacao.periodoAplicavel;
      novo.classificadoEmMs = instante;
    }
    novo.inicioDoQuartoEmVigor = classificacao.inicioDoQuarto;
    if (classificacao.situacao == ERSE_PRONTA) {
      erseFormatarHoraLegal(classificacao.inicioDoQuarto, novo.inicioDoQuartoTexto,
                            sizeof(novo.inicioDoQuartoTexto));
    }
    novo.validadoEmMs = instante;
    formatarDuracao(novo.validadoEmMs, novo.validadoEmMsTexto,
                    sizeof(novo.validadoEmMsTexto));
    novo.regiao                = erseRegiao;
    novo.opcao                 = erseOpcao;
    novo.ciclo                 = erseCiclo;
    novo.versaoDaTabela        = erseVersao;
    novo.tabelaValidada        = erseTabelaValidada;
    novo.discrepanciasDaTabela = erseDiscrepancias;
    novo.leituraComparadaEmMs  = erseLeituraComparadaEmMs;
    novo.periodoDoContador     = ersePeriodoDoContador;
    novo.contadorDiverge       = erseContadorDiverge;
    ersePublicar(novo);

    //  Só a transição vai ao registo, e a primeira passagem conta como uma.
    if (classificacao.situacao != situacaoAnterior) {
      registarLog(erseNivelDaMudanca(situacaoAnterior, classificacao.situacao),
                  LOG_SITUACAO_DA_ERSE_MUDOU, (int32_t)classificacao.situacao);
      situacaoAnterior = classificacao.situacao;
    }

    int64_t esperaMs = ERSE_ESPERA_POR_APURAR_MS;
    if (classificacao.situacao == ERSE_PRONTA && agora != 0) {
      const int64_t faltam =
          ERSE_SEGUNDOS_POR_QUARTO - (agora % ERSE_SEGUNDOS_POR_QUARTO);
      esperaMs = faltam * 1000LL;
      if (esperaMs > ERSE_TETO_DA_ESPERA_MS) esperaMs = ERSE_TETO_DA_ESPERA_MS;
    }
    vTaskDelay(pdMS_TO_TICKS(esperaMs));
  }
}

// ---------------------------------------------------------------------------
//  Diagnóstico — o que esta tarefa mostra de si
// ---------------------------------------------------------------------------
//  Primeiro os três períodos, como grandezas; depois o diagnóstico.

static void erseMostrarPeriodo(Escritor& e, const DescritorDeCampo& d, Periodo periodo,
                               int64_t instante) {
  mostrarCampo(e, d, instante != 0, (int64_t)periodo, erseNomeDoPeriodo(periodo), instante);
}

void erseMostrar(Escritor& e) {
  diagnosticoDaTarefa(e, erseHandle, PILHA_DA_ERSE);

  EstadoErse t = {};
  erseLer(t);

  erseMostrarPeriodo(e, ERSE_CAMPOS[0], t.periodoDiario, t.classificadoEmMs);
  erseMostrarPeriodo(e, ERSE_CAMPOS[1], t.periodoSemanal, t.classificadoEmMs);
  erseMostrarPeriodo(e, ERSE_CAMPOS[2], t.periodoAplicavel, t.classificadoEmMs);

  char texto[40];

  escreverTexto(e, "situacao", erseNomeDaSituacao(t.situacao));

  if (t.inicioDoQuartoEmVigor == 0) {
    escreverAusente(e, "inicio do quarto (UTC)");
  } else {
    escreverInteiro(e, "inicio do quarto (UTC)", t.inicioDoQuartoEmVigor);
  }
  if (t.inicioDoQuartoTexto[0] == '\0') {
    escreverAusente(e, "inicio do quarto (legal)");
  } else {
    escreverTexto(e, "inicio do quarto (legal)", t.inicioDoQuartoTexto);
  }

  if (t.validadoEmMs == 0) {
    escreverAusente(e, "validado as");
    escreverAusente(e, "validado ha");
  } else {
    char duracao[LARGURA_DA_DURACAO];
    escreverTexto(e, "validado as", t.validadoEmMsTexto);
    formatarDuracao(agoraEmMs() - t.validadoEmMs, duracao, sizeof(duracao));
    escreverTexto(e, "validado ha", duracao);
  }

  const char* regiao = erseNomeDaRegiao(t.regiao);
  escreverTexto(e, "regiao", regiao != nullptr ? regiao : "?");
  escreverTexto(e, "opcao", erseNomeDaOpcao(t.opcao));
  escreverTexto(e, "ciclo do contador", erseNomeDoCiclo(t.ciclo));
  escreverInteiro(e, "versao da tabela", (int64_t)t.versaoDaTabela);

  if (!t.tabelaValidada) {
    escreverTexto(e, "tabela", "por validar");
  } else if (t.discrepanciasDaTabela == 0) {
    escreverTexto(e, "tabela", "validada");
  } else {
    snprintf(texto, sizeof(texto), "%u discrepancias (ver logs)",
             (unsigned)t.discrepanciasDaTabela);
    escreverTexto(e, "tabela", texto);
  }

  if (t.leituraComparadaEmMs == 0) {
    escreverAusente(e, "periodo do contador");
    escreverAusente(e, "contador vs erse");
    escreverAusente(e, "comparado ha");
  } else {
    snprintf(texto, sizeof(texto), "%s (%u)", erseNomeDoPeriodo(t.periodoDoContador),
             (unsigned)t.periodoDoContador);
    escreverTexto(e, "periodo do contador", texto);
    escreverTexto(e, "contador vs erse", t.contadorDiverge ? "DIVERGE" : "bate certo");

    char duracao[LARGURA_DA_DURACAO];
    formatarDuracao(agoraEmMs() - t.leituraComparadaEmMs, duracao, sizeof(duracao));
    escreverTexto(e, "comparado ha", duracao);
  }
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  O texto que a logs mostra ao lado do valor cru. Registam-se no criar, mais
//  abaixo. São puros: só o valor, sem estados nem trancas, porque correm na
//  tarefa de quem pede a lista. Sem acentos, que isto sai pela série.

//  período da ERSE × 10 + período do contador: "31" é a ERSE a dizer cheia e
//  o contador vazio.
static void erseTraduzirComparacao(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "erse %s, contador %s",
           erseNomeDoPeriodo((Periodo)(uint8_t)(valor / 10)),
           erseNomeDoPeriodo((Periodo)(uint8_t)(valor % 10)));
}

static void erseTraduzirSituacao(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s", erseNomeDaSituacao((SituacaoDaErse)(uint8_t)valor));
}

//  região × 10 + ciclo, em texto. Uma região desconhecida sai como "?".
static void erseEscreverRamo(int32_t ramo, char* destino, size_t tamanho) {
  const char* regiao = erseNomeDaRegiao((RegiaoErse)(uint8_t)(ramo / 10));
  snprintf(destino, tamanho, "%s %s", regiao != nullptr ? regiao : "?",
           erseNomeDoCiclo((CicloHorario)(uint8_t)(ramo % 10)));
}

//  opção × 100 + região × 10 + ciclo; zero é o cabeçalho ou o JSON.
static void erseTraduzirRamo(int32_t valor, char* destino, size_t tamanho) {
  if (valor == 0) {
    snprintf(destino, tamanho, "cabecalho ou json da tabela");
    return;
  }
  char ramo[32];
  erseEscreverRamo(valor % 100, ramo, sizeof(ramo));
  snprintf(destino, tamanho, "%s, %s",
           erseNomeDaOpcao((OpcaoTarifaria)(uint8_t)(valor / 100)), ramo);
}

//  (região × 10 + ciclo) × 1000 + quarto. O quarto diz-se em hora legal, do
//  início ao fim, como se lê numa folha da ERSE.
static void erseTraduzirBiDiverge(int32_t valor, char* destino, size_t tamanho) {
  char ramo[32];
  erseEscreverRamo(valor / 1000, ramo, sizeof(ramo));

  const int32_t quarto = valor % 1000;
  if (quarto == ERSE_QUARTO_DAS_EPOCAS) {
    snprintf(destino, tamanho, "%s, epocas com regras diferentes", ramo);
    return;
  }
  const int32_t inicio = quarto * 15;
  const int32_t fim    = inicio + 15;
  snprintf(destino, tamanho, "%s, quarto %02ld:%02ld-%02ld:%02ld", ramo,
           (long)(inicio / 60), (long)(inicio % 60), (long)(fim / 60), (long)(fim % 60));
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void erseCriar() {
  erseEstado.iniciar();
  erseTrancaDoRamo = xSemaphoreCreateMutex();

  logsRegistarTradutor(LOG_PERIODO_DO_CONTADOR_DIVERGE, erseTraduzirComparacao);
  logsRegistarTradutor(LOG_PERIODO_DO_CONTADOR_VOLTA,   erseTraduzirComparacao);
  logsRegistarTradutor(LOG_SITUACAO_DA_ERSE_MUDOU,      erseTraduzirSituacao);
  logsRegistarTradutor(LOG_ERSE_RAMO_EM_FALTA,          erseTraduzirRamo);
  logsRegistarTradutor(LOG_ERSE_FOLHA_INVALIDA,         erseTraduzirRamo);
  logsRegistarTradutor(LOG_ERSE_BI_DIVERGE_DO_TRI,      erseTraduzirBiDiverge);

  xTaskCreatePinnedToCore(erseTarefa, "erse", PILHA_DA_ERSE, nullptr, PRIORIDADE_DA_ERSE,
                          &erseHandle, NUCLEO_DA_ERSE);
}
