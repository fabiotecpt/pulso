// ============================================================================
//  sistema_dados.h — Os dados da tarefa sistema
//
//  A lista das linhas DADO do sistema (ver a documentação geral, 65). Não leva
//  #pragma once: é incluída uma vez por cada geração.
//
//  A SAÚDE DO PRODUTO numa pergunta: deixei isto ligado a noite toda —
//  reiniciou? Respondem-lhe o tempo desde o arranque e desde a energia, os
//  arranques contados na memória RTC, como acabou o arranque anterior, a
//  memória livre e a temperatura do chip. E que firmware está a correr.
// ============================================================================

//  Quem pede reinícios, e porquê. Acrescentar um motivo é uma linha aqui; o
//  sistema não sabe quem lhe pede.
//
//    configuração   um dado gravado ou uma reposição. É o reinício que a faz
//                   valer.
//    ota            imagem nova gravada.
//    consola        o comando de reinício, pela série.
//    rota           a rota de reinício, pela página ou pelo túnel.
//    mundo          a sondagem_mundo deu pelo mundo diferente: o mundo não
//                   muda em execução.
//    hora           o relógio do contador saltou mais do que a relogio aceita
//                   acertar em execução.
OPCOES_LISTA(MotivoDoReinicio,
             OPCAO_COM_VALOR(REINICIO_POR_CONFIGURACAO, 0, "configuracao", "Configuração gravada ou reposta"),
             OPCAO_COM_VALOR(REINICIO_POR_OTA,          1, "ota",          "Firmware novo (OTA)"),
             OPCAO_COM_VALOR(REINICIO_POR_CONSOLA,      2, "consola",      "Comando na consola"),
             OPCAO_COM_VALOR(REINICIO_POR_ROTA,         3, "rota",         "Pedido pela rota"),
             OPCAO_COM_VALOR(REINICIO_POR_MUNDO,        4, "mundo",        "Mundo do contador mudou"),
             OPCAO_COM_VALOR(REINICIO_POR_HORA,         5, "hora",         "Hora do contador saltou"))

//  Como este arranque começou, nos números do ESP-IDF (esp_reset_reason_t).
//  Um número que não esteja aqui mostra-se pelo número.
OPCOES_LISTA(RazaoDoReset,
             OPCAO_COM_VALOR(RESET_LIGADO_A_CORRENTE,  ESP_RST_POWERON,   "ligado_a_corrente",  "Ligado à corrente"),
             OPCAO_COM_VALOR(RESET_PELO_PINO,          ESP_RST_EXT,       "pino",               "Pino de reset"),
             OPCAO_COM_VALOR(RESET_POR_SOFTWARE,       ESP_RST_SW,        "software",           "Reinício por software"),
             OPCAO_COM_VALOR(RESET_POR_PANICO,         ESP_RST_PANIC,     "panico",             "Exceção ou pânico"),
             OPCAO_COM_VALOR(RESET_WATCHDOG_INTERRUPCOES, ESP_RST_INT_WDT, "watchdog_interrupcoes", "Watchdog das interrupções"),
             OPCAO_COM_VALOR(RESET_WATCHDOG_TAREFAS,   ESP_RST_TASK_WDT,  "watchdog_tarefas",   "Watchdog das tarefas"),
             OPCAO_COM_VALOR(RESET_OUTRO_WATCHDOG,     ESP_RST_WDT,       "outro_watchdog",     "Outro watchdog"),
             OPCAO_COM_VALOR(RESET_SONO_PROFUNDO,      ESP_RST_DEEPSLEEP, "sono_profundo",      "Saída do sono profundo"),
             OPCAO_COM_VALOR(RESET_TENSAO_BAIXA,       ESP_RST_BROWNOUT,  "tensao_baixa",       "Tensão baixa (brownout)"),
             OPCAO_COM_VALOR(RESET_PELO_SDIO,          ESP_RST_SDIO,      "sdio",               "Reset pelo SDIO"),
             OPCAO_COM_VALOR(RESET_PELO_USB,           ESP_RST_USB,       "usb",                "Reset pelo USB (gravação de firmware)"),
             OPCAO_COM_VALOR(RESET_PELO_JTAG,          ESP_RST_JTAG,      "jtag",               "Reset pelo JTAG"))

