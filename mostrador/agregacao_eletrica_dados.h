// ============================================================================
//  agregacao_eletrica_dados.h — Os dados da tarefa agregacao_eletrica
//
//  O ÚNICO sítio onde um dado da agregacao_eletrica é declarado.
//
//  NÃO LEVA #pragma once: é incluído várias vezes, pelo gerar_estado.h, pelo
//  gerar_tabela.h e pelo dados.h, com a macro DADO definida de cada vez de
//  forma diferente.
//
//  UM BLOCO (vocabulario.h)
//    15000 a 15199   os dados da tarefa: parâmetros, situação (com os
//                    intervalos abertos), o último minuto e os últimos
//                    extremos, a reconstrução, a potência ativa mínima do
//                    dia, o ICP e os quatro comuns
//    15200 a 15599   os indicadores de hoje e dos últimos 30 dias, pela
//                    fórmula numeroDoIndicadorEletrico: âmbito × série ×
//                    indicador. De 15600 a 15799, reservado para os 365 dias
//
//  OS CANAIS SÃO OS DO CODEC_MUNDO: no monofásico, a tensão é a L1 e a
//  aparente e a potência ativa são o total; as outras ficam com a marca
//  naoExisteNoContador. No trifásico há tudo. A tensão não tem total.
// ============================================================================

// ============================================================================
//  As opções
// ============================================================================

//  O que a tarefa está a fazer, pela ordem em que se espera.
//    à espera do mundo   a sondagem_mundo ainda não apurou o contador
//    à espera da flash   a montagem ainda não está decidida
//    à espera da hora    a relogio ainda não tem hora
//    a reconstruir       a ler os ficheiros dos últimos 30 dias
//    em regime           a agregar
//    parada              o mundo foi retirado em regime: vem aí um reinício
OPCOES_LISTA(SituacaoDaAgregacaoEletrica,
             OPCAO(ELETRICA_A_ESPERA_DO_MUNDO, "a_espera_do_mundo", "À espera do mundo"),
             OPCAO(ELETRICA_A_ESPERA_DA_FLASH, "a_espera_da_flash", "À espera da flash"),
             OPCAO(ELETRICA_A_ESPERA_DA_HORA,  "a_espera_da_hora",  "À espera da hora"),
             OPCAO(ELETRICA_A_RECONSTRUIR,     "a_reconstruir",     "A reconstruir"),
             OPCAO(ELETRICA_EM_REGIME,         "em_regime",         "Em regime"),
             OPCAO(ELETRICA_PARADA,            "parada",            "Parada, a reiniciar"))

//  Como acabou a reconstrução do arranque.
OPCOES_LISTA(ResultadoDaReconstrucaoEletrica,
             OPCAO(RECONSTRUCAO_ELETRICA_SEM_FICHEIROS,  "sem_ficheiros",  "Sem ficheiros"),
             OPCAO(RECONSTRUCAO_ELETRICA_CONCLUIDA,      "concluida",      "Concluída"),
             OPCAO(RECONSTRUCAO_ELETRICA_LEITURA_FALHOU, "leitura_falhou", "A leitura falhou"))

//  O sentido da aparente máxima: consumida (importada) ou injetada
//  (exportada). Sem o controlo da exportação no ICP, só a consumida conta, e
//  o sentido é sempre esse.
OPCOES_LISTA(SentidoDaAparente,
             OPCAO(APARENTE_CONSUMIDA, "consumida", "A consumir"),
             OPCAO(APARENTE_INJETADA,  "injetada",  "A injetar"))

//  A OrigemDoValor (de onde veio um valor) é partilhada com o ambiente: vive
//  no opcoes_partilhadas.h. Aqui, o adaptado é a média de um minuto no lugar
//  de um extremo da tensão ou da aparente; na potência mínima, o
//  reconstruído é o valor lido do /fantasma.json.

// ============================================================================
//  Os parâmetros
// ============================================================================

DADO(uint8_t, minimoDeAmostrasPorMedia, BLOCO_DA_AGREGACAO_ELETRICA + 1, 1, 0,
     .rotulo = "Mínimo de amostras por média", .restricao = intervalo(0, 255),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "parametros",
     .ajuda = "Uma média de 1 min com menos leituras do que isto fica sem valor; 0 aceita "
              "as que houver.")

//  Em hora LEGAL e com as duas horas incluídas: 3 e 4 é das 03:00 às 04:59.
//  Um início depois do fim atravessa a meia-noite, e iguais são uma hora só.
DADO(uint8_t, inicioDaMedicaoDaPotenciaAtivaMinima, BLOCO_DA_AGREGACAO_ELETRICA + 2, 1, 3,
     .rotulo = "Início da medição da potência mínima (inclusive)", .unidade = "h", .restricao = intervalo(0, 23),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "parametros",
     .ajuda = "Hora legal. A medição inclui as duas horas e pode atravessar a meia-noite.")

DADO(uint8_t, fimDaMedicaoDaPotenciaAtivaMinima, BLOCO_DA_AGREGACAO_ELETRICA + 3, 1, 4,
     .rotulo = "Fim da medição da potência mínima (inclusive)", .unidade = "h", .restricao = intervalo(0, 23),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "parametros",
     .ajuda = "Hora legal. A medição inclui as duas horas e pode atravessar a meia-noite.")

