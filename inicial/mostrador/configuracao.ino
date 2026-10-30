// ============================================================================
//  configuracao.ino — Parâmetros em vigor
//
//  PAPEL
//    Serve os parâmetros através do estado_configuracao.
//    UM ficheiro, o do utilizador. Os valores de fábrica são CÓDIGO — a tabela
//    descritora aqui em baixo —, tal como os tarifários. Não há fabrica.json:
//    um ficheiro de último recurso que se corrompesse deixava o sistema sem
//    último recurso nenhum.
//
//    Quem lê confere primeiro o estaPublicada. A partir daí recebe SEMPRE
//    valor válido e nunca sabe de onde veio: não existe estado "por
//    configurar" no resto do sistema. O flashMontada é outra pergunta — se se
//    pode tocar em ficheiros — e só interessa a quem usa o LittleFS.
//
//  A FLASH NÃO É DESTA TAREFA
//    Quem monta, formata e mexe em ficheiros é o armazenamento, o único dono
//    da flash. Esta tarefa espera pela montagem dele, copia o resultado para o
//    flashMontada, e lê e grava o seu ficheiro pelas funções de ficheiro dele.
//    Da reposição fica com a marca e com os âmbitos que só tocam no ficheiro
//    dela; a formatação do REPOR_TUDO é do armazenamento.
//
//  A TABELA MANDA
//    CONFIGURACAO_PARAMETROS é a única fonte: dela saem a leitura do ficheiro,
//    a validação, a gravação, o que a rota /api/config serve e o formulário que
//    a página desenha sozinha — com os nomes, as ajudas, as casas decimais, as
//    unidades e os nomes das opções. A página não sabe nada dos parâmetros. Um
//    parâmetro novo é UMA linha na tabela mais UM campo no EstadoConfiguracao.
//    Mais nenhum ficheiro sabe que ele existe.
//
//    A tabela é o MAPA do estado, não o estado: guarda o deslocamento e o
//    tamanho do campo, e quem consome continua a escrever c.brilho, com tipo
//    verificado pelo compilador. O preço é que um deslocamento mal declarado
//    compila — por isso há uma verificação no arranque.
//
//  GRAVA, MAS NÃO É A TAREFA QUE GRAVA
//    A gravação é conhecimento desta caixa, mas corre na tarefa de quem a pede
//    (ligacao_local ou consola), protegida por uma tranca. A tarefa continua a
//    dormir. Não há caixa de pedidos: só se grava por ação humana e reinicia-se
//    logo a seguir. As alterações aplicam-se por reinício.
//
//  GRAVAR É ACRESCENTAR, NÃO SUBSTITUIR
//    Cada gravação parte do ficheiro que lá está e escreve por cima só o que
//    tem de escrever: o que foi pedido nessa gravação e as chaves que faltam.
//    O resto fica como estava — as chaves que a tabela não conhece e os
//    valores que a tabela recusa. Um firmware com um engano na tabela, ou um
//    retrocesso de firmware, não apaga nada que um firmware corrigido não
//    possa voltar a ler.
//
//    Um firmware novo que traga parâmetros novos acrescenta-os ao ficheiro no
//    primeiro arranque, com o valor de fábrica, e di-lo uma vez no log.
//
//  INICIALIZA
//    O botão de reposição — que tem de ser lido por esta tarefa porque a escada
//    de âmbitos é dela. A porta série NÃO: é constante de compilação, não
//    depende de configuração, e a consola precisa dela antes desta tarefa
//    existir. Fica no setup().
//
//  ESCREVE   estado_configuracao
//  LÊ        estado_armazenamento (a montagem da flash)
//  CADÊNCIA  espera pela flash, lê, publica uma vez. Depois só vigia o botão.
// ============================================================================

//  O tipos.h primeiro: é ele que define o ARDUINOJSON_USE_LONG_LONG antes de a
//  biblioteca entrar, e a regra só pega se nenhum ficheiro a incluir antes.
#include "tipos.h"
#include <ArduinoJson.h>
#include <esp_mac.h>
#include <esp_heap_caps.h>

static TaskHandle_t configuracaoHandle = nullptr;

// ---------------------------------------------------------------------------
//  O estado que esta tarefa escreve
// ---------------------------------------------------------------------------

static Estado<EstadoConfiguracao> configuracaoEstado;

void configuracaoLer(EstadoConfiguracao& destino) { configuracaoEstado.ler(destino); }

static void configuracaoPublicar(const EstadoConfiguracao& novo) {
  configuracaoEstado.publicar(novo);
}

// A gravação corre na tarefa de quem pede. Esta tranca é o que impede duas
// portas de entrada de escreverem o ficheiro ao mesmo tempo.
static SemaphoreHandle_t configuracaoTranca = nullptr;

// ---------------------------------------------------------------------------
//  Fronteiras com outras tarefas, num sítio só
// ---------------------------------------------------------------------------
//  >>> AQUI: confirmar os nomes exatos das funções da logs e da reiniciar. São
//      as duas únicas dependências desta tarefa, e estão isoladas nestas duas
//      funções precisamente para que corrigir o nome seja mexer numa linha. <<<

static void configuracaoRegistar(NivelDeLog nivel, uint16_t codigo, int32_t valor) {
  registarLog(nivel, codigo, valor);
}

static void configuracaoPedirReinicio(MotivoDoReinicio motivo) {
  pedirReinicio(motivo);
}

// ============================================================================
//  TABELA DESCRITORA DOS PARÂMETROS
// ============================================================================
//  Uma linha por parâmetro. É aqui que se acrescenta, se muda o valor de
//  fábrica, se apertam limites ou se muda o que a página mostra — e mais em
//  lado nenhum.
//
//  Colunas, por esta ordem:
//    chave, grupo, tipo,
//    CAMPO(campo), mínimo, máximo, fábrica inteiro, fábrica texto,
//    segredo, derivado, opções,
//    caracteres permitidos, aceita vazio,
//    rótulo, casas, unidade,
//    ajuda, rótulos das opções
//
//  Nos parâmetros de texto, as regras sobre o vazio são o mínimo e o aceita
//  vazio: mínimo zero aceita texto vazio; acima de zero recusa-o, a não ser
//  que o aceita vazio faça do vazio um valor à parte — "sem chave", por
//  exemplo — e aí o mínimo vale só para o texto que não está vazio.
//
//  O QUE A PÁGINA MOSTRA
//    rótulo      o nome do parâmetro. Obrigatório, e pode ter acentos: só sai
//                no esquema, que é para a página.
//    casas       só nos inteiros: o valor, o mínimo e o máximo mostram-se
//                divididos por 10^casas. O que se grava e o que se envia
//                continua a ser o inteiro.
//    unidade     só nos inteiros. nullptr = sem unidade.
//    ajuda       uma frase curta. nullptr = sem ajuda.
//    rótulos     só nos enums: um nome por opção, pela mesma ordem das opções.
//
//  Acrescentar um parâmetro: uma linha aqui e um campo no EstadoConfiguracao.
//  Mudar a chave ou o grupo de um parâmetro que já existe faz os ficheiros
//  antigos deixarem de o encontrar — o valor antigo continua no ficheiro, mas
//  o estado fica com o de fábrica. O rótulo muda-se à vontade.
// ============================================================================

//  As FORMAS (TipoDeParametro, GrupoDeParametro, DescritorDeConfiguracao,
//  PatamarDoBotao) vivem no tipos.h — aparecem em assinaturas, e o IDE gera
//  protótipos até para as funções static. Aqui vive só o CONTEÚDO.

static const char* CONFIGURACAO_NOMES_DOS_GRUPOS[] = {
  "rede", "ecra", "ota", "remoto", "tarifario", "dados", "reconstrucao"
};

//  O que a página mostra como título de cada grupo, pela mesma ordem.
static const char* CONFIGURACAO_ROTULOS_DOS_GRUPOS[] = {
  "Rede", "Ecrã", "Atualizações", "Ligação remota", "Tarifário", "Dados",
  "Reconstrução"
};

static const uint8_t CONFIGURACAO_NUMERO_DE_GRUPOS = NUMERO_DE_GRUPOS_DE_PARAMETROS;

//  Um nome e um rótulo por grupo, conferidos pelo compilador: um grupo novo no
//  enum sem nome aqui faria ler fora do vetor.
static_assert(sizeof(CONFIGURACAO_NOMES_DOS_GRUPOS) /
                  sizeof(CONFIGURACAO_NOMES_DOS_GRUPOS[0]) ==
                  NUMERO_DE_GRUPOS_DE_PARAMETROS,
              "CONFIGURACAO_NOMES_DOS_GRUPOS tem de ter um nome por GrupoDeParametro");

static_assert(sizeof(CONFIGURACAO_ROTULOS_DOS_GRUPOS) /
                  sizeof(CONFIGURACAO_ROTULOS_DOS_GRUPOS[0]) ==
                  NUMERO_DE_GRUPOS_DE_PARAMETROS,
              "CONFIGURACAO_ROTULOS_DOS_GRUPOS tem de ter um rotulo por GrupoDeParametro");

//  No esquema, o objeto de cada grupo leva o rótulo dele ao lado dos
//  parâmetros. Um parâmetro com esta chave ficaria por cima do rótulo.
static const char* const CONFIGURACAO_CHAVE_DO_ROTULO = "rotulo";

//  O buffer de uma opção de enum, com o terminador. Uma opção mais comprida
//  cortava-se ao gravar e não voltava a ser reconhecida ao ler — por isso a
//  verificação da tabela a recusa.
static const size_t CONFIGURACAO_TAMANHO_DA_OPCAO = 24;

//  10^9 ainda cabe num int32_t. Mais do que isto não tem sentido em nenhum
//  parâmetro.
static const uint8_t CONFIGURACAO_MAXIMO_DE_CASAS = 9;

//  Os caracteres de um parâmetro que só aceita algarismos.
static const char* const CONFIGURACAO_SO_ALGARISMOS = "0123456789";

//  Escreve o par (deslocamento, tamanho) sem repetir o nome do campo, que é
//  onde estes enganos costumam acontecer.
#define CAMPO(x) (uint16_t)offsetof(EstadoConfiguracao, x), \
                 (uint16_t)sizeof(EstadoConfiguracao::x)

