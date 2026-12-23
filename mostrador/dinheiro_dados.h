// ============================================================================
//  dinheiro_dados.h — Os dados da tarefa dinheiro
//
//  O ÚNICO sítio onde um dado do dinheiro é declarado.
//
//  NÃO LEVA #pragma once: é incluído várias vezes, pelo gerar_estado.h, pelo
//  gerar_tabela.h e pelo dados.h, com a macro DADO definida de cada vez de
//  forma diferente.
//
//  UM BLOCO (vocabulario.h)
//    21000 a 21099   a situação, os tarifários, o consumo e o excedente por
//                    hora, a passagem, os parâmetros (de 21040) e os quatro
//                    comuns (21196 a 21199)
//    21100 a 21102   o mês até hoje: o par atual
//    21200 a 21205   a estimativa do mês: o par atual e as três diferenças
//
//  NO DINHEIRO, o consumo é o dinheiro da energia importada, e o excedente o
//  da exportada (já sem o IVA dele).
//
//  OS EUROS em cêntimos, num int32; o consumo e o excedente por hora em
//  milésimos de €/h, para o ecrã e a página escreverem "< 0,01 €/h" em vez de um zero
//  que não é zero. As contas fazem-se em 1e-11 € (contas_do_dinheiro.h) e só
//  no fim se arredonda.
//
//  OS TARIFÁRIOS NÃO SÃO DADOS: vivem nos dois ficheiros do dinheiro
//  (FICHEIRO_DOS_TARIFARIOS_LOCAIS e _REMOTOS), que a página lê pelo
//  /api/descarregar e grava pela rota do dinheiro. Aqui fica só o que o ecrã
//  precisa e o que diz como está a tarefa.
// ============================================================================

// ============================================================================
//  As opções
// ============================================================================

//  O que a tarefa está a fazer, pela ordem em que se espera:
//    à espera da flash     a montagem ainda não está decidida
//    à espera da energia   o mundo por apurar, ou o mês da fatura ainda sem
//                          valor na agregacao_energia
//    sem tarifário atual   sem o atual do consumo, não há par atual
//    em regime             a fazer as contas
OPCOES_LISTA(SituacaoDoDinheiro,
             OPCAO(DINHEIRO_A_ESPERA_DA_FLASH,   "a_espera_da_flash",   "À espera da flash"),
             OPCAO(DINHEIRO_A_ESPERA_DA_ENERGIA, "a_espera_da_energia", "À espera da energia"),
             OPCAO(DINHEIRO_SEM_TARIFARIO_ATUAL, "sem_tarifario_atual", "Sem tarifário atual"),
             OPCAO(DINHEIRO_EM_REGIME,           "em_regime",           "Em regime"))

//  Como ficou a leitura de um ficheiro dos tarifários. O motivo de uma
//  recusa vai para o log.
OPCOES_LISTA(ValidacaoDosTarifarios,
             OPCAO(TARIFARIOS_SEM_FICHEIRO, "sem_ficheiro", "Sem ficheiro"),
             OPCAO(TARIFARIOS_VALIDOS,      "validos",      "Válidos"),
             OPCAO(TARIFARIOS_INVALIDOS,    "invalidos",    "Inválidos"))

//  O que os Custos avaliam por omissão: as combinações do consumo com a
//  injeção, só o consumo ou só a injeção. Sem exportação é sempre o consumo.
OPCOES_LISTA(AvaliacaoDosCustos,
             OPCAO(AVALIACAO_COMBINADA, "combinado", "Combinações"),
             OPCAO(AVALIACAO_CONSUMO,   "consumo",   "Energia consumida"),
             OPCAO(AVALIACAO_INJECAO,   "injecao",   "Energia injetada"))

// ============================================================================
//  A situação e os tarifários
// ============================================================================

DADO(SituacaoDoDinheiro, situacao, BLOCO_DO_DINHEIRO + 1, 1, DINHEIRO_A_ESPERA_DA_FLASH,
     .rotulo = "Situação", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "situacao")

