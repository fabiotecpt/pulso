// ============================================================================
//  ambiente_dados.h — Os dados da tarefa ambiente
//
//  O ÚNICO sítio onde um dado do ambiente é declarado.
//
//  NÃO LEVA #pragma once: é incluído várias vezes, pelo gerar_estado.h, pelo
//  gerar_tabela.h e pelo dados.h, com a macro DADO definida de cada vez de
//  forma diferente.
//
//  UM BLOCO (vocabulario.h)
//    20000 a 20199   os dados da tarefa: parâmetros, situação, o valor atual,
//                    o último quarto de hora fechado, o sensor, os ficheiros,
//                    a reconstrução e os quatro comuns
//    20200 a 20399   os indicadores de hoje e dos últimos 30 dias, pela
//                    fórmula numeroDoIndicadorDoAmbiente: âmbito × indicador.
//                    De 20400 a 20499, reservado para os 365 dias
//
//  NÃO DEPENDE DO CONTADOR: todos os dados são INDEPENDENTE.
//
//  AS ESCALAS: a temperatura em décimas de °C, num int16; a humidade em %
//  inteiros, num uint8, como no ficheiro. As contas fazem-se com a resolução
//  toda do sensor, e só no fim se arredonda.
// ============================================================================

// ============================================================================
//  As opções
// ============================================================================

//  O que a tarefa está a fazer, pela ordem em que se espera. As leituras do
//  sensor correm sempre; o que espera é a agregação.
//    à espera da flash   a montagem ainda não está decidida
//    à espera da hora    a relogio ainda não tem hora
//    a reconstruir       a ler os ficheiros dos últimos 30 dias
//    em regime           a agregar
OPCOES_LISTA(SituacaoDoAmbiente,
             OPCAO(AMBIENTE_A_ESPERA_DA_FLASH, "a_espera_da_flash", "À espera da flash"),
             OPCAO(AMBIENTE_A_ESPERA_DA_HORA,  "a_espera_da_hora",  "À espera da hora"),
             OPCAO(AMBIENTE_A_RECONSTRUIR,     "a_reconstruir",     "A reconstruir"),
             OPCAO(AMBIENTE_EM_REGIME,         "em_regime",         "Em regime"))

//  O sensor: a iniciar até à primeira leitura boa; sem resposta quando passa
//  o prazo da validade sem nenhuma.
OPCOES_LISTA(SituacaoDoSensor,
             OPCAO(SENSOR_A_INICIAR,    "a_iniciar",    "A iniciar"),
             OPCAO(SENSOR_A_FUNCIONAR,  "a_funcionar",  "A funcionar"),
             OPCAO(SENSOR_SEM_RESPOSTA, "sem_resposta", "Sem resposta"))

//  Como acabou a reconstrução do arranque.
OPCOES_LISTA(ResultadoDaReconstrucaoDoAmbiente,
             OPCAO(RECONSTRUCAO_DO_AMBIENTE_SEM_FICHEIROS,  "sem_ficheiros",  "Sem ficheiros"),
             OPCAO(RECONSTRUCAO_DO_AMBIENTE_CONCLUIDA,      "concluida",      "Concluída"),
             OPCAO(RECONSTRUCAO_DO_AMBIENTE_LEITURA_FALHOU, "leitura_falhou", "A leitura falhou"))

//  A OrigemDoValor é partilhada com a agregacao_eletrica (opcoes_partilhadas.h).
//  Aqui, o adaptado é a média de um quarto de hora no lugar de um extremo.

// ============================================================================
//  Os parâmetros
// ============================================================================
//  A correção, y = m × x + b, com o m em milésimos e o b em décimas. De
//  fábrica não mexe em nada. A temperatura corrige-se primeiro; a humidade
//  passa depois para a temperatura corrigida pelo fator do orvalho (se
//  ligado), e só então leva a reta dela. O que se grava é sempre o corrigido.

DADO(uint16_t, decliveDaTemperatura, BLOCO_DO_AMBIENTE + 1, 1, 1000,
     .rotulo = "Declive da correção da temperatura", .decimais = 3, .restricao = intervalo(500, 1500),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "parametros",
     .ajuda = "O m da correção: temperatura = m × lida + b. De fábrica, 1,000.")