//  Os da curva de disparo do ICP, com os valores de fábrica do DEF-C44-506
//  (E-REDES, JUL 2020, anexo B1). O distribuidor pode tê-los mudado no
//  contador, e não há como os ler: ficam aqui para se acertarem à mão.
DADO(uint16_t, constanteQDoIcp, BLOCO_DA_AGREGACAO_ELETRICA + 4, 1, 50,
     .rotulo = "Constante Q do ICP", .restricao = intervalo(1, 1000),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "parametros_icp",
     .ajuda = "O Q da curva de disparo, Tdisp = Q / (S / Slimite - k). De fábrica, 50.")

DADO(uint8_t, toleranciaDoIcpMonofasico, BLOCO_DA_AGREGACAO_ELETRICA + 5, 1, 12,
     .rotulo = "Tolerância do ICP, monofásico", .unidade = "×", .decimais = 1,
     .restricao = intervalo(10, 50), .leitura = CANAIS_DE_PARAMETRO,
     .escrita = CANAIS_DE_CONFIGURACAO, .ficheiro = FICHEIRO_CONFIGURACAO,
     .grupo = "parametros_icp",
     .ajuda = "O k da curva de disparo num contador monofásico: abaixo de k vezes a potência "
              "contratada o ICP não abre. De fábrica, 1,2.")

DADO(uint8_t, toleranciaDoIcpTrifasico, BLOCO_DA_AGREGACAO_ELETRICA + 6, 1, 13,
     .rotulo = "Tolerância do ICP, trifásico", .unidade = "×", .decimais = 1,
     .restricao = intervalo(10, 50), .leitura = CANAIS_DE_PARAMETRO,
     .escrita = CANAIS_DE_CONFIGURACAO, .ficheiro = FICHEIRO_CONFIGURACAO,
     .grupo = "parametros_icp",
     .ajuda = "O k da curva de disparo num contador trifásico, no total e em cada fase. De "
              "fábrica, 1,3.")

DADO(uint32_t, potenciaMaximaPorFaseDoIcp, BLOCO_DA_AGREGACAO_ELETRICA + 7, 1, 0,
     .rotulo = "Potência máxima por fase do ICP", .unidade = "VA", .restricao = intervalo(0, 100000),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "parametros_icp",
     .ajuda = "O SPMF do trifásico: o limite de cada fase é o maior da contratada a dividir "
              "por 3 e disto a dividir por k. De fábrica, 0.")

DADO(bool, controloDaExportacaoNoIcp, BLOCO_DA_AGREGACAO_ELETRICA + 8, 1, false,
     .rotulo = "Controlo da exportação no ICP", .leitura = CANAIS_DE_PARAMETRO,
     .escrita = CANAIS_DE_CONFIGURACAO, .ficheiro = FICHEIRO_CONFIGURACAO,
     .grupo = "parametros_icp",
     .ajuda = "Desligado (de fábrica), o ICP não conta a potência que a instalação injeta; "
              "ligado, conta-a como a consumida.")

//  Os dois seguintes são do regulamento da ERSE (987/2025, artigo 32.º): até
//  uma potência contratada, um trifásico só é controlado pela soma das fases.
DADO(bool, controloSoDaSomaDasFasesNoIcp, BLOCO_DA_AGREGACAO_ELETRICA + 9, 1, true,
     .rotulo = "Controlo só da soma das fases no ICP", .leitura = CANAIS_DE_PARAMETRO,
     .escrita = CANAIS_DE_CONFIGURACAO, .ficheiro = FICHEIRO_CONFIGURACAO,
     .grupo = "parametros_icp",
     .ajuda = "Ligado (de fábrica), nas potências contratadas mais baixas de um trifásico o ICP "
              "conta só a soma das três fases; desligado, conta sempre também cada fase.")

DADO(uint32_t, contratadaMaximaDaSomaDasFasesNoIcp, BLOCO_DA_AGREGACAO_ELETRICA + 17, 1, 6900,
     .rotulo = "Controlo só da soma das fases até", .unidade = "VA", .restricao = intervalo(0, 100000),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "parametros_icp",
     .ajuda = "A potência contratada mais alta, inclusive, em que o ICP de um trifásico conta só "
              "a soma das fases. De fábrica, 6900.")

// ============================================================================
//  A situação
// ============================================================================

DADO(SituacaoDaAgregacaoEletrica, situacao, BLOCO_DA_AGREGACAO_ELETRICA + 10, 1,
     ELETRICA_A_ESPERA_DO_MUNDO,
     .rotulo = "Situação", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "situacao")