// ============================================================================
//  O firmware
// ============================================================================

DADO(Texto, versaoDoFirmware, BLOCO_DO_SISTEMA + 1, 16, VERSAO_DO_FIRMWARE,
     .rotulo = "Versão do firmware", .leitura = CANAIS_DE_CONSULTA, .grupo = "firmware")

//  Tal como o compilador a dá ("Nov  1 2026 13:05:00"): é a hora local do PC
//  que compilou, sem fuso, e por isso não se passa a UTC.
DADO(Texto, compiladoEm, BLOCO_DO_SISTEMA + 2, 24, DATA_DA_COMPILACAO,
     .rotulo = "Compilado em", .leitura = CANAIS_DE_CONSULTA, .grupo = "firmware")

// ============================================================================
//  O arranque
// ============================================================================
//  Os arranques contam-se na memória RTC, que sobrevive a um reinício e se
//  perde quando falta a energia: a 1 depois de uma noite, faltou a luz; a 4,
//  houve quatro reinícios com o aparelho sempre alimentado.

//  A mecânica: um esp_restart() nosso e um da biblioteca da OTA são os dois
//  "por software". Quem pediu diz-se no reinicioAnteriorPedido.
DADO(RazaoDoReset, razaoDoReset, NUMERO_DA_RAZAO_DO_RESET, 1, SEM_VALOR,
     .rotulo = "Como este arranque começou", .leitura = CANAIS_DE_CONSULTA, .grupo = "arranque")

DADO(uint32_t, arranquesSemFaltarEnergia, BLOCO_DO_SISTEMA + 4, 1, SEM_VALOR,
     .rotulo = "Arranques desde a última falta de energia", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "arranque")

//  O agoraEmMs(): volta a zero em qualquer reinício.
DADO(int64_t, tempoDesdeOArranqueMs, BLOCO_DO_SISTEMA + 5, 1, SEM_VALOR,
     .rotulo = "Tempo desde o arranque", .leitura = CANAIS_DE_CONSULTA, .grupo = "arranque",
     .tempo = TEMPO_DURACAO)

//  A soma das vidas dos arranques desde a última falta de energia, mais a
//  deste. Fica curta pelo tempo de cada reinício em si, uma fração de segundo.
DADO(int64_t, tempoDesdeAEnergiaMs, BLOCO_DO_SISTEMA + 6, 1, SEM_VALOR,
     .rotulo = "Tempo desde a última falta de energia", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "arranque", .tempo = TEMPO_DURACAO)

//  Falso: o aparelho reiniciou com corrente e sem ninguém pedir — watchdog,
//  pânico, um esp_restart() de fora do sistema, ou a gravação de firmware.
//  Sem valor quando não se conhece o arranque anterior: faltou a energia.
DADO(bool, reinicioAnteriorPedido, BLOCO_DO_SISTEMA + 7, 1, SEM_VALOR,
     .rotulo = "Reinício anterior pedido", .leitura = CANAIS_DE_CONSULTA, .grupo = "arranque")

//  Sem valor se o reinício anterior não foi pedido, ou não se conhece.
DADO(MotivoDoReinicio, motivoDoReinicioAnterior, BLOCO_DO_SISTEMA + 8, 1, SEM_VALOR,
     .rotulo = "Motivo do reinício anterior", .leitura = CANAIS_DE_CONSULTA, .grupo = "arranque")

//  Cinco minutos ou seis horas é a diferença entre uma avaria de arranque e
//  uma degradação lenta. Certa a menos de um segundo, mesmo depois de um
//  pânico. Sem valor quando não se conhece o arranque anterior.
DADO(int64_t, vidaDoArranqueAnteriorMs, BLOCO_DO_SISTEMA + 9, 1, SEM_VALOR,
     .rotulo = "Vida do arranque anterior", .leitura = CANAIS_DE_CONSULTA, .grupo = "arranque",
     .tempo = TEMPO_DURACAO)

// ============================================================================
//  O reinício em curso
// ============================================================================
//  Sem valor enquanto não houver anúncio. O reinício acontece entre o "não
//  antes de" e o "no máximo": na mínima, se todos já salvaram; na máxima, de
//  qualquer maneira.

