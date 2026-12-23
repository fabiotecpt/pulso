// ============================================================================
//  ota_dados.h — Os dados da tarefa ota
//
//  O ÚNICO sítio onde um dado da ota é declarado. Sem #pragma once: é incluído
//  uma vez por geração (documentação geral, 65). O que a ota faz e porquê:
//  documentação da ota, 17.
// ============================================================================

OPCOES_LISTA(SituacaoDaOta,
             OPCAO(OTA_PARADA,             "parada",             "Sem nada a fazer"),
             OPCAO(OTA_A_VERIFICAR,        "a_verificar",        "A verificar se há versão nova"),
             OPCAO(OTA_A_DESCARREGAR,      "a_descarregar",      "A descarregar a versão nova"),
             OPCAO(OTA_A_ESPERA_DA_HORA,   "a_espera_da_hora",   "Descarregada, à espera da hora de instalar"),
             OPCAO(OTA_A_ESPERA_DE_ORDEM,  "a_espera_de_ordem",  "Descarregada, à espera de ordem para instalar"),
             OPCAO(OTA_A_RECEBER,          "a_receber",          "A receber um firmware carregado"),
             OPCAO(OTA_A_CONFIRMAR,        "a_confirmar",        "Versão nova a confirmar"),
             OPCAO(OTA_A_REINICIAR,        "a_reiniciar",        "A reiniciar para instalar"),
             OPCAO(OTA_A_REVERTER,         "a_reverter",         "A reiniciar antes da confirmação: volta à versão anterior"))

//  O desfecho da última verificação, com a descarga, ou de um carregamento.
OPCOES_LISTA(ResultadoDaOta,
             OPCAO(OTA_SEM_NOVIDADE,       "sem_novidade",       "Sem versão nova"),
             OPCAO(OTA_VERSAO_NOVA,        "versao_nova",        "Versão nova descarregada"),
             OPCAO(OTA_SEM_REDE,           "sem_rede",           "Sem rede de casa (STA)"),
             OPCAO(OTA_SEM_HORA,           "sem_hora",           "Sem hora"),
             OPCAO(OTA_ERRO_NA_LIGACAO,    "erro_na_ligacao",    "A ligação ao servidor falhou"),
             OPCAO(OTA_ERRO_HTTP,          "erro_http",          "O servidor respondeu com erro"),
             OPCAO(OTA_MANIFESTO_ILEGIVEL, "manifesto_ilegivel", "O manifesto não se lê"),
             OPCAO(OTA_VERSAO_RECUSADA,    "versao_recusada",    "Versão posta de parte: falhou três vezes"),
             OPCAO(OTA_IMAGEM_NAO_CABE,    "imagem_nao_cabe",    "A imagem não cabe na partição"),
             OPCAO(OTA_IMAGEM_INVALIDA,    "imagem_invalida",    "Não é um firmware do Mostrador para este chip"),
             OPCAO(OTA_VERSAO_DIFERENTE,   "versao_diferente",   "A imagem não é da versão do manifesto"),
             OPCAO(OTA_SHA_ERRADO,         "sha_errado",         "O SHA-256 não bate com o manifesto"),
             OPCAO(OTA_DESCARGA_CORTADA,   "descarga_cortada",   "A descarga parou a meio"),
             OPCAO(OTA_ESCRITA_FALHOU,     "escrita_falhou",     "A escrita na partição falhou"),
             OPCAO(OTA_SEM_MEMORIA,        "sem_memoria",        "Sem memória"),
             OPCAO(OTA_OCUPADA,            "ocupada",            "Já há uma atualização em curso"))

//  O estado de uma partição de aplicação, como o gestor de arranque o tem.
OPCOES_LISTA(EstadoDaImagem,
             OPCAO(IMAGEM_NOVA,            "nova",               "Nova, ainda não arrancou"),
             OPCAO(IMAGEM_POR_CONFIRMAR,   "por_confirmar",      "Por confirmar"),
             OPCAO(IMAGEM_VALIDA,          "valida",             "Válida"),
             OPCAO(IMAGEM_INVALIDA,        "invalida",           "Inválida"),
             OPCAO(IMAGEM_ABORTADA,        "abortada",           "Abortada: reiniciou sem ser confirmada"),
             OPCAO(IMAGEM_SEM_ESTADO,      "sem_estado",         "Sem estado: nunca arrancou pela ota"),
             OPCAO(IMAGEM_VAZIA,           "vazia",              "Sem imagem válida"))

OPCOES_LISTA(OrigemDaImagem,
             OPCAO(ORIGEM_POR_CABO,        "cabo",               "Gravada por cabo (USB)"),
             OPCAO(ORIGEM_PELA_INTERNET,   "internet",           "Pela internet"),
             OPCAO(ORIGEM_CARREGADA,       "carregada",          "Carregada à mão"))

