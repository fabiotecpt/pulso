// ============================================================================
//  relogio_dados.h — Os dados da tarefa relogio
//
//  A lista das linhas DADO da relogio (ver a documentação geral, 65). Não leva
//  #pragma once: é incluída uma vez por cada geração.
//
//  A HORA É UM PAR, O ACERTO: um UTC em segundos (utcDoAcerto) e o agoraEmMs()
//  em que esse segundo começou (acertadoEmMs). Qualquer instante do Mostrador
//  se converte em UTC por utcDoAcerto + (instante − acertadoEmMs) / 1000, com
//  a divisão por defeito. O par muda quando a hora se estabelece e quando se
//  corrige, e mais nada: entre acertos a hora anda pelo cristal.
// ============================================================================

//  A situação da hora, numa linha. A confirmação é o contador estar a dar
//  leituras aceites AGORA; sem ela a hora continua utilizável, em roda livre.
OPCOES_LISTA(SituacaoDoRelogio,
             OPCAO(HORA_A_ESPERA,        "a_espera",        "À espera da primeira leitura"),
             OPCAO(HORA_CONFIRMADA,      "confirmada",      "Confirmada pelo contador"),
             OPCAO(HORA_SEM_CONFIRMACAO, "sem_confirmacao", "Sem confirmação (roda livre)"),
             OPCAO(HORA_SALTOU,          "saltou",          "Hora do contador saltou, a reiniciar"))

//  O que diz o bit 7 do byte de estado do contador.
OPCOES_LISTA(HorarioLegal,
             OPCAO(HORARIO_DE_INVERNO, "inverno", "Inverno"),
             OPCAO(HORARIO_DE_VERAO,   "verao",   "Verão"))

//  1 = segunda .. 7 = domingo, como o contador o manda (DLMS).
OPCOES_LISTA(DiaDaSemana,
             OPCAO_COM_VALOR(DIA_SEGUNDA, 1, "segunda", "Segunda-feira"),
             OPCAO_COM_VALOR(DIA_TERCA,   2, "terca",   "Terça-feira"),
             OPCAO_COM_VALOR(DIA_QUARTA,  3, "quarta",  "Quarta-feira"),
             OPCAO_COM_VALOR(DIA_QUINTA,  4, "quinta",  "Quinta-feira"),
             OPCAO_COM_VALOR(DIA_SEXTA,   5, "sexta",   "Sexta-feira"),
             OPCAO_COM_VALOR(DIA_SABADO,  6, "sabado",  "Sábado"),
             OPCAO_COM_VALOR(DIA_DOMINGO, 7, "domingo", "Domingo"))

//  O fuso de inverno de cada região. O verão soma uma hora a todas.
OPCOES_LISTA(Regiao,
             OPCAO(REGIAO_CONTINENTE, "continente", "Continente"),
             OPCAO(REGIAO_MADEIRA,    "madeira",    "Madeira"),
             OPCAO(REGIAO_ACORES,     "acores",     "Açores"))

//  A primeira verificação que recusou a última leitura do relógio, pela
//  ordem em que se fazem. Os campos fora da gama vêm tipicamente a 0xFF, o
//  "não especificado" do contador.
OPCOES_LISTA(MotivoDaRecusa,
             OPCAO_COM_VALOR(RECUSADA_PELO_ANO,           1,  "ano",           "Ano fora da gama"),
             OPCAO_COM_VALOR(RECUSADA_PELO_MES,           2,  "mes",           "Mês fora da gama"),
             OPCAO_COM_VALOR(RECUSADA_PELO_DIA,           3,  "dia",           "Dia que não existe no mês"),
             OPCAO_COM_VALOR(RECUSADA_PELO_DIA_DA_SEMANA, 4,  "dia_da_semana", "Dia da semana fora da gama"),
             OPCAO_COM_VALOR(RECUSADA_PELA_HORA,          5,  "hora",          "Hora fora da gama"),
             OPCAO_COM_VALOR(RECUSADA_PELO_MINUTO,        6,  "minuto",        "Minuto fora da gama"),
             OPCAO_COM_VALOR(RECUSADA_PELO_SEGUNDO,       7,  "segundo",       "Segundo fora da gama"),
             OPCAO_COM_VALOR(RECUSADA_PELOS_CENTESIMOS,   8,  "centesimos",    "Centésimos fora da gama"),
             OPCAO_COM_VALOR(RECUSADA_PELO_ESTADO,        9,  "estado",        "Estado inválido ou duvidoso"),
             OPCAO_COM_VALOR(RECUSADA_PELA_SEMANA,        10, "semana",        "Dia da semana não bate com a data"),
             OPCAO_COM_VALOR(RECUSADA_PELO_VERAO,         11, "verao",         "Verão diverge da regra"))

