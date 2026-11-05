// ============================================================================
//  agregacao_energia_dados.h — Os dados da tarefa agregacao_energia
//
//  O ÚNICO sítio onde um dado da agregacao_energia é declarado.
//
//  NÃO LEVA #pragma once: é incluído várias vezes, pelo gerar_estado.h, pelo
//  gerar_tabela.h e pelo dados.h, com a macro DADO definida de cada vez de
//  forma diferente.
//
//  TRÊS BLOCOS (vocabulario.h)
//    11000 a 11199   os dados da tarefa: parâmetros, situação, motor, anel,
//                    reconstrução, ficheiro, dia típico, perfil e os quatro
//                    comuns
//    11200 a 13999   as grandezas, pela fórmula numeroDaEnergia: âmbito ×
//                    série × conta × casa, cada uma com folga
//
//  AS GRANDEZAS declaram-se por macros (AE_AMBITO e as de dentro), que se
//  expandem em linhas DADO: cada uma é um DADO como os outros, com nome,
//  número, rótulo e propriedades, e passa pelas mesmas verificações. Um
//  âmbito são 120 linhas: 4 séries × (3 contas × 9 casas + 3 indicadores).
//
//  CADA GRANDEZA TEM O SEU NASCIMENTO: o instante da leitura mais recente que
//  entrou no balde dela. É lida sozinha, pelo número, pelo ecrã e pela API, e
//  leva a idade consigo.
//
//  O QUE O CONTADOR NÃO TEM fica com a marca naoExisteNoContador: as fases num
//  monofásico, o excedente e o cancelado sem exportação.
//
//  O TOTAL NÃO É A SOMA DAS FASES: o total vem dos totalizadores agregados, que
//  são os que se faturam; as fases são o diagnóstico de cada uma.
// ============================================================================

// ============================================================================
//  As opções
// ============================================================================

//  Como se reparte uma lacuna (a energia que a Base não leu enquanto faltou,
//  conhecida só no fim, pela diferença dos totalizadores).
OPCOES_LISTA(MetodoDasLacunas,
             OPCAO(LACUNAS_PELO_PERFIL,          "perfil",             "Pelo perfil de consumo"),
             OPCAO(LACUNAS_A_POTENCIA_CONSTANTE, "potencia_constante", "A potência constante"))

//  O que a tarefa está a fazer, pela ordem em que se espera.
//    à espera do mundo     a sondagem_mundo ainda não apurou o contador
//    à espera da hora      a relogio ainda não tem hora
//    à espera da ERSE      a erse ainda não classifica
//    à espera das leituras o A+ (e o A−, com exportação) ainda não chegaram frescos
//    a reconstruir         a ler os ficheiros de energia
//    em regime             a agregar
//    parada                o mundo foi retirado em regime: vem aí um reinício
OPCOES_LISTA(SituacaoDaAgregacaoEnergia,
             OPCAO(AGREGACAO_A_ESPERA_DO_MUNDO,     "a_espera_do_mundo",     "À espera do mundo"),
             OPCAO(AGREGACAO_A_ESPERA_DA_FLASH,     "a_espera_da_flash",     "À espera da flash"),
             OPCAO(AGREGACAO_A_ESPERA_DA_HORA,      "a_espera_da_hora",      "À espera da hora"),
             OPCAO(AGREGACAO_A_ESPERA_DA_ERSE,      "a_espera_da_erse",      "À espera da ERSE"),
             OPCAO(AGREGACAO_A_ESPERA_DAS_LEITURAS, "a_espera_das_leituras", "À espera das leituras"),
             OPCAO(AGREGACAO_A_RECONSTRUIR,         "a_reconstruir",         "A reconstruir"),
             OPCAO(AGREGACAO_EM_REGIME,             "em_regime",             "Em regime"),
             OPCAO(AGREGACAO_PARADA,                "parada",                "Parada, a reiniciar"))

//  Como acabou a reconstrução do arranque.
//    sem ficheiros   sem flash, ou sem janela para ler
//    concluída       leu até ao fim
//    leitura falhou  a leitura parou a meio; o que se leu até aí conta
OPCOES_LISTA(ResultadoDaReconstrucao,
             OPCAO(RECONSTRUCAO_SEM_FICHEIROS,   "sem_ficheiros",   "Sem ficheiros"),
             OPCAO(RECONSTRUCAO_CONCLUIDA,       "concluida",       "Concluída"),
             OPCAO(RECONSTRUCAO_LEITURA_FALHOU,  "leitura_falhou",  "A leitura falhou"))