//  Os intervalos que estão a ser calculados, do primeiro ao último segundo
//  deles (o fim acaba em :59). Quando há dois abertos — o anterior ainda à
//  espera de leituras atrasadas —, é o mais recente.
DADO(int64_t, minutoAbertoInicioEmUtc, BLOCO_DA_AGREGACAO_ELETRICA + 11, 1, SEM_VALOR,
     .rotulo = "Minuto aberto: início", .leitura = CANAIS_DE_CONSULTA, .grupo = "situacao",
     .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, minutoAbertoFimEmUtc, BLOCO_DA_AGREGACAO_ELETRICA + 12, 1, SEM_VALOR,
     .rotulo = "Minuto aberto: fim", .leitura = CANAIS_DE_CONSULTA, .grupo = "situacao",
     .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, extremosAbertosInicioEmUtc, BLOCO_DA_AGREGACAO_ELETRICA + 13, 1, SEM_VALOR,
     .rotulo = "Extremos abertos: início", .leitura = CANAIS_DE_CONSULTA, .grupo = "situacao",
     .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, extremosAbertosFimEmUtc, BLOCO_DA_AGREGACAO_ELETRICA + 14, 1, SEM_VALOR,
     .rotulo = "Extremos abertos: fim", .leitura = CANAIS_DE_CONSULTA, .grupo = "situacao",
     .tempo = TEMPO_ISO_DE_UTC)

//  Onde começa cada âmbito dos indicadores: a meia-noite legal de hoje e a
//  de há 29 dias. O fim é sempre agora.
DADO(int64_t, hojeInicioEmUtc, BLOCO_DA_AGREGACAO_ELETRICA + 15, 1, SEM_VALOR,
     .rotulo = "Hoje: início", .leitura = CANAIS_DE_CONSULTA, .grupo = "situacao",
     .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, ultimos30DiasInicioEmUtc, BLOCO_DA_AGREGACAO_ELETRICA + 16, 1, SEM_VALOR,
     .rotulo = "Últimos 30 dias: início", .leitura = CANAIS_DE_CONSULTA, .grupo = "situacao",
     .tempo = TEMPO_ISO_DE_UTC)

// ============================================================================
//  O último minuto fechado
// ============================================================================
//  As médias, tal como foram para o ficheiro: a tensão quadrática, a
//  aparente aritmética. No trifásico, a aparente total é a soma das fases.