// ============================================================================
//  A hora
// ============================================================================

DADO(SituacaoDoRelogio, situacaoDaHora, BLOCO_DO_RELOGIO + 1, 1, HORA_A_ESPERA,
     .rotulo = "Situação", .leitura = CANAIS_DE_CONSULTA, .grupo = "hora")

//  O UTC do acerto, em segundos desde 1970. Sem valor até à primeira leitura
//  aceite; a partir daí não volta a ficar sem valor neste arranque.
DADO(int64_t, acertoEmUtc, BLOCO_DO_RELOGIO + 2, 1, SEM_VALOR,
     .rotulo = "Acerto da hora, em UTC", .leitura = CANAIS_DE_CONSULTA, .grupo = "hora",
     .tempo = TEMPO_ISO_DE_UTC)

//  O agoraEmMs() em que começou o segundo utcDoAcerto. A hora ISO dele é a
//  hora do acerto.
DADO(int64_t, relogioInternoNoAcertoEmMs, BLOCO_DO_RELOGIO + 3, 1, SEM_VALOR,
     .rotulo = "Relógio interno no acerto da hora", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "hora", .tempo = TEMPO_DURACAO)

//  O desvio da hora legal em relação ao UTC, agora: o da região mais a hora
//  de verão pela regra da UE. É o que o produto aplica.
DADO(int16_t, desvioDaHoraLegal, BLOCO_DO_RELOGIO + 4, 1, SEM_VALOR,
     .rotulo = "Desvio da hora legal", .unidade = "min", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "hora")

//  O dia da semana da hora legal de agora, que a forma ISO não diz.
DADO(DiaDaSemana, diaDaSemana, BLOCO_DO_RELOGIO + 5, 1, SEM_VALOR,
     .rotulo = "Dia da semana", .leitura = CANAIS_DE_CONSULTA, .grupo = "hora")

//  A hora da publicação deste estado, em UTC, mostrada na hora legal: a hora
//  de agora, uma vez por segundo. As outras tarefas não a leem daqui: pedem-na
//  à relogioAgora. Sem valor enquanto não houver hora.
DADO(int64_t, horaDaPublicacaoEmUtc, BLOCO_DO_RELOGIO + 21, 1, SEM_VALOR,
     .rotulo = "Hora da publicação", .leitura = CANAIS_DE_CONSULTA, .grupo = "hora",
     .tempo = TEMPO_ISO_DE_UTC)

// ============================================================================
//  A região — parâmetro
// ============================================================================
//  É da relogio porque é ela que faz o fuso. A erse lê-a daqui, e pede-a
//  também pelo número (NUMERO_DA_REGIAO), para o rótulo nos logs. Mudá-la grava
//  e reinicia, como qualquer parâmetro.

DADO(Regiao, regiao, NUMERO_DA_REGIAO, 1, REGIAO_CONTINENTE,
     .rotulo = "Região", .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "regiao",
     .ajuda = "Dá o fuso: continente e Madeira em UTC+0 no inverno, Açores em UTC−1. "
              "No verão, mais uma hora.")

// ============================================================================
//  As leituras do relógio do contador
// ============================================================================

//  O instante (do Mostrador) em que a Base fez a última leitura aceite. PODE
//  SER NEGATIVO: uma leitura de antes do arranque.
DADO(int64_t, ultimaLeituraAceiteEmMs, BLOCO_DO_RELOGIO + 7, 1, SEM_VALOR,
     .rotulo = "Última leitura aceite", .leitura = CANAIS_DE_CONSULTA, .grupo = "leituras",
     .tempo = TEMPO_ISO)