static const DescritorDeConfiguracao CONFIGURACAO_PARAMETROS[] = {

  // --- rede -----------------------------------------------------------------
  { "ap_nome",             GRUPO_REDE,      PARAMETRO_TEXTO,
    CAMPO(nomeDoAp),             1,  32,  0, "",              false, true,  nullptr,
    nullptr, false,
    "Nome da rede do Mostrador", 0, nullptr,
    "Nome com que a rede própria do Mostrador aparece.", nullptr },

  //  >>> AQUI: password igual em todos os aparelhos está em texto claro dentro
  //      do .bin publicado para a OTA — a encriptação da flash não a protege.
  //      Antes de haver produto em casa de clientes, tem de passar a ser
  //      aleatória, gerada no fabrico e impressa na etiqueta. <<<
  { "ap_password",         GRUPO_REDE,      PARAMETRO_TEXTO,
    CAMPO(passwordDoAp),         8,  64,  0, "Mostrador2026.", true, false, nullptr,
    nullptr, false,
    "Palavra-passe da rede do Mostrador", 0, nullptr,
    nullptr, nullptr },

  //  NÃO pode ser 192.168.4.x: em BASE_PELO_AP a Base mantém o AP dela nessa
  //  sub-rede, e duas sub-redes iguais nas duas pontas partem o encaminhamento.
  { "ap_ip",               GRUPO_REDE,      PARAMETRO_TEXTO,
    CAMPO(enderecoDoAp),         7,  15,  0, "192.168.5.1",   false, false, nullptr,
    nullptr, false,
    "Endereço do Mostrador na rede própria", 0, nullptr,
    "Não pode estar em 192.168.4.x, que é a sub-rede da Base.", nullptr },

  { "nome_mdns",           GRUPO_REDE,      PARAMETRO_TEXTO,
    CAMPO(nomeMdns),             0,  32,  0, "",              false, true,  nullptr,
    nullptr, false,
    "Nome na rede de casa", 0, nullptr,
    "Nome pelo qual o Mostrador se encontra na rede de casa. Vazio desliga.",
    nullptr },

  { "sta_nome",            GRUPO_REDE,      PARAMETRO_TEXTO,
    CAMPO(nomeDaRede),           0,  32,  0, "",              false, false, nullptr,
    nullptr, false,
    "Rede Wi-Fi de casa", 0, nullptr,
    nullptr, nullptr },

  { "sta_password",        GRUPO_REDE,      PARAMETRO_TEXTO,
    CAMPO(passwordDaRede),       0,  64,  0, "",              true,  false, nullptr,
    nullptr, false,
    "Palavra-passe da rede Wi-Fi de casa", 0, nullptr,
    nullptr, nullptr },

  { "caminho_ate_a_base",  GRUPO_REDE,      PARAMETRO_ENUM,
    CAMPO(caminhoParaABase),     0,   1,  BASE_PELA_STA, nullptr,
    false, false, "pela_sta|pelo_ap",
    nullptr, false,
    "Ligação à Base", 0, nullptr,
    "Pela rede do Mostrador serve as casas sem internet.",
    "Pela rede de casa|Pela rede do Mostrador" },

  //  Só tem uso em BASE_PELA_STA. Em BASE_PELO_AP o endereço é atribuído pelo
  //  nosso próprio DHCP e descobre-se pela lista de clientes associados.
  { "base_ip",             GRUPO_REDE,      PARAMETRO_TEXTO,
    CAMPO(enderecoDaBase),       0,  15,  0, "",              false, false, nullptr,
    nullptr, false,
    "Endereço da Base", 0, nullptr,
    "Só se usa com a ligação pela rede de casa.", nullptr },

  //  Vazia = sem chave. Havendo chave, são exatamente doze algarismos, e é a
  //  mesma na Base e no Mostrador. Está no grupo rede, portanto a reposição da
  //  rede apaga-a.
  { "chave_base_mostrador", GRUPO_REDE,     PARAMETRO_TEXTO,
    CAMPO(chaveBaseMostrador),  12,  12,  0, "",              true,  false, nullptr,
    CONFIGURACAO_SO_ALGARISMOS, true,
    "Chave da Base", 0, nullptr,
    "A mesma na Base e no Mostrador. Vazia: sem chave; senão, doze algarismos.",
    nullptr },

  // --- ecrã -----------------------------------------------------------------
  { "brilho",              GRUPO_ECRA,      PARAMETRO_INTEIRO,
    CAMPO(brilho),               0, 100, 70, nullptr,         false, false, nullptr,
    nullptr, false,
    "Brilho", 0, "%",
    nullptr, nullptr },

  { "tempo_por_ecra",      GRUPO_ECRA,      PARAMETRO_INTEIRO,
    CAMPO(tempoPorEcraEmSegundos), 3, 120, 10, nullptr,       false, false, nullptr,
    nullptr, false,
    "Tempo por ecrã", 0, "s",
    nullptr, nullptr },

  //  As grandezas pela CHAVE, que se guarda pelo seu resumo. A validação NÃO
  //  se faz aqui: esta tarefa não conhece as chaves das outras, e o mundo pode
  //  mudar depois de se gravar. É a tarefa ecra que salta as que não aparecem,
  //  e usa a lista de fábrica se sobrar lista vazia.
  { "grandezas_do_ecra",   GRUPO_ECRA,      PARAMETRO_GRANDEZAS,
    CAMPO(chavesDoEcra),         0, NUMERO_MAXIMO_DE_GRANDEZAS_NO_ECRA, 0, nullptr,
    false, false, nullptr,
    nullptr, false,
    "Grandezas no ecrã", 0, nullptr,
    "As que este contador não tiver são saltadas.", nullptr },

  // --- OTA ------------------------------------------------------------------
  { "url_do_firmware",     GRUPO_OTA,       PARAMETRO_TEXTO,
    CAMPO(urlDoFirmware),        0,  96,  0, "https://exemplo.pt/mostrador/version.json",
    false, false, nullptr,
    nullptr, false,
    "Endereço das atualizações", 0, nullptr,
    nullptr, nullptr },

  { "verificacao_automatica", GRUPO_OTA,    PARAMETRO_BOOLEANO,
    CAMPO(verificacaoAutomatica), 0,  1,  1, nullptr,         false, false, nullptr,
    nullptr, false,
    "Procurar atualizações automaticamente", 0, nullptr,
    nullptr, nullptr },

  //  Hora LEGAL, não UTC: o utilizador que escreve 3 quer as 3 da manhã dele.
  //  A conversão faz-se no uso, com a regra DST que o relogio já tem.
  { "hora_da_verificacao", GRUPO_OTA,       PARAMETRO_INTEIRO,
    CAMPO(horaDaVerificacao),    0,  23,  3, nullptr,         false, false, nullptr,
    nullptr, false,
    "Hora da procura de atualizações", 0, nullptr,
    "Hora legal, de 0 a 23.", nullptr },

  // --- ligação remota -------------------------------------------------------
  { "chave_do_tunel",      GRUPO_REMOTO,    PARAMETRO_TEXTO,
    CAMPO(chaveDoTunel),         0,  32,  0, "",              true,  false, nullptr,
    nullptr, false,
    "Chave da ligação remota", 0, nullptr,
    "Vazia: sem ligação remota.", nullptr },

  { "url_do_relay",        GRUPO_REMOTO,    PARAMETRO_TEXTO,
    CAMPO(urlDoRelay),           0,  96,  0, "wss://exemplo.pt/tunel",
    false, false, nullptr,
    nullptr, false,
    "Endereço do servidor da ligação remota", 0, nullptr,
    nullptr, nullptr },

  // --- tarifário ------------------------------------------------------------
  { "dia_de_faturacao",    GRUPO_TARIFARIO, PARAMETRO_INTEIRO,
    CAMPO(diaDeFaturacao),       1,  28,  1, nullptr,         false, false, nullptr,
    nullptr, false,
    "Dia de faturação", 0, nullptr,
    "De 1 a 28, para existir em todos os meses.", nullptr },

  { "regiao",              GRUPO_TARIFARIO, PARAMETRO_ENUM,
    CAMPO(regiao),               0,   2,  REGIAO_CONTINENTE, nullptr,
    false, false, "continente|madeira|acores",
    nullptr, false,
    "Região", 0, nullptr,
    nullptr, "Continente|Madeira|Açores" },

  { "opcao_tarifaria",     GRUPO_TARIFARIO, PARAMETRO_ENUM,
    CAMPO(opcaoTarifaria),       0,   2,  OPCAO_SIMPLES, nullptr,
    false, false, "simples|bi_horaria|tri_horaria",
    nullptr, false,
    "Opção tarifária", 0, nullptr,
    nullptr, "Simples|Bi-horária|Tri-horária" },

  { "iva",                 GRUPO_TARIFARIO, PARAMETRO_INTEIRO,
    CAMPO(taxaDeIva),            0,  99, 23, nullptr,         false, false, nullptr,
    nullptr, false,
    "IVA", 0, "%",
    nullptr, nullptr },

  //  Diz se os preços introduzidos JÁ o incluem. Sem isto não se sabe se o
  //  cálculo tem de o acrescentar, e as comercializadoras publicam das duas
  //  maneiras.
  { "precos_com_iva",      GRUPO_TARIFARIO, PARAMETRO_BOOLEANO,
    CAMPO(precosComIva),         0,   1,  1, nullptr,         false, false, nullptr,
    nullptr, false,
    "Os preços já incluem IVA", 0, nullptr,
    nullptr, nullptr },

  //  Centésimos de cêntimo, quatro casas decimais em euros. O topo é 100 €,
  //  absurdo de propósito: serve para apanhar enganos de escala, não para
  //  limitar preços.
  //  Guardam-se as TRÊS opções e não só a que está em vigor — mudar de
  //  tarifário não obriga a reintroduzir nada, e a simulação de opções
  //  alternativas no browser passa a ter os números todos.
  { "custo_pc",            GRUPO_TARIFARIO, PARAMETRO_INTEIRO,
    CAMPO(custoDaPotenciaContratada), 0, 1000000, 0, nullptr, false, false, nullptr,
    nullptr, false,
    "Potência contratada", 4, "€/dia",
    nullptr, nullptr },

  { "custo_kwh_simples",   GRUPO_TARIFARIO, PARAMETRO_INTEIRO,
    CAMPO(custoSimples),         0, 1000000, 0, nullptr,      false, false, nullptr,
    nullptr, false,
    "Energia, simples", 4, "€/kWh",
    nullptr, nullptr },

  { "custo_kwh_bi_vazio",  GRUPO_TARIFARIO, PARAMETRO_INTEIRO,
    CAMPO(custoBiEmVazio),       0, 1000000, 0, nullptr,      false, false, nullptr,
    nullptr, false,
    "Energia, bi-horária, vazio", 4, "€/kWh",
    nullptr, nullptr },

  { "custo_kwh_bi_fora_vazio", GRUPO_TARIFARIO, PARAMETRO_INTEIRO,
    CAMPO(custoBiForaDeVazio),   0, 1000000, 0, nullptr,      false, false, nullptr,
    nullptr, false,
    "Energia, bi-horária, fora de vazio", 4, "€/kWh",
    nullptr, nullptr },

  { "custo_kwh_tri_vazio", GRUPO_TARIFARIO, PARAMETRO_INTEIRO,
    CAMPO(custoTriEmVazio),      0, 1000000, 0, nullptr,      false, false, nullptr,
    nullptr, false,
    "Energia, tri-horária, vazio", 4, "€/kWh",
    nullptr, nullptr },

  { "custo_kwh_tri_cheia", GRUPO_TARIFARIO, PARAMETRO_INTEIRO,
    CAMPO(custoTriEmCheia),      0, 1000000, 0, nullptr,      false, false, nullptr,
    nullptr, false,
    "Energia, tri-horária, cheia", 4, "€/kWh",
    nullptr, nullptr },

  { "custo_kwh_tri_ponta", GRUPO_TARIFARIO, PARAMETRO_INTEIRO,
    CAMPO(custoTriEmPonta),      0, 1000000, 0, nullptr,      false, false, nullptr,
    nullptr, false,
    "Energia, tri-horária, ponta", 4, "€/kWh",
    nullptr, nullptr },

  { "receita_kwh_injecao", GRUPO_TARIFARIO, PARAMETRO_INTEIRO,
    CAMPO(receitaDaInjecao),     0, 1000000, 0, nullptr,      false, false, nullptr,
    nullptr, false,
    "Receita da energia injetada", 4, "€/kWh",
    nullptr, nullptr },

  //  Verdadeiro: a receita da injeção é descontada ao custo, na mesma fatura.
  //  Falso: é faturada à parte.
  { "receita_abate_custo", GRUPO_TARIFARIO, PARAMETRO_BOOLEANO,
    CAMPO(receitaAbateCusto),    0,   1,  1, nullptr,         false, false, nullptr,
    nullptr, false,
    "A receita abate ao custo", 0, nullptr,
    "Desligado: a receita da injeção é faturada à parte.", nullptr },

  // --- dados ----------------------------------------------------------------
  { "limiar_de_amostras",  GRUPO_DADOS,     PARAMETRO_INTEIRO,
    CAMPO(limiarDeAmostras),     0, 255,  0, nullptr,         false, false, nullptr,
    nullptr, false,
    "Mínimo de amostras por média", 0, nullptr,
    "0 grava a média com as amostras que houver.", nullptr },

  //  A noite, em hora LEGAL e com as duas horas incluídas: 3 e 4 é das 03:00
  //  às 04:59. Um início depois do fim atravessa a meia-noite, e iguais são
  //  uma hora só. Não há relação imposta entre os dois.
  { "hora_noite_inicial",  GRUPO_DADOS,     PARAMETRO_INTEIRO,
    CAMPO(horaInicialDaNoite),   0,  23,  3, nullptr,         false, false, nullptr,
    nullptr, false,
    "Início da noite", 0, nullptr,
    "Hora legal. A noite inclui as duas horas e pode atravessar a meia-noite.",
    nullptr },

  { "hora_noite_final",    GRUPO_DADOS,     PARAMETRO_INTEIRO,
    CAMPO(horaFinalDaNoite),     0,  23,  4, nullptr,         false, false, nullptr,
    nullptr, false,
    "Fim da noite", 0, nullptr,
    "Hora legal. A noite inclui as duas horas e pode atravessar a meia-noite.",
    nullptr },

  // --- reconstrução ---------------------------------------------------------
  { "estimacao_de_lacunas", GRUPO_RECONSTRUCAO, PARAMETRO_ENUM,
    CAMPO(estimacaoDeLacunas),   0,   1,  LACUNAS_PERFIL_DE_CONSUMO, nullptr,
    false, false, "perfil_de_consumo|potencia_constante",
    nullptr, false,
    "Estimação de lacunas", 0, nullptr,
    "Método utilizado para reconstruir os dados a partir da memória permanente.",
    "Perfil de consumo|Potência constante" },

  //  Em décimas, uma casa decimal: 20 é um fator de 2,0. O mínimo é 1,0 porque
  //  abaixo dele um consumo normal já daria erro; o máximo é o do campo.
  { "limite_fator_importacao", GRUPO_RECONSTRUCAO, PARAMETRO_INTEIRO,
    CAMPO(limiteDoFatorDeImportacao), 10, 255, 20, nullptr,   false, false, nullptr,
    nullptr, false,
    "Limite do fator de importação", 1, nullptr,
    "Acima deste fator multiplicado pela potência contratada gera erro.",
    nullptr },

  { "limite_fator_exportacao", GRUPO_RECONSTRUCAO, PARAMETRO_INTEIRO,
    CAMPO(limiteDoFatorDeExportacao), 10, 255, 20, nullptr,   false, false, nullptr,
    nullptr, false,
    "Limite do fator de exportação", 1, nullptr,
    "Acima deste fator multiplicado pela potência contratada gera erro.",
    nullptr }
};

