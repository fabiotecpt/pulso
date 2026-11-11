// ============================================================================
//  logs_dados.h — Os dados da tarefa logs
//
//  A lista das linhas DADO da logs (ver a documentação geral, 65). Não leva
//  #pragma once: é incluída uma vez por cada geração.
//
//  OS LOGS em três perguntas: estão a ir para a flash (os ficheiros)? O que
//  ainda só está em RAM (o anel)? E como têm corrido as gravações?
// ============================================================================

//  O que se faz com os logs. As duas primeiras não mudam até ao reinício
//  seguinte: sem flash, os logs ficam só no anel e perdem-se no reinício.
OPCOES_LISTA(SituacaoDosLogs,
             OPCAO(LOGS_A_ESPERA_DA_FLASH, "a_espera_da_flash", "À espera da flash"),
             OPCAO(LOGS_SO_NO_ANEL,        "so_no_anel",        "Sem flash: só no anel, até reiniciar"),
             OPCAO(LOGS_A_GRAVAR,          "a_gravar",          "A gravar"),
             OPCAO(LOGS_GRAVACAO_FALHOU,   "gravacao_falhou",   "A última gravação falhou"))

// ============================================================================
//  Os ficheiros
// ============================================================================
//  Dezasseis de dezasseis quilobytes, "/logs-NNNNNN.bin", que rodam por
//  tamanho: quando nasce o décimo sétimo, sai o mais antigo. Sem valor
//  enquanto a flash não estiver montada, ou sem ficheiros.

DADO(SituacaoDosLogs, situacaoDosLogs, BLOCO_DOS_LOGS + 1, 1, LOGS_A_ESPERA_DA_FLASH,
     .rotulo = "Situação", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiros")

//  O número do arranque, contado nos próprios ficheiros: a sessão do último
//  registo gravado, mais um. Ao contrário dos arranques do sistema, que vivem
//  na memória RTC, sobrevive à falta de energia.
DADO(uint32_t, sessaoAtual, BLOCO_DOS_LOGS + 2, 1, SEM_VALOR,
     .rotulo = "Sessão", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiros")

DADO(uint32_t, ficheiroEmCurso, BLOCO_DOS_LOGS + 3, 1, SEM_VALOR,
     .rotulo = "Ficheiro em curso", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiros")

DADO(uint16_t, registosNoFicheiroEmCurso, BLOCO_DOS_LOGS + 4, 1, SEM_VALOR,
     .rotulo = "Registos no ficheiro em curso", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ficheiros")

DADO(uint32_t, ficheiroMaisAntigo, BLOCO_DOS_LOGS + 5, 1, SEM_VALOR,
     .rotulo = "Ficheiro mais antigo", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiros")

// ============================================================================
//  O anel
// ============================================================================
//  As últimas entradas, em RAM, já carimbadas e fundidas. É de lá que se
//  grava, e é lá que estão as que ainda não chegaram à flash.

//  As repetições fundidas contam como uma.
DADO(uint32_t, entradasDesdeOArranque, BLOCO_DOS_LOGS + 6, 1, 0,
     .rotulo = "Entradas desde o arranque", .leitura = CANAIS_DE_CONSULTA, .grupo = "anel")

DADO(uint16_t, entradasNoAnel, BLOCO_DOS_LOGS + 7, 1, 0,
     .rotulo = "Entradas no anel", .leitura = CANAIS_DE_CONSULTA, .grupo = "anel")

DADO(uint32_t, entradasPorGravar, BLOCO_DOS_LOGS + 8, 1, 0,
     .rotulo = "Entradas por gravar", .leitura = CANAIS_DE_CONSULTA, .grupo = "anel")

//  O que o sistema pergunta antes de reiniciar: a fila vazia e o anel todo
//  nos ficheiros. Sem flash, verdadeiro: não há onde salvar.
DADO(bool, jaSalvou, BLOCO_DOS_LOGS + 9, 1, SEM_VALOR,
     .rotulo = "Já salvou", .leitura = CANAIS_DE_CONSULTA, .grupo = "anel")

//  Mensagens que não couberam na fila, numa rajada. Cada episódio vai ao log.
DADO(uint32_t, mensagensDescartadas, BLOCO_DOS_LOGS + 10, 1, 0,
     .rotulo = "Mensagens descartadas", .leitura = CANAIS_DE_CONSULTA, .grupo = "anel")

// ============================================================================
//  A gravação
// ============================================================================
//  A FALHA e o EVENTO gravam-se logo; o resto de 30 em 30 minutos, mais cedo
//  se o anel estiver a encher, e antes de reiniciar.

DADO(int64_t, ultimaGravacaoEmMs, BLOCO_DOS_LOGS + 11, 1, SEM_VALOR,
     .rotulo = "Última gravação", .leitura = CANAIS_DE_CONSULTA, .grupo = "gravacao",
     .tempo = TEMPO_IDADE)

//  A da cadência normal; uma FALHA, um EVENTO ou o anel a encher adiantam-na.
DADO(int64_t, proximaGravacaoEmMs, BLOCO_DOS_LOGS + 12, 1, SEM_VALOR,
     .rotulo = "Próxima gravação", .leitura = CANAIS_DE_CONSULTA, .grupo = "gravacao",
     .tempo = TEMPO_IDADE)

DADO(uint32_t, gravacoesFeitas, BLOCO_DOS_LOGS + 13, 1, 0,
     .rotulo = "Gravações feitas", .leitura = CANAIS_DE_CONSULTA, .grupo = "gravacao")

DADO(uint32_t, gravacoesFalhadas, BLOCO_DOS_LOGS + 14, 1, 0,
     .rotulo = "Gravações falhadas", .leitura = CANAIS_DE_CONSULTA, .grupo = "gravacao")

//  Entradas que saíram do anel antes de chegarem à flash.
DADO(uint32_t, entradasNaoGravadas, BLOCO_DOS_LOGS + 15, 1, 0,
     .rotulo = "Entradas não gravadas", .leitura = CANAIS_DE_CONSULTA, .grupo = "gravacao")

// ============================================================================
//  A tarefa
// ============================================================================
//  Os quatro dados que todas as tarefas têm (documentação geral, 65). A cadência é a
//  espera máxima pela fila.

DADO(uint32_t, pilhaMinimaLivre, BLOCO_DOS_LOGS + 16, 1, SEM_VALOR,
     .rotulo = "Pilha mínima livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "tarefa")

DADO(uint32_t, pilhaTotal, BLOCO_DOS_LOGS + 17, 1, PILHA_DOS_LOGS,
     .rotulo = "Pilha", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa")

DADO(int64_t, cadenciaMs, BLOCO_DOS_LOGS + 18, 1, SEM_VALOR,
     .rotulo = "Cadência", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa", .tempo = TEMPO_DURACAO)

DADO(int64_t, estadoAtualizadoEmMs, BLOCO_DOS_LOGS + 19, 1, SEM_VALOR,
     .rotulo = "Estado atualizado", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa",
     .tempo = TEMPO_IDADE)
