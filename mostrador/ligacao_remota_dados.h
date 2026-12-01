// ============================================================================
//  ligacao_remota_dados.h — Os dados da tarefa ligacao_remota
//
//  O ÚNICO sítio onde um dado da ligacao_remota é declarado. Sem #pragma once:
//  é incluído uma vez por geração (documentação geral, 65).
//
//  Tudo muda na própria tarefa: é ela que abre o túnel, atende os pedidos que
//  descem e publica. Não há contadores partilhados com outra tarefa.
// ============================================================================

OPCOES_LISTA(SituacaoDoTunel,
             OPCAO(TUNEL_SEM_CHAVE,     "sem_chave",     "Sem chave: a ligação remota está desligada"),
             OPCAO(TUNEL_SEM_ENDERECO,  "sem_endereco",  "Sem endereço do servidor"),
             OPCAO(TUNEL_SEM_STA,       "sem_sta",       "Sem rede de casa"),
             OPCAO(TUNEL_A_LIGAR,       "a_ligar",       "A ligar"),
             OPCAO(TUNEL_POR_ASSOCIAR,  "por_associar",  "Aberto, por associar a uma conta"),
             OPCAO(TUNEL_ABERTO,        "aberto",        "Aberto"),
             OPCAO(TUNEL_A_AGUARDAR,    "a_aguardar",    "A aguardar nova tentativa"),
             //  Só até ao reinício: a chave apaga-se, e depois é igual ao sem_chave.
             OPCAO(TUNEL_REMOVIDO_DA_CONTA, "removido",      "Removido da conta: a chave apaga-se"))

// ============================================================================
//  Os parâmetros
// ============================================================================

//  32 bytes do gerador de hardware (esp_fill_random), em hexadecimal. Gera-a o
//  próprio Mostrador, no "remota ativar": ninguém a escreve à mão, e por isso a
//  escrita é só pelo INTERNO. Nunca sai: lê-se ofuscada, para se ver se existe.
//  No servidor fica só o hash dela. Vazia: a ligação remota está desligada.
//  Só a reposição total a apaga: quem muda de operador, ou repõe a
//  configuração, está na mesma casa e com a mesma conta. Grava-se sem
//  reiniciar: é a própria tarefa que a gera ou apaga, e liga ou desliga logo.
DADO(Texto, chaveDoTunel, BLOCO_DA_LIGACAO_REMOTA + 1, 64, "",
     .rotulo = "Chave do túnel",
     .restricao = comprimentoOuVazio(64, 64) + caracteres("0123456789abcdef"),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = INTERNO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "ligacao", .ambito = REPOR_TUDO,
     .ajuda = "Gera-a o Mostrador ao ativar a ligação remota. Uma chave nova obriga a emparelhar de novo.",
     .ofuscar = true, .semReinicio = true)

//  De fábrica, o do Pulso. Só se liga com a chave, que só existe depois do
//  "remota ativar": o endereço sozinho não abre nada.
//
//  SÓ SE ALTERA EM DESENVOLVIMENTO: num produto, quem estivesse na rede de casa
//  podia apontá-lo para um servidor dele, e receber a chave e os dados para
//  sempre. Um domínio novo chega pela ota: quem tem ligação remota tem internet.
//  O ws://, sem TLS, também só em desenvolvimento (o servidor de ensaio no PC).
DADO(Texto, enderecoDoServidorRemoto, BLOCO_DA_LIGACAO_REMOTA + 2, 127, "wss://pulso.fabiotec.pt/tunel",
     .rotulo = "Endereço do servidor remoto",
     .restricao = comprimentoOuVazio(8, 127) + prefixo(FIRMWARE_EM_DESENVOLVIMENTO ? "ws" : "wss://"),
     .leitura = CANAIS_DE_PARAMETRO,
     .escrita = FIRMWARE_EM_DESENVOLVIMENTO ? CANAIS_DE_CONFIGURACAO : (uint8_t)0,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "ligacao",
     .ajuda = "wss://servidor/caminho. Vazio: sem ligação remota.")