// ============================================================================
//  Os parâmetros
// ============================================================================

DADO(uint8_t, diaDeFaturacao, BLOCO_DA_AGREGACAO_ENERGIA + 1, 1, 1,
     .rotulo = "Dia de faturação", .restricao = intervalo(1, 28),
     .leitura = CANAIS_DE_CONFIGURACAO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "parametros",
     .ajuda = "O dia do mês em que começa cada fatura, à meia-noite legal; de 1 a 28, "
              "para existir em todos os meses.")

DADO(MetodoDasLacunas, metodoDasLacunas, BLOCO_DA_AGREGACAO_ENERGIA + 2, 1, LACUNAS_PELO_PERFIL,
     .rotulo = "Repartição das lacunas", .leitura = CANAIS_DE_CONFIGURACAO,
     .escrita = CANAIS_DE_CONFIGURACAO, .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "parametros",
     .ajuda = "Como se reparte pelos quartos a energia de quando a Base faltou: pela forma "
              "do consumo dos últimos sete dias, ou por igual no tempo.")

//  Em décimas: 20 é 2,0 vezes a potência contratada.
DADO(uint8_t, fatorDeImportacao, BLOCO_DA_AGREGACAO_ENERGIA + 3, 1, 20,
     .rotulo = "Salto máximo do A+", .unidade = "×", .decimais = 1, .restricao = intervalo(10, 100),
     .leitura = CANAIS_DE_CONFIGURACAO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "parametros",
     .ajuda = "Um A+ que sobe mais do que isto vezes a potência contratada, no tempo entre "
              "dois registos, é um corte, e não energia.")

DADO(uint8_t, fatorDeExportacao, BLOCO_DA_AGREGACAO_ENERGIA + 4, 1, 20,
     .rotulo = "Salto máximo do A−", .unidade = "×", .decimais = 1, .restricao = intervalo(10, 100),
     .leitura = CANAIS_DE_CONFIGURACAO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "parametros",
     .ajuda = "Um A− que sobe mais do que isto vezes a potência contratada, no tempo entre "
              "dois registos, é um corte, e não energia.")

// ============================================================================
//  A situação
// ============================================================================

DADO(SituacaoDaAgregacaoEnergia, situacao, BLOCO_DA_AGREGACAO_ENERGIA + 10, 1,
     AGREGACAO_A_ESPERA_DO_MUNDO,
     .rotulo = "Situação", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "situacao")

//  Os intervalos dizem-se do primeiro ao último segundo (o fim acaba em :59).
//  Os inícios dos âmbitos, à meia-noite legal, e o fim da fatura, que é até
//  onde vai a estimativa.
DADO(int64_t, hojeInicioEmUtc, BLOCO_DA_AGREGACAO_ENERGIA + 11, 1, SEM_VALOR,
     .rotulo = "Hoje: início", .leitura = CANAIS_DE_CONSULTA, .grupo = "situacao",
     .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, faturaInicioEmUtc, BLOCO_DA_AGREGACAO_ENERGIA + 12, 1, SEM_VALOR,
     .rotulo = "Fatura: início", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "situacao",
     .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, faturaFimEmUtc, BLOCO_DA_AGREGACAO_ENERGIA + 13, 1, SEM_VALOR,
     .rotulo = "Fatura: fim", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "situacao",
     .tempo = TEMPO_ISO_DE_UTC)

// ============================================================================
//  O quarto em vigor
// ============================================================================
//  A parte medida do quarto em vigor, que entra nos âmbitos como provisória.
//  O saldo é o de até agora: só fica decidido quando o quarto fecha, e uma
//  exportação no fim pode anular um consumo do princípio. Diz se o quarto vai
//  com excedente, para se ligar alguma coisa que o aproveite. Os brutos são o
//  A+ e o A− do quarto, antes do balanço. O início e o fim servem todas as séries.

DADO(int64_t, quartoEmVigorInicioEmUtc, BLOCO_DA_AGREGACAO_ENERGIA + 14, 1, SEM_VALOR,
     .rotulo = "Quarto em vigor: início", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "quarto_em_vigor", .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, quartoEmVigorFimEmUtc, BLOCO_DA_AGREGACAO_ENERGIA + 15, 1, SEM_VALOR,
     .rotulo = "Quarto em vigor: fim", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "quarto_em_vigor", .tempo = TEMPO_ISO_DE_UTC)

