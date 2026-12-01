// ============================================================================
//  erse_dados.h — Os dados da tarefa erse
//
//  A lista das linhas DADO da erse (ver a documentação geral, 65). Não leva
//  #pragma once: é incluída uma vez por cada geração.
//
//  OS PERÍODOS DO AGORA:
//    no ciclo diário     vazio, cheia ou ponta, pela folha tri-horária da
//    no ciclo semanal    região em cada um dos dois ciclos. Não dependem da
//                        opção do cliente nem do ciclo do contador: saem
//                        sempre os dois. É por eles que se acumula, e o
//                        histórico serve qualquer opção nos dois ciclos.
//    no ciclo em vigor   o do ciclo do contador (9006): um dos dois de cima.
//    na opção tarifária  o que se aplica ao cliente: a opção do tarifário
//                        atual do consumo (o dinheiro), no ciclo do contador
//                        (9006). No tri é o próprio período; no bi é vazio ou
//                        fora de vazio; no simples é simples.
//
//  Saem todos juntos ou não sai nenhum: sem a situação pronta, ficam sem
//  valor, e a situação diz o que falta. O da opção tarifária fica também sem
//  valor sem tarifário atual.
// ============================================================================

// ============================================================================
//  As opções
// ============================================================================

//  O que falta para a erse estar pronta. A ordem é a ordem em que se
//  verificam: diz-se a primeira que falhar, porque é a que tem de se resolver
//  primeiro.
//    sem região              a relogio ainda não publicou a região (3006)
//    mundo por apurar        o ciclo do contador (9006) ainda não tem valor
//    calendário desconhecido o ciclo do contador é desconhecido
//    região sem ramo         a tabela não tem a região
//    tabela inválida         o ramo da região está estragado
//    sem hora                a relogio ainda não tem hora
//
//  COMEÇA NO 1: uma ClassificacaoDoPeriodo lida com "= {}" não pode dizer
//  pronta.
OPCOES_LISTA(SituacaoDaErse,
             OPCAO_COM_VALOR(ERSE_PRONTA,                  1, "pronta",                  "Pronta"),
             OPCAO_COM_VALOR(ERSE_SEM_REGIAO,              2, "sem_regiao",              "À espera da região"),
             OPCAO_COM_VALOR(ERSE_MUNDO_POR_APURAR,        3, "mundo_por_apurar",        "Mundo por apurar"),
             OPCAO_COM_VALOR(ERSE_CALENDARIO_DESCONHECIDO, 4, "calendario_desconhecido", "Calendário do contador desconhecido"),
             OPCAO_COM_VALOR(ERSE_REGIAO_SEM_RAMO,         5, "regiao_sem_ramo",         "Região sem ramo na tabela"),
             OPCAO_COM_VALOR(ERSE_TABELA_INVALIDA,         6, "tabela_invalida",         "Tabela inválida"),
             OPCAO_COM_VALOR(ERSE_SEM_HORA,                7, "sem_hora",                "Sem hora"))

//  A opção contratada com o comercializador. O contador conta sempre em
//  tri-horário; a opção só muda o período que se aplica ao cliente.
OPCOES_LISTA(OpcaoTarifaria,
             OPCAO(OPCAO_SIMPLES,     "simples",     "Simples"),
             OPCAO(OPCAO_BI_HORARIA,  "bi_horaria",  "Bi-horária"),
             OPCAO(OPCAO_TRI_HORARIA, "tri_horaria", "Tri-horária"))

//  De onde vem a tabela em uso.
OPCOES_LISTA(OrigemDaTabela,
             OPCAO(TABELA_DO_CODIGO, "codigo", "Código do firmware"),
             OPCAO(TABELA_DA_FLASH,  "flash",  "Ficheiro na flash"))

//  O resultado da validação de uma tabela: válida, ou a primeira discrepância
//  encontrada. Todas vão para os logs, com o ramo e o quarto. Os dois últimos
//  só acontecem a um ficheiro na flash.
OPCOES_LISTA(ValidacaoDaTabela,
             OPCAO(TABELA_VALIDA,             "valida",             "Válida"),
             OPCAO(TABELA_CABECALHO_INVALIDO, "cabecalho_invalido", "JSON, versão ou cabeçalho inválidos"),
             OPCAO(TABELA_RAMO_EM_FALTA,      "ramo_em_falta",      "Ramo em falta"),
             OPCAO(TABELA_FOLHA_INVALIDA,     "folha_invalida",     "Folha inválida"),
             OPCAO(TABELA_BI_DIVERGE_DO_TRI,  "bi_diverge_do_tri",  "Os vazios do bi divergem do tri"),
             OPCAO(TABELA_ILEGIVEL,           "ilegivel",           "Ficheiro ilegível"),
             OPCAO(TABELA_GRANDE_DEMAIS,      "grande_demais",      "Ficheiro grande demais"))

// ============================================================================
//  Os períodos do agora
// ============================================================================

DADO(SituacaoDaErse, situacao, BLOCO_DA_ERSE + 1, 1, SEM_VALOR,
     .rotulo = "Situação", .leitura = CANAIS_DE_CONSULTA, .grupo = "periodos")

DADO(PeriodoHorario, periodoNoCicloDiario, BLOCO_DA_ERSE + 2, 1, SEM_VALOR,
     .rotulo = "Período no ciclo diário", .leitura = CANAIS_DE_CONSULTA, .grupo = "periodos")