static const uint8_t CONFIGURACAO_NUMERO_DE_PARAMETROS =
    (uint8_t)(sizeof(CONFIGURACAO_PARAMETROS) / sizeof(CONFIGURACAO_PARAMETROS[0]));

//  Cada gravação marca numa máscara de 64 bits, um por entrada da tabela, os
//  parâmetros que tem de escrever. Passar de 64 parâmetros obriga a mudar a
//  máscara, e o compilador di-lo.
static_assert(sizeof(CONFIGURACAO_PARAMETROS) / sizeof(CONFIGURACAO_PARAMETROS[0]) <= 64,
              "a máscara dos parâmetros a escrever tem 64 bits");

//  A lista de fábrica do ecrã. Fica aqui porque é valor de fábrica como
//  qualquer outro; a tabela não a consegue exprimir numa linha.
//
//  Pelas chaves, que são o que existe em todas as tarefas e em todos os
//  mundos: a potência ativa com sinal, o consumo de hoje e a hora.
static const uint32_t CONFIGURACAO_GRANDEZAS_DE_FABRICA[] = {
  resumoDaChave("potencia ativa"),
  resumoDaChave("hoje consumo"),
  resumoDaChave("hora legal")
};

static const uint8_t CONFIGURACAO_NUMERO_DE_GRANDEZAS_DE_FABRICA =
    (uint8_t)(sizeof(CONFIGURACAO_GRANDEZAS_DE_FABRICA) /
              sizeof(CONFIGURACAO_GRANDEZAS_DE_FABRICA[0]));

static_assert(sizeof(CONFIGURACAO_GRANDEZAS_DE_FABRICA) /
                  sizeof(CONFIGURACAO_GRANDEZAS_DE_FABRICA[0]) <=
                  NUMERO_MAXIMO_DE_GRANDEZAS_NO_ECRA,
              "a lista de fábrica do ecrã não cabe no chavesDoEcra");

// ---------------------------------------------------------------------------
//  Acesso ao campo pelo descritor
// ---------------------------------------------------------------------------

static char* configuracaoTextoDoCampo(EstadoConfiguracao& c,
                                      const DescritorDeConfiguracao& d) {
  return (char*)((uint8_t*)&c + d.deslocamento);
}

static const char* configuracaoTextoDoCampoConst(const EstadoConfiguracao& c,
                                                 const DescritorDeConfiguracao& d) {
  return (const char*)((const uint8_t*)&c + d.deslocamento);
}

//  Os campos inteiros têm 1, 2, 4 ou 8 bytes. Os de 8 são os de tempo, que no
//  produto são todos int64_t; os limites da tabela continuam em int32_t, porque
//  nenhum parâmetro precisa de mais, e é a validação que garante que cabem.
//
//  Os de 1 e 2 bytes leem-se SEM sinal: a leitura não sabe se o campo o tem.
//  É por isso que a verificação da tabela recusa mínimos negativos neles.
static void configuracaoEscreverInteiroNoCampo(EstadoConfiguracao& c,
                                               const DescritorDeConfiguracao& d,
                                               int32_t valor) {
  uint8_t* base = (uint8_t*)&c + d.deslocamento;
  switch (d.tamanho) {
    case 1: *(uint8_t*)base  = (uint8_t)valor;  break;
    case 2: *(uint16_t*)base = (uint16_t)valor; break;
    case 4: *(uint32_t*)base = (uint32_t)valor; break;
    case 8: *(int64_t*)base  = (int64_t)valor;  break;
    default: break;
  }
}

static int32_t configuracaoInteiroDoCampo(const EstadoConfiguracao& c,
                                          const DescritorDeConfiguracao& d) {
  const uint8_t* base = (const uint8_t*)&c + d.deslocamento;
  switch (d.tamanho) {
    case 1: return (int32_t)(*(const uint8_t*)base);
    case 2: return (int32_t)(*(const uint16_t*)base);
    case 4: return (int32_t)(*(const uint32_t*)base);
    case 8: return (int32_t)(*(const int64_t*)base);
    default: return 0;
  }
}

//  Copia truncando e termina sempre. O tamanho do campo manda, não o do texto.
static void configuracaoCopiarTexto(char* destino, size_t capacidade,
                                    const char* origem) {
  if (destino == nullptr || capacidade == 0) return;
  if (origem == nullptr) origem = "";
  strncpy(destino, origem, capacidade - 1);
  destino[capacidade - 1] = '\0';
}

//  A n-ésima opção de um enum, para servir e para interpretar texto.
static bool configuracaoOpcaoDoEnum(const DescritorDeConfiguracao& d, int32_t indice,
                                    char* destino, size_t capacidade) {
  if (d.opcoes == nullptr) return false;
  const char* p = d.opcoes;
  int32_t     n = 0;
  while (true) {
    const char* fim = strchr(p, '|');
    size_t comprimento = (fim != nullptr) ? (size_t)(fim - p) : strlen(p);
    if (n == indice) {
      if (comprimento >= capacidade) comprimento = capacidade - 1;
      memcpy(destino, p, comprimento);
      destino[comprimento] = '\0';
      return true;
    }
    if (fim == nullptr) return false;
    p = fim + 1;
    n++;
  }
}

static bool configuracaoIndiceDaOpcao(const DescritorDeConfiguracao& d,
                                      const char* texto, int32_t& indice) {
  if (d.opcoes == nullptr || texto == nullptr) return false;
  const char* p = d.opcoes;
  int32_t     n = 0;
  while (true) {
    const char* fim = strchr(p, '|');
    size_t comprimento = (fim != nullptr) ? (size_t)(fim - p) : strlen(p);
    if (strlen(texto) == comprimento && strncmp(texto, p, comprimento) == 0) {
      indice = n;
      return true;
    }
    if (fim == nullptr) return false;
    p = fim + 1;
    n++;
  }
}

//  Nenhuma opção vazia nem repetida: uma repetida nunca seria escolhida pelo
//  nome, porque a procura devolve sempre a primeira.
static bool configuracaoOpcoesDistintas(const DescritorDeConfiguracao& d) {
  if (d.opcoes == nullptr) return false;
  const char* p = d.opcoes;
  while (true) {
    const char*  fim         = strchr(p, '|');
    const size_t comprimento = (fim != nullptr) ? (size_t)(fim - p) : strlen(p);
    if (comprimento == 0) return false;

    //  As anteriores acabam todas numa barra, porque estão antes desta.
    const char* q = d.opcoes;
    while (q < p) {
      const char*  fimDaAnterior = strchr(q, '|');
      const size_t anterior      = (size_t)(fimDaAnterior - q);
      if (anterior == comprimento && strncmp(q, p, comprimento) == 0) return false;
      q = fimDaAnterior + 1;
    }

    if (fim == nullptr) return true;
    p = fim + 1;
  }
}

//  Quantos itens tem uma lista separada por barras, o comprimento do maior em
//  bytes e se algum está vazio. Serve as opções e os rótulos das opções.
static int32_t configuracaoContarItens(const char* lista, size_t& maiorComprimento,
                                       bool& temVazio) {
  maiorComprimento = 0;
  temVazio         = false;
  if (lista == nullptr) return 0;
  const char* p = lista;
  int32_t     n = 0;
  while (true) {
    const char* fim = strchr(p, '|');
    size_t comprimento = (fim != nullptr) ? (size_t)(fim - p) : strlen(p);
    if (comprimento == 0) temVazio = true;
    if (comprimento > maiorComprimento) maiorComprimento = comprimento;
    n++;
    if (fim == nullptr) return n;
    p = fim + 1;
  }
}

// ---------------------------------------------------------------------------
//  Procurar pelo nome
// ---------------------------------------------------------------------------

static const DescritorDeConfiguracao* configuracaoDescritorDaChave(const char* chave) {
  if (chave == nullptr) return nullptr;
  for (uint8_t i = 0; i < CONFIGURACAO_NUMERO_DE_PARAMETROS; i++) {
    if (strcmp(CONFIGURACAO_PARAMETROS[i].chave, chave) == 0) {
      return &CONFIGURACAO_PARAMETROS[i];
    }
  }
  return nullptr;
}

static bool configuracaoGrupoPeloNome(const char* nome, GrupoDeParametro& grupo) {
  if (nome == nullptr) return false;
  for (uint8_t g = 0; g < CONFIGURACAO_NUMERO_DE_GRUPOS; g++) {
    if (strcmp(CONFIGURACAO_NOMES_DOS_GRUPOS[g], nome) == 0) {
      grupo = (GrupoDeParametro)g;
      return true;
    }
  }
  return false;
}

// ---------------------------------------------------------------------------
//  Valores de fábrica
// ---------------------------------------------------------------------------