DADO(int16_t, desvioDaTemperatura, BLOCO_DO_AMBIENTE + 2, 1, 0,
     .rotulo = "Desvio da correção da temperatura", .unidade = "°C", .decimais = 1,
     .restricao = intervalo(-200, 200), .leitura = CANAIS_DE_PARAMETRO,
     .escrita = CANAIS_DE_CONFIGURACAO, .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "parametros",
     .ajuda = "O b da correção: temperatura = m × lida + b. De fábrica, 0,0 °C.")

DADO(uint16_t, decliveDaHumidade, BLOCO_DO_AMBIENTE + 3, 1, 1000,
     .rotulo = "Declive da correção da humidade", .decimais = 3, .restricao = intervalo(500, 1500),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "parametros",
     .ajuda = "O m da correção: humidade = m × (lida × fator do orvalho) + b. De fábrica, 1,000.")

DADO(int16_t, desvioDaHumidade, BLOCO_DO_AMBIENTE + 4, 1, 0,
     .rotulo = "Desvio da correção da humidade", .unidade = "%", .decimais = 1,
     .restricao = intervalo(-200, 200), .leitura = CANAIS_DE_PARAMETRO,
     .escrita = CANAIS_DE_CONFIGURACAO, .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "parametros",
     .ajuda = "O b da correção: humidade = m × (lida × fator do orvalho) + b. De fábrica, 0,0 %.")

//  Ligado, a humidade acompanha a correção da temperatura: o ar à volta do
//  sensor tem a mesma água, e só a temperatura a que se mede é outra (o calor
//  da caixa). Desliga-se no caso raro de o erro da temperatura ser do próprio
//  sensor, e não do sítio onde ele está.
DADO(bool, correcaoDaHumidadePeloOrvalho, BLOCO_DO_AMBIENTE + 5, 1, true,
     .rotulo = "Correção da humidade pelo orvalho", .leitura = CANAIS_DE_PARAMETRO,
     .escrita = CANAIS_DE_CONFIGURACAO, .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "parametros",
     .ajuda = "Ligado (de fábrica), a humidade passa para a temperatura corrigida. Desligado, "
              "só leva a reta dela.")

// ============================================================================
//  A situação
// ============================================================================

DADO(SituacaoDoAmbiente, situacao, BLOCO_DO_AMBIENTE + 10, 1, AMBIENTE_A_ESPERA_DA_FLASH,
     .rotulo = "Situação", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "situacao")

//  O quarto de hora que está a ser calculado, do primeiro ao último segundo.
DADO(int64_t, quartoAbertoInicioEmUtc, BLOCO_DO_AMBIENTE + 11, 1, SEM_VALOR,
     .rotulo = "Quarto de hora aberto: início", .leitura = CANAIS_DE_CONSULTA, .grupo = "situacao",
     .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, quartoAbertoFimEmUtc, BLOCO_DO_AMBIENTE + 12, 1, SEM_VALOR,
     .rotulo = "Quarto de hora aberto: fim", .leitura = CANAIS_DE_CONSULTA, .grupo = "situacao",
     .tempo = TEMPO_ISO_DE_UTC)

//  Onde começa cada âmbito dos indicadores: a meia-noite legal de hoje e a
//  de há 29 dias. O fim é sempre agora.
DADO(int64_t, hojeInicioEmUtc, BLOCO_DO_AMBIENTE + 13, 1, SEM_VALOR,
     .rotulo = "Hoje: início", .leitura = CANAIS_DE_CONSULTA, .grupo = "situacao",
     .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, ultimos30DiasInicioEmUtc, BLOCO_DO_AMBIENTE + 14, 1, SEM_VALOR,
     .rotulo = "Últimos 30 dias: início", .leitura = CANAIS_DE_CONSULTA, .grupo = "situacao",
     .tempo = TEMPO_ISO_DE_UTC)

// ============================================================================
//  O valor atual
// ============================================================================
//  Os passos da correção, cada um no seu dado, para se verem todos. Ficam
//  todos sem valor ao fim de 60 s sem uma leitura aceite. O instante é o da
//  última leitura, e vale para todos.

DADO(int16_t, temperaturaLida, BLOCO_DO_AMBIENTE + 20, 1, SEM_VALOR,
     .rotulo = "Temperatura lida", .unidade = "°C", .decimais = 1,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "atual")