DADO(PeriodoHorario, periodoNoCicloSemanal, BLOCO_DA_ERSE + 3, 1, SEM_VALOR,
     .rotulo = "Período no ciclo semanal", .leitura = CANAIS_DE_CONSULTA, .grupo = "periodos")

//  O período do tri no ciclo do contador (9006): o 10002 ou o 10003. É o que o
//  contador devia estar a mostrar agora, comparável de relance com o 11.
DADO(PeriodoHorario, periodoNoCicloEmVigor, BLOCO_DA_ERSE + 4, 1, SEM_VALOR,
     .rotulo = "Período no ciclo em vigor", .leitura = CANAIS_DE_CONSULTA, .grupo = "periodos")

//  O que interessa no dia a dia, e por isso o único que vai para o ecrã.
DADO(PeriodoHorario, periodoNaOpcaoTarifaria, BLOCO_DA_ERSE + 5, 1, SEM_VALOR,
     .rotulo = "Período horário em vigor", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "periodos")

//  O quarto de hora a que os períodos se referem. Os desvios das três regiões
//  são horas inteiras, e por isso as fronteiras dos quartos em UTC e em hora
//  legal coincidem.
DADO(int64_t, inicioDoQuartoEmUtc, BLOCO_DA_ERSE + 6, 1, SEM_VALOR,
     .rotulo = "Início do quarto de hora", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "periodos", .tempo = TEMPO_ISO_DE_UTC)

// ============================================================================
//  A opção tarifária
// ============================================================================
//  É da erse porque é ela que diz o período aplicável, mas não se configura:
//  é a opção do tarifário atual do consumo, que a erse lê do dinheiro a cada
//  passagem. Sem tarifário atual fica sem valor, e o período na opção também.
//  Muda sem reiniciar: os baldes da agregacao_energia não dependem dela.

DADO(OpcaoTarifaria, opcaoTarifaria, BLOCO_DA_ERSE + 7, 1, SEM_VALOR,
     .rotulo = "Opção tarifária", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "opcao_tarifaria")

// ============================================================================
//  A tabela
// ============================================================================
//  Decidida uma vez no arranque, antes da primeira publicação: a da flash, se
//  for válida e mais recente, ou a do código.

DADO(OrigemDaTabela, origemDaTabela, BLOCO_DA_ERSE + 8, 1, SEM_VALOR,
     .rotulo = "Tabela em uso", .leitura = CANAIS_DE_CONSULTA, .grupo = "tabela")

//  AAAAMMDDhhmm, do "v" da tabela em uso. Não é tempo: é um número de versão
//  que por acaso se escreve como data. Sem valor se não se conseguiu ler.
DADO(uint64_t, versaoDaTabela, BLOCO_DA_ERSE + 9, 1, SEM_VALOR,
     .rotulo = "Versão da tabela", .leitura = CANAIS_DE_CONSULTA, .grupo = "tabela")

//  Uma discrepância não para a classificação: diz-se e segue-se com o que há,
//  porque sem tabela o produto não funcionava.
DADO(ValidacaoDaTabela, validacaoDaTabela, BLOCO_DA_ERSE + 10, 1, SEM_VALOR,
     .rotulo = "Validação da tabela", .leitura = CANAIS_DE_CONSULTA, .grupo = "tabela")

// ============================================================================
//  A comparação com o contador
// ============================================================================
//  O período que a ERSE dá, no ciclo do contador, para o instante de uma
//  leitura do período do contador (11), contra o que o contador disse nela.
//  Só se compara uma leitura bem dentro do quarto de hora: nas transições o
//  contador chega atrasado, e isso não é um contador mal registado. O que se
//  quer apanhar é um contador com os períodos trocados.
//
//  Sem valor enquanto não houver comparação.

//  O nascimento da leitura comparada; pode ser negativo.
DADO(int64_t, ultimaLeituraComparadaEmMs, BLOCO_DA_ERSE + 11, 1, SEM_VALOR,
     .rotulo = "Última leitura comparada", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "comparacao", .tempo = TEMPO_IDADE)

DADO(PeriodoHorario, periodoDoContador, BLOCO_DA_ERSE + 12, 1, SEM_VALOR,
     .rotulo = "Período do contador", .leitura = CANAIS_DE_CONSULTA, .grupo = "comparacao")

DADO(PeriodoHorario, periodoDaErse, BLOCO_DA_ERSE + 13, 1, SEM_VALOR,
     .rotulo = "Período da ERSE", .leitura = CANAIS_DE_CONSULTA, .grupo = "comparacao")

DADO(bool, contadorDivergeDaErse, BLOCO_DA_ERSE + 14, 1, SEM_VALOR,
     .rotulo = "Contador diverge da ERSE", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "comparacao")

// ============================================================================
//  A tarefa
// ============================================================================
//  Os quatro dados que todas as tarefas têm (documentação geral, 65).

DADO(uint32_t, pilhaMinimaLivre, BLOCO_DA_ERSE + 15, 1, SEM_VALOR,
     .rotulo = "Pilha mínima livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "tarefa")

DADO(uint32_t, pilhaTotal, BLOCO_DA_ERSE + 16, 1, PILHA_DA_ERSE,
     .rotulo = "Pilha", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa")

DADO(int64_t, cadenciaMs, BLOCO_DA_ERSE + 17, 1, SEM_VALOR,
     .rotulo = "Cadência", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa", .tempo = TEMPO_DURACAO)

DADO(int64_t, estadoAtualizadoEmMs, BLOCO_DA_ERSE + 18, 1, SEM_VALOR,
     .rotulo = "Estado atualizado", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa",
     .tempo = TEMPO_IDADE)
