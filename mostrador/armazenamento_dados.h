// ============================================================================
//  armazenamento_dados.h — Os dados da tarefa armazenamento
//
//  A lista das linhas DADO do armazenamento (ver a documentação geral, 65). Não leva
//  #pragma once: é incluída uma vez por cada geração.
//
//  O DONO DA FLASH em duas perguntas: a flash está utilizável (a montagem), e
//  está a gravar (a situação)? O resto diz porquê: o espaço, os ficheiros que
//  lá estão, a fila de gravação e o que correu mal.
// ============================================================================

//  A fase da montagem. As duas primeiras são o que a tarefa está a fazer, e
//  é por elas que o ecrã sabe dizer "a formatar" enquanto espera; as outras
//  três são o resultado, que não muda até ao reinício seguinte.
//
//    montada depois de formatar   não montava, ou houve reposição total:
//                                 perdeu-se tudo o que lá estava
//    falhou                       nem depois de formatar: sem flash até
//                                 reiniciar
OPCOES_LISTA(MontagemDaFlash,
             OPCAO(MONTAGEM_A_MONTAR,                 "a_montar",                   "A montar a flash"),
             OPCAO(MONTAGEM_A_FORMATAR,               "a_formatar",                 "A formatar a flash"),
             OPCAO(MONTAGEM_FEITA,                    "montada",                    "Montada"),
             OPCAO(MONTAGEM_FEITA_DEPOIS_DE_FORMATAR, "montada_depois_de_formatar", "Montada depois de formatar"),
             OPCAO(MONTAGEM_FALHOU,                   "falhou",                     "Falhou: sem flash até reiniciar"))

//  Pela ordem de gravidade: quando há mais do que uma, diz-se a primeira.
//
//  Sem registos não é avaria do armazenamento: é ninguém lhe entregar nada —
//  a agregação à espera da hora, a Base calada. Diz-se na mesma, porque quem
//  quer saber se se está a gravar quer saber também que não se está.
OPCOES_LISTA(SituacaoDoArmazenamento,
             OPCAO(ARMAZENAMENTO_SEM_FLASH,      "sem_flash",      "Sem flash"),
             OPCAO(ARMAZENAMENTO_ESCRITA_FALHOU, "escrita_falhou", "A última escrita falhou"),
             OPCAO(ARMAZENAMENTO_SEM_ESPACO,     "sem_espaco",     "Sem espaço: abaixo da reserva, sem nada que apagar"),
             OPCAO(ARMAZENAMENTO_SEM_REGISTOS,   "sem_registos",   "Sem registos gravados nos últimos 10 min"),
             OPCAO(ARMAZENAMENTO_A_GRAVAR,       "a_gravar",       "A gravar"))

//  As famílias de registos. O NÚMERO É O TIPO NO CABEÇALHO DOS FICHEIROS: não
//  se renumera. As 0 e 1 são da agregacao_energia; as 2 a 5, da
//  agregacao_eletrica: as médias de cada minuto e os extremos de cada 5 min,
//  no monofásico e no trifásico.
OPCOES_LISTA(FamiliaDeRegisto,
             OPCAO_COM_VALOR(FAMILIA_ENERGIA,       0, "energia",       "Energia"),
             OPCAO_COM_VALOR(FAMILIA_TRI_ENERGIA,   1, "tri_energia",   "Energia por fase"),
             OPCAO_COM_VALOR(FAMILIA_MONO_ELETRICO, 2, "mono_eletrico", "Médias de 1 min, monofásico"),
             OPCAO_COM_VALOR(FAMILIA_TRI_ELETRICO,  3, "tri_eletrico",  "Médias de 1 min, trifásico"),
             OPCAO_COM_VALOR(FAMILIA_MONO_EXTREMOS, 4, "mono_extremos", "Extremos de 5 min, monofásico"),
             OPCAO_COM_VALOR(FAMILIA_TRI_EXTREMOS,  5, "tri_extremos",  "Extremos de 5 min, trifásico"),
             OPCAO_COM_VALOR(FAMILIA_AMBIENTE,      6, "ambiente",      "Ambiente de 15 min"))