DADO(uint8_t, humidadeLida, BLOCO_DO_AMBIENTE + 21, 1, SEM_VALOR,
     .rotulo = "Humidade lida", .unidade = "%", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "atual")

//  m × lida + b, com os parâmetros da temperatura.
DADO(int16_t, temperaturaCorrigida, BLOCO_DO_AMBIENTE + 22, 1, SEM_VALOR,
     .rotulo = "Temperatura", .unidade = "°C", .decimais = 1,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "atual")

//  A razão entre a pressão de saturação à temperatura lida e à corrigida
//  (Magnus): o que a humidade relativa muda só por a temperatura ser outra.
//  Com a correção pelo orvalho desligada, 1,000.
DADO(uint16_t, fatorDoOrvalho, BLOCO_DO_AMBIENTE + 23, 1, SEM_VALOR,
     .rotulo = "Fator do orvalho", .decimais = 3, .leitura = CANAIS_DE_CONSULTA, .grupo = "atual")

//  m × (lida × fator) + b, com os parâmetros da humidade, cortada entre 0 e
//  100.
DADO(uint8_t, humidadeCorrigida, BLOCO_DO_AMBIENTE + 24, 1, SEM_VALOR,
     .rotulo = "Humidade", .unidade = "%", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "atual")

//  Da temperatura e da humidade corrigidas, pela fórmula de Magnus com os
//  coeficientes da Sensirion (17,62 e 243,12 °C, sobre água). Sem valor com a
//  humidade a 0. Não se grava: tira-se do que se grava.
DADO(int16_t, pontoDeOrvalho, BLOCO_DO_AMBIENTE + 25, 1, SEM_VALOR,
     .rotulo = "Ponto de orvalho", .unidade = "°C", .decimais = 1,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "atual")

DADO(int64_t, ultimaLeituraAceiteEmMs, BLOCO_DO_AMBIENTE + 26, 1, SEM_VALOR,
     .rotulo = "Última leitura aceite", .leitura = CANAIS_DE_CONSULTA, .grupo = "atual",
     .tempo = TEMPO_IDADE)

// ============================================================================
//  O último quarto de hora fechado
// ============================================================================
//  O que foi para o ficheiro: a média e os extremos das leituras corrigidas.

DADO(int64_t, ultimoQuartoFechadoInicioEmUtc, BLOCO_DO_AMBIENTE + 30, 1, SEM_VALOR,
     .rotulo = "Último quarto de hora fechado: início", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "quarto", .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, ultimoQuartoFechadoFimEmUtc, BLOCO_DO_AMBIENTE + 31, 1, SEM_VALOR,
     .rotulo = "Último quarto de hora fechado: fim", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "quarto", .tempo = TEMPO_ISO_DE_UTC)

DADO(int16_t, ultimoQuartoTemperaturaMedia, BLOCO_DO_AMBIENTE + 32, 1, SEM_VALOR,
     .rotulo = "Último quarto: temperatura média", .unidade = "°C", .decimais = 1,
     .leitura = CANAIS_DE_CONSULTA, .grupo = "quarto")

DADO(int16_t, ultimoQuartoTemperaturaMinima, BLOCO_DO_AMBIENTE + 33, 1, SEM_VALOR,
     .rotulo = "Último quarto: temperatura mínima", .unidade = "°C", .decimais = 1,
     .leitura = CANAIS_DE_CONSULTA, .grupo = "quarto")

DADO(int16_t, ultimoQuartoTemperaturaMaxima, BLOCO_DO_AMBIENTE + 34, 1, SEM_VALOR,
     .rotulo = "Último quarto: temperatura máxima", .unidade = "°C", .decimais = 1,
     .leitura = CANAIS_DE_CONSULTA, .grupo = "quarto")

DADO(uint8_t, ultimoQuartoHumidadeMedia, BLOCO_DO_AMBIENTE + 35, 1, SEM_VALOR,
     .rotulo = "Último quarto: humidade média", .unidade = "%", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "quarto")

DADO(uint8_t, ultimoQuartoHumidadeMinima, BLOCO_DO_AMBIENTE + 36, 1, SEM_VALOR,
     .rotulo = "Último quarto: humidade mínima", .unidade = "%", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "quarto")