//  Os critérios para confirmar uma versão nova, pela ordem em que se olham:
//  documentação da ota, 17.
OPCOES_LISTA(CriterioDaConfirmacao,
             OPCAO(CRITERIO_PRIMEIRAS_GRAVACOES, "primeiras_gravacoes", "Sem gravações válidas"),
             OPCAO(CRITERIO_HORA,          "hora",               "Sem hora"),
             OPCAO(CRITERIO_FLASH,         "flash",              "Flash por montar"),
             OPCAO(CRITERIO_SERVIDOR,      "servidor",           "Servidor local fora do ar"),
             OPCAO(CRITERIO_MUNDO,         "mundo",              "Mundo por apurar"),
             OPCAO(CRITERIO_BASE,          "base",               "Base sem leituras válidas"),
             OPCAO(CRITERIO_TAREFAS,       "tarefas",            "Tarefa parada"))

// ============================================================================
//  Os parâmetros
// ============================================================================

DADO(uint8_t, horaDaInstalacao, BLOCO_DA_OTA + 1, 1, 20,
     .rotulo = "Hora da instalação", .restricao = intervalo(0, 23),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "atualizacoes",
     .ajuda = "Hora legal em que uma versão já descarregada se instala, se a instalação automática estiver ligada.",
     .semReinicio = true)

//  O manifesto: {"version": "0.0.2", "url": "https://…/firmware….bin",
//  "sha256": "…"}.
DADO(Texto, enderecoDasAtualizacoes, BLOCO_DA_OTA + 2, 127,
     "https://raw.githubusercontent.com/fabiojdsoliveira/OTA_tests/main/emi_e_redes/mostrador/version.json",
     .rotulo = "Endereço das atualizações", .restricao = comprimento(9, 127) + prefixo("https://"),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "atualizacoes",
     .ajuda = "O manifesto em JSON, com a versão, o endereço da imagem e o SHA-256 dela.")

DADO(bool, verificacaoAutomatica, BLOCO_DA_OTA + 3, 1, true,
     .rotulo = "Verificação automática",
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "atualizacoes",
     .ajuda = "Uma vez por dia, procura e descarrega a versão nova.",
     .semReinicio = true)

DADO(bool, instalacaoAutomatica, BLOCO_DA_OTA + 4, 1, true,
     .rotulo = "Instalação automática",
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "atualizacoes",
     .ajuda = "Instala a versão descarregada na hora da instalação. Só tem efeito com a verificação automática ligada.",
     .semReinicio = true)

// ============================================================================
//  A verificação
// ============================================================================

//  A hora UTC do dia em que este produto verifica, tirada do MAC: espalha a
//  frota pelo dia inteiro.
DADO(int64_t, horaUtcDaVerificacaoMs, BLOCO_DA_OTA + 5, 1, SEM_VALOR,
     .rotulo = "Hora UTC da verificação", .leitura = CANAIS_DE_CONSULTA, .grupo = "verificacao",
     .tempo = TEMPO_DURACAO)

DADO(SituacaoDaOta, situacaoDaOta, BLOCO_DA_OTA + 6, 1, OTA_PARADA,
     .rotulo = "Situação", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "verificacao")

//  Sem valor com a verificação automática desligada, ou sem hora.
DADO(int64_t, proximaVerificacaoEmMs, BLOCO_DA_OTA + 7, 1, SEM_VALOR,
     .rotulo = "Próxima verificação", .leitura = CANAIS_DE_CONSULTA, .grupo = "verificacao",
     .tempo = TEMPO_ISO)

DADO(int64_t, ultimaVerificacaoEmMs, BLOCO_DA_OTA + 8, 1, SEM_VALOR,
     .rotulo = "Última verificação", .leitura = CANAIS_DE_CONSULTA, .grupo = "verificacao",
     .tempo = TEMPO_ISO)

DADO(ResultadoDaOta, resultadoDaUltimaVerificacao, BLOCO_DA_OTA + 9, 1, SEM_VALOR,
     .rotulo = "Resultado da última verificação", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "verificacao")

//  O código HTTP do servidor, ou o negativo do HTTPClient.
DADO(int32_t, codigoDaUltimaVerificacao, BLOCO_DA_OTA + 10, 1, SEM_VALOR,
     .rotulo = "Código da última verificação", .leitura = CANAIS_DE_CONSULTA, .grupo = "verificacao")

// ============================================================================
//  A versão nova
// ============================================================================

//  Sem valor: não há versão nova. Com valor: a versão descarregada, que o
//  ecrã anuncia.
DADO(Texto, versaoDisponivel, BLOCO_DA_OTA + 11, 23, SEM_VALOR,
     .rotulo = "Versão disponível", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "versao nova")

DADO(uint32_t, tamanhoDaVersaoDisponivel, BLOCO_DA_OTA + 12, 1, SEM_VALOR,
     .rotulo = "Tamanho da versão disponível", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "versao nova")

//  Sem valor se não houver instalação marcada (desligada, ou à espera de
//  ordem).
DADO(int64_t, instalacaoMarcadaParaEmMs, BLOCO_DA_OTA + 13, 1, SEM_VALOR,
     .rotulo = "Instalação marcada para", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "versao nova",
     .tempo = TEMPO_ISO)

