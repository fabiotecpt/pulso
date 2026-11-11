// ============================================================================
//  codec_mundo_dados.h — Os dados da tarefa codec_mundo
//
//  O ÚNICO sítio onde um dado do codec_mundo é declarado.
//
//  NÃO LEVA #pragma once: é incluído várias vezes, pelo gerar_estado.h, pelo
//  gerar_tabela.h e pelo dados.h, com a macro DADO definida de cada vez de
//  forma diferente.
//
//  TRÊS BLOCOS
//    0  as primárias: o que o contador disse, em cru, na escala do registo. O
//       número é o endereço do registo.
//    1  as derivadas: as junções do catálogo de comandos, e mais nenhuma conta.
//    2  a tarefa: a lista na Base, o /api/data e os quatro dados comuns.
//
//  CADA LEITURA TEM O SEU NASCIMENTO (.nascimento): o momento em que a Base
//  leu o registo, no relógio do Mostrador. Pode ser negativo, se a Base o leu
//  antes de o Mostrador arrancar. Um valor expira pela validade da trama que o
//  traz, e fica sem valor; o nascimento vai com ele.
//
//  O QUE O MUNDO NÃO TEM fica com a marca naoExisteNoContador. Mostra-se na
//  mesma; esconde-o quem pede (estados ... ocultar=1 na consola).
// ============================================================================

// ============================================================================
//  As opções
// ============================================================================

//  O período tarifário em curso usa a PeriodoHorario, partilhada com a erse
//  (opcoes_partilhadas.h). Um valor fora da lista mostra-se pelo número.

//  Onde está a lista de tramas na Base.
//    à espera do mundo  a sondagem_mundo ainda não apurou o contador
//    mundo sem lista    o mundo, ou a versão HAN, não tem lista: não se toca na
//                       Base
//    a reconciliar      um GET, um remove ou um upsert em curso
//    acertada           a Base lê o que o mundo precisa
//    Base cheia         too_many_parameters: só um humano resolve; volta a
//                       tentar-se de 5 em 5 min
//    falhou             outra falha; volta a tentar-se em 30 s
OPCOES_LISTA(SituacaoDaListaDaBase,
             OPCAO(LISTA_A_ESPERA_DO_MUNDO, "a_espera_do_mundo", "À espera do mundo"),
             OPCAO(LISTA_MUNDO_SEM_LISTA,   "mundo_sem_lista",   "Mundo sem lista"),
             OPCAO(LISTA_A_RECONCILIAR,     "a_reconciliar",     "A reconciliar"),
             OPCAO(LISTA_ACERTADA,          "acertada",          "Acertada"),
             OPCAO(LISTA_BASE_CHEIA,        "base_cheia",        "Base cheia"),
             OPCAO(LISTA_FALHOU,            "falhou",            "Falhou"))

//  Como correu o último /api/data. É o que diz se uma expiração já tem causa
//  no log.
//    bom            200 que se leu
//    sem transação  a Base não respondeu, ou não está alcançável: diz-o a base,
//                   ou a rede
//    recusado       houve resposta que não serve: diz-o o codec_mundo
OPCOES_LISTA(CanalDosDados,
             OPCAO(CANAL_BOM,           "bom",           "Bom"),
             OPCAO(CANAL_SEM_TRANSACAO, "sem_transacao", "Sem transação"),
             OPCAO(CANAL_RECUSADO,      "recusado",      "Recusado"))

// ============================================================================
//  Bloco 0 — as primárias
// ============================================================================
//  Os registos de 4 bytes são uint32_t, os de 2 bytes uint16_t. As parcelas
//  das junções (P+, P-, S+, S-) não vão para o ecrã: o mesmo número não se
//  oferece por duas vias.

//  Os doze bytes do relógio do contador, TAL COMO CHEGARAM: data e hora
//  legais, dia da semana, centésimos, desvio e byte de estado. O codec_mundo
//  valida a trama e não julga os campos; parti-los e julgá-los é do relogio.
DADO(uint8_t, relogioDoContadorCru, REGISTO_RELOGIO, 12, SEM_VALOR,
     .rotulo = "Relógio do contador (cru)", .leitura = CANAIS_DE_CONSULTA, .grupo = "relogio",
     .hexadecimal = HEXADECIMAL_JUNTO, .nascimento = true,
     .existeSe = MONO | TRI | SEXP | CEXP | HAN0 | HAN1)