DADO(int64_t, ultimoMinutoFechadoInicioEmUtc, BLOCO_DA_AGREGACAO_ELETRICA + 20, 1, SEM_VALOR,
     .rotulo = "Último minuto fechado: início", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimo_minuto", .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, ultimoMinutoFechadoFimEmUtc, BLOCO_DA_AGREGACAO_ELETRICA + 28, 1, SEM_VALOR,
     .rotulo = "Último minuto fechado: fim", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimo_minuto", .tempo = TEMPO_ISO_DE_UTC)

DADO(uint16_t, ultimoMinutoTensaoL1, BLOCO_DA_AGREGACAO_ELETRICA + 21, 1, SEM_VALOR,
     .rotulo = "Tensão (L1)", .unidade = "V", .decimais = 1, .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimo_minuto")

DADO(uint16_t, ultimoMinutoTensaoL2, BLOCO_DA_AGREGACAO_ELETRICA + 22, 1, SEM_VALOR,
     .rotulo = "Tensão (L2)", .unidade = "V", .decimais = 1, .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimo_minuto",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint16_t, ultimoMinutoTensaoL3, BLOCO_DA_AGREGACAO_ELETRICA + 23, 1, SEM_VALOR,
     .rotulo = "Tensão (L3)", .unidade = "V", .decimais = 1, .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimo_minuto",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint32_t, ultimoMinutoAparente, BLOCO_DA_AGREGACAO_ELETRICA + 24, 1, SEM_VALOR,
     .rotulo = "Potência aparente", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimo_minuto")

DADO(uint32_t, ultimoMinutoAparenteL1, BLOCO_DA_AGREGACAO_ELETRICA + 25, 1, SEM_VALOR,
     .rotulo = "Potência aparente (L1)", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimo_minuto",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint32_t, ultimoMinutoAparenteL2, BLOCO_DA_AGREGACAO_ELETRICA + 26, 1, SEM_VALOR,
     .rotulo = "Potência aparente (L2)", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimo_minuto",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint32_t, ultimoMinutoAparenteL3, BLOCO_DA_AGREGACAO_ELETRICA + 27, 1, SEM_VALOR,
     .rotulo = "Potência aparente (L3)", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimo_minuto",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

// ============================================================================
//  Os últimos extremos fechados
// ============================================================================
//  Das leituras dos últimos 5 min fechados. No trifásico, a aparente máxima
//  total é a das leituras da aparente agregada, e não a soma das das fases.

DADO(int64_t, ultimosExtremosFechadosInicioEmUtc, BLOCO_DA_AGREGACAO_ELETRICA + 30, 1, SEM_VALOR,
     .rotulo = "Últimos extremos fechados: início", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimos_extremos", .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, ultimosExtremosFechadosFimEmUtc, BLOCO_DA_AGREGACAO_ELETRICA + 41, 1, SEM_VALOR,
     .rotulo = "Últimos extremos fechados: fim", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimos_extremos", .tempo = TEMPO_ISO_DE_UTC)

DADO(uint16_t, ultimosExtremosTensaoMinimaL1, BLOCO_DA_AGREGACAO_ELETRICA + 31, 1, SEM_VALOR,
     .rotulo = "Tensão mínima (L1)", .unidade = "V", .decimais = 1, .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimos_extremos")

DADO(uint16_t, ultimosExtremosTensaoMinimaL2, BLOCO_DA_AGREGACAO_ELETRICA + 32, 1, SEM_VALOR,
     .rotulo = "Tensão mínima (L2)", .unidade = "V", .decimais = 1, .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimos_extremos",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint16_t, ultimosExtremosTensaoMinimaL3, BLOCO_DA_AGREGACAO_ELETRICA + 33, 1, SEM_VALOR,
     .rotulo = "Tensão mínima (L3)", .unidade = "V", .decimais = 1, .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimos_extremos",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint16_t, ultimosExtremosTensaoMaximaL1, BLOCO_DA_AGREGACAO_ELETRICA + 34, 1, SEM_VALOR,
     .rotulo = "Tensão máxima (L1)", .unidade = "V", .decimais = 1, .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimos_extremos")

DADO(uint16_t, ultimosExtremosTensaoMaximaL2, BLOCO_DA_AGREGACAO_ELETRICA + 35, 1, SEM_VALOR,
     .rotulo = "Tensão máxima (L2)", .unidade = "V", .decimais = 1, .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimos_extremos",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint16_t, ultimosExtremosTensaoMaximaL3, BLOCO_DA_AGREGACAO_ELETRICA + 36, 1, SEM_VALOR,
     .rotulo = "Tensão máxima (L3)", .unidade = "V", .decimais = 1, .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimos_extremos",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint32_t, ultimosExtremosAparenteMaxima, BLOCO_DA_AGREGACAO_ELETRICA + 37, 1, SEM_VALOR,
     .rotulo = "Potência aparente máxima", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimos_extremos")

DADO(uint32_t, ultimosExtremosAparenteMaximaL1, BLOCO_DA_AGREGACAO_ELETRICA + 38, 1, SEM_VALOR,
     .rotulo = "Potência aparente máxima (L1)", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimos_extremos",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint32_t, ultimosExtremosAparenteMaximaL2, BLOCO_DA_AGREGACAO_ELETRICA + 39, 1, SEM_VALOR,
     .rotulo = "Potência aparente máxima (L2)", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimos_extremos",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint32_t, ultimosExtremosAparenteMaximaL3, BLOCO_DA_AGREGACAO_ELETRICA + 40, 1, SEM_VALOR,
     .rotulo = "Potência aparente máxima (L3)", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ultimos_extremos",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

// ============================================================================
//  O motor e os ficheiros
// ============================================================================

//  Leituras velhas demais, ou de um intervalo que já fechou.
DADO(uint32_t, amostrasIgnoradas, BLOCO_DA_AGREGACAO_ELETRICA + 50, 1, 0,
     .rotulo = "Leituras ignoradas", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiros")

DADO(uint32_t, registosEntregues, BLOCO_DA_AGREGACAO_ELETRICA + 51, 1, 0,
     .rotulo = "Registos entregues", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiros")

DADO(uint32_t, registosRecusados, BLOCO_DA_AGREGACAO_ELETRICA + 52, 1, 0,
     .rotulo = "Registos recusados", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiros")

// ============================================================================
//  A reconstrução
// ============================================================================
//  Lê os últimos 30 dias legais dos ficheiros de extremos e de médias, para
//  os resumos dos dias, e os dois últimos dias, para a potência mínima. Cada
//  minuto entra também como extremo adaptado, sem contar no tempo conhecido:
//  preenche os intervalos de 5 min que perderam os extremos num corte. Os
//  registos do minuto e dos 5 min em curso são os que ficaram a meio antes
//  de um reinício anunciado: retomam-se, e as contas continuam deles. O
//  último minuto gravado diz até quando o Mostrador esteve vivo antes deste
//  arranque.

DADO(ResultadoDaReconstrucaoEletrica, resultadoDaReconstrucao, BLOCO_DA_AGREGACAO_ELETRICA + 60, 1,
     SEM_VALOR, .rotulo = "Reconstrução", .leitura = CANAIS_DE_CONSULTA, .grupo = "reconstrucao")

DADO(int64_t, reconstrucaoIniciadaEmMs, BLOCO_DA_AGREGACAO_ELETRICA + 61, 1, SEM_VALOR,
     .rotulo = "Reconstrução iniciada", .leitura = CANAIS_DE_CONSULTA, .grupo = "reconstrucao",
     .tempo = TEMPO_ISO)

DADO(int64_t, reconstrucaoConcluidaEmMs, BLOCO_DA_AGREGACAO_ELETRICA + 62, 1, SEM_VALOR,
     .rotulo = "Reconstrução concluída", .leitura = CANAIS_DE_CONSULTA, .grupo = "reconstrucao",
     .tempo = TEMPO_ISO)

//  Do início ao fim da reconstrução: a leitura dos ficheiros e as contas.
DADO(int64_t, duracaoDaReconstrucaoMs, BLOCO_DA_AGREGACAO_ELETRICA + 63, 1, SEM_VALOR,
     .rotulo = "Duração da reconstrução", .leitura = CANAIS_DE_CONSULTA, .grupo = "reconstrucao",
     .tempo = TEMPO_DURACAO)

DADO(int64_t, reconstrucaoDesdeEmUtc, BLOCO_DA_AGREGACAO_ELETRICA + 64, 1, SEM_VALOR,
     .rotulo = "Reconstrução desde", .leitura = CANAIS_DE_CONSULTA, .grupo = "reconstrucao",
     .tempo = TEMPO_ISO_DE_UTC)

DADO(uint32_t, registosLidosNaReconstrucao, BLOCO_DA_AGREGACAO_ELETRICA + 65, 1, 0,
     .rotulo = "Registos lidos", .leitura = CANAIS_DE_CONSULTA, .grupo = "reconstrucao")

DADO(int64_t, ultimoRegistoAntesDoArranqueEmUtc, BLOCO_DA_AGREGACAO_ELETRICA + 66, 1, SEM_VALOR,
     .rotulo = "Último minuto gravado antes do arranque", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "reconstrucao", .tempo = TEMPO_ISO_DE_UTC)

// ============================================================================
//  A potência ativa mínima
// ============================================================================
//  A mínima das leituras da potência ativa entre as horas dos parâmetros,
//  com sinal (negativa com produção a injetar): o consumo de fundo. Conta
//  uma leitura quando ela e o agora estão dentro da janela. A da janela em
//  curso faz-se à parte; quando a janela fecha, passa para a da janela
//  fechada, que fica até a seguinte fechar. Fora da janela, a em curso
//  fica sem valor. As duas vão para o /fantasma.json, e no arranque vêm de
//  lá, com a origem reconstruída; uma leitura medida menor passa-a a
//  medida. Sem ficheiro, ficam sem valor até uma janela correr: a aparente
//  dos aparelhos em espera chega ao dobro da ativa, e não serve.

DADO(bool, aMedirPotenciaAtivaMinima, BLOCO_DA_AGREGACAO_ELETRICA + 70, 1, SEM_VALOR,
     .rotulo = "A medir a potência ativa mínima", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "potencia_minima")

DADO(int32_t, potenciaAtivaMinimaDaJanelaFechada, BLOCO_DA_AGREGACAO_ELETRICA + 71, 1, SEM_VALOR,
     .rotulo = "Potência ativa mínima da última janela fechada", .unidade = "W",
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "potencia_minima", .nascimento = true,
     .nascimentoComo = TEMPO_ISO)

DADO(OrigemDoValor, potenciaAtivaMinimaDaJanelaFechadaOrigem, BLOCO_DA_AGREGACAO_ELETRICA + 72, 1, SEM_VALOR,
     .rotulo = "Origem da potência ativa mínima da última janela fechada", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "potencia_minima")

DADO(int32_t, potenciaAtivaMinimaDaJanelaFechadaL1, BLOCO_DA_AGREGACAO_ELETRICA + 73, 1, SEM_VALOR,
     .rotulo = "Potência ativa mínima da última janela fechada (L1)", .unidade = "W",
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "potencia_minima", .nascimento = true,
     .nascimentoComo = TEMPO_ISO,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(OrigemDoValor, potenciaAtivaMinimaDaJanelaFechadaL1Origem, BLOCO_DA_AGREGACAO_ELETRICA + 74, 1, SEM_VALOR,
     .rotulo = "Origem da potência ativa mínima da última janela fechada (L1)", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "potencia_minima",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(int32_t, potenciaAtivaMinimaDaJanelaFechadaL2, BLOCO_DA_AGREGACAO_ELETRICA + 75, 1, SEM_VALOR,
     .rotulo = "Potência ativa mínima da última janela fechada (L2)", .unidade = "W",
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "potencia_minima", .nascimento = true,
     .nascimentoComo = TEMPO_ISO,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(OrigemDoValor, potenciaAtivaMinimaDaJanelaFechadaL2Origem, BLOCO_DA_AGREGACAO_ELETRICA + 76, 1, SEM_VALOR,
     .rotulo = "Origem da potência ativa mínima da última janela fechada (L2)", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "potencia_minima",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(int32_t, potenciaAtivaMinimaDaJanelaFechadaL3, BLOCO_DA_AGREGACAO_ELETRICA + 77, 1, SEM_VALOR,
     .rotulo = "Potência ativa mínima da última janela fechada (L3)", .unidade = "W",
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "potencia_minima", .nascimento = true,
     .nascimentoComo = TEMPO_ISO,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(OrigemDoValor, potenciaAtivaMinimaDaJanelaFechadaL3Origem, BLOCO_DA_AGREGACAO_ELETRICA + 78, 1, SEM_VALOR,
     .rotulo = "Origem da potência ativa mínima da última janela fechada (L3)", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "potencia_minima",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(int32_t, potenciaAtivaMinimaDaJanelaEmCurso, BLOCO_DA_AGREGACAO_ELETRICA + 80, 1, SEM_VALOR,
     .rotulo = "Potência ativa mínima da janela em curso", .unidade = "W",
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "potencia_minima", .nascimento = true,
     .nascimentoComo = TEMPO_ISO)

DADO(OrigemDoValor, potenciaAtivaMinimaDaJanelaEmCursoOrigem, BLOCO_DA_AGREGACAO_ELETRICA + 81, 1, SEM_VALOR,
     .rotulo = "Origem da potência ativa mínima da janela em curso", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "potencia_minima")

DADO(int32_t, potenciaAtivaMinimaDaJanelaEmCursoL1, BLOCO_DA_AGREGACAO_ELETRICA + 82, 1, SEM_VALOR,
     .rotulo = "Potência ativa mínima da janela em curso (L1)", .unidade = "W",
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "potencia_minima", .nascimento = true,
     .nascimentoComo = TEMPO_ISO,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(OrigemDoValor, potenciaAtivaMinimaDaJanelaEmCursoL1Origem, BLOCO_DA_AGREGACAO_ELETRICA + 83, 1, SEM_VALOR,
     .rotulo = "Origem da potência ativa mínima da janela em curso (L1)", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "potencia_minima",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(int32_t, potenciaAtivaMinimaDaJanelaEmCursoL2, BLOCO_DA_AGREGACAO_ELETRICA + 84, 1, SEM_VALOR,
     .rotulo = "Potência ativa mínima da janela em curso (L2)", .unidade = "W",
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "potencia_minima", .nascimento = true,
     .nascimentoComo = TEMPO_ISO,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(OrigemDoValor, potenciaAtivaMinimaDaJanelaEmCursoL2Origem, BLOCO_DA_AGREGACAO_ELETRICA + 85, 1, SEM_VALOR,
     .rotulo = "Origem da potência ativa mínima da janela em curso (L2)", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "potencia_minima",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(int32_t, potenciaAtivaMinimaDaJanelaEmCursoL3, BLOCO_DA_AGREGACAO_ELETRICA + 86, 1, SEM_VALOR,
     .rotulo = "Potência ativa mínima da janela em curso (L3)", .unidade = "W",
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "potencia_minima", .nascimento = true,
     .nascimentoComo = TEMPO_ISO,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(OrigemDoValor, potenciaAtivaMinimaDaJanelaEmCursoL3Origem, BLOCO_DA_AGREGACAO_ELETRICA + 87, 1, SEM_VALOR,
     .rotulo = "Origem da potência ativa mínima da janela em curso (L3)", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "potencia_minima",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

// ============================================================================
//  O ICP
// ============================================================================
//  A curva de disparo do DEF-C44-506 corrida sobre as leituras: o total
//  contra a potência contratada e, no trifásico, cada fase contra o limite
//  por fase. O excesso é estar acima do limiar (k vezes o limite); o disparo
//  previsto é quando o ICP abriria se a aparente ficasse como está. Conta a
//  aparente importada; com o controlo da exportação ligado, a maior das duas.
//  O limite por fase é o que se compara com cada fase, como a contratada com
//  o total; o limiar é ele vezes a tolerância. Os dois só existem quando o
//  contador controla as fases.

DADO(uint32_t, limiteDoIcpPorFase, BLOCO_DA_AGREGACAO_ELETRICA + 89, 1, SEM_VALOR,
     .rotulo = "Limite do ICP por fase", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "icp",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(uint32_t, limiarDoIcp, BLOCO_DA_AGREGACAO_ELETRICA + 90, 1, SEM_VALOR,
     .rotulo = "Limiar do ICP", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA, .grupo = "icp")

DADO(uint32_t, limiarDoIcpPorFase, BLOCO_DA_AGREGACAO_ELETRICA + 91, 1, SEM_VALOR,
     .rotulo = "Limiar do ICP por fase", .unidade = "VA", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "icp",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(bool, emExcessoNoIcp, BLOCO_DA_AGREGACAO_ELETRICA + 92, 1, SEM_VALOR,
     .rotulo = "Em excesso no ICP", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "icp")

DADO(int64_t, disparoDoIcpPrevistoEmMs, BLOCO_DA_AGREGACAO_ELETRICA + 93, 1, SEM_VALOR,
     .rotulo = "Disparo do ICP previsto", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "icp",
     .tempo = TEMPO_IDADE)

DADO(bool, emExcessoNoIcpL1, BLOCO_DA_AGREGACAO_ELETRICA + 94, 1, SEM_VALOR,
     .rotulo = "Em excesso no ICP (L1)", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "icp",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(int64_t, disparoDoIcpPrevistoL1EmMs, BLOCO_DA_AGREGACAO_ELETRICA + 95, 1, SEM_VALOR,
     .rotulo = "Disparo do ICP previsto (L1)", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "icp",
     .tempo = TEMPO_IDADE,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(bool, emExcessoNoIcpL2, BLOCO_DA_AGREGACAO_ELETRICA + 96, 1, SEM_VALOR,
     .rotulo = "Em excesso no ICP (L2)", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "icp",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(int64_t, disparoDoIcpPrevistoL2EmMs, BLOCO_DA_AGREGACAO_ELETRICA + 97, 1, SEM_VALOR,
     .rotulo = "Disparo do ICP previsto (L2)", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "icp",
     .tempo = TEMPO_IDADE,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(bool, emExcessoNoIcpL3, BLOCO_DA_AGREGACAO_ELETRICA + 98, 1, SEM_VALOR,
     .rotulo = "Em excesso no ICP (L3)", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "icp",
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

DADO(int64_t, disparoDoIcpPrevistoL3EmMs, BLOCO_DA_AGREGACAO_ELETRICA + 99, 1, SEM_VALOR,
     .rotulo = "Disparo do ICP previsto (L3)", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "icp",
     .tempo = TEMPO_IDADE,
     .existeSe = TRI | SEXP | CEXP | HAN0 | HAN1)

// ============================================================================
//  Os indicadores de hoje e dos últimos 30 dias
// ============================================================================
//  Hoje, desde a meia-noite legal, e os últimos 30 dias legais, com hoje
//  incluído até agora, tirados dos resumos dos dias: o que se mediu neste
//  arranque e o que a reconstrução leu dos ficheiros. A mínima e a máxima
//  contam também com os 5 min ainda abertos, para uma leitura nova aparecer
//  logo. Por série:
//    tensão     a mínima e a máxima das leituras, com o instante e a origem,
//               e a média quadrática das médias de 1 min
//    aparente   só a importada, ou também a exportada com o controlo dela no ICP:
//               a máxima das leituras, com o instante, a origem e o sentido,
//               e a média aritmética das médias de 1 min
//  e o tempo conhecido de cada um, em % da janela. Um extremo de um ficheiro
//  tem como instante o início do intervalo de 5 min dele, ou o do minuto, se
//  veio das médias. O nascimento da mínima e da máxima mostra-se na hora
//  legal: diz quando aconteceram.

#ifndef AEL_AMBITO
#define AEL_TENSAO(A_NOME, A_I, A_R, F_NOME, F_I, F_R, G, E)                                        \
  DADO(uint16_t, A_NOME##TensaoMinima##F_NOME,                                                   \
       numeroDoIndicadorEletrico(A_I, F_I, INDICADOR_TENSAO_MINIMA), 1, SEM_VALOR,               \
       .rotulo = A_R ": tensão mínima" F_R, .unidade = "V", .decimais = 1,                       \
       .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .nascimento = true,                     \
       .nascimentoComo = TEMPO_ISO, .existeSe = E)                                                          \
  DADO(OrigemDoValor, A_NOME##TensaoMinima##F_NOME##Origem,                                      \
       numeroDoIndicadorEletrico(A_I, F_I, INDICADOR_TENSAO_MINIMA_ORIGEM), 1, SEM_VALOR,        \
       .rotulo = A_R ": origem da tensão mínima" F_R, .leitura = CANAIS_DE_CONSULTA | ECRA,      \
       .grupo = G, .existeSe = E)                                                                               \
  DADO(uint16_t, A_NOME##TensaoMaxima##F_NOME,                                                   \
       numeroDoIndicadorEletrico(A_I, F_I, INDICADOR_TENSAO_MAXIMA), 1, SEM_VALOR,               \
       .rotulo = A_R ": tensão máxima" F_R, .unidade = "V", .decimais = 1,                       \
       .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .nascimento = true,                     \
       .nascimentoComo = TEMPO_ISO, .existeSe = E)                                                          \
  DADO(OrigemDoValor, A_NOME##TensaoMaxima##F_NOME##Origem,                                      \
       numeroDoIndicadorEletrico(A_I, F_I, INDICADOR_TENSAO_MAXIMA_ORIGEM), 1, SEM_VALOR,        \
       .rotulo = A_R ": origem da tensão máxima" F_R, .leitura = CANAIS_DE_CONSULTA | ECRA,      \
       .grupo = G, .existeSe = E)                                                                               \
  DADO(uint16_t, A_NOME##TensaoMedia##F_NOME,                                                    \
       numeroDoIndicadorEletrico(A_I, F_I, INDICADOR_TENSAO_MEDIA), 1, SEM_VALOR,                \
       .rotulo = A_R ": tensão média" F_R, .unidade = "V", .decimais = 1,                        \
       .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .existeSe = E)                                         \
  DADO(uint16_t, A_NOME##TempoConhecidoTensaoMinima##F_NOME,                                     \
       numeroDoIndicadorEletrico(A_I, F_I, INDICADOR_TEMPO_CONHECIDO_TENSAO_MINIMA), 1,          \
       SEM_VALOR, .rotulo = A_R ": tempo conhecido da tensão mínima" F_R, .unidade = "%",        \
       .decimais = 1, .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .existeSe = E)                          \
  DADO(uint16_t, A_NOME##TempoConhecidoTensaoMaxima##F_NOME,                                     \
       numeroDoIndicadorEletrico(A_I, F_I, INDICADOR_TEMPO_CONHECIDO_TENSAO_MAXIMA), 1,          \
       SEM_VALOR, .rotulo = A_R ": tempo conhecido da tensão máxima" F_R, .unidade = "%",        \
       .decimais = 1, .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .existeSe = E)                          \
  DADO(uint16_t, A_NOME##TempoConhecidoTensaoMedia##F_NOME,                                      \
       numeroDoIndicadorEletrico(A_I, F_I, INDICADOR_TEMPO_CONHECIDO_TENSAO_MEDIA), 1,           \
       SEM_VALOR, .rotulo = A_R ": tempo conhecido da tensão média" F_R, .unidade = "%",         \
       .decimais = 1, .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .existeSe = E)

#define AEL_APARENTE(A_NOME, A_I, A_R, S_NOME, S_I, S_R, G, E)                                      \
  DADO(uint32_t, A_NOME##AparenteMaxima##S_NOME,                                                 \
       numeroDoIndicadorEletrico(A_I, S_I, INDICADOR_APARENTE_MAXIMA), 1, SEM_VALOR,             \
       .rotulo = A_R ": potência aparente máxima" S_R, .unidade = "VA",                          \
       .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .nascimento = true,                     \
       .nascimentoComo = TEMPO_ISO, .existeSe = E)                                                          \
  DADO(OrigemDoValor, A_NOME##AparenteMaxima##S_NOME##Origem,                                    \
       numeroDoIndicadorEletrico(A_I, S_I, INDICADOR_APARENTE_MAXIMA_ORIGEM), 1, SEM_VALOR,      \
       .rotulo = A_R ": origem da potência aparente máxima" S_R,                                 \
       .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .existeSe = E)                                         \
  DADO(SentidoDaAparente, A_NOME##AparenteMaxima##S_NOME##Sentido,                               \
       numeroDoIndicadorEletrico(A_I, S_I, INDICADOR_APARENTE_MAXIMA_SENTIDO), 1, SEM_VALOR,     \
       .rotulo = A_R ": sentido da potência aparente máxima" S_R,                                \
       .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .existeSe = E)                                         \
  DADO(uint32_t, A_NOME##AparenteMedia##S_NOME,                                                  \
       numeroDoIndicadorEletrico(A_I, S_I, INDICADOR_APARENTE_MEDIA), 1, SEM_VALOR,              \
       .rotulo = A_R ": potência aparente média" S_R, .unidade = "VA",                           \
       .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .existeSe = E)                                         \
  DADO(uint16_t, A_NOME##TempoConhecidoAparenteMaxima##S_NOME,                                   \
       numeroDoIndicadorEletrico(A_I, S_I, INDICADOR_TEMPO_CONHECIDO_APARENTE_MAXIMA), 1,        \
       SEM_VALOR, .rotulo = A_R ": tempo conhecido da potência aparente máxima" S_R,             \
       .unidade = "%", .decimais = 1, .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .existeSe = E)          \
  DADO(uint16_t, A_NOME##TempoConhecidoAparenteMedia##S_NOME,                                    \
       numeroDoIndicadorEletrico(A_I, S_I, INDICADOR_TEMPO_CONHECIDO_APARENTE_MEDIA), 1,         \
       SEM_VALOR, .rotulo = A_R ": tempo conhecido da potência aparente média" S_R,              \
       .unidade = "%", .decimais = 1, .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .existeSe = E)

#define AEL_AMBITO(A_NOME, A_I, A_R, G)                                                          \
  AEL_APARENTE(A_NOME, A_I, A_R, , SERIE_TOTAL, "", G "_agregado", INDEPENDENTE)                               \
  AEL_TENSAO(A_NOME, A_I, A_R, L1, SERIE_L1, " (L1)", G "_l1", INDEPENDENTE)                                   \
  AEL_APARENTE(A_NOME, A_I, A_R, L1, SERIE_L1, " (L1)", G "_l1", TRI | SEXP | CEXP | HAN0 | HAN1)                                 \
  AEL_TENSAO(A_NOME, A_I, A_R, L2, SERIE_L2, " (L2)", G "_l2", TRI | SEXP | CEXP | HAN0 | HAN1)                                   \
  AEL_APARENTE(A_NOME, A_I, A_R, L2, SERIE_L2, " (L2)", G "_l2", TRI | SEXP | CEXP | HAN0 | HAN1)                                 \
  AEL_TENSAO(A_NOME, A_I, A_R, L3, SERIE_L3, " (L3)", G "_l3", TRI | SEXP | CEXP | HAN0 | HAN1)                                   \
  AEL_APARENTE(A_NOME, A_I, A_R, L3, SERIE_L3, " (L3)", G "_l3", TRI | SEXP | CEXP | HAN0 | HAN1)
#endif

AEL_AMBITO(hoje,          AMBITO_ELETRICO_HOJE,   "Hoje",            "hoje")
AEL_AMBITO(ultimos30Dias, AMBITO_ULTIMOS_30_DIAS, "Últimos 30 dias", "ultimos30dias")

// ============================================================================
//  A tarefa
// ============================================================================
//  Os quatro dados que todas as tarefas têm (documentação geral, 65).

DADO(uint32_t, pilhaMinimaLivre, BLOCO_DA_AGREGACAO_ELETRICA + 196, 1, SEM_VALOR,
     .rotulo = "Pilha mínima livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "tarefa")

DADO(uint32_t, pilhaTotal, BLOCO_DA_AGREGACAO_ELETRICA + 197, 1, PILHA_DA_AGREGACAO_ELETRICA,
     .rotulo = "Pilha", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa")

//  500 ms em regime, 1 s à espera.
DADO(int64_t, cadenciaMs, BLOCO_DA_AGREGACAO_ELETRICA + 198, 1, SEM_VALOR,
     .rotulo = "Cadência", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa", .tempo = TEMPO_DURACAO)

DADO(int64_t, estadoAtualizadoEmMs, BLOCO_DA_AGREGACAO_ELETRICA + 199, 1, SEM_VALOR,
     .rotulo = "Estado atualizado", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa",
     .tempo = TEMPO_IDADE)
