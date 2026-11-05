// ============================================================================
//  publicador.h — Os dados das tarefas em JSON, pelas rotas
//
//  Módulo genérico: trabalha só sobre as tabelas descritivas (registo.h) e
//  não conhece tarefa nenhuma, como a consola. É o "estados" da consola do
//  outro lado de uma porta, com o que a API pode trazer a mais.
//
//    GET  /api/estados        os dados com o canal de consulta do pedido na
//                             .leitura (API_LOCAL, ou API_EXTERNA pelo túnel)
//    GET  /api/configuracao   o mesmo, pelo canal de configuração (CFG_LOCAL),
//                             com o que a página precisa para o formulário
//    POST /api/configuracao   grava um lote, {"4009": "Casa", ...}, e reinicia
//
//  O contrato (os argumentos e as duas formas, compacta e descritiva) está no
//  arquitetura.md, ponto 25.
// ============================================================================

#pragma once

#include "comum.h"

//  As três rotas, no registo das rotas. Chama-o a porta que as serve, no
//  Iniciar() dela.
void publicadorRegistarRotas();
