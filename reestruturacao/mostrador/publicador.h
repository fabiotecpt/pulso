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

//  Como se escrevem os nascimentos no texto: pela forma de cada linha
//  (.nascimentoComo), que é o de omissão, ou todos pela idade, pelo instante
//  cru (na forma da coluna dos logs, para os cruzar), ou pela hora ISO.
enum FormaDoNascimento : uint8_t {
  NASCIMENTO_PELA_IDADE    = 0,
  NASCIMENTO_PELO_INSTANTE = 1,
  NASCIMENTO_PELA_HORA_ISO = 2,
  NASCIMENTO_PELA_LINHA    = 3
};

//  Uma tarefa em texto, como o estados da consola: é a consola que a chama
//  com a Serial e o canal SERIE, e a rota com formato=texto, com a resposta.
//  Um grupo nullptr é todos.
void publicadorEscreverTarefaEmTexto(Print& saida, const RegistoDeTarefa& tarefa, uint8_t canal,
                                     FormaDoNascimento forma, bool ocultarInexistentes, const char* grupo);

//  As três rotas, no registo das rotas. Chama-o a porta que as serve, no
//  Iniciar() dela.
void publicadorRegistarRotas();