//  O saldo e os brutos, por série: 11140 + série × 10 + conta (como o perfil),
//  com o consumo, o excedente e o cancelado nas contas, e os brutos A+ e A− em
//  +3 e +4. As fases são o diagnóstico de cada uma; o que se fatura é o total.
#ifndef AE_QUARTO_EM_VIGOR
//  E é o .existeSe da série; E_EXPORTACAO, o do excedente, do cancelado e do
//  A−, que só existem com exportação.
#define AE_QUARTO_EM_VIGOR(S_NOME, S_I, S_R, G, E, E_EXPORTACAO)                                    DADO(int64_t, quartoEmVigorConsumo##S_NOME,                                                            BLOCO_DA_AGREGACAO_ENERGIA + 140 + (S_I) * 10 + CONTA_CONSUMO, 1, SEM_VALOR,                      .rotulo = "Quarto em vigor: consumo" S_R, .unidade = "kWh", .decimais = 3,                        .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .nascimento = true, .existeSe = E)         DADO(int64_t, quartoEmVigorExcedente##S_NOME,                                                          BLOCO_DA_AGREGACAO_ENERGIA + 140 + (S_I) * 10 + CONTA_EXCEDENTE, 1, SEM_VALOR,                    .rotulo = "Quarto em vigor: excedente" S_R, .unidade = "kWh", .decimais = 3,                      .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .nascimento = true,                             .existeSe = E_EXPORTACAO)                                                                    DADO(int64_t, quartoEmVigorCancelado##S_NOME,                                                          BLOCO_DA_AGREGACAO_ENERGIA + 140 + (S_I) * 10 + CONTA_CANCELADO, 1, SEM_VALOR,                    .rotulo = "Quarto em vigor: cancelado" S_R, .unidade = "kWh", .decimais = 3,                      .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .nascimento = true,                             .existeSe = E_EXPORTACAO)                                                                    DADO(int64_t, quartoEmVigorBrutoImportado##S_NOME,                                                     BLOCO_DA_AGREGACAO_ENERGIA + 143 + (S_I) * 10, 1, SEM_VALOR,                                      .rotulo = "Quarto em vigor: bruto A+" S_R, .unidade = "kWh", .decimais = 3,                       .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .nascimento = true, .existeSe = E)         DADO(int64_t, quartoEmVigorBrutoExportado##S_NOME,                                                     BLOCO_DA_AGREGACAO_ENERGIA + 144 + (S_I) * 10, 1, SEM_VALOR,                                      .rotulo = "Quarto em vigor: bruto A−" S_R, .unidade = "kWh", .decimais = 3,                       .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .nascimento = true,                             .existeSe = E_EXPORTACAO)
#endif

AE_QUARTO_EM_VIGOR(, SERIE_TOTAL, "", "quarto_em_vigor", INDEPENDENTE, MONO | TRI | CEXP | HAN0 | HAN1)
AE_QUARTO_EM_VIGOR(L1, SERIE_L1, " (L1)", "quarto_em_vigor_l1", TRI | SEXP | CEXP | HAN0 | HAN1,
                   TRI | CEXP | HAN0 | HAN1)
AE_QUARTO_EM_VIGOR(L2, SERIE_L2, " (L2)", "quarto_em_vigor_l2", TRI | SEXP | CEXP | HAN0 | HAN1,
                   TRI | CEXP | HAN0 | HAN1)
AE_QUARTO_EM_VIGOR(L3, SERIE_L3, " (L3)", "quarto_em_vigor_l3", TRI | SEXP | CEXP | HAN0 | HAN1,
                   TRI | CEXP | HAN0 | HAN1)

// ============================================================================
//  O motor da série total
// ============================================================================
//  As fases têm cada uma o seu motor, com os mesmos contadores; publicam-se
//  só os do total, que é o que se fatura, e os saltos das fases somados.

DADO(int64_t, ultimoPosteEmUtc, BLOCO_DA_AGREGACAO_ENERGIA + 30, 1, SEM_VALOR,
     .rotulo = "Último poste", .leitura = CANAIS_DE_CONSULTA, .grupo = "motor",
     .tempo = TEMPO_ISO_DE_UTC)

DADO(bool, lacunaAberta, BLOCO_DA_AGREGACAO_ENERGIA + 31, 1, false,
     .rotulo = "Lacuna aberta", .leitura = CANAIS_DE_CONSULTA, .grupo = "motor")