//  O que o contador diz, pelo bit 7 do byte de estado da última leitura
//  aceite. A hora que o produto mostra não sai daqui, sai da regra (o
//  desvioDaHoraLegal); os dois só divergem na guarda da mudança de hora.
DADO(HorarioLegal, horarioDoContador, BLOCO_DO_RELOGIO + 8, 1, SEM_VALOR,
     .rotulo = "Horário do contador", .leitura = CANAIS_DE_CONSULTA, .grupo = "leituras")

DADO(uint32_t, leiturasDoRelogioAceites, BLOCO_DO_RELOGIO + 9, 1, 0,
     .rotulo = "Leituras aceites", .leitura = CANAIS_DE_CONSULTA, .grupo = "leituras")

DADO(uint32_t, leiturasDoRelogioRecusadas, BLOCO_DO_RELOGIO + 10, 1, 0,
     .rotulo = "Leituras recusadas", .leitura = CANAIS_DE_CONSULTA, .grupo = "leituras")

//  Porque é que a última leitura julgada foi recusada, e o valor cru que
//  falhou. Sem valor quando a última leitura foi aceite. Com a hora sem
//  confirmação, diz se é o contador a mandar o que não serve; sem motivo, a
//  leitura simplesmente não está a chegar.
DADO(MotivoDaRecusa, motivoDaRecusa, BLOCO_DO_RELOGIO + 11, 1, SEM_VALOR,
     .rotulo = "Motivo da recusa", .leitura = CANAIS_DE_CONSULTA, .grupo = "leituras")

DADO(uint16_t, valorRecusado, BLOCO_DO_RELOGIO + 12, 1, SEM_VALOR,
     .rotulo = "Valor recusado", .leitura = CANAIS_DE_CONSULTA, .grupo = "leituras")

// ============================================================================
//  As correções
// ============================================================================
//  Uma leitura aceite dá um UTC, que se compara com o que a hora em curso
//  previa. Abaixo da banda morta é ruído e não se mexe; até ao salto que
//  reinicia, acerta-se; acima, a hora interna do contador foi mudada, e o
//  produto reinicia.

//  Positivo é o contador adiantado. O instante é o do acerto que a fez.
DADO(int64_t, ultimaCorrecaoMs, BLOCO_DO_RELOGIO + 13, 1, SEM_VALOR,
     .rotulo = "Última correção", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "correcao", .tempo = TEMPO_DURACAO)

//  As duas constantes, para comparar com a última correção.
DADO(int64_t, bandaMortaMs, BLOCO_DO_RELOGIO + 14, 1, 5000,
     .rotulo = "Banda morta", .leitura = CANAIS_DE_CONSULTA, .grupo = "correcao",
     .tempo = TEMPO_DURACAO)

DADO(int64_t, saltoQueReiniciaMs, BLOCO_DO_RELOGIO + 15, 1, 60000,
     .rotulo = "Salto que reinicia", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "correcao", .tempo = TEMPO_DURACAO)

//  O salto que pediu o reinício. Sem valor enquanto não houver.
DADO(int64_t, saltoQuePediuReinicioMs, BLOCO_DO_RELOGIO + 16, 1, SEM_VALOR,
     .rotulo = "Salto que pediu reinício", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "correcao", .tempo = TEMPO_DURACAO)

// ============================================================================
//  A tarefa
// ============================================================================
//  Os quatro dados que todas as tarefas têm (documentação geral, 65).

DADO(uint32_t, pilhaMinimaLivre, BLOCO_DO_RELOGIO + 17, 1, SEM_VALOR,
     .rotulo = "Pilha mínima livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "tarefa")

DADO(uint32_t, pilhaTotal, BLOCO_DO_RELOGIO + 18, 1, PILHA_DO_RELOGIO,
     .rotulo = "Pilha", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa")

DADO(int64_t, cadenciaMs, BLOCO_DO_RELOGIO + 19, 1, SEM_VALOR,
     .rotulo = "Cadência", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa", .tempo = TEMPO_DURACAO)

DADO(int64_t, estadoAtualizadoEmMs, BLOCO_DO_RELOGIO + 20, 1, SEM_VALOR,
     .rotulo = "Estado atualizado", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa",
     .tempo = TEMPO_IDADE)