//  mostrXXXX, dos últimos dois bytes do MAC. Não precisa do WiFi iniciado.
static void configuracaoNomeDerivado(char* destino, size_t capacidade) {
  uint8_t mac[6] = {0};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(destino, capacidade, "mostr%02X%02X", mac[4], mac[5]);
}

static void configuracaoAplicarFabrica(EstadoConfiguracao& c) {
  memset(&c, 0, sizeof(c));

  for (uint8_t i = 0; i < CONFIGURACAO_NUMERO_DE_PARAMETROS; i++) {
    const DescritorDeConfiguracao& d = CONFIGURACAO_PARAMETROS[i];

    switch (d.tipo) {
      case PARAMETRO_TEXTO:
        if (d.derivado && (d.fabricaTexto == nullptr || d.fabricaTexto[0] == '\0')) {
          configuracaoNomeDerivado(configuracaoTextoDoCampo(c, d), d.tamanho);
        } else {
          configuracaoCopiarTexto(configuracaoTextoDoCampo(c, d), d.tamanho,
                                  d.fabricaTexto);
        }
        break;

      case PARAMETRO_INTEIRO:
      case PARAMETRO_BOOLEANO:
      case PARAMETRO_ENUM:
        configuracaoEscreverInteiroNoCampo(c, d, d.fabricaInteiro);
        break;

      case PARAMETRO_GRANDEZAS:
        for (uint8_t g = 0; g < CONFIGURACAO_NUMERO_DE_GRANDEZAS_DE_FABRICA; g++) {
          c.chavesDoEcra[g] = CONFIGURACAO_GRANDEZAS_DE_FABRICA[g];
        }
        c.numeroDeChavesDoEcra = CONFIGURACAO_NUMERO_DE_GRANDEZAS_DE_FABRICA;
        break;
    }
  }

  //  O estaPublicada só passa a verdadeiro na própria publicação, e em mais
  //  sítio nenhum: uma cópia de trabalho nunca o leva ligado por engano.
  c.estaPublicada   = false;
  c.veioDeFabrica   = true;
  c.flashMontada    = false;
  c.camposEmFalta   = 0;
  c.camposInvalidos = 0;
}

// ---------------------------------------------------------------------------
//  Aplicar um valor vindo de JSON
// ---------------------------------------------------------------------------
//  Serve os dois caminhos: o corpo que a página envia, e os pares chave=valor
//  da consola, que se convertem num JsonDocument antes de chegar aqui. Por isso
//  cada tipo aceita a forma nativa E a forma em texto.
//
//  Em caso de recusa o campo não é tocado: fica com o valor que tinha.

//  As regras de um texto, num sítio só: servem a aplicação de um valor e a
//  verificação dos valores de fábrica da tabela.
//
//  As regras sobre o vazio são o mínimo e o aceitaVazio. Com mínimo zero,
//  texto vazio é um valor legítimo e APAGA — é assim que se tira a password da
//  rede ou a chave do túnel. Com mínimo acima de zero é recusado como qualquer
//  texto curto — o nome, a password e o endereço do AP nunca podem ficar
//  vazios —, a não ser que o aceitaVazio faça do vazio um valor à parte: a
//  chave da Base pode não existir, mas existindo tem doze algarismos.
static bool configuracaoTextoValido(const DescritorDeConfiguracao& d,
                                    const char* texto,
                                    char* erro, size_t tamanhoDoErro) {
  const size_t comprimento = strlen(texto);
  const bool   vazioAceite = (d.minimo == 0) || d.aceitaVazio;

  if (comprimento == 0 && vazioAceite) return true;

  if (comprimento < (size_t)d.minimo) {
    snprintf(erro, tamanhoDoErro, "%s: minimo %d caracteres",
             d.chave, (int)d.minimo);
    return false;
  }
  if (comprimento > (size_t)d.maximo) {
    snprintf(erro, tamanhoDoErro, "%s: maximo %d caracteres",
             d.chave, (int)d.maximo);
    return false;
  }
  if (d.permitidos != nullptr && strspn(texto, d.permitidos) != comprimento) {
    snprintf(erro, tamanhoDoErro, "%s: so aceita %s", d.chave, d.permitidos);
    return false;
  }
  return true;
}

static bool configuracaoAplicarValor(EstadoConfiguracao& c,
                                     const DescritorDeConfiguracao& d,
                                     JsonVariantConst valor,
                                     char* erro, size_t tamanhoDoErro) {
  switch (d.tipo) {

    case PARAMETRO_TEXTO: {
      const char* texto = valor.as<const char*>();
      if (texto == nullptr) {
        snprintf(erro, tamanhoDoErro, "%s: esperava texto", d.chave);
        return false;
      }
      //  Manter o que lá está faz-se omitindo a chave — que é o que a página
      //  faz com os segredos, porque nunca recebeu o valor deles.
      if (!configuracaoTextoValido(d, texto, erro, tamanhoDoErro)) return false;
      configuracaoCopiarTexto(configuracaoTextoDoCampo(c, d), d.tamanho, texto);
      return true;
    }

    case PARAMETRO_INTEIRO: {
      int32_t v = 0;
      if (valor.is<const char*>()) {
        const char* texto = valor.as<const char*>();
        char* fim = nullptr;
        v = (int32_t)strtol(texto, &fim, 10);
        if (fim == texto || *fim != '\0') {
          snprintf(erro, tamanhoDoErro, "%s: nao e numero", d.chave);
          return false;
        }
      } else if (valor.is<int32_t>()) {
        v = valor.as<int32_t>();
      } else {
        snprintf(erro, tamanhoDoErro, "%s: esperava numero", d.chave);
        return false;
      }
      if (v < d.minimo || v > d.maximo) {
        snprintf(erro, tamanhoDoErro, "%s: fora da gama %d..%d",
                 d.chave, (int)d.minimo, (int)d.maximo);
        return false;
      }
      configuracaoEscreverInteiroNoCampo(c, d, v);
      return true;
    }

    case PARAMETRO_BOOLEANO: {
      bool v = false;
      if (valor.is<bool>()) {
        v = valor.as<bool>();
      } else if (valor.is<const char*>()) {
        const char* texto = valor.as<const char*>();
        if      (strcmp(texto, "sim") == 0 || strcmp(texto, "true") == 0 ||
                 strcmp(texto, "1") == 0)   v = true;
        else if (strcmp(texto, "nao") == 0 || strcmp(texto, "false") == 0 ||
                 strcmp(texto, "0") == 0)   v = false;
        else {
          snprintf(erro, tamanhoDoErro, "%s: use sim ou nao", d.chave);
          return false;
        }
      } else if (valor.is<int32_t>()) {
        v = (valor.as<int32_t>() != 0);
      } else {
        snprintf(erro, tamanhoDoErro, "%s: esperava sim ou nao", d.chave);
        return false;
      }
      configuracaoEscreverInteiroNoCampo(c, d, v ? 1 : 0);
      return true;
    }

    case PARAMETRO_ENUM: {
      int32_t indice = -1;
      if (valor.is<const char*>()) {
        if (!configuracaoIndiceDaOpcao(d, valor.as<const char*>(), indice)) {
          snprintf(erro, tamanhoDoErro, "%s: use uma de %s", d.chave, d.opcoes);
          return false;
        }
      } else if (valor.is<int32_t>()) {
        indice = valor.as<int32_t>();
      } else {
        snprintf(erro, tamanhoDoErro, "%s: esperava uma de %s", d.chave, d.opcoes);
        return false;
      }
      if (indice < d.minimo || indice > d.maximo) {
        snprintf(erro, tamanhoDoErro, "%s: use uma de %s", d.chave, d.opcoes);
        return false;
      }
      configuracaoEscreverInteiroNoCampo(c, d, indice);
      return true;
    }

    //  Cada elemento é a CHAVE de uma grandeza, em texto, e guarda-se o resumo
    //  dela. Um número aceita-se como resumo já feito: é o que o ficheiro
    //  guarda, e o que a página pode mandar. Da consola vem uma linha só, com
    //  as chaves separadas por vírgulas e "_" no lugar dos espaços:
    //  "hoje_consumo,hora_legal".
    case PARAMETRO_GRANDEZAS: {
      uint32_t lista[NUMERO_MAXIMO_DE_GRANDEZAS_NO_ECRA];
      uint8_t  quantas = 0;

      if (valor.is<JsonArrayConst>()) {
        for (JsonVariantConst item : valor.as<JsonArrayConst>()) {
          if (quantas >= NUMERO_MAXIMO_DE_GRANDEZAS_NO_ECRA) {
            snprintf(erro, tamanhoDoErro, "%s: maximo %d grandezas",
                     d.chave, (int)NUMERO_MAXIMO_DE_GRANDEZAS_NO_ECRA);
            return false;
          }
          if (item.is<const char*>()) {
            lista[quantas++] = resumoDaChave(item.as<const char*>());
          } else if (item.is<uint32_t>()) {
            lista[quantas++] = item.as<uint32_t>();
          } else {
            snprintf(erro, tamanhoDoErro, "%s: cada grandeza e uma chave", d.chave);
            return false;
          }
        }
      } else if (valor.is<const char*>()) {
        const char* p = valor.as<const char*>();
        while (*p != '\0') {
          while (*p == ',' || *p == ' ') p++;
          if (*p == '\0') break;

          char   chave[LARGURA_DO_NOME + 1];
          size_t n = 0;
          while (*p != '\0' && *p != ',') {
            if (n < LARGURA_DO_NOME) chave[n++] = *p;
            p++;
          }
          while (n > 0 && chave[n - 1] == ' ') n--;
          chave[n] = '\0';
          if (n == 0) continue;

          if (quantas >= NUMERO_MAXIMO_DE_GRANDEZAS_NO_ECRA) {
            snprintf(erro, tamanhoDoErro, "%s: maximo %d grandezas",
                     d.chave, (int)NUMERO_MAXIMO_DE_GRANDEZAS_NO_ECRA);
            return false;
          }
          lista[quantas++] = resumoDaChave(chave);
        }
      } else {
        snprintf(erro, tamanhoDoErro, "%s: esperava lista", d.chave);
        return false;
      }

      for (uint8_t i = 0; i < quantas; i++) c.chavesDoEcra[i] = lista[i];
      for (uint8_t i = quantas; i < NUMERO_MAXIMO_DE_GRANDEZAS_NO_ECRA; i++) {
        c.chavesDoEcra[i] = 0;
      }
      c.numeroDeChavesDoEcra = quantas;
      return true;
    }
  }
  return false;
}

// ---------------------------------------------------------------------------
//  Verificação da tabela
// ---------------------------------------------------------------------------
//  O preço de mapear por deslocamento é que um engano compila. Isto apanha-o na
//  primeira execução em vez de o deixar chegar ao campo — e apanha também:
//
//    - os enganos que cabem no campo mas não sobrevivem à ida e volta pelo
//      ficheiro: um negativo num campo lido sem sinal, um máximo que não cabe
//      no campo, uma opção que se corta ao gravar;
//    - um valor de fábrica que a própria linha recusaria: seria gravado, lido
//      como inválido no arranque seguinte e avisado para sempre;
//    - uma chave repetida, ou igual ao nome de um grupo: a procura pelo nome
//      devolve a primeira, e a outra ficava escondida — mesmo em grupos
//      diferentes, porque a consola manda as chaves soltas, sem grupo, e uma
//      chave solta com o nome de um grupo passaria por ele;
//    - uma chave igual à do rótulo do grupo no esquema, que ficaria por cima
//      dele;
//    - um grupo ou um tipo fora dos enums: o grupo indexa o vetor dos nomes;
//    - uma coluna preenchida num tipo que não a usa: ficaria ignorada em
//      silêncio, ou pior — o segredo lê o campo como texto;
//    - um enum com uma opção vazia ou repetida, ou com rótulos que não batem
//      com as opções;
//    - um parâmetro sem rótulo, ou com ajuda ou unidade vazias — nullptr é que
//      quer dizer "não tem".
//
//  Devolve o índice da primeira entrada doente, ou -1 se estiverem todas sãs.

