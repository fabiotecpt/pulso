// ============================================================================
//  ligacao_local_dados.h — Os dados da tarefa ligacao_local
//
//  O ÚNICO sítio onde um dado da ligacao_local é declarado. Sem #pragma once:
//  é incluído uma vez por geração (arquitetura.md, ponto 5.8).
//
//  Os contadores e os tempos dos pedidos mudam na tarefa do servidor; a
//  ligacao_local copia-os, debaixo de um spinlock, e publica-os a cada
//  segundo. Só ela publica.
// ============================================================================

OPCOES_LISTA(SituacaoDoServidorLocal,
             OPCAO(SERVIDOR_A_ESPERA_DO_AP, "a_espera_do_ap", "À espera do AP"),
             OPCAO(SERVIDOR_NO_AR,          "no_ar",          "No ar"),
             OPCAO(SERVIDOR_FALHOU,         "falhou",         "Falhou a arrancar; tenta de novo"))

// ============================================================================
//  O servidor
// ============================================================================

DADO(SituacaoDoServidorLocal, situacaoDoServidor, BLOCO_DA_LIGACAO_LOCAL + 1, 1, SERVIDOR_A_ESPERA_DO_AP,
     .rotulo = "Servidor", .leitura = CANAIS_DE_CONSULTA, .grupo = "servidor")

DADO(uint32_t, tentativasDeArranqueDoServidor, BLOCO_DA_LIGACAO_LOCAL + 2, 1, 0,
     .rotulo = "Tentativas de arranque", .leitura = CANAIS_DE_CONSULTA, .grupo = "servidor")

//  Sem valor enquanto o mDNS da rede (mdnsNoAr, 4008) ou o servidor não estão
//  no ar. O mDNS é só o nome: o servidor responde pelo IP sem ele.
DADO(bool, servicoAceiteNoMdns, BLOCO_DA_LIGACAO_LOCAL + 3, 1, SEM_VALOR,
     .rotulo = "Serviço aceite no mDNS", .leitura = CANAIS_DE_CONSULTA, .grupo = "servidor")

//  A pilha do servidor é a que pode rebentar: as rotas de todas as tarefas
//  correm nela. A da tarefa que vigia é a dos dados comuns.
DADO(uint32_t, pilhaMinimaLivreDoServidor, BLOCO_DA_LIGACAO_LOCAL + 4, 1, SEM_VALOR,
     .rotulo = "Pilha mínima livre do servidor", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "servidor")

DADO(uint32_t, pilhaTotalDoServidor, BLOCO_DA_LIGACAO_LOCAL + 5, 1, PILHA_DO_SERVIDOR_LOCAL,
     .rotulo = "Pilha do servidor", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "servidor")

// ============================================================================
//  Os pedidos
// ============================================================================

DADO(uint32_t, pedidosAtendidos, BLOCO_DA_LIGACAO_LOCAL + 6, 1, 0,
     .rotulo = "Pedidos atendidos", .leitura = CANAIS_DE_CONSULTA, .grupo = "pedidos")

//  As que não chegaram inteiras: um envio falhou, ou um erro a meio cortou a
//  ligação.
DADO(uint32_t, respostasInterrompidas, BLOCO_DA_LIGACAO_LOCAL + 7, 1, 0,
     .rotulo = "Respostas interrompidas", .leitura = CANAIS_DE_CONSULTA, .grupo = "pedidos")

DADO(int64_t, ultimoPedidoEmMs, BLOCO_DA_LIGACAO_LOCAL + 8, 1, SEM_VALOR,
     .rotulo = "Último pedido", .leitura = CANAIS_DE_CONSULTA, .grupo = "pedidos", .tempo = TEMPO_IDADE)

//  Sem a consulta: ela pode levar uma palavra-passe.
DADO(Texto, caminhoDoUltimoPedido, BLOCO_DA_LIGACAO_LOCAL + 9, 48, SEM_VALOR,
     .rotulo = "Caminho do último pedido", .leitura = CANAIS_DE_CONSULTA, .grupo = "pedidos")

DADO(int16_t, codigoDaUltimaResposta, BLOCO_DA_LIGACAO_LOCAL + 10, 1, SEM_VALOR,
     .rotulo = "Código da última resposta", .leitura = CANAIS_DE_CONSULTA, .grupo = "pedidos")

DADO(int64_t, duracaoDoUltimoPedidoMs, BLOCO_DA_LIGACAO_LOCAL + 11, 1, SEM_VALOR,
     .rotulo = "Duração do último pedido", .leitura = CANAIS_DE_CONSULTA, .grupo = "pedidos",
     .tempo = TEMPO_DURACAO)

DADO(int64_t, duracaoMaximaDoPedidoMs, BLOCO_DA_LIGACAO_LOCAL + 12, 1, SEM_VALOR,
     .rotulo = "Duração máxima de um pedido", .leitura = CANAIS_DE_CONSULTA, .grupo = "pedidos",
     .tempo = TEMPO_DURACAO)

// ============================================================================
//  A tarefa
// ============================================================================
//  Os quatro dados que todas as tarefas têm (arquitetura.md, ponto 15), da
//  tarefa que vigia.

DADO(uint32_t, pilhaMinimaLivre, BLOCO_DA_LIGACAO_LOCAL + 13, 1, SEM_VALOR,
     .rotulo = "Pilha mínima livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "tarefa")

DADO(uint32_t, pilhaTotal, BLOCO_DA_LIGACAO_LOCAL + 14, 1, PILHA_DA_LIGACAO_LOCAL,
     .rotulo = "Pilha", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa")

DADO(int64_t, cadenciaMs, BLOCO_DA_LIGACAO_LOCAL + 15, 1, SEM_VALOR,
     .rotulo = "Cadência", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa", .tempo = TEMPO_DURACAO)

DADO(int64_t, estadoAtualizadoEmMs, BLOCO_DA_LIGACAO_LOCAL + 16, 1, SEM_VALOR,
     .rotulo = "Estado atualizado", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa",
     .tempo = TEMPO_IDADE)