DADO(uint8_t, ultimoQuartoHumidadeMaxima, BLOCO_DO_AMBIENTE + 37, 1, SEM_VALOR,
     .rotulo = "Último quarto: humidade máxima", .unidade = "%", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "quarto")

// ============================================================================
//  O sensor
// ============================================================================
//  A recuperação sobe por degraus, com as leituras falhadas seguidas: soltar
//  o barramento (9 impulsos no SCL e um STOP), reiniciar o sensor por
//  software, reiniciar pelo NRST (só com o pino ligado), e criar o driver de
//  novo. Cada degrau conta-se.

DADO(SituacaoDoSensor, situacaoDoSensor, BLOCO_DO_AMBIENTE + 40, 1, SENSOR_A_INICIAR,
     .rotulo = "Situação do sensor", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "sensor")

DADO(int64_t, situacaoDoSensorMudouEmMs, BLOCO_DO_AMBIENTE + 41, 1, SEM_VALOR,
     .rotulo = "Situação do sensor mudou", .leitura = CANAIS_DE_CONSULTA, .grupo = "sensor",
     .tempo = TEMPO_IDADE)

//  As que não chegaram e as que vieram com o CRC errado, desde o arranque.
DADO(uint32_t, leiturasFalhadas, BLOCO_DO_AMBIENTE + 42, 1, 0,
     .rotulo = "Leituras falhadas", .leitura = CANAIS_DE_CONSULTA, .grupo = "sensor")

DADO(uint32_t, recuperacoesDoBarramento, BLOCO_DO_AMBIENTE + 43, 1, 0,
     .rotulo = "Recuperações do barramento", .leitura = CANAIS_DE_CONSULTA, .grupo = "sensor")

DADO(uint32_t, reiniciosDoSensorPorSoftware, BLOCO_DO_AMBIENTE + 44, 1, 0,
     .rotulo = "Reinícios do sensor por software", .leitura = CANAIS_DE_CONSULTA, .grupo = "sensor")

//  Fica a 0 até o NRST estar ligado (PINO_DO_AMBIENTE_NRST).
DADO(uint32_t, reiniciosDoSensorPorHardware, BLOCO_DO_AMBIENTE + 45, 1, 0,
     .rotulo = "Reinícios do sensor por hardware", .leitura = CANAIS_DE_CONSULTA, .grupo = "sensor")

DADO(uint32_t, recriacoesDoDriver, BLOCO_DO_AMBIENTE + 46, 1, 0,
     .rotulo = "Recriações do driver do I2C", .leitura = CANAIS_DE_CONSULTA, .grupo = "sensor")

//  A palavra de estado do sensor (comando 0xF32D), crua, para diagnóstico: o
//  bit 13 é o aquecedor, o 4 um reinício que o sensor viu. Lê-se de minuto a
//  minuto.
DADO(uint16_t, registoDeEstadoDoSensor, BLOCO_DO_AMBIENTE + 47, 1, SEM_VALOR,
     .rotulo = "Registo de estado do sensor", .leitura = CANAIS_DE_CONSULTA, .grupo = "sensor",
     .hexadecimal = HEXADECIMAL_JUNTO)

//  O aquecedor interno do sensor. O firmware nunca o liga: encontrado ligado,
//  desliga-o e diz no log. Os três ficam para um uso futuro (secar o sensor
//  depois de muito tempo acima dos 80 % de humidade), já com o tempo que
//  esteve ligado.
DADO(bool, aquecedorLigado, BLOCO_DO_AMBIENTE + 48, 1, SEM_VALOR,
     .rotulo = "Aquecedor do sensor ligado", .leitura = CANAIS_DE_CONSULTA, .grupo = "sensor")

DADO(int64_t, aquecedorMudouEmMs, BLOCO_DO_AMBIENTE + 49, 1, SEM_VALOR,
     .rotulo = "Aquecedor do sensor mudou", .leitura = CANAIS_DE_CONSULTA, .grupo = "sensor",
     .tempo = TEMPO_ISO)

DADO(int64_t, tempoDoAquecedorLigadoMs, BLOCO_DO_AMBIENTE + 50, 1, 0,
     .rotulo = "Tempo do aquecedor ligado", .leitura = CANAIS_DE_CONSULTA, .grupo = "sensor",
     .tempo = TEMPO_DURACAO)