static int16_t configuracaoEntradaDoente() {
  uint8_t parametrosDeGrandezas = 0;
  char    ignorado[8];   // a mensagem de recusa não interessa aqui

  for (uint8_t i = 0; i < CONFIGURACAO_NUMERO_DE_PARAMETROS; i++) {
    const DescritorDeConfiguracao& d = CONFIGURACAO_PARAMETROS[i];

    if (d.chave == nullptr || d.chave[0] == '\0') return i;
    for (uint8_t j = 0; j < i; j++) {
      if (strcmp(CONFIGURACAO_PARAMETROS[j].chave, d.chave) == 0) return i;
    }
    for (uint8_t g = 0; g < CONFIGURACAO_NUMERO_DE_GRUPOS; g++) {
      if (strcmp(CONFIGURACAO_NOMES_DOS_GRUPOS[g], d.chave) == 0) return i;
    }
    if (strcmp(d.chave, CONFIGURACAO_CHAVE_DO_ROTULO) == 0) return i;

    if ((uint8_t)d.grupo >= CONFIGURACAO_NUMERO_DE_GRUPOS) return i;

    //  O que a página mostra.
    if (d.rotulo == nullptr || d.rotulo[0] == '\0') return i;
    if (d.ajuda != nullptr && d.ajuda[0] == '\0') return i;
    if (d.unidade != nullptr && d.unidade[0] == '\0') return i;
    if (d.casas > CONFIGURACAO_MAXIMO_DE_CASAS) return i;

    //  Colunas que só o texto usa, as que só o inteiro usa e as que só o enum
    //  usa.
    if (d.tipo != PARAMETRO_TEXTO &&
        (d.segredo || d.derivado || d.permitidos != nullptr || d.aceitaVazio)) {
      return i;
    }
    if (d.tipo != PARAMETRO_INTEIRO && (d.casas != 0 || d.unidade != nullptr)) {
      return i;
    }
    if (d.tipo != PARAMETRO_ENUM &&
        (d.opcoes != nullptr || d.rotulosDasOpcoes != nullptr)) {
      return i;
    }
    if (d.permitidos != nullptr && d.permitidos[0] == '\0') return i;

    if ((size_t)d.deslocamento + (size_t)d.tamanho > sizeof(EstadoConfiguracao)) {
      return i;
    }
    if (d.minimo > d.maximo) return i;

    switch (d.tipo) {
      case PARAMETRO_TEXTO: {
        if (d.minimo < 0) return i;
        if (d.tamanho <= (uint16_t)d.maximo) return i;   // não cabe o terminador

        //  O de fábrica tal como a configuracaoAplicarFabrica o põe no campo,
        //  incluindo o nome calculado do MAC.
        const char* fabrica = (d.fabricaTexto != nullptr) ? d.fabricaTexto : "";
        char        derivado[33];
        if (d.derivado && fabrica[0] == '\0') {
          configuracaoNomeDerivado(derivado, sizeof(derivado));
          fabrica = derivado;
        }
        if (!configuracaoTextoValido(d, fabrica, ignorado, sizeof(ignorado))) return i;
        break;
      }

      case PARAMETRO_INTEIRO:
      case PARAMETRO_BOOLEANO:
      case PARAMETRO_ENUM:
        //  Os de 1 e 2 bytes leem-se sem sinal: um negativo voltava do ficheiro
        //  como outro número, e um máximo maior do que o campo cortava-se ao
        //  escrever. Os de 4 e 8 bytes devolvem o int32_t certo.
        if (d.tamanho == 1) {
          if (d.minimo < 0 || d.maximo > 0xFF) return i;
        } else if (d.tamanho == 2) {
          if (d.minimo < 0 || d.maximo > 0xFFFF) return i;
        } else if (d.tamanho != 4 && d.tamanho != 8) {
          return i;
        }

        if (d.fabricaInteiro < d.minimo || d.fabricaInteiro > d.maximo) return i;

        if (d.tipo == PARAMETRO_ENUM) {
          //  O índice é a posição na lista: começa em zero e acaba na última.
          size_t        maior  = 0;
          bool          vazio  = false;
          const int32_t opcoes = configuracaoContarItens(d.opcoes, maior, vazio);
          if (d.minimo != 0 || opcoes != d.maximo + 1) return i;
          if (maior >= CONFIGURACAO_TAMANHO_DA_OPCAO) return i;
          if (!configuracaoOpcoesDistintas(d)) return i;

          //  Um rótulo por opção, nenhum vazio. Sem rótulos a contagem dá
          //  zero, e não bate.
          size_t maiorRotulo = 0;
          bool   rotuloVazio = false;
          if (configuracaoContarItens(d.rotulosDasOpcoes, maiorRotulo,
                                      rotuloVazio) != opcoes ||
              rotuloVazio) {
            return i;
          }
        }
        break;

      case PARAMETRO_GRANDEZAS:
        //  Este tipo escreve sempre no chavesDoEcra e no
        //  numeroDeChavesDoEcra, e não onde o descritor diz. Um segundo
        //  parâmetro deste tipo escreveria por cima do primeiro.
        parametrosDeGrandezas++;
        if (parametrosDeGrandezas > 1) return i;
        if (d.deslocamento !=
            (uint16_t)offsetof(EstadoConfiguracao, chavesDoEcra)) {
          return i;
        }
        if (d.minimo < 0 || d.maximo > NUMERO_MAXIMO_DE_GRANDEZAS_NO_ECRA) return i;
        if (CONFIGURACAO_NUMERO_DE_GRANDEZAS_DE_FABRICA < d.minimo ||
            CONFIGURACAO_NUMERO_DE_GRANDEZAS_DE_FABRICA > d.maximo) {
          return i;
        }
        break;

      default:
        return i;   // tipo que nenhum switch deste ficheiro conhece
    }
  }
  return -1;
}

// ---------------------------------------------------------------------------
//  Ficheiro: o buffer
// ---------------------------------------------------------------------------
//  O ficheiro passa inteiro por um buffer, porque é assim que as funções de
//  ficheiro do armazenamento o leem e gravam. São poucos KB, e vão para a PSRAM
//  para não pesarem na RAM interna; sem PSRAM, servem da interna.