//  O último poste antes da lacuna aberta; sem valor sem ela.
DADO(int64_t, lacunaDesdeEmUtc, BLOCO_DA_AGREGACAO_ENERGIA + 32, 1, SEM_VALOR,
     .rotulo = "Lacuna desde", .leitura = CANAIS_DE_CONSULTA, .grupo = "motor",
     .tempo = TEMPO_ISO_DE_UTC)

DADO(uint32_t, registosSemPoste, BLOCO_DA_AGREGACAO_ENERGIA + 33, 1, 0,
     .rotulo = "Posições antes do primeiro poste", .leitura = CANAIS_DE_CONSULTA, .grupo = "motor")

DADO(uint32_t, registosEmFalta, BLOCO_DA_AGREGACAO_ENERGIA + 34, 1, 0,
     .rotulo = "Posições em falta", .leitura = CANAIS_DE_CONSULTA, .grupo = "motor")

DADO(uint32_t, quartosMedidos, BLOCO_DA_AGREGACAO_ENERGIA + 35, 1, 0,
     .rotulo = "Quartos medidos", .leitura = CANAIS_DE_CONSULTA, .grupo = "motor")

DADO(uint32_t, interpolacoes, BLOCO_DA_AGREGACAO_ENERGIA + 36, 1, 0,
     .rotulo = "Interpolações", .leitura = CANAIS_DE_CONSULTA, .grupo = "motor")

DADO(uint32_t, lacunasRepartidas, BLOCO_DA_AGREGACAO_ENERGIA + 37, 1, 0,
     .rotulo = "Lacunas repartidas", .leitura = CANAIS_DE_CONSULTA, .grupo = "motor")

DADO(uint32_t, lacunasPeloPerfil, BLOCO_DA_AGREGACAO_ENERGIA + 38, 1, 0,
     .rotulo = "Lacunas pelo perfil", .leitura = CANAIS_DE_CONSULTA, .grupo = "motor")

DADO(uint32_t, lacunasAPotenciaConstante, BLOCO_DA_AGREGACAO_ENERGIA + 39, 1, 0,
     .rotulo = "Lacunas a potência constante", .leitura = CANAIS_DE_CONSULTA, .grupo = "motor")

DADO(uint32_t, cortes, BLOCO_DA_AGREGACAO_ENERGIA + 40, 1, 0,
     .rotulo = "Cortes", .leitura = CANAIS_DE_CONSULTA, .grupo = "motor")

DADO(uint32_t, descontinuidades, BLOCO_DA_AGREGACAO_ENERGIA + 41, 1, 0,
     .rotulo = "Descontinuidades", .leitura = CANAIS_DE_CONSULTA, .grupo = "motor")

DADO(uint32_t, descontinuidadesNasFases, BLOCO_DA_AGREGACAO_ENERGIA + 42, 1, 0,
     .rotulo = "Descontinuidades nas fases", .leitura = CANAIS_DE_CONSULTA, .grupo = "motor")

//  Leituras que chegaram velhas demais para entrar em limite nenhum.
DADO(uint32_t, amostrasIgnoradas, BLOCO_DA_AGREGACAO_ENERGIA + 43, 1, 0,
     .rotulo = "Leituras ignoradas", .leitura = CANAIS_DE_CONSULTA, .grupo = "motor")

// ============================================================================
//  O anel, visto de fora
// ============================================================================
//  O anel não é dado: vê-se pelo comando anel da consola. Aqui fica só se
//  existe, até onde está em dia e quantas casas têm energia, na série total.

DADO(bool, anelEmMemoria, BLOCO_DA_AGREGACAO_ENERGIA + 50, 1, false,
     .rotulo = "Anel em memória", .leitura = CANAIS_DE_CONSULTA, .grupo = "anel")

//  O último segundo do quarto mais recente do anel.
DADO(int64_t, anelFimEmUtc, BLOCO_DA_AGREGACAO_ENERGIA + 51, 1, SEM_VALOR,
     .rotulo = "Anel: fim", .leitura = CANAIS_DE_CONSULTA, .grupo = "anel",
     .tempo = TEMPO_ISO_DE_UTC)

DADO(uint16_t, casasDoAnelComEnergia, BLOCO_DA_AGREGACAO_ENERGIA + 52, 1, SEM_VALOR,
     .rotulo = "Casas com energia", .leitura = CANAIS_DE_CONSULTA, .grupo = "anel")