DADO(ValidacaoDosTarifarios, validacaoDoFicheiroLocal, BLOCO_DO_DINHEIRO + 2, 1, SEM_VALOR,
     .rotulo = "Ficheiro dos tarifários locais", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarifarios")

DADO(ValidacaoDosTarifarios, validacaoDoFicheiroRemoto, BLOCO_DO_DINHEIRO + 3, 1, SEM_VALOR,
     .rotulo = "Ficheiro dos tarifários remotos", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarifarios")

DADO(uint8_t, tarifariosLocais, BLOCO_DO_DINHEIRO + 4, 1, SEM_VALOR,
     .rotulo = "Tarifários locais", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarifarios")

//  Os da região do Mostrador (3006); os outros deitam-se fora.
DADO(uint8_t, tarifariosRemotosAceites, BLOCO_DO_DINHEIRO + 5, 1, SEM_VALOR,
     .rotulo = "Tarifários remotos aceites", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarifarios")

DADO(uint8_t, tarifariosRemotosDeOutraRegiao, BLOCO_DO_DINHEIRO + 6, 1, SEM_VALOR,
     .rotulo = "Tarifários remotos de outra região", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarifarios")

//  As partes indexadas, locais e remotas: ainda não se calculam, e ficam fora
//  da comparação sem estragar o ficheiro.
DADO(uint8_t, partesIndexadas, BLOCO_DO_DINHEIRO + 7, 1, SEM_VALOR,
     .rotulo = "Partes indexadas, fora da comparação", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarifarios")

//  Os atuais, do contrato do cliente. Sem eles, sem valor.
DADO(Texto, nomeDoAtualDoConsumo, BLOCO_DO_DINHEIRO + 8, 64, SEM_VALOR,
     .rotulo = "Tarifário atual do consumo", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "tarifarios")

DADO(Texto, nomeDoAtualDoExcedente, BLOCO_DO_DINHEIRO + 9, 64, SEM_VALOR,
     .rotulo = "Tarifário atual do excedente", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "tarifarios",
     .existeSe = MONO | TRI | CEXP | HAN0 | HAN1)

//  Um aviso, e não um erro: a potência do atual do consumo não é a contratada
//  no contador (9004). O cliente pode pagar outra, mas o contrato e o contador
//  não dizem o mesmo. Sem atual do consumo, ou sem o mundo, sem valor.
DADO(bool, potenciaDoAtualDifereDaContratada, BLOCO_DO_DINHEIRO + 10, 1, SEM_VALOR,
     .rotulo = "Potência do tarifário atual diferente da contratada",
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "tarifarios")

// ============================================================================
//  Por hora
// ============================================================================
//  A potência ativa (1001, e 1002 a 1004 por fase) × o preço da energia do
//  atual do consumo no período em vigor (10004), com o IVA: a taxa reduzida
//  quando o tarifário tem IVA diferenciado e a estimativa da fatura (ou, sem
//  ela, o mês até hoje) fica dentro do limite; a normal, no resto. Só a
//  energia: a potência e as taxas não dependem do que se gasta agora.
//  Enquanto a casa injeta, o consumo fica sem valor e o excedente tem-no, e
//  ao contrário enquanto consome.

DADO(int32_t, consumoPorHora, BLOCO_DO_DINHEIRO + 20, 1, SEM_VALOR,
     .rotulo = "Consumo por hora", .unidade = "€/h", .decimais = 3,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "por_hora")

DADO(int32_t, consumoPorHoraL1, BLOCO_DO_DINHEIRO + 21, 1, SEM_VALOR,
     .rotulo = "Consumo por hora (L1)", .unidade = "€/h", .decimais = 3,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "por_hora",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(int32_t, consumoPorHoraL2, BLOCO_DO_DINHEIRO + 22, 1, SEM_VALOR,
     .rotulo = "Consumo por hora (L2)", .unidade = "€/h", .decimais = 3,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "por_hora",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(int32_t, consumoPorHoraL3, BLOCO_DO_DINHEIRO + 23, 1, SEM_VALOR,
     .rotulo = "Consumo por hora (L3)", .unidade = "€/h", .decimais = 3,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "por_hora",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

//  O que a energia injetada agora rende com o atual do excedente, já sem o
//  IVA dele (a base menos o IVA). Positivo. Só do total: o excedente que se paga é o
//  saldo do total, e não o de cada fase.
DADO(int32_t, excedentePorHora, BLOCO_DO_DINHEIRO + 24, 1, SEM_VALOR,
     .rotulo = "Excedente por hora", .unidade = "€/h", .decimais = 3,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "por_hora",
     .existeSe = MONO | TRI | CEXP | HAN0 | HAN1)

// ============================================================================
//  A passagem
// ============================================================================
//  O tempo de processador das contas de minuto a minuto (os dois períodos,
//  todos os tarifários e as combinações), pelo contador da tarefa no
//  FreeRTOS, como na agregacao_energia: para confirmar que não tiram tempo a
//  ninguém.

DADO(uint32_t, duracaoDasContas, BLOCO_DO_DINHEIRO + 30, 1, SEM_VALOR,
     .rotulo = "Duração das últimas contas", .unidade = "µs", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "passagem")

DADO(uint32_t, duracaoMaximaDasContas, BLOCO_DO_DINHEIRO + 31, 1, SEM_VALOR,
     .rotulo = "Duração máxima das contas", .unidade = "µs", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "passagem")

// ============================================================================
//  Os parâmetros
// ============================================================================
//  A página abre os Custos nesta avaliação, e o aviso de uma alternativa
//  melhor usa a diferença dela (21203 a 21205). Muda-se sem reiniciar: só a
//  página e o aviso a leem, e a tarefa não guarda nada que dependa dela.

DADO(AvaliacaoDosCustos, avaliacaoCustos, BLOCO_DO_DINHEIRO + 40, 1, AVALIACAO_COMBINADA,
     .rotulo = "Avaliação dos custos",
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "custos",
     .ajuda = "O que os Custos comparam ao abrir: as combinações do consumo com a injeção, só a energia "
              "consumida ou só a injetada. Sem exportação, é sempre a consumida.",
     .semReinicio = true)

// ============================================================================
//  Os dois períodos
// ============================================================================
//  O par atual, nos dois: o atual do consumo, no ciclo do contador (9006), o
//  atual do excedente, e o total (o consumo menos o excedente: negativo é a
//  receber). Sem o atual do consumo, o consumo e o total ficam sem valor; sem
//  o atual do excedente, ou sem exportação no contador, o excedente.
//
//  As três diferenças, só na estimativa: no princípio do mês o mês até hoje
//  ainda muda muito, e no fim já se aproxima da estimativa. Cada uma é o que o
//  cliente ganha com a melhor alternativa, sempre positiva, e fica sem valor
//  quando não há nenhuma que ganhe mais de um cêntimo:
//    só o consumo    o consumo do atual menos o do consumo mais barato
//    só o excedente  o excedente que mais rende menos o do atual
//    combinado       o total do atual menos o da combinação de menor total,
//                    qualquer consumo com qualquer excedente (só com exportação)
//  Um tarifário condicionado entra como os outros: a página diz a condição.
//  Qual é a alternativa vê-se na página.

#ifndef DIN_PAR_ATUAL
#define DIN_EXCEDENTE_EXISTE (MONO | TRI | CEXP | HAN0 | HAN1)
#define DIN_PAR_ATUAL(P, INICIO, R, G)                                                            \
  DADO(int32_t, P##AtualConsumo, (INICIO) + 0, 1, SEM_VALOR, .rotulo = R ": consumo do atual",    \
       .unidade = "€", .decimais = 2, .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G)           \
  DADO(int32_t, P##AtualExcedente, (INICIO) + 1, 1, SEM_VALOR, .rotulo = R ": excedente do atual", \
       .unidade = "€", .decimais = 2, .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G,           \
       .existeSe = DIN_EXCEDENTE_EXISTE)                                                          \
  DADO(int32_t, P##AtualTotal, (INICIO) + 2, 1, SEM_VALOR, .rotulo = R ": total do atual",        \
       .unidade = "€", .decimais = 2, .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G)
#endif

DIN_PAR_ATUAL(fatura,     BLOCO_DO_DINHEIRO + 100, "Mês até hoje",      "fatura")
DIN_PAR_ATUAL(estimativa, BLOCO_DO_DINHEIRO + 200, "Estimativa do mês", "estimativa")

DADO(int32_t, estimativaDiferencaSoConsumo, BLOCO_DO_DINHEIRO + 203, 1, SEM_VALOR,
     .rotulo = "Estimativa do mês: poupança com outro consumo", .unidade = "€", .decimais = 2,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "estimativa")

DADO(int32_t, estimativaDiferencaSoExcedente, BLOCO_DO_DINHEIRO + 204, 1, SEM_VALOR,
     .rotulo = "Estimativa do mês: a mais com outro excedente", .unidade = "€", .decimais = 2,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "estimativa", .existeSe = DIN_EXCEDENTE_EXISTE)

DADO(int32_t, estimativaDiferencaCombinado, BLOCO_DO_DINHEIRO + 205, 1, SEM_VALOR,
     .rotulo = "Estimativa do mês: poupança com a melhor combinação", .unidade = "€", .decimais = 2,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "estimativa", .existeSe = DIN_EXCEDENTE_EXISTE)

// ============================================================================
//  A tarefa
// ============================================================================
//  Os quatro dados que todas as tarefas têm (documentação geral, 65). A
//  cadência é de 1 s: o custo por hora segue a potência; as contas dos
//  períodos fazem-se de minuto a minuto, e logo que os tarifários mudam.

DADO(uint32_t, pilhaMinimaLivre, BLOCO_DO_DINHEIRO + 196, 1, SEM_VALOR,
     .rotulo = "Pilha mínima livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "tarefa")

DADO(uint32_t, pilhaTotal, BLOCO_DO_DINHEIRO + 197, 1, PILHA_DO_DINHEIRO,
     .rotulo = "Pilha", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa")

DADO(int64_t, cadenciaMs, BLOCO_DO_DINHEIRO + 198, 1, SEM_VALOR,
     .rotulo = "Cadência", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa", .tempo = TEMPO_DURACAO)

DADO(int64_t, estadoAtualizadoEmMs, BLOCO_DO_DINHEIRO + 199, 1, SEM_VALOR,
     .rotulo = "Estado atualizado", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa",
     .tempo = TEMPO_IDADE)