static char* configuracaoReservarBuffer(size_t tamanho) {
  void* buffer = heap_caps_malloc(tamanho, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (buffer == nullptr) buffer = heap_caps_malloc(tamanho, MALLOC_CAP_8BIT);
  return (char*)buffer;
}

// ---------------------------------------------------------------------------
//  Ficheiro: ler
// ---------------------------------------------------------------------------

//  O ficheiro inteiro para um documento. Falso se não existir, não se ler, não
//  for JSON, ou não for um objeto — nesse caso o documento não serve para nada.
//
//  O buffer passa como const: assim o ArduinoJson copia os textos para o
//  documento, e o buffer pode largar-se logo a seguir.
static bool configuracaoLerDocumento(JsonDocument& documento) {
  const int32_t tamanho = armazenamentoTamanhoDoFicheiro(FICHEIRO_DE_CONFIGURACAO);
  if (tamanho <= 0) return false;

  char* buffer = configuracaoReservarBuffer((size_t)tamanho);
  if (buffer == nullptr) return false;

  size_t lidos = 0;
  const bool leu = armazenamentoLerFicheiro(FICHEIRO_DE_CONFIGURACAO, (uint8_t*)buffer,
                                            (size_t)tamanho, lidos);

  DeserializationError falha = DeserializationError::InvalidInput;
  if (leu) falha = deserializeJson(documento, (const char*)buffer, lidos);
  heap_caps_free(buffer);

  if (falha != DeserializationError::Ok) return false;
  return documento.is<JsonObject>();
}

//  Recurso CAMPO A CAMPO. Um parâmetro que não se aproveita fica com o valor de
//  fábrica, em vez de o ficheiro inteiro ser rejeitado. Contam-se em separado
//  as duas maneiras de não se aproveitar:
//
//    em falta   a chave não está lá. É um firmware novo a ler um ficheiro
//               antigo; a tarefa acrescenta-a logo ao ficheiro.
//    inválido   a chave está lá com um valor que a tabela recusa. Fica no
//               ficheiro como está — pode ser a tabela que está errada — e o
//               estado fica com o de fábrica.
//
//  Um ficheiro antigo com um texto vazio onde agora há mínimo — a password do
//  AP, por exemplo — conta como inválido.

static bool configuracaoLerDoUtilizador(EstadoConfiguracao& destino) {
  JsonDocument documento;
  if (!configuracaoLerDocumento(documento)) return false;

  char    erro[96];
  uint8_t emFalta   = 0;
  uint8_t invalidos = 0;

  for (uint8_t i = 0; i < CONFIGURACAO_NUMERO_DE_PARAMETROS; i++) {
    const DescritorDeConfiguracao& d = CONFIGURACAO_PARAMETROS[i];

    JsonVariantConst valor =
        documento[CONFIGURACAO_NOMES_DOS_GRUPOS[d.grupo]][d.chave];

    if (valor.isNull()) { emFalta++; continue; }

    erro[0] = '\0';
    if (!configuracaoAplicarValor(destino, d, valor, erro, sizeof(erro))) {
      invalidos++;
    }
  }

  destino.camposEmFalta   = emFalta;
  destino.camposInvalidos = invalidos;
  destino.veioDeFabrica   = false;
  return true;
}

// ---------------------------------------------------------------------------
//  Ficheiro: gravar
// ---------------------------------------------------------------------------
//  Escreve no documento os parâmetros que têm de ser escritos, e só esses:
//    - os marcados na máscara de pedidos — o que foi pedido nesta gravação;
//    - os que faltam no documento — parâmetros que o ficheiro ainda não tem.
//
//  Um parâmetro que já lá está e não foi pedido fica como está, mesmo que a
//  tabela o recuse: o estado tem o de fábrica, o ficheiro guarda o que lá
//  estava. As chaves que a tabela não conhece ninguém as toca.

static void configuracaoMontarDocumento(const EstadoConfiguracao& c,
                                        JsonDocument& documento,
                                        uint64_t pedidos) {
  if (!documento.is<JsonObject>()) documento.to<JsonObject>();

  for (uint8_t i = 0; i < CONFIGURACAO_NUMERO_DE_PARAMETROS; i++) {
    const DescritorDeConfiguracao& d = CONFIGURACAO_PARAMETROS[i];
    const char* nomeDoGrupo = CONFIGURACAO_NOMES_DOS_GRUPOS[d.grupo];

    //  O grupo cria-se à primeira vez e reaproveita-se depois: um to<JsonObject>()
    //  repetido apagaria o que lá estivesse.
    JsonObject grupo = documento[nomeDoGrupo].is<JsonObject>()
                           ? documento[nomeDoGrupo].as<JsonObject>()
                           : documento[nomeDoGrupo].to<JsonObject>();

    const bool pedido = (pedidos & (1ULL << i)) != 0;
    if (!pedido && !grupo[d.chave].isNull()) continue;

    switch (d.tipo) {
      case PARAMETRO_TEXTO:
        grupo[d.chave] = configuracaoTextoDoCampoConst(c, d);
        break;
      case PARAMETRO_INTEIRO:
        grupo[d.chave] = configuracaoInteiroDoCampo(c, d);
        break;
      case PARAMETRO_BOOLEANO:
        grupo[d.chave] = (configuracaoInteiroDoCampo(c, d) != 0);
        break;
      case PARAMETRO_ENUM: {
        char opcao[CONFIGURACAO_TAMANHO_DA_OPCAO];
        if (configuracaoOpcaoDoEnum(d, configuracaoInteiroDoCampo(c, d),
                                    opcao, sizeof(opcao))) {
          grupo[d.chave] = (char*)opcao;   // char* (nao const) faz o ArduinoJson copiar
        }
        break;
      }
      case PARAMETRO_GRANDEZAS: {
        JsonArray lista = grupo[d.chave].to<JsonArray>();
        //  No ficheiro ficam os resumos: é o que se lê de volta sem ter de
        //  conhecer as chaves das outras tarefas.
        for (uint8_t g = 0; g < c.numeroDeChavesDoEcra; g++) {
          lista.add(c.chavesDoEcra[g]);
        }
        break;
      }
    }
  }
}

//  Parte do ficheiro que lá está. Um ficheiro que não existe ou não se lê é o
//  ponto de partida vazio: aí tudo está em falta, e escreve-se tudo.
//
//  A gravação é atómica, e quem a garante é o armazenamento: escreve num
//  temporário e troca-o pelo ficheiro no fim, sem apagar o antigo antes. Um
//  corte de energia a meio deixa o ficheiro antigo inteiro, ou o novo inteiro.
static bool configuracaoGravarFicheiro(const EstadoConfiguracao& c, uint64_t pedidos) {
  JsonDocument documento;
  if (!configuracaoLerDocumento(documento)) documento.clear();
  configuracaoMontarDocumento(c, documento, pedidos);

  const size_t tamanho = measureJsonPretty(documento);
  if (tamanho == 0) return false;

  char* buffer = configuracaoReservarBuffer(tamanho + 1);
  if (buffer == nullptr) return false;

  const size_t escritos = serializeJsonPretty(documento, buffer, tamanho + 1);
  const bool   gravou   = (escritos == tamanho) &&
                        armazenamentoGravarFicheiro(FICHEIRO_DE_CONFIGURACAO,
                                                    (const uint8_t*)buffer, tamanho);
  heap_caps_free(buffer);
  if (!gravou) return false;

  configuracaoRegistar(LOG_NOTA, LOG_CONFIGURACAO_GRAVADA, 0);
  return true;
}

//  As gravações que a própria tarefa faz no arranque. Ainda ninguém de fora
//  consegue gravar — o configuracaoAplicar recusa enquanto não houver
//  publicação —, mas a tranca é a regra de quem escreve o ficheiro.
static bool configuracaoGravarNoArranque(const EstadoConfiguracao& c, uint64_t pedidos) {
  if (configuracaoTranca == nullptr) return configuracaoGravarFicheiro(c, pedidos);
  if (xSemaphoreTake(configuracaoTranca, portMAX_DELAY) != pdTRUE) return false;
  const bool gravou = configuracaoGravarFicheiro(c, pedidos);
  xSemaphoreGive(configuracaoTranca);
  return gravou;
}

// ---------------------------------------------------------------------------
//  Aplicar de fora — a fronteira que a ligacao_local e a consola usam
// ---------------------------------------------------------------------------
//  Ou entra tudo ou não entra nada: valida-se sobre uma CÓPIA e só se grava
//  quando a cópia inteira estiver boa. Corre na tarefa de quem chama.

bool configuracaoAplicar(const char* corpo, size_t tamanhoDoCorpo,
                         char* erro, size_t tamanhoDoErro) {
  static char erroDeRecurso[8];
  if (erro == nullptr || tamanhoDoErro == 0) {
    erro = erroDeRecurso;
    tamanhoDoErro = sizeof(erroDeRecurso);
  }
  erro[0] = '\0';

  JsonDocument         documento;
  DeserializationError falha = (tamanhoDoCorpo > 0)
      ? deserializeJson(documento, corpo, tamanhoDoCorpo)
      : deserializeJson(documento, corpo);

  if (falha != DeserializationError::Ok) {
    snprintf(erro, tamanhoDoErro, "json invalido");
    return false;
  }

  //  Percorrer a TABELA à procura do documento não chega: uma chave que a tabela
  //  não conhece não é encontrada por ninguém e passava em silêncio. Escrever
  //  "brilhos=50" gravava o ficheiro igual, dizia que tinha gravado e
  //  reiniciava. Por isso se percorre também o DOCUMENTO à procura da tabela.
  JsonObjectConst raiz = documento.as<JsonObjectConst>();
  if (raiz.isNull()) {
    snprintf(erro, tamanhoDoErro, "esperava um objeto");
    return false;
  }

  for (JsonPairConst par : raiz) {
    const char* nome = par.key().c_str();

    if (configuracaoDescritorDaChave(nome) != nullptr) continue;   // solta na raiz

    GrupoDeParametro grupo;
    if (configuracaoGrupoPeloNome(nome, grupo) && par.value().is<JsonObjectConst>()) {
      for (JsonPairConst dentro : par.value().as<JsonObjectConst>()) {
        const DescritorDeConfiguracao* d =
            configuracaoDescritorDaChave(dentro.key().c_str());
        if (d == nullptr) {
          snprintf(erro, tamanhoDoErro, "parametro desconhecido: %s",
                   dentro.key().c_str());
          return false;
        }
        //  Um parâmetro no grupo errado nunca seria encontrado pelo ciclo de
        //  aplicação — passaria em silêncio, exatamente como a chave inventada.
        if (d->grupo != grupo) {
          snprintf(erro, tamanhoDoErro, "%s nao pertence a %s",
                   d->chave, nome);
          return false;
        }
      }
      continue;
    }

    snprintf(erro, tamanhoDoErro, "parametro desconhecido: %s", nome);
    return false;
  }

  if (configuracaoTranca == nullptr) {
    snprintf(erro, tamanhoDoErro, "configuracao ainda nao iniciou");
    return false;
  }
  if (xSemaphoreTake(configuracaoTranca, portMAX_DELAY) != pdTRUE) return false;

  EstadoConfiguracao copia = {};
  configuracaoLer(copia);

  //  Primeiro o estaPublicada: sem ele a cópia são zeros, e gravá-la por cima
  //  do ficheiro apagava a configuração toda do utilizador.
  if (!copia.estaPublicada) {
    xSemaphoreGive(configuracaoTranca);
    snprintf(erro, tamanhoDoErro, "configuracao ainda nao publicada");
    return false;
  }

  if (!copia.flashMontada) {
    xSemaphoreGive(configuracaoTranca);
    snprintf(erro, tamanhoDoErro, "sistema de ficheiros nao montado");
    return false;
  }

  bool     tudoBem = true;
  uint64_t pedidos = 0;   // um bit por entrada da tabela: o que esta gravação escreve

  for (uint8_t i = 0; i < CONFIGURACAO_NUMERO_DE_PARAMETROS && tudoBem; i++) {
    const DescritorDeConfiguracao& d = CONFIGURACAO_PARAMETROS[i];

    //  Aceita a chave dentro do grupo ou solta na raiz — a consola manda solta.
    JsonVariantConst valor =
        documento[CONFIGURACAO_NOMES_DOS_GRUPOS[d.grupo]][d.chave];
    if (valor.isNull()) valor = documento[d.chave];

    //  Chave ausente = manter. É assim que a página grava sem apagar as
    //  passwords que nunca chegou a receber.
    if (valor.isNull()) continue;

    tudoBem = configuracaoAplicarValor(copia, d, valor, erro, tamanhoDoErro);
    if (tudoBem) pedidos |= (1ULL << i);
  }

  //  Rede de segurança: se nada foi aplicado, não se grava nem se reinicia. Com
  //  a recusa acima isto quase não acontece — mas dizer "gravado" sem ter
  //  mudado nada é a falha que se está a corrigir.
  if (tudoBem && pedidos == 0) {
    tudoBem = false;
    snprintf(erro, tamanhoDoErro, "nada para gravar");
  }

  if (tudoBem) {
    tudoBem = configuracaoGravarFicheiro(copia, pedidos);
    if (!tudoBem) snprintf(erro, tamanhoDoErro, "gravacao falhou");
  }

  xSemaphoreGive(configuracaoTranca);

  if (!tudoBem) configuracaoRegistar(LOG_AVISO, LOG_CONFIGURACAO_RECUSADA, 0);
  return tudoBem;
}

// ---------------------------------------------------------------------------
//  A flash
// ---------------------------------------------------------------------------
//  Quem a monta é o armazenamento, na tarefa dele, logo ao nascer — formatando
//  antes se a reposição for total. Esta tarefa espera pela decisão: montou ou
//  não montou. Só depois toca no ficheiro.
//
//  A ESPERA TEM PRAZO. Se o armazenamento nunca chegar a decidir — não nasceu,
//  por exemplo —, a configuração não pode ficar por publicar, ou o produto
//  inteiro ficava parado, sem AP para lá se chegar. Passado o prazo, segue-se
//  como se a flash tivesse falhado: de fábrica e sem ficheiros.
//
//  O prazo cobre com folga uma formatação, que é o caso mais lento.
static const int64_t CONFIGURACAO_ESPERA_MAXIMA_PELA_FLASH_MS = 5000;
static const int64_t CONFIGURACAO_PASSO_DA_ESPERA_PELA_FLASH_MS = 50;

//  Devolve o que o armazenamento publicou. Montagem por fazer à saída quer
//  dizer que o prazo acabou sem decisão.
static void configuracaoEsperarPelaFlash(EstadoArmazenamento& destino) {
  const int64_t inicio = agoraEmMs();
  for (;;) {
    destino = {};
    armazenamentoLer(destino);
    if (destino.montagem != MONTAGEM_POR_FAZER) return;
    if ((agoraEmMs() - inicio) >= CONFIGURACAO_ESPERA_MAXIMA_PELA_FLASH_MS) return;
    vTaskDelay(pdMS_TO_TICKS(CONFIGURACAO_PASSO_DA_ESPERA_PELA_FLASH_MS));
  }
}

// ---------------------------------------------------------------------------
//  Reposição
// ---------------------------------------------------------------------------
//  A marca vive em memória RTC, que sobrevive a reinício por software e não
//  toca na flash. Um ficheiro não serviria: o cenário que isto acautela é
//  justamente aquele em que o sistema de ficheiros está mal.
//
//  RTC_NOINIT vem com lixo ao ligar à corrente — daí a assinatura.

static const uint32_t CONFIGURACAO_ASSINATURA_DA_MARCA = 0x5245504FUL;   // "REPO"

static RTC_NOINIT_ATTR uint32_t configuracaoMarca;
static RTC_NOINIT_ATTR uint32_t configuracaoAmbitoMarcado;

//  Marca e pede o reinício. A reposição executa-se no arranque seguinte, antes
//  de alguém abrir ficheiros — que é a única altura em que se pode formatar com
//  segurança.
void configuracaoRepor(AmbitoDeReposicao ambito) {
  if (ambito == REPOR_NADA) return;

  configuracaoMarca         = CONFIGURACAO_ASSINATURA_DA_MARCA;
  configuracaoAmbitoMarcado = (uint32_t)ambito;

  configuracaoRegistar(LOG_AVISO, LOG_REPOSICAO_PEDIDA, (int32_t)ambito);
  configuracaoPedirReinicio(REINICIO_POR_CONFIGURACAO);
}

static AmbitoDeReposicao configuracaoColherMarca() {
  AmbitoDeReposicao ambito = REPOR_NADA;
  if (configuracaoMarca == CONFIGURACAO_ASSINATURA_DA_MARCA) {
    if (configuracaoAmbitoMarcado <= (uint32_t)REPOR_TUDO) {
      ambito = (AmbitoDeReposicao)configuracaoAmbitoMarcado;
    }
  }
  configuracaoMarca         = 0;
  configuracaoAmbitoMarcado = 0;
  return ambito;
}

//  O âmbito colhido neste arranque. Colhe-se uma vez, no configuracaoCriar(),
//  ainda no setup() e antes de o armazenamento nascer — está antes dele na
//  tabela de criação. Quem o lê a seguir nunca o vê mudar, e por isso não
//  precisa de tranca.
//
//  Colhe-se SEMPRE, mesmo com a tabela descritora doente. Nesse caso a
//  formatação de um REPOR_TUDO acontece na mesma, porque é do armazenamento;
//  as reposições que só tocam no ficheiro desta tarefa perdem-se, porque ela
//  não toca no ficheiro com a tabela doente.
static AmbitoDeReposicao configuracaoAmbitoColhido = REPOR_NADA;

//  É por aqui que o armazenamento sabe se tem de formatar antes de montar.
AmbitoDeReposicao configuracaoAmbitoDoArranque() { return configuracaoAmbitoColhido; }

//  Só os campos do grupo rede voltam a fábrica, e só eles se escrevem no
//  ficheiro. Os dados não se tocam.
static void configuracaoReporApenasARede() {
  EstadoConfiguracao atual;
  EstadoConfiguracao fabrica;

  configuracaoAplicarFabrica(fabrica);
  configuracaoAplicarFabrica(atual);
  if (!configuracaoLerDoUtilizador(atual)) return;

  uint64_t daRede = 0;

  for (uint8_t i = 0; i < CONFIGURACAO_NUMERO_DE_PARAMETROS; i++) {
    const DescritorDeConfiguracao& d = CONFIGURACAO_PARAMETROS[i];
    if (d.grupo != GRUPO_REDE) continue;

    if (d.tipo == PARAMETRO_TEXTO) {
      configuracaoCopiarTexto(configuracaoTextoDoCampo(atual, d), d.tamanho,
                              configuracaoTextoDoCampoConst(fabrica, d));
    } else {
      configuracaoEscreverInteiroNoCampo(atual, d,
                                         configuracaoInteiroDoCampo(fabrica, d));
    }
    daRede |= (1ULL << i);
  }
  configuracaoGravarNoArranque(atual, daRede);
}

// ---------------------------------------------------------------------------
//  Botão de reposição
// ---------------------------------------------------------------------------
//  Três peças separadas de propósito: o leitor do gesto só sabe de pinos e de
//  tempo; a tabela traduz tempo em âmbito; o executor é o mesmo que a rota
//  /repor chama. Mudar a escada é mexer só na tabela.
//
//  >>> AQUI: o pino real, e se o botão é a massa ou a alimentação. <<<

static const int      CONFIGURACAO_PINO_DO_BOTAO      = -1;    // -1 = sem botão
static const bool     CONFIGURACAO_BOTAO_ATIVO_A_ZERO = true;
static const int64_t  CONFIGURACAO_AMOSTRAGEM_MS      = 100;
static const int64_t  CONFIGURACAO_JANELA_DE_CONFIRMACAO_MS = 8000;

//  Por ordem crescente. Escolhe-se o último cujo tempo já foi ultrapassado.
static const PatamarDoBotao CONFIGURACAO_PATAMARES[] = {
  {  3000, REPOR_REDE,         false },
  { 10000, REPOR_CONFIGURACAO, false },
  { 20000, REPOR_TUDO,         true  }
};

static const uint8_t CONFIGURACAO_NUMERO_DE_PATAMARES =
    (uint8_t)(sizeof(CONFIGURACAO_PATAMARES) / sizeof(CONFIGURACAO_PATAMARES[0]));

//  Instantes do agoraEmMs(). São interior desta tarefa — ninguém os lê de fora
//  —, logo não há leitura partida ao meio a acautelar.
static int64_t  configuracaoMillisDaPremida       = 0;
static bool     configuracaoBotaoEstavaPremido    = false;
static AmbitoDeReposicao configuracaoAmbitoPorConfirmar = REPOR_NADA;
static int64_t  configuracaoMillisDaConfirmacao   = 0;

static void configuracaoIniciarBotao() {
  if (CONFIGURACAO_PINO_DO_BOTAO < 0) return;
  pinMode(CONFIGURACAO_PINO_DO_BOTAO,
          CONFIGURACAO_BOTAO_ATIVO_A_ZERO ? INPUT_PULLUP : INPUT_PULLDOWN);
}

static bool configuracaoBotaoPremido() {
  if (CONFIGURACAO_PINO_DO_BOTAO < 0) return false;
  int nivel = digitalRead(CONFIGURACAO_PINO_DO_BOTAO);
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

//  >>> AQUI: enquanto o botão está premido, o ecrã devia dizer o que acontece
//      se se largar agora. Sem sinal, o gesto é adivinhação. <<<
static void configuracaoVigiarBotao() {
  const int64_t  agora    = agoraEmMs();
  const bool     premido  = configuracaoBotaoPremido();

  if (premido && !configuracaoBotaoEstavaPremido) {
    configuracaoMillisDaPremida = agora;
  }

  if (!premido && configuracaoBotaoEstavaPremido) {
    const int64_t duracao = agora - configuracaoMillisDaPremida;
    const PatamarDoBotao* patamar = configuracaoPatamarAtingido(duracao);

    if (patamar != nullptr) {
      const bool aConfirmar =
          (configuracaoAmbitoPorConfirmar == patamar->ambito) &&
          ((agora - configuracaoMillisDaConfirmacao) <
           CONFIGURACAO_JANELA_DE_CONFIRMACAO_MS);

      if (patamar->exigeConfirmacao && !aConfirmar) {
        //  Apagar anos de dados não pode ser um gesto único: repete-se.
        configuracaoAmbitoPorConfirmar = patamar->ambito;
        configuracaoMillisDaConfirmacao = agora;
      } else {
        configuracaoAmbitoPorConfirmar = REPOR_NADA;
        configuracaoRepor(patamar->ambito);
      }
    }
  }

  if (configuracaoAmbitoPorConfirmar != REPOR_NADA &&
      (agora - configuracaoMillisDaConfirmacao) >=
          CONFIGURACAO_JANELA_DE_CONFIRMACAO_MS) {
    configuracaoAmbitoPorConfirmar = REPOR_NADA;
  }

  configuracaoBotaoEstavaPremido = premido;
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void configuracaoTarefa(void* /*parametro*/) {
  EstadoConfiguracao config;

  //  Fábrica primeiro, para que o que se ler do ficheiro caia por cima campo a
  //  campo. NÃO se publica aqui: quem precisa da configuração espera pelo
  //  estaPublicada, e publicar valores provisórios só daria a impressão de que
  //  já há configuração quando ainda não há.
  configuracaoAplicarFabrica(config);

  //  A flash primeiro, com a tabela sã ou doente: o flashMontada diz às outras
  //  tarefas se podem tocar em ficheiros, e isso não depende desta tabela.
  EstadoArmazenamento flash = {};
  configuracaoEsperarPelaFlash(flash);
  config.flashMontada = (flash.montagem == MONTAGEM_FEITA ||
                         flash.montagem == MONTAGEM_FEITA_DEPOIS_DE_FORMATAR);

  const AmbitoDeReposicao ambito        = configuracaoAmbitoColhido;
  const int16_t           entradaDoente = configuracaoEntradaDoente();

  if (entradaDoente >= 0) {
    //  Engano de programação, não de utilizador: um deslocamento fora da
    //  estrutura corromperia memória alheia, e os outros enganos estragariam o
    //  ficheiro ao gravar. Melhor ficar de fábrica, sem tocar no ficheiro.
    configuracaoRegistar(LOG_FALHA, LOG_CONFIGURACAO_RECUSADA,
                         -1 - (int32_t)entradaDoente);
  } else if (config.flashMontada) {
    //  A reposição total já correu: foi o armazenamento a formatar, antes de
    //  montar. Se a formatação falhou, a reposição não aconteceu, e não se diz
    //  que foi executada.
    const bool reposicaoFalhou =
        (ambito == REPOR_TUDO) && flash.formatacaoDaReposicaoFalhou;

    if (ambito == REPOR_CONFIGURACAO) {
      armazenamentoApagarFicheiro(FICHEIRO_DE_CONFIGURACAO);
    } else if (ambito == REPOR_REDE) {
      configuracaoReporApenasARede();
    }

    if (ambito != REPOR_NADA && !reposicaoFalhou) {
      configuracaoRegistar(LOG_AVISO, LOG_REPOSICAO_EXECUTADA, (int32_t)ambito);
    }

    if (!configuracaoLerDoUtilizador(config)) {
      //  Sem ficheiro utilizável grava-se o de fábrica, para que a página o
      //  encontre já preenchido em vez de vazio.
      configuracaoRegistar(LOG_NOTA, LOG_CONFIGURACAO_DE_FABRICA, 0);
      configuracaoGravarNoArranque(config, 0);
    } else {
      //  Valores que a tabela recusa: ficam no ficheiro e não se resolvem
      //  sozinhos, por isso diz-se em todos os arranques.
      if (config.camposInvalidos > 0) {
        configuracaoRegistar(LOG_AVISO, LOG_CONFIGURACAO_INCOMPLETA,
                             (int32_t)config.camposInvalidos);
      }

      //  Chaves em falta: é um firmware novo a ler um ficheiro antigo.
      //  Acrescentam-se já, com o valor de fábrica que o estado já tem, e
      //  diz-se uma vez — no arranque seguinte já lá estão.
      if (config.camposEmFalta > 0 && configuracaoGravarNoArranque(config, 0)) {
        configuracaoRegistar(LOG_NOTA, LOG_CONFIGURACAO_ACRESCENTADA,
                             (int32_t)config.camposEmFalta);
      }
    }
  }

  //  Publica-se SEMPRE, por qualquer dos caminhos acima — incluindo a tabela
  //  doente e a flash que não montou, em que os valores são os de fábrica. É
  //  o estaPublicada que diz às outras tarefas que podem ler; o flashMontada
  //  diz só se podem tocar em ficheiros.
  config.estaPublicada = true;
  configuracaoPublicar(config);
  configuracaoIniciarBotao();

  for (;;) {
    configuracaoVigiarBotao();
    vTaskDelay(pdMS_TO_TICKS(CONFIGURACAO_AMOSTRAGEM_MS));
  }
}

// ---------------------------------------------------------------------------
//  Rotas — vivem aqui porque quem sabe dos parâmetros é esta caixa
// ---------------------------------------------------------------------------
//  Duas entradas na tabela do rotas.ino, com permissões diferentes:
//    ROTA_CONFIGURAR_LER   /api/config   inócua: local e série, comando "config"
//    ROTA_CONFIGURAR       /config       escrita: local, e série só em
//                                        desenvolvimento, comando "configurar"
//
//  A leitura aceita esquema=1 para juntar tudo o que a página precisa para
//  desenhar o formulário sozinha: tipos, limites, rótulos, ajudas, casas,
//  unidades e nomes das opções. Um parâmetro novo aparece lá sem se tocar no
//  HTML. Por omissão saem só os valores, que é o que se quer ler na consola.
//
//  No esquema, cada grupo é um objeto com o campo "rotulo" (texto) e um objeto
//  por parâmetro. Os rótulos e as ajudas têm acentos: são para a página. Pedir
//  o esquema pela consola mostra-os como a série os souber mostrar.

static const char* configuracaoNomeDoTipo(TipoDeParametro tipo) {
  switch (tipo) {
    case PARAMETRO_TEXTO:     return "texto";
    case PARAMETRO_INTEIRO:   return "inteiro";
    case PARAMETRO_BOOLEANO:  return "booleano";
    case PARAMETRO_ENUM:      return "opcao";
    case PARAMETRO_GRANDEZAS: return "grandezas";
  }
  return "?";
}

static bool configuracaoPediuEsquema(const PedidoDeRota& pedido) {
  for (uint8_t i = 0; i < pedido.numeroDeParametros; i++) {
    if (strcmp(pedido.parametros[i].nome, "esquema") == 0) return true;
  }
  return false;
}

void configuracaoRotaLer(const PedidoDeRota& pedido, Escritor& e) {
  //  "= {}" porque o ler() sai sem escrever nada enquanto a tranca for nula, e
  //  a estrutura ficava com lixo da pilha.
  EstadoConfiguracao c = {};
  configuracaoLer(c);

  const bool comEsquema = configuracaoPediuEsquema(pedido);

  for (uint8_t g = 0; g < CONFIGURACAO_NUMERO_DE_GRUPOS; g++) {
    e.abrirObjeto(e.contexto, CONFIGURACAO_NOMES_DOS_GRUPOS[g]);

    if (comEsquema) {
      e.campoTexto(e.contexto, CONFIGURACAO_CHAVE_DO_ROTULO,
                   CONFIGURACAO_ROTULOS_DOS_GRUPOS[g]);
    }

    for (uint8_t i = 0; i < CONFIGURACAO_NUMERO_DE_PARAMETROS; i++) {
      const DescritorDeConfiguracao& d = CONFIGURACAO_PARAMETROS[i];
      if (d.grupo != g) continue;

      if (comEsquema) e.abrirObjeto(e.contexto, d.chave);
      const char* nome = comEsquema ? "valor" : d.chave;

      //  O segredo nunca sai. Diz-se se existe, não qual é.
      if (d.segredo) {
        e.campoBooleano(e.contexto, comEsquema ? "definido" : d.chave,
                        configuracaoTextoDoCampoConst(c, d)[0] != '\0');
      } else {
        switch (d.tipo) {
          case PARAMETRO_TEXTO:
            e.campoTexto(e.contexto, nome, configuracaoTextoDoCampoConst(c, d));
            break;
          case PARAMETRO_INTEIRO:
            e.campoInteiro(e.contexto, nome,
                           (int64_t)configuracaoInteiroDoCampo(c, d));
            break;
          case PARAMETRO_BOOLEANO:
            e.campoBooleano(e.contexto, nome,
                            configuracaoInteiroDoCampo(c, d) != 0);
            break;
          case PARAMETRO_ENUM: {
            char opcao[CONFIGURACAO_TAMANHO_DA_OPCAO];
            if (configuracaoOpcaoDoEnum(d, configuracaoInteiroDoCampo(c, d),
                                        opcao, sizeof(opcao))) {
              e.campoTexto(e.contexto, nome, opcao);
            } else {
              e.campoAusente(e.contexto, nome);
            }
            break;
          }
          case PARAMETRO_GRANDEZAS:
            e.abrirLista(e.contexto, nome);
            //  Os resumos: a página casa-os com as chaves que conhece.
            for (uint8_t k = 0; k < c.numeroDeChavesDoEcra; k++) {
              e.campoInteiro(e.contexto, "", (int64_t)c.chavesDoEcra[k]);
            }
            e.fecharLista(e.contexto);
            break;
        }
      }

      if (comEsquema) {
        e.campoTexto(e.contexto, "tipo", configuracaoNomeDoTipo(d.tipo));
        e.campoTexto(e.contexto, "rotulo", d.rotulo);
        if (d.ajuda != nullptr) e.campoTexto(e.contexto, "ajuda", d.ajuda);
        e.campoBooleano(e.contexto, "segredo", d.segredo);

        if (d.tipo == PARAMETRO_ENUM) {
          e.campoTexto(e.contexto, "opcoes", d.opcoes);
          e.campoTexto(e.contexto, "rotulos_das_opcoes", d.rotulosDasOpcoes);
        } else {
          e.campoInteiro(e.contexto, "minimo", (int64_t)d.minimo);
          e.campoInteiro(e.contexto, "maximo", (int64_t)d.maximo);
        }

        //  No inteiro, como mostrar: o valor, o mínimo e o máximo dividem-se
        //  por 10^casas. O que se envia de volta é o inteiro.
        if (d.tipo == PARAMETRO_INTEIRO) {
          e.campoInteiro(e.contexto, "casas", (int64_t)d.casas);
          if (d.unidade != nullptr) e.campoTexto(e.contexto, "unidade", d.unidade);
        }

        //  No texto, se o vazio é aceite e que caracteres são — para a página
        //  poder avisar antes de enviar. A validação que conta é a de cá.
        if (d.tipo == PARAMETRO_TEXTO) {
          e.campoBooleano(e.contexto, "aceita_vazio",
                          (d.minimo == 0) || d.aceitaVazio);
          if (d.permitidos != nullptr) {
            e.campoTexto(e.contexto, "permitidos", d.permitidos);
          }
        }
        e.fecharObjeto(e.contexto);
      }
    }
    e.fecharObjeto(e.contexto);
  }
}

//  A página manda corpo JSON; a consola manda pares chave=valor. Os dois
//  acabam no mesmo validador — a consola é que é convertida antes.
void configuracaoRotaGravar(const PedidoDeRota& pedido, Escritor& e) {
  char erro[96];
  bool conseguiu = false;

  if (pedido.corpo != nullptr && pedido.tamanhoDoCorpo > 0) {
    conseguiu = configuracaoAplicar((const char*)pedido.corpo,
                                    pedido.tamanhoDoCorpo, erro, sizeof(erro));
  } else if (pedido.numeroDeParametros > 0) {
    JsonDocument documento;
    for (uint8_t i = 0; i < pedido.numeroDeParametros; i++) {
      documento[pedido.parametros[i].nome] = pedido.parametros[i].valor;
    }
    char texto[512];
    size_t n = serializeJson(documento, texto, sizeof(texto));
    conseguiu = configuracaoAplicar(texto, n, erro, sizeof(erro));
  } else {
    snprintf(erro, sizeof(erro), "nada para gravar");
  }

  if (!conseguiu) {
    e.erro(e.contexto, 400, erro);
    return;
  }

  //  Responde-se PRIMEIRO e reinicia-se depois: a tarefa reiniciar anuncia e
  //  espera um prazo, tempo mais que suficiente para a resposta sair.
  e.abrirObjeto(e.contexto, "config");
  e.campoBooleano(e.contexto, "gravado", true);
  e.campoTexto(e.contexto, "nota", "a reiniciar para aplicar");
  e.fecharObjeto(e.contexto);

  configuracaoPedirReinicio(REINICIO_POR_CONFIGURACAO);
}

// ---------------------------------------------------------------------------
//  Diagnóstico — o que esta tarefa mostra de si
// ---------------------------------------------------------------------------

//  Os segredos NUNCA saem daqui. Diz-se se existem, não quais são.
void configuracaoMostrar(Escritor& e) {
  diagnosticoDaTarefa(e, configuracaoHandle, PILHA_DA_CONFIGURACAO);

  EstadoConfiguracao c = {};
  configuracaoLer(c);
  escreverBooleano(e, "publicada", c.estaPublicada);
  escreverBooleano(e, "flash montada", c.flashMontada);
  escreverBooleano(e, "veio de fabrica", c.veioDeFabrica);
  escreverInteiro(e, "campos em falta", (int64_t)c.camposEmFalta);
  escreverInteiro(e, "campos invalidos", (int64_t)c.camposInvalidos);
  escreverTexto(e, "ap nome", c.nomeDoAp);
  escreverBooleano(e, "ap tem password", c.passwordDoAp[0] != '\0');
  escreverTexto(e, "sta nome",
                c.nomeDaRede[0] ? c.nomeDaRede : "(sem credenciais)");
  escreverBooleano(e, "sta tem password", c.passwordDaRede[0] != '\0');
  escreverTexto(e, "caminho ate a base",
                c.caminhoParaABase == BASE_PELO_AP ? "pelo AP" : "pela STA");
  //  Vazio quer dizer que o endereço não foi dado à mão e é a rede que o
  //  descobre — não que ainda falte descobri-lo.
  escreverTexto(e, "endereco da base",
                c.enderecoDaBase[0] ? c.enderecoDaBase : "(a rede descobre-o)");
  escreverBooleano(e, "tem chave base mostrador", c.chaveBaseMostrador[0] != '\0');
  escreverBooleano(e, "tem chave de tunel", c.chaveDoTunel[0] != '\0');
  escreverInteiro(e, "grandezas no ecra", (int64_t)c.numeroDeChavesDoEcra);
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  O texto que a logs mostra ao lado do valor cru. Registam-se no criar, mais
//  abaixo. São puros: só o valor, sem estados nem trancas, porque correm na
//  tarefa de quem pede a lista. Sem acentos, que isto sai pela série.

static void configuracaoTraduzirInvalidos(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%ld campos invalidos ficaram de fabrica", (long)valor);
}

static void configuracaoTraduzirAcrescentados(int32_t valor, char* destino,
                                              size_t tamanho) {
  snprintf(destino, tamanho, "%ld campos acrescentados ao ficheiro", (long)valor);
}

//  Zero é a recusa de uma gravação, e o nome do código já o diz. Negativo é a
//  tabela descritora com uma entrada doente: -1 é a primeira, -2 a segunda.
static void configuracaoTraduzirRecusa(int32_t valor, char* destino, size_t tamanho) {
  if (valor < 0) {
    snprintf(destino, tamanho, "tabela descritora doente na entrada %ld",
             (long)(-1 - valor));
  }
}

//  Os mesmos nomes que a rota /repor aceita.
static const char* configuracaoNomeDoAmbito(uint8_t ambito) {
  switch (ambito) {
    case REPOR_NADA:         return "nada";
    case REPOR_REDE:         return "rede";
    case REPOR_CONFIGURACAO: return "configuracao";
    case REPOR_TUDO:         return "total";
    default:                 return "?";
  }
}

static void configuracaoTraduzirAmbito(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s", configuracaoNomeDoAmbito((uint8_t)valor));
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void configuracaoCriar() {
  configuracaoEstado.iniciar();
  if (configuracaoTranca == nullptr) configuracaoTranca = xSemaphoreCreateMutex();

  logsRegistarTradutor(LOG_CONFIGURACAO_INCOMPLETA,   configuracaoTraduzirInvalidos);
  logsRegistarTradutor(LOG_CONFIGURACAO_ACRESCENTADA, configuracaoTraduzirAcrescentados);
  logsRegistarTradutor(LOG_CONFIGURACAO_RECUSADA,     configuracaoTraduzirRecusa);
  logsRegistarTradutor(LOG_REPOSICAO_PEDIDA,          configuracaoTraduzirAmbito);
  logsRegistarTradutor(LOG_REPOSICAO_EXECUTADA,       configuracaoTraduzirAmbito);

  //  Aqui e não na tarefa: o armazenamento nasce a seguir e precisa de saber
  //  logo se tem de formatar antes de montar.
  configuracaoAmbitoColhido = configuracaoColherMarca();

  xTaskCreatePinnedToCore(configuracaoTarefa, "configuracao", PILHA_DA_CONFIGURACAO,
                          nullptr, PRIORIDADE_DA_CONFIGURACAO, &configuracaoHandle,
                          NUCLEO_DA_CONFIGURACAO);
}