// ============================================================================
//  A reconstrução
// ============================================================================

DADO(ResultadoDaReconstrucao, resultadoDaReconstrucao, BLOCO_DA_AGREGACAO_ENERGIA + 60, 1, SEM_VALOR,
     .rotulo = "Reconstrução", .leitura = CANAIS_DE_CONSULTA, .grupo = "reconstrucao")

DADO(int64_t, reconstrucaoIniciadaEmMs, BLOCO_DA_AGREGACAO_ENERGIA + 61, 1, SEM_VALOR,
     .rotulo = "Reconstrução iniciada", .leitura = CANAIS_DE_CONSULTA, .grupo = "reconstrucao",
     .tempo = TEMPO_ISO)

DADO(int64_t, reconstrucaoConcluidaEmMs, BLOCO_DA_AGREGACAO_ENERGIA + 62, 1, SEM_VALOR,
     .rotulo = "Reconstrução concluída", .leitura = CANAIS_DE_CONSULTA, .grupo = "reconstrucao",
     .tempo = TEMPO_ISO)

//  Do início ao fim da reconstrução: a leitura dos ficheiros e as contas.
DADO(int64_t, duracaoDaReconstrucaoMs, BLOCO_DA_AGREGACAO_ENERGIA + 63, 1, SEM_VALOR,
     .rotulo = "Duração da reconstrução", .leitura = CANAIS_DE_CONSULTA, .grupo = "reconstrucao",
     .tempo = TEMPO_DURACAO)

//  De onde se começou a ler: sete dias antes do primeiro poste, para haver
//  dia típico.
DADO(int64_t, reconstrucaoDesdeEmUtc, BLOCO_DA_AGREGACAO_ENERGIA + 64, 1, SEM_VALOR,
     .rotulo = "Reconstrução desde", .leitura = CANAIS_DE_CONSULTA, .grupo = "reconstrucao",
     .tempo = TEMPO_ISO_DE_UTC)

DADO(uint32_t, registosLidosNaReconstrucao, BLOCO_DA_AGREGACAO_ENERGIA + 65, 1, 0,
     .rotulo = "Registos lidos", .leitura = CANAIS_DE_CONSULTA, .grupo = "reconstrucao")

// ============================================================================
//  O ficheiro de energia
// ============================================================================
//  Um registo de 5 min por limite decidido: o do total no ficheiro de
//  energia, e o das três fases juntas no tri-energia.

