// ============================================================================
//  mostrador.ino — Ficheiro principal
//  Contador Inteligente · Mostrador ESP32-S3-WROOM-1-N16R8
//
//  Tem duas coisas e mais nenhuma: a tabela de criação das tarefas e o setup
//  que a percorre. O loop() fica vazio por desenho — não há rotina central,
//  não há ninguém a chamar ninguém. As tarefas nascem todas aqui e cada uma
//  dorme até a sua condição se verificar.
//
//  Ninguém manda em ninguém. O vazio deixa de ser caso especial: uma tarefa
//  sem Base contactável no arranque comporta-se como se comportaria três meses
//  depois.
//
//  Não há ordem obrigatória de arranque, EXCETO os logs, que têm de existir
//  primeiro para as primeiras mensagens terem para onde ir. Daí serem a
//  primeira linha da tabela, e só por isso.
//
//  A pilha, a prioridade e o núcleo de cada tarefa estão todos juntos no
//  vocabulario.h, para se dimensionarem num sítio só. A cadência não: é
//  interior da caixa, não fronteira, e fica no .ino dela.
// ============================================================================

#include "tipos.h"


void setup() {
  Serial.begin(115200);

  // -------------------------------------------------------------------------
  //  Tabela de criação
  // -------------------------------------------------------------------------
  //  A ordem é a da criação. Depois dos logs, é indiferente.
  //
  //  UMA TAREFA NOVA ENTRA EM QUATRO SÍTIOS, E SÓ QUATRO:
  //    1. o .ino dela;
  //    2. esta tabela, que a faz nascer;
  //    3. a tabela TAREFAS_A_MOSTRAR do rotas.ino, que a faz aparecer na
  //       consola e na rota dos estados;
  //    4. o vocabulario.h, com a pilha, a prioridade e o núcleo.
  //
  //  São quatro e não um porque a alternativa era uma tarefa conhecer outra, e
  //  isso não se troca por conveniência. Esquecer o ponto 3 não parte nada: a
  //  tarefa corre e fica invisível — que é a pior maneira de falhar, e por isso
  //  fica escrito nos dois sítios.
  //
  //  VIVE DENTRO DO setup() E TEM DE CONTINUAR A VIVER. O IDE gera os
  //  protótipos de todas as funções dos .ino, mas insere-os num ponto só:
  //  imediatamente antes da PRIMEIRA DEFINIÇÃO DE FUNÇÃO do sketch principal.
  //  Uma tabela declarada como variável global fica acima desse ponto e não vê
  //  protótipo nenhum — 'logsCriar was not declared in this scope'.
  //  Aqui dentro está depois, e compila.
  // -------------------------------------------------------------------------
  static const DescritorDeTarefa TAREFAS[] = {
      {"logs",            logsCriar},            // primeira, sempre
      {"configuracao",    configuracaoCriar},
      {"rede",            redeCriar},
      {"base",            baseCriar},
      {"relogio",         relogioCriar},
      {"sondagem_mundo",  sondagemMundoCriar},
      {"codec_mundo",     codecMundoCriar},
      {"erse",            erseCriar},
      {"agregacao_energia",  agregacaoEnergiaCriar},
      {"agregacao_eletrica", agregacaoEletricaCriar},
      {"armazenamento",   armazenamentoCriar},
      {"ecra",            ecraCriar},
      {"ligacao_local",   ligacaoLocalCriar},
      {"ligacao_remota",  ligacaoRemotaCriar},
      {"consola",         consolaCriar},
      {"reiniciar",       reiniciarCriar},
      {"ota",             otaCriar}};

  static const uint8_t NUMERO_DE_TAREFAS = sizeof(TAREFAS) / sizeof(TAREFAS[0]);

  // Cada criar() faz duas coisas, por esta ordem: inicia o estado e as caixas
  // de pedidos da tarefa (para que já estejam prontos quando alguém ler), e só
  // depois cria a tarefa. É por isso que a criação é síncrona e corre toda
  // aqui, antes de qualquer tarefa começar a trabalhar.
  for (uint8_t i = 0; i < NUMERO_DE_TAREFAS; i++) {
    TAREFAS[i].criar();
  }

  registarLog(LOG_NOTA, LOG_ARRANQUE, (int32_t)esp_reset_reason());
}

void loop() {
  // Vazio por desenho. Não há rotina central: cada tarefa tem execução própria
  // e dorme na sua condição. Manter assim.
  vTaskDelay(portMAX_DELAY);
}