//  Onde falhou a escrita de um registo.
OPCOES_LISTA(EtapaDaEscrita,
             OPCAO_COM_VALOR(ETAPA_ABRIR,      1, "abrir",      "Abrir o ficheiro"),
             OPCAO_COM_VALOR(ETAPA_QUARENTENA, 2, "quarentena", "Pôr o ficheiro de quarentena"),
             OPCAO_COM_VALOR(ETAPA_CRIAR,      3, "criar",      "Criar o ficheiro"),
             OPCAO_COM_VALOR(ETAPA_ENCHER,     4, "encher",     "Encher a 0xFF até à posição"),
             OPCAO_COM_VALOR(ETAPA_POSICIONAR, 5, "posicionar", "Posicionar"),
             OPCAO_COM_VALOR(ETAPA_ESCREVER,   6, "escrever",   "Escrever o registo"),
             OPCAO_COM_VALOR(ETAPA_FECHAR,     7, "fechar",     "Fechar: o tamanho não avançou"))

// ============================================================================
//  A flash
// ============================================================================

DADO(MontagemDaFlash, montagemDaFlash, BLOCO_DO_ARMAZENAMENTO + 1, 1, MONTAGEM_A_MONTAR,
     .rotulo = "Montagem da flash", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "flash")

//  Sem valor enquanto a montagem não está decidida.
DADO(SituacaoDoArmazenamento, situacaoDoArmazenamento, BLOCO_DO_ARMAZENAMENTO + 2, 1, SEM_VALOR,
     .rotulo = "Situação", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "flash")

//  Só tem valor quando este arranque tinha uma reposição total. A configuracao
//  lê-o, pela armazenamentoFormatacaoDaReposicaoFalhou, para saber se pode
//  dizer que a reposição foi executada.
DADO(bool, formatacaoDaReposicaoFalhou, BLOCO_DO_ARMAZENAMENTO + 3, 1, SEM_VALOR,
     .rotulo = "Formatação da reposição total falhou", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "flash")

// ============================================================================
//  O espaço
// ============================================================================
//  Medido de minuto a minuto: medir percorre o sistema de ficheiros. A idade
//  de todos é a do espacoMedidoEmMs.
//
//  A RESERVA não é só espaço: segura a vida útil da flash (o desgaste
//  repartido pelos blocos livres) e a mudança de sítio do superbloco, que o
//  LittleFS só faz com mais de 1/8 livre. É a maior de 1/6 da partição e de
//  2 MB. Abaixo dela apagam-se ficheiros; abaixoDaReserva só fica verdadeiro
//  quando já não há nada que se possa apagar.

DADO(uint32_t, flashTotal, BLOCO_DO_ARMAZENAMENTO + 4, 1, SEM_VALOR,
     .rotulo = "Total", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "espaco")