DADO(uint32_t, registosEntregues, BLOCO_DA_AGREGACAO_ENERGIA + 70, 1, 0,
     .rotulo = "Registos entregues", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiro")

DADO(uint32_t, registosRecusados, BLOCO_DA_AGREGACAO_ENERGIA + 71, 1, 0,
     .rotulo = "Registos recusados", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiro")

DADO(int64_t, ultimoRegistoEmUtc, BLOCO_DA_AGREGACAO_ENERGIA + 72, 1, SEM_VALOR,
     .rotulo = "Último registo", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiro",
     .tempo = TEMPO_ISO_DE_UTC)

// ============================================================================
//  O dia típico da série total
// ============================================================================
//  As 24 horas legais das últimas 168 h, tiradas do anel. Refaz-se a cada
//  quarto que fecha, menos com uma lacuna aberta, e quando uma lacuna abre
//  (com as 168 h antes dela). As durações são das passagens em regime: as da
//  reconstrução não contam, para não esconderem o custo de todos os dias.

DADO(int64_t, diaTipicoRefeitoEmMs, BLOCO_DA_AGREGACAO_ENERGIA + 80, 1, SEM_VALOR,
     .rotulo = "Dia típico refeito", .leitura = CANAIS_DE_CONSULTA, .grupo = "dia_tipico",
     .tempo = TEMPO_ISO)

//  O fim da janela: o último segundo antes do quarto em que ela acaba.
DADO(int64_t, diaTipicoFimEmUtc, BLOCO_DA_AGREGACAO_ENERGIA + 81, 1, SEM_VALOR,
     .rotulo = "Dia típico: fim", .leitura = CANAIS_DE_CONSULTA, .grupo = "dia_tipico",
     .tempo = TEMPO_ISO_DE_UTC)

//  Uma hora vale com pelo menos 30 min conhecidos em pelo menos 2 dias; com
//  menos de 12 horas válidas, não há média nem estimativa.
DADO(uint8_t, horasValidasDoDiaTipico, BLOCO_DA_AGREGACAO_ENERGIA + 82, 1, SEM_VALOR,
     .rotulo = "Horas válidas", .leitura = CANAIS_DE_CONSULTA, .grupo = "dia_tipico")

//  As durações são de processador, pelo contador da tarefa no FreeRTOS: sem o
//  tempo das outras tarefas nem o das pausas, que no de parede fazia o mesmo
//  cálculo variar entre 40 e 70 ms.
DADO(uint32_t, duracaoCalculoDoDiaTipico, BLOCO_DA_AGREGACAO_ENERGIA + 83, 1, SEM_VALOR,
     .rotulo = "Duração do último cálculo", .unidade = "µs", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "dia_tipico")

DADO(uint32_t, duracaoMaximaCalculoDoDiaTipico, BLOCO_DA_AGREGACAO_ENERGIA + 84, 1, SEM_VALOR,
     .rotulo = "Duração máxima do cálculo", .unidade = "µs", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "dia_tipico")

// ============================================================================
//  O perfil, por série
// ============================================================================
//  A potência média de cada hora legal (0 a 23) do dia típico, em W, por
//  conta, já com as horas inválidas interpoladas: é com ela que se repartem as
//  lacunas. As horas válidas são as medidas. Sem valor antes do primeiro dia
//  típico.

#ifndef AE_PERFIL
//  E é o .existeSe da série; E_EXPORTACAO, o do excedente e do cancelado, que
//  só existem com exportação.
#define AE_PERFIL(S_NOME, S_I, S_R, G, E, E_EXPORTACAO)                                           \
  DADO(uint32_t, perfilDoConsumo##S_NOME, BLOCO_DA_AGREGACAO_ENERGIA + 100 + (S_I) * 10, 24,      \
       SEM_VALOR, .rotulo = "Perfil do consumo" S_R, .unidade = "W",                              \
       .leitura = CANAIS_DE_CONSULTA, .grupo = G, .existeSe = E)                                  \
  DADO(uint32_t, perfilDoExcedente##S_NOME, BLOCO_DA_AGREGACAO_ENERGIA + 101 + (S_I) * 10, 24,    \
       SEM_VALOR, .rotulo = "Perfil do excedente" S_R, .unidade = "W",                            \
       .leitura = CANAIS_DE_CONSULTA, .grupo = G, .existeSe = E_EXPORTACAO)                       \
  DADO(uint32_t, perfilDoCancelado##S_NOME, BLOCO_DA_AGREGACAO_ENERGIA + 102 + (S_I) * 10, 24,    \
       SEM_VALOR, .rotulo = "Perfil do cancelado" S_R, .unidade = "W",                            \
       .leitura = CANAIS_DE_CONSULTA, .grupo = G, .existeSe = E_EXPORTACAO)                       \
  DADO(bool, perfilHorasValidas##S_NOME, BLOCO_DA_AGREGACAO_ENERGIA + 103 + (S_I) * 10, 24,       \
       SEM_VALOR, .rotulo = "Perfil, horas válidas" S_R, .leitura = CANAIS_DE_CONSULTA,           \
       .grupo = G, .existeSe = E)                                                                 \
  DADO(int64_t, ultimaLacunaPeloPerfil##S_NOME##EmUtc, BLOCO_DA_AGREGACAO_ENERGIA + 104 + (S_I) * 10, \
       1, SEM_VALOR, .rotulo = "Última lacuna pelo perfil" S_R, .leitura = CANAIS_DE_CONSULTA,    \
       .grupo = G, .tempo = TEMPO_ISO_DE_UTC, .existeSe = E)
#endif

AE_PERFIL(, SERIE_TOTAL, "", "perfil", INDEPENDENTE, MONO | TRI | CEXP | HAN0 | HAN1)
AE_PERFIL(L1, SERIE_L1, " (L1)", "perfil_l1", TRI | SEXP | CEXP | HAN0 | HAN1, TRI | CEXP | HAN0 | HAN1)
AE_PERFIL(L2, SERIE_L2, " (L2)", "perfil_l2", TRI | SEXP | CEXP | HAN0 | HAN1, TRI | CEXP | HAN0 | HAN1)
AE_PERFIL(L3, SERIE_L3, " (L3)", "perfil_l3", TRI | SEXP | CEXP | HAN0 | HAN1, TRI | CEXP | HAN0 | HAN1)

// ============================================================================
//  As grandezas
// ============================================================================
//  Em Wh, mostradas em kWh. Por âmbito e por série:
//    simples       a conta toda, com a energia por classificar
//    em cada ciclo vazio, ponta, cheia e fora de vazio (a cheia mais a ponta)
//  e os indicadores:
//    tempo conhecido     o tempo do âmbito com energia conhecida, em % e em ms
//    período certo       a energia que não veio de uma lacuna a cavalo de dois
//                        períodos ou dois dias
//
//  Na média, as grandezas são um dia do dia típico (as últimas 168 h); na
//  estimativa, até ao fim da fatura. Sem horas válidas que cheguem no dia
//  típico, a média e a estimativa ficam sem valor, e a média mostra só o tempo
//  conhecido, para se ver porquê. Na estimativa, o tempo conhecido é o da
//  fatura contra o mês de faturação inteiro (quanto dela é medido), e o
//  período certo é o da energia da estimativa toda.

#ifndef AE_GRANDEZA
//  E é o .existeSe: as fases só existem no trifásico, e o excedente e o
//  cancelado só com exportação.
#define AE_GRANDEZA(NOME, A_I, S_I, C_I, CASA, R, G, E)                                          \
  DADO(int64_t, NOME, numeroDaEnergia(A_I, S_I, C_I, CASA), 1, SEM_VALOR, .rotulo = R,            \
       .unidade = "kWh", .decimais = 3, .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G,         \
       .nascimento = true, .existeSe = E)

//  O nome e o rótulo vão pela ordem âmbito, ciclo, conta, período e fase, a fase
//  no fim como no codec_mundo; o simples ocupa o lugar do ciclo e não tem
//  período, e o total não tem fase.
#define AE_CICLO(A_NOME, A_I, A_R, S_NOME, S_I, S_R, G, C_NOME, C_I, C_R, K_NOME, K_BASE, K_R, E)  \
  AE_GRANDEZA(A_NOME##Ciclo##K_NOME##C_NOME##Vazio##S_NOME, A_I, S_I, C_I,                        \
              (K_BASE) + PERIODO_VAZIO, A_R " Ciclo " K_R " " C_R " Vazio" S_R, G, E)             \
  AE_GRANDEZA(A_NOME##Ciclo##K_NOME##C_NOME##Ponta##S_NOME, A_I, S_I, C_I,                        \
              (K_BASE) + PERIODO_PONTA, A_R " Ciclo " K_R " " C_R " Ponta" S_R, G, E)             \
  AE_GRANDEZA(A_NOME##Ciclo##K_NOME##C_NOME##Cheia##S_NOME, A_I, S_I, C_I,                        \
              (K_BASE) + PERIODO_CHEIA, A_R " Ciclo " K_R " " C_R " Cheia" S_R, G, E)             \
  AE_GRANDEZA(A_NOME##Ciclo##K_NOME##C_NOME##ForaDeVazio##S_NOME, A_I, S_I, C_I,                  \
              (K_BASE) + CASA_DO_FORA_DE_VAZIO, A_R " Ciclo " K_R " " C_R " Fora de Vazio" S_R, G, E)

#define AE_CONTA(A_NOME, A_I, A_R, S_NOME, S_I, S_R, G, C_NOME, C_I, C_R, E)                      \
  AE_GRANDEZA(A_NOME##Simples##C_NOME##S_NOME, A_I, S_I, C_I, CASA_DO_SIMPLES,                    \
              A_R " Simples " C_R S_R, G, E)                                                      \
  AE_CICLO(A_NOME, A_I, A_R, S_NOME, S_I, S_R, G, C_NOME, C_I, C_R, Diario,                       \
           CASAS_DO_CICLO_DIARIO, "Diário", E)                                                    \
  AE_CICLO(A_NOME, A_I, A_R, S_NOME, S_I, S_R, G, C_NOME, C_I, C_R, Semanal,                      \
           CASAS_DO_CICLO_SEMANAL, "Semanal", E)

#define AE_INDICADORES(A_NOME, A_I, A_R, S_NOME, S_I, S_R, G, E)                                  \
  DADO(uint16_t, A_NOME##TempoConhecido##S_NOME,                                                  \
       numeroDoIndicadorDaEnergia(A_I, S_I, INDICADOR_TEMPO_CONHECIDO), 1, SEM_VALOR,             \
       .rotulo = A_R ": tempo conhecido" S_R, .unidade = "%", .decimais = 1,                      \
       .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .existeSe = E)                           \
  DADO(uint16_t, A_NOME##PeriodoCerto##S_NOME,                                                    \
       numeroDoIndicadorDaEnergia(A_I, S_I, INDICADOR_PERIODO_CERTO), 1, SEM_VALOR,               \
       .rotulo = A_R ": período certo" S_R, .unidade = "%", .decimais = 1,                        \
       .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .existeSe = E)                           \
  DADO(int64_t, A_NOME##TempoConhecido##S_NOME##Ms,                                               \
       numeroDoIndicadorDaEnergia(A_I, S_I, INDICADOR_TEMPO_CONHECIDO_MS), 1, SEM_VALOR,          \
       .rotulo = A_R ": tempo conhecido" S_R, .leitura = CANAIS_DE_CONSULTA,                      \
       .grupo = G, .tempo = TEMPO_DURACAO, .existeSe = E)

//  E é o .existeSe da série; E_EXPORTACAO, o do excedente e do cancelado.
#define AE_SERIE(A_NOME, A_I, A_R, S_NOME, S_I, S_R, G, E, E_EXPORTACAO)                          \
  AE_CONTA(A_NOME, A_I, A_R, S_NOME, S_I, S_R, G, Consumo, CONTA_CONSUMO, "Consumo", E)           \
  AE_CONTA(A_NOME, A_I, A_R, S_NOME, S_I, S_R, G, Excedente, CONTA_EXCEDENTE, "Excedente",        \
           E_EXPORTACAO)                                                                          \
  AE_CONTA(A_NOME, A_I, A_R, S_NOME, S_I, S_R, G, Cancelado, CONTA_CANCELADO, "Cancelado",        \
           E_EXPORTACAO)                                                                          \
  AE_INDICADORES(A_NOME, A_I, A_R, S_NOME, S_I, S_R, G, E)

#define AE_AMBITO(A_NOME, A_I, A_R, G)                                                            \
  AE_SERIE(A_NOME, A_I, A_R, , SERIE_TOTAL, "", G, INDEPENDENTE,                                  \
           MONO | TRI | CEXP | HAN0 | HAN1)                                                       \
  AE_SERIE(A_NOME, A_I, A_R, L1, SERIE_L1, " (L1)", G "_l1", TRI | SEXP | CEXP | HAN0 | HAN1,     \
           TRI | CEXP | HAN0 | HAN1)                                                              \
  AE_SERIE(A_NOME, A_I, A_R, L2, SERIE_L2, " (L2)", G "_l2", TRI | SEXP | CEXP | HAN0 | HAN1,     \
           TRI | CEXP | HAN0 | HAN1)                                                              \
  AE_SERIE(A_NOME, A_I, A_R, L3, SERIE_L3, " (L3)", G "_l3", TRI | SEXP | CEXP | HAN0 | HAN1,     \
           TRI | CEXP | HAN0 | HAN1)
#endif

AE_AMBITO(hoje,       AMBITO_HOJE,       "Hoje",                 "hoje")
AE_AMBITO(fatura,     AMBITO_FATURA,     "Fatura em curso",      "fatura")
AE_AMBITO(media,      AMBITO_MEDIA,      "Média diária",         "media")
AE_AMBITO(estimativa, AMBITO_ESTIMATIVA, "Estimativa da fatura", "estimativa")

// ============================================================================
//  A tarefa
// ============================================================================
//  Os quatro dados que todas as tarefas têm (arquitetura.md).

DADO(uint32_t, pilhaMinimaLivre, BLOCO_DA_AGREGACAO_ENERGIA + 196, 1, SEM_VALOR,
     .rotulo = "Pilha mínima livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "tarefa")

DADO(uint32_t, pilhaTotal, BLOCO_DA_AGREGACAO_ENERGIA + 197, 1, PILHA_DA_AGREGACAO_ENERGIA,
     .rotulo = "Pilha", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa")

//  500 ms em regime, 1 s à espera.
DADO(int64_t, cadenciaMs, BLOCO_DA_AGREGACAO_ENERGIA + 198, 1, SEM_VALOR,
     .rotulo = "Cadência", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa", .tempo = TEMPO_DURACAO)

DADO(int64_t, estadoAtualizadoEmMs, BLOCO_DA_AGREGACAO_ENERGIA + 199, 1, SEM_VALOR,
     .rotulo = "Estado atualizado", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa",
     .tempo = TEMPO_IDADE)