// ============================================================================
//  O túnel
// ============================================================================

DADO(SituacaoDoTunel, situacaoDoTunel, BLOCO_DA_LIGACAO_REMOTA + 3, 1, SEM_VALOR,
     .rotulo = "Túnel", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "tunel")

//  Zera quando o túnel abre. Conta a espera crescente (de 5 s a 5 min).
DADO(uint32_t, tentativasFalhadasSeguidas, BLOCO_DA_LIGACAO_REMOTA + 4, 1, 0,
     .rotulo = "Tentativas falhadas seguidas", .leitura = CANAIS_DE_CONSULTA, .grupo = "tunel")

//  Positivo: o código HTTP com que o servidor recusou a passagem a WebSocket
//  (401, uma chave que ele não aceita). Negativo: a falha da ligação, um
//  esp_err_t ou o errno do socket.
DADO(int32_t, codigoDaUltimaFalha, BLOCO_DA_LIGACAO_REMOTA + 5, 1, SEM_VALOR,
     .rotulo = "Código da última falha", .leitura = CANAIS_DE_CONSULTA, .grupo = "tunel")

DADO(int64_t, proximaTentativaEmMs, BLOCO_DA_LIGACAO_REMOTA + 6, 1, SEM_VALOR,
     .rotulo = "Próxima tentativa", .leitura = CANAIS_DE_CONSULTA, .grupo = "tunel", .tempo = TEMPO_IDADE)

DADO(int64_t, tunelAbertoDesdeEmMs, BLOCO_DA_LIGACAO_REMOTA + 7, 1, SEM_VALOR,
     .rotulo = "Aberto desde", .leitura = CANAIS_DE_CONSULTA, .grupo = "tunel", .tempo = TEMPO_ISO)

//  O túnel está vivo enquanto o servidor responde ao ping (de 30 em 30 s).
DADO(int64_t, ultimaRespostaAoPingEmMs, BLOCO_DA_LIGACAO_REMOTA + 8, 1, SEM_VALOR,
     .rotulo = "Última resposta ao ping", .leitura = CANAIS_DE_CONSULTA, .grupo = "tunel",
     .tempo = TEMPO_IDADE)

// ============================================================================
//  O emparelhamento
// ============================================================================
//  O código nasce quando o servidor diz que a chave não está associada a
//  nenhuma conta, e vale 10 min. Seis caracteres de um alfabeto de 30, sem os
//  ambíguos; não deriva do MAC, do número de série nem da hora. Sem valor fora
//  do emparelhamento.

DADO(Texto, codigoDeEmparelhamento, BLOCO_DA_LIGACAO_REMOTA + 9, 6, SEM_VALOR,
     .rotulo = "Código de emparelhamento", .leitura = SERIE | API_LOCAL | CFG_LOCAL | ECRA,
     .grupo = "emparelhamento")

DADO(int64_t, emparelhamentoValidoAteEmMs, BLOCO_DA_LIGACAO_REMOTA + 10, 1, SEM_VALOR,
     .rotulo = "Código válido até", .leitura = SERIE | API_LOCAL | CFG_LOCAL | ECRA, .grupo = "emparelhamento",
     .tempo = TEMPO_IDADE)

//  O prazo do emparelhamento: 1 h desde o primeiro "não associado" desde o
//  arranque. Passado sem conta, o Mostrador desativa-se sozinho (apaga a chave
//  e reinicia), para não ficar a mostrar códigos para sempre a quem ativou e se
//  esqueceu. Uma queda do túnel não o recomeça; um reinício, sim. Sem valor
//  fora do emparelhamento. O ecrã mostra-o em contagem decrescente.
DADO(int64_t, emparelhamentoTerminaEmMs, BLOCO_DA_LIGACAO_REMOTA + 20, 1, SEM_VALOR,
     .rotulo = "Emparelhamento termina", .leitura = SERIE | API_LOCAL | CFG_LOCAL | ECRA,
     .grupo = "emparelhamento", .tempo = TEMPO_IDADE)