// ============================================================================
//  Os ficheiros
// ============================================================================

DADO(uint32_t, registosEntregues, BLOCO_DO_AMBIENTE + 55, 1, 0,
     .rotulo = "Registos entregues", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiros")

DADO(uint32_t, registosRecusados, BLOCO_DO_AMBIENTE + 56, 1, 0,
     .rotulo = "Registos recusados", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiros")

// ============================================================================
//  A reconstrução
// ============================================================================
//  Lê os últimos 30 dias legais do ficheiro do ambiente, para os resumos dos
//  dias. Cada registo entra com a média, a mínima e a máxima, e a média também
//  como extremo adaptado, que preenche um registo sem extremos. O registo do
//  quarto de hora em curso é o que ficou a meio antes de um reinício
//  anunciado: retoma-se com o peso do tempo que cobria. O último registo
//  gravado diz até quando o Mostrador esteve vivo antes deste arranque.

DADO(ResultadoDaReconstrucaoDoAmbiente, resultadoDaReconstrucao, BLOCO_DO_AMBIENTE + 60, 1, SEM_VALOR,
     .rotulo = "Resultado da reconstrução", .leitura = CANAIS_DE_CONSULTA, .grupo = "reconstrucao")

DADO(int64_t, reconstrucaoIniciadaEmMs, BLOCO_DO_AMBIENTE + 61, 1, SEM_VALOR,
     .rotulo = "Reconstrução iniciada", .leitura = CANAIS_DE_CONSULTA, .grupo = "reconstrucao",
     .tempo = TEMPO_ISO)

DADO(int64_t, reconstrucaoConcluidaEmMs, BLOCO_DO_AMBIENTE + 62, 1, SEM_VALOR,
     .rotulo = "Reconstrução concluída", .leitura = CANAIS_DE_CONSULTA, .grupo = "reconstrucao",
     .tempo = TEMPO_ISO)

DADO(int64_t, duracaoDaReconstrucaoMs, BLOCO_DO_AMBIENTE + 63, 1, SEM_VALOR,
     .rotulo = "Duração da reconstrução", .leitura = CANAIS_DE_CONSULTA, .grupo = "reconstrucao",
     .tempo = TEMPO_DURACAO)

DADO(int64_t, reconstrucaoDesdeEmUtc, BLOCO_DO_AMBIENTE + 64, 1, SEM_VALOR,
     .rotulo = "Reconstrução desde", .leitura = CANAIS_DE_CONSULTA, .grupo = "reconstrucao",
     .tempo = TEMPO_ISO_DE_UTC)

DADO(uint32_t, registosLidosNaReconstrucao, BLOCO_DO_AMBIENTE + 65, 1, 0,
     .rotulo = "Registos lidos na reconstrução", .leitura = CANAIS_DE_CONSULTA, .grupo = "reconstrucao")

DADO(int64_t, ultimoRegistoAntesDoArranqueEmUtc, BLOCO_DO_AMBIENTE + 66, 1, SEM_VALOR,
     .rotulo = "Último registo antes do arranque", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "reconstrucao", .tempo = TEMPO_ISO_DE_UTC)

// ============================================================================
//  Os indicadores de hoje e dos últimos 30 dias
// ============================================================================
//  Hoje, desde a meia-noite legal, e os últimos 30 dias legais, com hoje
//  incluído até agora, tirados dos resumos dos dias. A mínima e a máxima
//  contam também com o quarto de hora aberto, para uma leitura nova aparecer
//  logo; a média e o tempo conhecido, só com os quartos fechados. A média é a
//  das médias dos quartos, como no ficheiro, para não mudar com um reinício.
//  O tempo conhecido é um só: os quartos com média, contra a janela do início
//  do âmbito até ao início do quarto aberto. Um extremo de um ficheiro tem
//  como instante o início do quarto de hora dele.

#ifndef AMB_AMBITO
#define AMB_EXTREMO(A_NOME, A_I, A_R, G, TIPO, GRANDEZA, IND, IND_ORIGEM, R_GRANDEZA, U, DEC)   \
  DADO(TIPO, A_NOME##GRANDEZA, numeroDoIndicadorDoAmbiente(A_I, IND), 1, SEM_VALOR,             \
       .rotulo = A_R ": " R_GRANDEZA, .unidade = U, .decimais = DEC,                            \
       .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G, .nascimento = true,                    \
       .nascimentoComo = TEMPO_ISO)                                                             \
  DADO(OrigemDoValor, A_NOME##GRANDEZA##Origem, numeroDoIndicadorDoAmbiente(A_I, IND_ORIGEM),   \
       1, SEM_VALOR, .rotulo = A_R ": origem da " R_GRANDEZA,                                   \
       .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G)

#define AMB_AMBITO(A_NOME, A_I, A_R, G)                                                         \
  AMB_EXTREMO(A_NOME, A_I, A_R, G, int16_t, TemperaturaMinima, INDICADOR_TEMPERATURA_MINIMA,    \
              INDICADOR_TEMPERATURA_MINIMA_ORIGEM, "temperatura mínima", "°C", 1)               \
  AMB_EXTREMO(A_NOME, A_I, A_R, G, int16_t, TemperaturaMaxima, INDICADOR_TEMPERATURA_MAXIMA,    \
              INDICADOR_TEMPERATURA_MAXIMA_ORIGEM, "temperatura máxima", "°C", 1)               \
  DADO(int16_t, A_NOME##TemperaturaMedia,                                                       \
       numeroDoIndicadorDoAmbiente(A_I, INDICADOR_TEMPERATURA_MEDIA), 1, SEM_VALOR,             \
       .rotulo = A_R ": temperatura média", .unidade = "°C", .decimais = 1,                     \
       .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G)                                        \
  AMB_EXTREMO(A_NOME, A_I, A_R, G, uint8_t, HumidadeMinima, INDICADOR_HUMIDADE_MINIMA,          \
              INDICADOR_HUMIDADE_MINIMA_ORIGEM, "humidade mínima", "%", 0)                      \
  AMB_EXTREMO(A_NOME, A_I, A_R, G, uint8_t, HumidadeMaxima, INDICADOR_HUMIDADE_MAXIMA,          \
              INDICADOR_HUMIDADE_MAXIMA_ORIGEM, "humidade máxima", "%", 0)                      \
  DADO(uint8_t, A_NOME##HumidadeMedia,                                                          \
       numeroDoIndicadorDoAmbiente(A_I, INDICADOR_HUMIDADE_MEDIA), 1, SEM_VALOR,                \
       .rotulo = A_R ": humidade média", .unidade = "%",                                        \
       .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G)                                        \
  DADO(uint16_t, A_NOME##TempoConhecido,                                                        \
       numeroDoIndicadorDoAmbiente(A_I, INDICADOR_TEMPO_CONHECIDO_DO_AMBIENTE), 1, SEM_VALOR,   \
       .rotulo = A_R ": tempo conhecido", .unidade = "%", .decimais = 1,                        \
       .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = G)
#endif

AMB_AMBITO(hoje,          AMBITO_ELETRICO_HOJE,   "Hoje",            "hoje")
AMB_AMBITO(ultimos30Dias, AMBITO_ULTIMOS_30_DIAS, "Últimos 30 dias", "ultimos30dias")

// ============================================================================
//  A tarefa
// ============================================================================
//  Os quatro dados que todas as tarefas têm (documentação geral, 65). A
//  cadência é o tempo até à próxima leitura, alinhada aos 00, 15, 30 e 45 s.

DADO(uint32_t, pilhaMinimaLivre, BLOCO_DO_AMBIENTE + 196, 1, SEM_VALOR,
     .rotulo = "Pilha mínima livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "tarefa")

DADO(uint32_t, pilhaTotal, BLOCO_DO_AMBIENTE + 197, 1, PILHA_DO_AMBIENTE,
     .rotulo = "Pilha", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa")

DADO(int64_t, cadenciaMs, BLOCO_DO_AMBIENTE + 198, 1, SEM_VALOR,
     .rotulo = "Cadência", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa", .tempo = TEMPO_DURACAO)

DADO(int64_t, estadoAtualizadoEmMs, BLOCO_DO_AMBIENTE + 199, 1, SEM_VALOR,
     .rotulo = "Estado atualizado", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa",
     .tempo = TEMPO_IDADE)