DADO(uint32_t, flashLivre, BLOCO_DO_ARMAZENAMENTO + 5, 1, SEM_VALOR,
     .rotulo = "Livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "espaco")

//  O livre em percentagem do total, em décimas: lê-se de relance, e é o que o
//  ecrã pode mostrar.
DADO(uint16_t, flashLivrePercentagem, BLOCO_DO_ARMAZENAMENTO + 6, 1, SEM_VALOR,
     .rotulo = "Livre", .unidade = "%", .decimais = 1, .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "espaco")

DADO(uint32_t, flashReserva, BLOCO_DO_ARMAZENAMENTO + 7, 1, SEM_VALOR,
     .rotulo = "Reserva", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "espaco")

DADO(bool, abaixoDaReserva, BLOCO_DO_ARMAZENAMENTO + 8, 1, SEM_VALOR,
     .rotulo = "Abaixo da reserva, sem nada que apagar", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "espaco")

DADO(int64_t, espacoMedidoEmMs, BLOCO_DO_ARMAZENAMENTO + 9, 1, SEM_VALOR,
     .rotulo = "Medido", .leitura = CANAIS_DE_CONSULTA, .grupo = "espaco", .tempo = TEMPO_IDADE)

// ============================================================================
//  Os ficheiros
// ============================================================================
//  O resumo da pasta, de minuto a minuto, com a medição. Os meses contam-se
//  pelos ficheiros bons; o mais antigo diz até onde vai o histórico, e fica
//  sem valor sem nenhum ficheiro. A lista completa vê-se pelo comando
//  ficheiros da consola.

DADO(uint16_t, mesesDeEnergia, BLOCO_DO_ARMAZENAMENTO + 10, 1, SEM_VALOR,
     .rotulo = "Meses de energia", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiros")

DADO(int64_t, mesMaisAntigoDeEnergiaEmUtc, BLOCO_DO_ARMAZENAMENTO + 11, 1, SEM_VALOR,
     .rotulo = "Mês mais antigo de energia", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiros",
     .tempo = TEMPO_ISO_DE_UTC)

DADO(uint16_t, mesesDeTriEnergia, BLOCO_DO_ARMAZENAMENTO + 12, 1, SEM_VALOR,
     .rotulo = "Meses de energia por fase", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiros")

DADO(int64_t, mesMaisAntigoDeTriEnergiaEmUtc, BLOCO_DO_ARMAZENAMENTO + 13, 1, SEM_VALOR,
     .rotulo = "Mês mais antigo de energia por fase", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ficheiros", .tempo = TEMPO_ISO_DE_UTC)

//  As famílias da agregacao_eletrica, com os números a seguir aos comuns: só
//  as do mundo em vigor ganham meses.
DADO(uint16_t, mesesDeMonoEletrico, BLOCO_DO_ARMAZENAMENTO + 14, 1, SEM_VALOR,
     .rotulo = "Meses de médias, monofásico", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiros")

DADO(int64_t, mesMaisAntigoDeMonoEletricoEmUtc, BLOCO_DO_ARMAZENAMENTO + 15, 1, SEM_VALOR,
     .rotulo = "Mês mais antigo de médias, monofásico", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ficheiros", .tempo = TEMPO_ISO_DE_UTC)

DADO(uint16_t, mesesDeTriEletrico, BLOCO_DO_ARMAZENAMENTO + 16, 1, SEM_VALOR,
     .rotulo = "Meses de médias, trifásico", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiros")

DADO(int64_t, mesMaisAntigoDeTriEletricoEmUtc, BLOCO_DO_ARMAZENAMENTO + 17, 1, SEM_VALOR,
     .rotulo = "Mês mais antigo de médias, trifásico", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ficheiros", .tempo = TEMPO_ISO_DE_UTC)

DADO(uint16_t, mesesDeMonoExtremos, BLOCO_DO_ARMAZENAMENTO + 18, 1, SEM_VALOR,
     .rotulo = "Meses de extremos, monofásico", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiros")

DADO(int64_t, mesMaisAntigoDeMonoExtremosEmUtc, BLOCO_DO_ARMAZENAMENTO + 19, 1, SEM_VALOR,
     .rotulo = "Mês mais antigo de extremos, monofásico", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ficheiros", .tempo = TEMPO_ISO_DE_UTC)

DADO(uint16_t, mesesDeTriExtremos, BLOCO_DO_ARMAZENAMENTO + 20, 1, SEM_VALOR,
     .rotulo = "Meses de extremos, trifásico", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiros")

DADO(int64_t, mesMaisAntigoDeTriExtremosEmUtc, BLOCO_DO_ARMAZENAMENTO + 21, 1, SEM_VALOR,
     .rotulo = "Mês mais antigo de extremos, trifásico", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ficheiros", .tempo = TEMPO_ISO_DE_UTC)

//  Ficheiros cujo cabeçalho não batia, postos de lado com ".quarentena" no
//  nome. Saem ao fim de dois meses inteiros; por espaço, só depois do
//  energia abaixo dos 4 anos.
DADO(uint16_t, ficheirosEmQuarentena, BLOCO_DO_ARMAZENAMENTO + 22, 1, SEM_VALOR,
     .rotulo = "Ficheiros em quarentena", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiros")

// ============================================================================
//  Os registos
// ============================================================================
//  Por família. O último registo é o instante do limite a que ele diz
//  respeito, que é a posição dele no ficheiro; a gravação é quando foi
//  escrito na flash. Os gravados contam desde o
//  arranque e ficam SEM VALOR até ao primeiro: uma família que este contador
//  não usa (o tri-energia num monofásico) fica sempre com "—".

DADO(int64_t, ultimoRegistoDeEnergiaEmUtc, BLOCO_DO_ARMAZENAMENTO + 23, 1, SEM_VALOR,
     .rotulo = "Último registo de energia", .leitura = CANAIS_DE_CONSULTA, .grupo = "registos",
     .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, ultimaGravacaoDeEnergiaEmMs, BLOCO_DO_ARMAZENAMENTO + 24, 1, SEM_VALOR,
     .rotulo = "Última gravação de energia", .leitura = CANAIS_DE_CONSULTA, .grupo = "registos",
     .tempo = TEMPO_IDADE)

DADO(uint32_t, registosDeEnergiaGravados, BLOCO_DO_ARMAZENAMENTO + 25, 1, SEM_VALOR,
     .rotulo = "Registos de energia gravados", .leitura = CANAIS_DE_CONSULTA, .grupo = "registos")

DADO(int64_t, ultimoRegistoDeTriEnergiaEmUtc, BLOCO_DO_ARMAZENAMENTO + 26, 1, SEM_VALOR,
     .rotulo = "Último registo de energia por fase", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "registos", .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, ultimaGravacaoDeTriEnergiaEmMs, BLOCO_DO_ARMAZENAMENTO + 27, 1, SEM_VALOR,
     .rotulo = "Última gravação de energia por fase", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "registos", .tempo = TEMPO_IDADE)

DADO(uint32_t, registosDeTriEnergiaGravados, BLOCO_DO_ARMAZENAMENTO + 28, 1, SEM_VALOR,
     .rotulo = "Registos de energia por fase gravados", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "registos")

DADO(int64_t, ultimoRegistoDeMonoEletricoEmUtc, BLOCO_DO_ARMAZENAMENTO + 29, 1, SEM_VALOR,
     .rotulo = "Último registo de médias, monofásico", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "registos", .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, ultimaGravacaoDeMonoEletricoEmMs, BLOCO_DO_ARMAZENAMENTO + 30, 1, SEM_VALOR,
     .rotulo = "Última gravação de médias, monofásico", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "registos", .tempo = TEMPO_IDADE)

DADO(uint32_t, registosDeMonoEletricoGravados, BLOCO_DO_ARMAZENAMENTO + 31, 1, SEM_VALOR,
     .rotulo = "Registos de médias gravados, monofásico", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "registos")

DADO(int64_t, ultimoRegistoDeTriEletricoEmUtc, BLOCO_DO_ARMAZENAMENTO + 32, 1, SEM_VALOR,
     .rotulo = "Último registo de médias, trifásico", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "registos", .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, ultimaGravacaoDeTriEletricoEmMs, BLOCO_DO_ARMAZENAMENTO + 33, 1, SEM_VALOR,
     .rotulo = "Última gravação de médias, trifásico", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "registos", .tempo = TEMPO_IDADE)

DADO(uint32_t, registosDeTriEletricoGravados, BLOCO_DO_ARMAZENAMENTO + 34, 1, SEM_VALOR,
     .rotulo = "Registos de médias gravados, trifásico", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "registos")

DADO(int64_t, ultimoRegistoDeMonoExtremosEmUtc, BLOCO_DO_ARMAZENAMENTO + 35, 1, SEM_VALOR,
     .rotulo = "Último registo de extremos, monofásico", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "registos", .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, ultimaGravacaoDeMonoExtremosEmMs, BLOCO_DO_ARMAZENAMENTO + 36, 1, SEM_VALOR,
     .rotulo = "Última gravação de extremos, monofásico", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "registos", .tempo = TEMPO_IDADE)

DADO(uint32_t, registosDeMonoExtremosGravados, BLOCO_DO_ARMAZENAMENTO + 37, 1, SEM_VALOR,
     .rotulo = "Registos de extremos gravados, monofásico", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "registos")

DADO(int64_t, ultimoRegistoDeTriExtremosEmUtc, BLOCO_DO_ARMAZENAMENTO + 38, 1, SEM_VALOR,
     .rotulo = "Último registo de extremos, trifásico", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "registos", .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, ultimaGravacaoDeTriExtremosEmMs, BLOCO_DO_ARMAZENAMENTO + 39, 1, SEM_VALOR,
     .rotulo = "Última gravação de extremos, trifásico", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "registos", .tempo = TEMPO_IDADE)

DADO(uint32_t, registosDeTriExtremosGravados, BLOCO_DO_ARMAZENAMENTO + 40, 1, SEM_VALOR,
     .rotulo = "Registos de extremos gravados, trifásico", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "registos")

//  A última escrita que falhou: de que família, em que etapa e quando. Sem
//  valor até à primeira.
DADO(FamiliaDeRegisto, familiaDaUltimaFalha, BLOCO_DO_ARMAZENAMENTO + 41, 1, SEM_VALOR,
     .rotulo = "Família da última falha", .leitura = CANAIS_DE_CONSULTA, .grupo = "registos")

DADO(EtapaDaEscrita, etapaDaUltimaFalha, BLOCO_DO_ARMAZENAMENTO + 42, 1, SEM_VALOR,
     .rotulo = "Etapa da última falha", .leitura = CANAIS_DE_CONSULTA, .grupo = "registos")

DADO(int64_t, ultimaFalhaEmMs, BLOCO_DO_ARMAZENAMENTO + 43, 1, SEM_VALOR,
     .rotulo = "Última falha", .leitura = CANAIS_DE_CONSULTA, .grupo = "registos",
     .tempo = TEMPO_ISO)

// ============================================================================
//  A fila de gravação
// ============================================================================
//  Quem entrega nunca espera: com a fila cheia, sai o registo mais antigo. O
//  máximo compara-se com os lugares, para ver se a fila está bem dimensionada.

DADO(uint16_t, registosNaFila, BLOCO_DO_ARMAZENAMENTO + 44, 1, 0,
     .rotulo = "Registos na fila", .leitura = CANAIS_DE_CONSULTA, .grupo = "fila")

DADO(uint16_t, maximoDeRegistosNaFila, BLOCO_DO_ARMAZENAMENTO + 45, 1, 0,
     .rotulo = "Máximo de registos na fila", .leitura = CANAIS_DE_CONSULTA, .grupo = "fila")

DADO(uint16_t, lugaresDaFila, BLOCO_DO_ARMAZENAMENTO + 46, 1, LUGARES_DA_FILA_DO_ARMAZENAMENTO,
     .rotulo = "Lugares da fila", .leitura = CANAIS_DE_CONSULTA, .grupo = "fila")

DADO(uint32_t, registosDescartadosComAFilaCheia, BLOCO_DO_ARMAZENAMENTO + 47, 1, 0,
     .rotulo = "Registos descartados com a fila cheia", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "fila")

// ============================================================================
//  Os contadores, desde o arranque
// ============================================================================

DADO(uint32_t, ficheirosCriados, BLOCO_DO_ARMAZENAMENTO + 48, 1, 0,
     .rotulo = "Ficheiros criados", .leitura = CANAIS_DE_CONSULTA, .grupo = "contadores")

//  As posições enchidas a 0xFF entre o fim de um ficheiro e um registo mais à
//  frente: o tempo em que ninguém entregou nada.
DADO(uint32_t, posicoesPreenchidasSemDados, BLOCO_DO_ARMAZENAMENTO + 49, 1, 0,
     .rotulo = "Posições preenchidas sem dados", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "contadores")

DADO(uint32_t, ficheirosApagadosPorEspaco, BLOCO_DO_ARMAZENAMENTO + 50, 1, 0,
     .rotulo = "Ficheiros apagados por espaço", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "contadores")

//  As quarentenas, ao fim de dois meses inteiros. Os registos não saem por
//  idade.
DADO(uint32_t, ficheirosApagadosPorIdade, BLOCO_DO_ARMAZENAMENTO + 51, 1, 0,
     .rotulo = "Ficheiros apagados por idade", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "contadores")

//  Recusados à entrega, de todas as tarefas que entregam: família ou tamanho
//  errados, sem hora, ou sem flash. O motivo está no log.
DADO(uint32_t, registosRecusados, BLOCO_DO_ARMAZENAMENTO + 52, 1, 0,
     .rotulo = "Registos recusados", .leitura = CANAIS_DE_CONSULTA, .grupo = "contadores")

DADO(uint32_t, escritasFalhadas, BLOCO_DO_ARMAZENAMENTO + 53, 1, 0,
     .rotulo = "Escritas falhadas", .leitura = CANAIS_DE_CONSULTA, .grupo = "contadores")

// ============================================================================
//  A família do ambiente
// ============================================================================
//  Entrou depois dos contadores, e por isso tem os números a seguir aos
//  comuns. Os mesmos cinco das outras famílias, nos mesmos grupos.

DADO(uint16_t, mesesDeAmbiente, BLOCO_DO_ARMAZENAMENTO + 58, 1, SEM_VALOR,
     .rotulo = "Meses de ambiente", .leitura = CANAIS_DE_CONSULTA, .grupo = "ficheiros")

DADO(int64_t, mesMaisAntigoDeAmbienteEmUtc, BLOCO_DO_ARMAZENAMENTO + 59, 1, SEM_VALOR,
     .rotulo = "Mês mais antigo de ambiente", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "ficheiros", .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, ultimoRegistoDeAmbienteEmUtc, BLOCO_DO_ARMAZENAMENTO + 60, 1, SEM_VALOR,
     .rotulo = "Último registo de ambiente", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "registos", .tempo = TEMPO_ISO_DE_UTC)

DADO(int64_t, ultimaGravacaoDeAmbienteEmMs, BLOCO_DO_ARMAZENAMENTO + 61, 1, SEM_VALOR,
     .rotulo = "Última gravação de ambiente", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "registos", .tempo = TEMPO_IDADE)

DADO(uint32_t, registosDeAmbienteGravados, BLOCO_DO_ARMAZENAMENTO + 62, 1, SEM_VALOR,
     .rotulo = "Registos de ambiente gravados", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "registos")

// ============================================================================
//  A tarefa
// ============================================================================
//  Os quatro dados que todas as tarefas têm (documentação geral, 65). A cadência é a
//  espera máxima pela fila.

DADO(uint32_t, pilhaMinimaLivre, BLOCO_DO_ARMAZENAMENTO + 54, 1, SEM_VALOR,
     .rotulo = "Pilha mínima livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "tarefa")

DADO(uint32_t, pilhaTotal, BLOCO_DO_ARMAZENAMENTO + 55, 1, PILHA_DO_ARMAZENAMENTO,
     .rotulo = "Pilha", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa")

DADO(int64_t, cadenciaMs, BLOCO_DO_ARMAZENAMENTO + 56, 1, SEM_VALOR,
     .rotulo = "Cadência", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa", .tempo = TEMPO_DURACAO)

DADO(int64_t, estadoAtualizadoEmMs, BLOCO_DO_ARMAZENAMENTO + 57, 1, SEM_VALOR,
     .rotulo = "Estado atualizado", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa",
     .tempo = TEMPO_IDADE)