DADO(int64_t, reinicioAnunciadoEmMs, BLOCO_DO_SISTEMA + 10, 1, SEM_VALOR,
     .rotulo = "Reinício anunciado", .leitura = CANAIS_DE_CONSULTA, .grupo = "reinicio",
     .tempo = TEMPO_IDADE)

DADO(MotivoDoReinicio, motivoDoReinicioAnunciado, BLOCO_DO_SISTEMA + 11, 1, SEM_VALOR,
     .rotulo = "Motivo do reinício anunciado", .leitura = CANAIS_DE_CONSULTA, .grupo = "reinicio")

DADO(int64_t, reinicioNaoAntesDeEmMs, BLOCO_DO_SISTEMA + 12, 1, SEM_VALOR,
     .rotulo = "Reinício não antes de", .leitura = CANAIS_DE_CONSULTA, .grupo = "reinicio",
     .tempo = TEMPO_IDADE)

DADO(int64_t, reinicioNoMaximoEmMs, BLOCO_DO_SISTEMA + 13, 1, SEM_VALOR,
     .rotulo = "Reinício no máximo", .leitura = CANAIS_DE_CONSULTA, .grupo = "reinicio",
     .tempo = TEMPO_IDADE)

//  As duas esperas, contadas do anúncio. A MÍNIMA cumpre-se sempre: cada
//  tarefa lê o vaiReiniciar() na sua cadência, e um corte antes de ela acordar
//  era um anúncio que nunca existiu para ela; é também o tempo para a resposta
//  de quem pediu sair. A MÁXIMA é o teto: o sistema não fica refém de quem não
//  responde. O código lê-as daqui: o número está escrito só nesta linha.
DADO(int64_t, esperaMinimaDoReinicioMs, BLOCO_DO_SISTEMA + 14, 1, 5000,
     .rotulo = "Espera mínima do reinício", .leitura = CANAIS_DE_CONSULTA, .grupo = "reinicio",
     .tempo = TEMPO_DURACAO)

DADO(int64_t, esperaMaximaDoReinicioMs, BLOCO_DO_SISTEMA + 15, 1, 15000,
     .rotulo = "Espera máxima do reinício", .leitura = CANAIS_DE_CONSULTA, .grupo = "reinicio",
     .tempo = TEMPO_DURACAO)

// ============================================================================
//  O chip
// ============================================================================

//  Pelo sensor interno do ESP32-S3, na amostra de cada segundo. É a do chip, e
//  não a do ar: diz se o aparelho aquece dentro da caixa. Sem valor se o
//  sensor não responder.
DADO(int16_t, temperaturaDoChip, BLOCO_DO_SISTEMA + 16, 1, SEM_VALOR,
     .rotulo = "Temperatura do chip", .unidade = "°C", .decimais = 1,
     .leitura = CANAIS_DE_CONSULTA, .grupo = "chip")

// ============================================================================
//  A memória
// ============================================================================
//  Interna e PSRAM separadas: somadas, um aperto de RAM interna escondia-se
//  atrás de oito megabytes de folga externa.
//
//  O TOTAL não muda num arranque: está aqui para se ler o livre contra ele,
//  e as percentagens fazem essa conta.
//
//  DUAS MÍNIMAS, de propósito: a exata é a do sistema, o mínimo verdadeiro
//  desde o arranque, e não sabe quando; a vista é a da amostra de cada
//  segundo, sabe quando e pode falhar um pico entre amostras.
//
//  O maior bloco é o que realmente parte alocações: pode haver noventa mil
//  bytes livres e falhar um pedido de vinte mil por fragmentação.

DADO(uint32_t, ramInternaTotal, BLOCO_DO_SISTEMA + 17, 1, SEM_VALOR,
     .rotulo = "Total", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "memoria interna")