//  O primeiro byte do registo; o segundo vem a zero.
DADO(PeriodoHorario, periodoDoContador, REGISTO_PERIODO_DO_CONTADOR, 1, SEM_VALOR,
     .rotulo = "Período do contador", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "energia",
     .nascimento = true,
     .existeSe = MONO | TRI | SEXP | CEXP | HAN0 | HAN1)

// --- energia, em Wh; mostra-se em kWh ---------------------------------------

DADO(uint32_t, energiaImportada, REGISTO_ENERGIA_ATIVA_IMPORTADA, 1, SEM_VALOR,
     .rotulo = "Energia importada", .unidade = "kWh", .decimais = 3,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "energia",
     .nascimento = true,
     .existeSe = MONO | TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint32_t, energiaExportada, REGISTO_ENERGIA_ATIVA_EXPORTADA, 1, SEM_VALOR,
     .rotulo = "Energia exportada", .unidade = "kWh", .decimais = 3,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "energia",
     .nascimento = true,
     .existeSe = MONO | TRI | CEXP | HAN0 | HAN1)

DADO(uint32_t, energiaImportadaL1, REGISTO_ENERGIA_ATIVA_IMPORTADA_L1, 1, SEM_VALOR,
     .rotulo = "Energia importada (L1)", .unidade = "kWh", .decimais = 3,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "energia",
     .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint32_t, energiaImportadaL2, REGISTO_ENERGIA_ATIVA_IMPORTADA_L2, 1, SEM_VALOR,
     .rotulo = "Energia importada (L2)", .unidade = "kWh", .decimais = 3,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "energia",
     .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint32_t, energiaImportadaL3, REGISTO_ENERGIA_ATIVA_IMPORTADA_L3, 1, SEM_VALOR,
     .rotulo = "Energia importada (L3)", .unidade = "kWh", .decimais = 3,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "energia",
     .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint32_t, energiaExportadaL1, REGISTO_ENERGIA_ATIVA_EXPORTADA_L1, 1, SEM_VALOR,
     .rotulo = "Energia exportada (L1)", .unidade = "kWh", .decimais = 3,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "energia",
     .nascimento = true,
     .existeSe = TRI | CEXP | HAN0 | HAN1)

DADO(uint32_t, energiaExportadaL2, REGISTO_ENERGIA_ATIVA_EXPORTADA_L2, 1, SEM_VALOR,
     .rotulo = "Energia exportada (L2)", .unidade = "kWh", .decimais = 3,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "energia",
     .nascimento = true,
     .existeSe = TRI | CEXP | HAN0 | HAN1)

DADO(uint32_t, energiaExportadaL3, REGISTO_ENERGIA_ATIVA_EXPORTADA_L3, 1, SEM_VALOR,
     .rotulo = "Energia exportada (L3)", .unidade = "kWh", .decimais = 3,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "energia",
     .nascimento = true,
     .existeSe = TRI | CEXP | HAN0 | HAN1)

// --- tensão e corrente, em décimas ------------------------------------------