//  O progresso da descarga ou do carregamento em curso.
DADO(uint32_t, bytesGravados, BLOCO_DA_OTA + 14, 1, SEM_VALOR,
     .rotulo = "Bytes gravados", .unidade = "B", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "versao nova")

// ============================================================================
//  As partições
// ============================================================================

DADO(Texto, particaoEmExecucao, BLOCO_DA_OTA + 15, 15, SEM_VALOR,
     .rotulo = "Partição em execução", .leitura = CANAIS_DE_CONSULTA, .grupo = "particoes")

//  A versão deste firmware, ao lado da versaoNaOutraParticao. Não muda em
//  execução: é o valor de fábrica, como o versaoDoFirmware da sistema.
DADO(Texto, versaoEmExecucao, BLOCO_DA_OTA + 16, 23, VERSAO_DO_FIRMWARE,
     .rotulo = "Versão em execução", .leitura = CANAIS_DE_CONSULTA, .grupo = "particoes")

DADO(EstadoDaImagem, estadoDaImagem, BLOCO_DA_OTA + 17, 1, SEM_VALOR,
     .rotulo = "Estado da imagem em execução", .leitura = CANAIS_DE_CONSULTA, .grupo = "particoes")

DADO(OrigemDaImagem, origemDaImagem, BLOCO_DA_OTA + 18, 1, SEM_VALOR,
     .rotulo = "Origem da imagem em execução", .leitura = CANAIS_DE_CONSULTA, .grupo = "particoes")

//  Só quando a confirmação foi deste arranque.
DADO(int64_t, imagemConfirmadaEmMs, BLOCO_DA_OTA + 19, 1, SEM_VALOR,
     .rotulo = "Imagem confirmada", .leitura = CANAIS_DE_CONSULTA, .grupo = "particoes",
     .tempo = TEMPO_ISO)

//  O prazo da confirmação: depois dele, volta-se à versão anterior.
DADO(int64_t, confirmacaoAteEmMs, BLOCO_DA_OTA + 20, 1, SEM_VALOR,
     .rotulo = "Confirmação até", .leitura = CANAIS_DE_CONSULTA, .grupo = "particoes",
     .tempo = TEMPO_IDADE)

//  O primeiro critério em falta, enquanto a imagem está por confirmar.
DADO(CriterioDaConfirmacao, criterioEmFalta, BLOCO_DA_OTA + 21, 1, SEM_VALOR,
     .rotulo = "Critério em falta", .leitura = CANAIS_DE_CONSULTA, .grupo = "particoes")

DADO(Texto, versaoNaOutraParticao, BLOCO_DA_OTA + 22, 23, SEM_VALOR,
     .rotulo = "Versão na outra partição", .leitura = CANAIS_DE_CONSULTA, .grupo = "particoes")

DADO(EstadoDaImagem, estadoDaOutraParticao, BLOCO_DA_OTA + 23, 1, SEM_VALOR,
     .rotulo = "Estado da outra partição", .leitura = CANAIS_DE_CONSULTA, .grupo = "particoes")

//  De onde veio a imagem da outra partição (ota.json), anotada na descarga,
//  no carregamento e na instalação; sem registo dela, por cabo.
DADO(OrigemDaImagem, origemDaOutraParticao, BLOCO_DA_OTA + 24, 1, SEM_VALOR,
     .rotulo = "Origem da outra partição", .leitura = CANAIS_DE_CONSULTA, .grupo = "particoes")

DADO(uint32_t, espacoParaImagem, BLOCO_DA_OTA + 25, 1, SEM_VALOR,
     .rotulo = "Espaço para uma imagem", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "particoes")

//  A última versão que falhou ao confirmar, e quantas vezes (ota.json).
DADO(Texto, versaoQueFalhou, BLOCO_DA_OTA + 26, 23, SEM_VALOR,
     .rotulo = "Versão que falhou", .leitura = CANAIS_DE_CONSULTA, .grupo = "particoes")

DADO(uint8_t, falhasDaVersao, BLOCO_DA_OTA + 27, 1, SEM_VALOR,
     .rotulo = "Falhas dessa versão", .leitura = CANAIS_DE_CONSULTA, .grupo = "particoes")

// ============================================================================
//  A tarefa
// ============================================================================
//  Os quatro dados que todas as tarefas têm (documentação geral, 65).

DADO(uint32_t, pilhaMinimaLivre, BLOCO_DA_OTA + 28, 1, SEM_VALOR,
     .rotulo = "Pilha mínima livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "tarefa")

DADO(uint32_t, pilhaTotal, BLOCO_DA_OTA + 29, 1, PILHA_DA_OTA,
     .rotulo = "Pilha", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa")

DADO(int64_t, cadenciaMs, BLOCO_DA_OTA + 30, 1, SEM_VALOR,
     .rotulo = "Cadência", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa", .tempo = TEMPO_DURACAO)

DADO(int64_t, estadoAtualizadoEmMs, BLOCO_DA_OTA + 31, 1, SEM_VALOR,
     .rotulo = "Estado atualizado", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa",
     .tempo = TEMPO_IDADE)