DADO(uint32_t, ramInternaLivre, BLOCO_DO_SISTEMA + 18, 1, SEM_VALOR,
     .rotulo = "Livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "memoria interna")

//  O livre em percentagem do total, em décimas: lê-se de relance.
DADO(uint16_t, ramInternaLivrePercentagem, BLOCO_DO_SISTEMA + 19, 1, SEM_VALOR,
     .rotulo = "Livre", .unidade = "%", .decimais = 1, .leitura = CANAIS_DE_CONSULTA,
     .grupo = "memoria interna")

DADO(uint32_t, ramInternaMaiorBloco, BLOCO_DO_SISTEMA + 20, 1, SEM_VALOR,
     .rotulo = "Maior bloco livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "memoria interna")

DADO(uint32_t, ramInternaMinimaExata, BLOCO_DO_SISTEMA + 21, 1, SEM_VALOR,
     .rotulo = "Mínima exata", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "memoria interna")

//  A mínima exata em percentagem do total, em décimas: o pior aperto desde o
//  arranque, de relance.
DADO(uint16_t, ramInternaMinimaPercentagem, BLOCO_DO_SISTEMA + 22, 1, SEM_VALOR,
     .rotulo = "Mínima exata", .unidade = "%", .decimais = 1, .leitura = CANAIS_DE_CONSULTA,
     .grupo = "memoria interna")

DADO(uint32_t, ramInternaMinimaVista, BLOCO_DO_SISTEMA + 23, 1, SEM_VALOR,
     .rotulo = "Mínima vista", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "memoria interna")

DADO(int64_t, ramInternaMinimaVistaEmMs, BLOCO_DO_SISTEMA + 24, 1, SEM_VALOR,
     .rotulo = "Mínima vista em", .leitura = CANAIS_DE_CONSULTA, .grupo = "memoria interna",
     .tempo = TEMPO_ISO)

//  Sem valor se o aparelho arrancou sem PSRAM.
DADO(uint32_t, psramTotal, BLOCO_DO_SISTEMA + 25, 1, SEM_VALOR,
     .rotulo = "Total", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "psram")

DADO(uint32_t, psramLivre, BLOCO_DO_SISTEMA + 26, 1, SEM_VALOR,
     .rotulo = "Livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "psram")

DADO(uint16_t, psramLivrePercentagem, BLOCO_DO_SISTEMA + 27, 1, SEM_VALOR,
     .rotulo = "Livre", .unidade = "%", .decimais = 1, .leitura = CANAIS_DE_CONSULTA,
     .grupo = "psram")

DADO(uint32_t, psramMaiorBloco, BLOCO_DO_SISTEMA + 28, 1, SEM_VALOR,
     .rotulo = "Maior bloco livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "psram")

DADO(uint32_t, psramMinimaExata, BLOCO_DO_SISTEMA + 29, 1, SEM_VALOR,
     .rotulo = "Mínima exata", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "psram")

DADO(uint16_t, psramMinimaPercentagem, BLOCO_DO_SISTEMA + 30, 1, SEM_VALOR,
     .rotulo = "Mínima exata", .unidade = "%", .decimais = 1, .leitura = CANAIS_DE_CONSULTA,
     .grupo = "psram")

DADO(uint32_t, psramMinimaVista, BLOCO_DO_SISTEMA + 31, 1, SEM_VALOR,
     .rotulo = "Mínima vista", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "psram")

DADO(int64_t, psramMinimaVistaEmMs, BLOCO_DO_SISTEMA + 32, 1, SEM_VALOR,
     .rotulo = "Mínima vista em", .leitura = CANAIS_DE_CONSULTA, .grupo = "psram",
     .tempo = TEMPO_ISO)

// ============================================================================
//  A tarefa
// ============================================================================
//  Os quatro dados que todas as tarefas têm (documentação geral, 65). A cadência é a
//  da amostra da memória; durante a espera do reinício é o passo da espera.

DADO(uint32_t, pilhaMinimaLivre, BLOCO_DO_SISTEMA + 33, 1, SEM_VALOR,
     .rotulo = "Pilha mínima livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "tarefa")

DADO(uint32_t, pilhaTotal, BLOCO_DO_SISTEMA + 34, 1, PILHA_DO_SISTEMA,
     .rotulo = "Pilha", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa")

DADO(int64_t, cadenciaMs, BLOCO_DO_SISTEMA + 35, 1, SEM_VALOR,
     .rotulo = "Cadência", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa", .tempo = TEMPO_DURACAO)

DADO(int64_t, estadoAtualizadoEmMs, BLOCO_DO_SISTEMA + 36, 1, SEM_VALOR,
     .rotulo = "Estado atualizado", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa",
     .tempo = TEMPO_IDADE)