DADO(uint16_t, tensaoL1, REGISTO_TENSAO_L1, 1, SEM_VALOR,
     .rotulo = "Tensão (L1)", .unidade = "V", .decimais = 1,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "tensao e corrente",
     .nascimento = true,
     .existeSe = MONO | TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint16_t, correnteL1, REGISTO_CORRENTE_L1, 1, SEM_VALOR,
     .rotulo = "Corrente (L1)", .unidade = "A", .decimais = 1,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "tensao e corrente",
     .nascimento = true,
     .existeSe = MONO | TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint16_t, tensaoL2, REGISTO_TENSAO_L2, 1, SEM_VALOR,
     .rotulo = "Tensão (L2)", .unidade = "V", .decimais = 1,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "tensao e corrente",
     .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint16_t, correnteL2, REGISTO_CORRENTE_L2, 1, SEM_VALOR,
     .rotulo = "Corrente (L2)", .unidade = "A", .decimais = 1,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "tensao e corrente",
     .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint16_t, tensaoL3, REGISTO_TENSAO_L3, 1, SEM_VALOR,
     .rotulo = "Tensão (L3)", .unidade = "V", .decimais = 1,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "tensao e corrente",
     .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint16_t, correnteL3, REGISTO_CORRENTE_L3, 1, SEM_VALOR,
     .rotulo = "Corrente (L3)", .unidade = "A", .decimais = 1,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "tensao e corrente",
     .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint16_t, correnteSoma, REGISTO_CORRENTE_SOMA, 1, SEM_VALOR,
     .rotulo = "Corrente (soma das fases)", .unidade = "A", .decimais = 1,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "tensao e corrente",
     .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

// --- potência ativa, em W: as parcelas das junções --------------------------

DADO(uint32_t, potenciaAtivaImportadaL1, REGISTO_POTENCIA_ATIVA_IMPORTADA_L1, 1, SEM_VALOR,
     .rotulo = "Potência ativa importada (L1)", .unidade = "W", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "potencia", .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint32_t, potenciaAtivaExportadaL1, REGISTO_POTENCIA_ATIVA_EXPORTADA_L1, 1, SEM_VALOR,
     .rotulo = "Potência ativa exportada (L1)", .unidade = "W", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "potencia", .nascimento = true,
     .existeSe = TRI | CEXP | HAN0 | HAN1)

DADO(uint32_t, potenciaAtivaImportadaL2, REGISTO_POTENCIA_ATIVA_IMPORTADA_L2, 1, SEM_VALOR,
     .rotulo = "Potência ativa importada (L2)", .unidade = "W", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "potencia", .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint32_t, potenciaAtivaExportadaL2, REGISTO_POTENCIA_ATIVA_EXPORTADA_L2, 1, SEM_VALOR,
     .rotulo = "Potência ativa exportada (L2)", .unidade = "W", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "potencia", .nascimento = true,
     .existeSe = TRI | CEXP | HAN0 | HAN1)

DADO(uint32_t, potenciaAtivaImportadaL3, REGISTO_POTENCIA_ATIVA_IMPORTADA_L3, 1, SEM_VALOR,
     .rotulo = "Potência ativa importada (L3)", .unidade = "W", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "potencia", .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint32_t, potenciaAtivaExportadaL3, REGISTO_POTENCIA_ATIVA_EXPORTADA_L3, 1, SEM_VALOR,
     .rotulo = "Potência ativa exportada (L3)", .unidade = "W", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "potencia", .nascimento = true,
     .existeSe = TRI | CEXP | HAN0 | HAN1)

DADO(uint32_t, potenciaAtivaImportada, REGISTO_POTENCIA_ATIVA_IMPORTADA, 1, SEM_VALOR,
     .rotulo = "Potência ativa importada", .unidade = "W", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "potencia", .nascimento = true,
     .existeSe = MONO | TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint32_t, potenciaAtivaExportada, REGISTO_POTENCIA_ATIVA_EXPORTADA, 1, SEM_VALOR,
     .rotulo = "Potência ativa exportada", .unidade = "W", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "potencia", .nascimento = true,
     .existeSe = MONO | TRI | CEXP | HAN0 | HAN1)

// --- fator de potência, em milésimos, e frequência, em décimas --------------

DADO(uint16_t, fatorDePotencia, REGISTO_FATOR_DE_POTENCIA, 1, SEM_VALOR,
     .rotulo = "Fator de potência", .decimais = 3, .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "fator de potencia", .nascimento = true,
     .existeSe = MONO | TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint16_t, fatorDePotenciaL1, REGISTO_FATOR_DE_POTENCIA_L1, 1, SEM_VALOR,
     .rotulo = "Fator de potência (L1)", .decimais = 3, .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "fator de potencia", .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint16_t, fatorDePotenciaL2, REGISTO_FATOR_DE_POTENCIA_L2, 1, SEM_VALOR,
     .rotulo = "Fator de potência (L2)", .decimais = 3, .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "fator de potencia", .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint16_t, fatorDePotenciaL3, REGISTO_FATOR_DE_POTENCIA_L3, 1, SEM_VALOR,
     .rotulo = "Fator de potência (L3)", .decimais = 3, .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "fator de potencia", .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint16_t, frequencia, REGISTO_FREQUENCIA, 1, SEM_VALOR,
     .rotulo = "Frequência", .unidade = "Hz", .decimais = 1, .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "frequencia", .nascimento = true,
     .existeSe = MONO | TRI | SEXP | CEXP | HAN0 | HAN1)

// --- potência aparente, em VA: as parcelas das junções; só na V1 ------------

DADO(uint32_t, potenciaAparenteImportadaL1, REGISTO_APARENTE_IMPORTADA_L1, 1, SEM_VALOR,
     .rotulo = "Potência aparente importada (L1)", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "aparente", .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN1)

DADO(uint32_t, potenciaAparenteExportadaL1, REGISTO_APARENTE_EXPORTADA_L1, 1, SEM_VALOR,
     .rotulo = "Potência aparente exportada (L1)", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "aparente", .nascimento = true,
     .existeSe = TRI | CEXP | HAN1)

DADO(uint32_t, potenciaAparenteImportadaL2, REGISTO_APARENTE_IMPORTADA_L2, 1, SEM_VALOR,
     .rotulo = "Potência aparente importada (L2)", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "aparente", .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN1)

DADO(uint32_t, potenciaAparenteExportadaL2, REGISTO_APARENTE_EXPORTADA_L2, 1, SEM_VALOR,
     .rotulo = "Potência aparente exportada (L2)", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "aparente", .nascimento = true,
     .existeSe = TRI | CEXP | HAN1)

DADO(uint32_t, potenciaAparenteImportadaL3, REGISTO_APARENTE_IMPORTADA_L3, 1, SEM_VALOR,
     .rotulo = "Potência aparente importada (L3)", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "aparente", .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN1)

DADO(uint32_t, potenciaAparenteExportadaL3, REGISTO_APARENTE_EXPORTADA_L3, 1, SEM_VALOR,
     .rotulo = "Potência aparente exportada (L3)", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "aparente", .nascimento = true,
     .existeSe = TRI | CEXP | HAN1)

DADO(uint32_t, potenciaAparenteImportada, REGISTO_APARENTE_IMPORTADA, 1, SEM_VALOR,
     .rotulo = "Potência aparente importada", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "aparente", .nascimento = true,
     .existeSe = MONO | TRI | SEXP | CEXP | HAN1)

DADO(uint32_t, potenciaAparenteExportada, REGISTO_APARENTE_EXPORTADA, 1, SEM_VALOR,
     .rotulo = "Potência aparente exportada", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "aparente", .nascimento = true,
     .existeSe = MONO | TRI | CEXP | HAN1)

// ============================================================================
//  Bloco 1 — as derivadas
// ============================================================================
//  Só as junções do catálogo de comandos, uma fase no trifásico ou o agregado:
//    P = P+ - P-       com P- = 0 onde não existe no mundo
//    S = S+ + S-       com S+ lido (V1), e S- = 0 onde não existe
//    S = V x I         sem S+ (V0), arredondado ao VA por excesso
//  O S total do trifásico na V0 é a soma das três fases. O instante é o mais
//  recente dos pais, e um pai sem valor deixa a derivada sem valor.

//  Com sinal: positivo é importação.
DADO(int32_t, potenciaAtiva, BLOCO_DO_CODEC_MUNDO + 1001, 1, SEM_VALOR,
     .rotulo = "Potência ativa", .unidade = "W", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "derivadas", .nascimento = true,
     .existeSe = MONO | TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(int32_t, potenciaAtivaL1, BLOCO_DO_CODEC_MUNDO + 1002, 1, SEM_VALOR,
     .rotulo = "Potência ativa (L1)", .unidade = "W", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "derivadas", .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(int32_t, potenciaAtivaL2, BLOCO_DO_CODEC_MUNDO + 1003, 1, SEM_VALOR,
     .rotulo = "Potência ativa (L2)", .unidade = "W", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "derivadas", .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(int32_t, potenciaAtivaL3, BLOCO_DO_CODEC_MUNDO + 1004, 1, SEM_VALOR,
     .rotulo = "Potência ativa (L3)", .unidade = "W", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "derivadas", .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint32_t, potenciaAparente, BLOCO_DO_CODEC_MUNDO + 1005, 1, SEM_VALOR,
     .rotulo = "Potência aparente", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "derivadas", .nascimento = true,
     .existeSe = MONO | TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint32_t, potenciaAparenteL1, BLOCO_DO_CODEC_MUNDO + 1006, 1, SEM_VALOR,
     .rotulo = "Potência aparente (L1)", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "derivadas", .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint32_t, potenciaAparenteL2, BLOCO_DO_CODEC_MUNDO + 1007, 1, SEM_VALOR,
     .rotulo = "Potência aparente (L2)", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "derivadas", .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint32_t, potenciaAparenteL3, BLOCO_DO_CODEC_MUNDO + 1008, 1, SEM_VALOR,
     .rotulo = "Potência aparente (L3)", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "derivadas", .nascimento = true,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

// ============================================================================
//  Bloco 2 — a lista de tramas na Base
// ============================================================================

DADO(SituacaoDaListaDaBase, situacaoDaLista, BLOCO_DO_CODEC_MUNDO + 2001, 1,
     LISTA_A_ESPERA_DO_MUNDO,
     .rotulo = "Lista na Base", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "lista")

//  O código da última falha da lista: o HTTP da Base, um CodigoDoPedido da
//  base, ou um LISTA_* do codec_mundo.h. Sem valor sem falha.
DADO(int32_t, codigoDaUltimaFalha, BLOCO_DO_CODEC_MUNDO + 2002, 1, SEM_VALOR,
     .rotulo = "Código da última falha", .leitura = CANAIS_DE_CONSULTA, .grupo = "lista")

//  Quando se volta a tentar, depois de uma falha ou da Base cheia. Sem valor
//  fora delas, e com um pedido em curso.
DADO(int64_t, proximaTentativaDaListaEmMs, BLOCO_DO_CODEC_MUNDO + 2003, 1, SEM_VALOR,
     .rotulo = "Próxima tentativa", .leitura = CANAIS_DE_CONSULTA, .grupo = "lista",
     .tempo = TEMPO_IDADE)

// ============================================================================
//  Bloco 2 — o /api/data
// ============================================================================

//  Sem valor até ao primeiro pedido.
DADO(CanalDosDados, canalDosDados, BLOCO_DO_CODEC_MUNDO + 2004, 1, SEM_VALOR,
     .rotulo = "Canal dos dados", .leitura = CANAIS_DE_CONSULTA, .grupo = "dados")

DADO(uint32_t, pedidosDeDadosRespondidos, BLOCO_DO_CODEC_MUNDO + 2005, 1, 0,
     .rotulo = "Pedidos de dados respondidos", .leitura = CANAIS_DE_CONSULTA, .grupo = "dados")

DADO(uint32_t, pedidosDeDadosFalhados, BLOCO_DO_CODEC_MUNDO + 2006, 1, 0,
     .rotulo = "Pedidos de dados falhados", .leitura = CANAIS_DE_CONSULTA, .grupo = "dados")

//  O código do último /api/data: 200, ou o da falha. Sem valor até ao primeiro.
DADO(int32_t, ultimoCodigoDosDados, BLOCO_DO_CODEC_MUNDO + 2007, 1, SEM_VALOR,
     .rotulo = "Último código dos dados", .leitura = CANAIS_DE_CONSULTA, .grupo = "dados")

//  Todas as tramas da última resposta vieram caladas. Sem valor até à
//  primeira resposta.
DADO(bool, contadorEmSilencio, BLOCO_DO_CODEC_MUNDO + 2008, 1, SEM_VALOR,
     .rotulo = "Contador em silêncio", .leitura = CANAIS_DE_CONSULTA, .grupo = "dados")

// ============================================================================
//  Bloco 2 — a tarefa
// ============================================================================
//  Os quatro dados que todas as tarefas têm (documentação geral, 65).

DADO(uint32_t, pilhaMinimaLivre, BLOCO_DO_CODEC_MUNDO + 2009, 1, SEM_VALOR,
     .rotulo = "Pilha mínima livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "tarefa")

DADO(uint32_t, pilhaTotal, BLOCO_DO_CODEC_MUNDO + 2010, 1, PILHA_DO_CODEC_MUNDO,
     .rotulo = "Pilha", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa")

//  50 ms com um pedido em voo, 500 ms parada.
DADO(int64_t, cadenciaMs, BLOCO_DO_CODEC_MUNDO + 2011, 1, SEM_VALOR,
     .rotulo = "Cadência", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa", .tempo = TEMPO_DURACAO)

DADO(int64_t, estadoAtualizadoEmMs, BLOCO_DO_CODEC_MUNDO + 2012, 1, SEM_VALOR,
     .rotulo = "Estado atualizado", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa",
     .tempo = TEMPO_IDADE)