// ============================================================================
//  A subscrição
// ============================================================================
//  Dita pelo servidor, que manda a validade a cada ligação (o 15), e guardada
//  aqui: igual em todos os canais, em casa e pelo servidor. Escreve-a só esta
//  tarefa (INTERNO), por isso nenhuma configuração carregada a muda. Grava-se
//  sem reiniciar, só quando muda. Não depende da chave: desativar, ou ser
//  removido da conta, não apaga o que está pago. Só a reposição total a apaga.

//  O último segundo em que a subscrição vale. Sem valor: sem subscrição.
DADO(int64_t, subscricaoValidaAteEmUtc, BLOCO_DA_LIGACAO_REMOTA + 21, 1, SEM_VALOR,
     .rotulo = "Subscrição válida até", .leitura = CANAIS_DE_CONSULTA | ECRA, .escrita = INTERNO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "subscricao", .tempo = TEMPO_ISO_DE_UTC,
     .ambito = REPOR_TUDO, .semReinicio = true)

//  Ativa enquanto a hora UTC não passou da validade; sem validade, inativa.
//  Sem a hora estabelecida, sem valor: quem lê trata-o como inativa.
DADO(bool, subscricaoAtiva, BLOCO_DA_LIGACAO_REMOTA + 22, 1, SEM_VALOR,
     .rotulo = "Subscrição", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "subscricao")

// ============================================================================
//  Os pedidos
// ============================================================================

DADO(uint32_t, pedidosAtendidos, BLOCO_DA_LIGACAO_REMOTA + 11, 1, 0,
     .rotulo = "Pedidos atendidos", .leitura = CANAIS_DE_CONSULTA, .grupo = "pedidos")

//  Respondidos com 429: chegaram com a fila cheia.
DADO(uint32_t, pedidosRecusadosPorFilaCheia, BLOCO_DA_LIGACAO_REMOTA + 12, 1, 0,
     .rotulo = "Pedidos recusados por fila cheia", .leitura = CANAIS_DE_CONSULTA, .grupo = "pedidos")

DADO(int64_t, ultimoPedidoEmMs, BLOCO_DA_LIGACAO_REMOTA + 13, 1, SEM_VALOR,
     .rotulo = "Último pedido", .leitura = CANAIS_DE_CONSULTA, .grupo = "pedidos", .tempo = TEMPO_IDADE)

//  Sem a consulta: ela pode levar uma palavra-passe.
DADO(Texto, caminhoDoUltimoPedido, BLOCO_DA_LIGACAO_REMOTA + 14, 48, SEM_VALOR,
     .rotulo = "Caminho do último pedido", .leitura = CANAIS_DE_CONSULTA, .grupo = "pedidos")

DADO(int16_t, codigoDaUltimaResposta, BLOCO_DA_LIGACAO_REMOTA + 15, 1, SEM_VALOR,
     .rotulo = "Código da última resposta", .leitura = CANAIS_DE_CONSULTA, .grupo = "pedidos")

// ============================================================================
//  A tarefa
// ============================================================================
//  Os quatro dados que todas as tarefas têm (documentação geral, 65).

DADO(uint32_t, pilhaMinimaLivre, BLOCO_DA_LIGACAO_REMOTA + 16, 1, SEM_VALOR,
     .rotulo = "Pilha mínima livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "tarefa")

DADO(uint32_t, pilhaTotal, BLOCO_DA_LIGACAO_REMOTA + 17, 1, PILHA_DA_LIGACAO_REMOTA,
     .rotulo = "Pilha", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa")

DADO(int64_t, cadenciaMs, BLOCO_DA_LIGACAO_REMOTA + 18, 1, SEM_VALOR,
     .rotulo = "Cadência", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa", .tempo = TEMPO_DURACAO)

DADO(int64_t, estadoAtualizadoEmMs, BLOCO_DA_LIGACAO_REMOTA + 19, 1, SEM_VALOR,
     .rotulo = "Estado atualizado", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa",
     .tempo = TEMPO_IDADE)
