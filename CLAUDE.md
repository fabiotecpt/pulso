# Mostrador — migração para a nova arquitetura

Projeto ESP32 em Arduino: migração do Mostrador antigo, tarefa a tarefa, para a arquitetura descrita em `reestruturacao\mostrador\arquitetura.md`.

## 1. Mapa do projeto

1.1. **`inicial\mostrador`**: o projeto antigo. **Só leitura**: nunca se altera nem se compila. Lê-se só a parte da tarefa em migração (o `.ino` dela e quem lê o estado dela), não o projeto inteiro. Contém o `esquema.md` antigo e os comuns antigos `tipos.h` e `vocabulario.h`.

1.2. **`reestruturacao\mostrador`**: o projeto novo, onde se altera e compila. O que uma tarefa expõe às outras vive nos comuns desta pasta (`vocabulario.h`, `comum.h`, `modbus.h`, …) e no `.h` dela.

1.3. **`arquitetura.md`** é o único documento de trabalho. As pendências registadas nele (ponto 22) contam como autorizadas. O `esquema.md` antigo é só referência.

1.4. **A unidade de trabalho é a tarefa**: a tarefa do projeto antigo migra para o projeto novo de acordo com o `arquitetura.md`. Estado atual:

| N.º | Estado | Tarefas |
|---|---|---|
| 1.4.1 | Completas | `rede`, `base`, `sondagem_mundo`, `codec_mundo`, `relogio`, `erse`, `sistema`, `agregacao_energia`, `armazenamento`, `logs`, `agregacao_eletrica`, `ligacao_local`, `ota` |
| 1.4.2 | Infraestrutura migrada, sem dados próprios | `configuracao`, `consola` |
| 1.4.3 | Primeira fase migrada (o painel, a hora e o brilho); por fazer os ecrãs de dados e de situação (`arquitetura.md`, ponto 28) | `ecra` |
| 1.4.4 | Feita só do lado do Mostrador, à espera do servidor | `ligacao_remota` (`arquitetura.md`, ponto 27) |

A `rotas.ino` antiga não é tarefa: reparte-se pelas tarefas que a usam. Esta tabela atualiza-se no fim de cada tarefa.

1.5. **A migração está terminada**: tudo o que funcionava no `inicial` está no projeto novo. O que falta ao `ecra` e à `ligacao_remota` já faltava no `inicial` e é trabalho novo, registado no `arquitetura.md`. Não há `esquema.md` novo: dois documentos de trabalho desatualizavam-se um do outro. O que ficou pendente no `esquema.md` antigo e ainda vale passou para o ponto 22 do `arquitetura.md`; o antigo fica em `inicial` sem alterações.

1.6. **`ensaios`**: ensaios no PC do código puro do projeto novo, compilado tal como está em `reestruturacao\mostrador` (não é uma cópia). `ensaios\motor_de_energia\correr.cmd` compila o `motor_de_energia.cpp` para WebAssembly (LLVM, em `C:\Program Files\LLVM`) e corre-o no Node; o `ensaios\motor_eletrico\correr.cmd` faz o mesmo ao `motor_eletrico.cpp`. Uma mudança num motor corre o ensaio dele; se mudar o comportamento, o ensaio atualiza-se na mesma passagem.

1.7. **`ferramentas`**: ferramentas no PC sobre o projeto novo, lido tal como está em `reestruturacao\mostrador`. `ferramentas\existencia_por_mundo` extrai o `.existeSe` de todas as linhas DADO e monta uma página para os rever (`arquitetura.md`, 6.2.19); o `LEIAME.md` diz como se corre. Uma tarefa nova, ou uma opção nova num eixo do mundo, revê-se com ela. `ferramentas\letra_da_hora` gera a letra da hora do ecrã (`letra_da_hora.h`, `arquitetura.md`, 28.3.4). `ferramentas\servidor_de_ensaio` é o carteiro do túnel em ponto pequeno, para ensaiar a `ligacao_remota` sem o servidor verdadeiro. Arranca-se e pára-se sem pedir nada ao utilizador: a rede de casa está marcada como privada no Windows, e o Node aceite nessas redes.

## 2. Dados técnicos

2.1. **arduino-cli** (não está no PATH):
```
"C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
```

2.2. **Placa**: ESP32S3 Dev Module (ESP32-S3-WROOM-1-N16R8), core esp32 **3.3.11** (APIs 3.x). FQBN completo, com todas as opções escritas para não depender dos valores por omissão do core:
```
esp32:esp32:esp32s3:UploadSpeed=921600,USBMode=hwcdc,CDCOnBoot=cdc,MSCOnBoot=default,DFUOnBoot=default,UploadMode=default,CPUFreq=240,FlashMode=qio,FlashSize=16M,PartitionScheme=custom,DebugLevel=none,PSRAM=opi,LoopCore=1,EventsCore=1,EraseFlash=none,JTAGAdapter=default,ZigbeeMode=default
```

2.3. **Compilar** sempre pelo caminho completo de `reestruturacao\mostrador`, com o máximo da partição de aplicação. O core escreve 16 MB à mão para o esquema "Custom" e não lê o `partitions.csv`; o tamanho da `app0` (0x300000) passa-se assim:
```
--build-property upload.maximum_size=3145728
```

2.4. **Partições**: o `partitions.csv` existe nas duas pastas; conta o de `reestruturacao`.

2.5. **Porta**: COM4. Autorizado a carregar firmware e a ler e escrever no monitor série (115200). Se a porta der "Acesso negado", está aberta noutro programa (normalmente o Monitor Série do IDE): pede-se ao utilizador que a liberte.

2.6. **Validar em bancada**: `estados <tarefa>`, `logs` e `configurar` na consola.

## 3. Regras de trabalho

3.1. **TODOS OS PARÁGRAFOS SÃO NUMERADOS, E A RESPOSTA A UM PONTO FICA NO NÚMERO DELE**, nas respostas e nos documentos, para o utilizador poder apontar um em concreto. O que se acrescenta ao ponto X.Y são os subpontos X.Y.1, X.Y.2…, e NUNCA um número novo no fim da secção. Só um assunto que ainda não tinha ponto ganha número novo.

3.2. **Nunca se gera código sem ordem do utilizador, nem enquanto houver dúvidas.** As dúvidas discutem-se primeiro. Numa resposta que ainda leva perguntas, não se altera nenhum ficheiro do projeto, nem as partes já decididas.

3.3. **Antes de gerar os ficheiros de uma tarefa, listam-se as pendências que ela desbloqueia** — incluindo as que estão noutras tarefas mas esperavam por ela — e pergunta-se se se fazem nessa passagem.

3.4. **Explicar com clareza**: primeiro o que é, depois porquê.

3.5. **Nenhuma regra é imutável**, nem estas nem as do `arquitetura.md`. Se uma regra não fizer sentido face ao que se for encontrando, não se bloqueia nem se segue às cegas: aponta-se o problema, explica-se porquê e propõe-se a alteração, para o utilizador decidir.

3.6. **As perguntas ficam no ponto onde nascem.** Não se acrescenta, no fim de uma resposta, uma lista de pendências ou perguntas se todas já foram especificadas em pontos anteriores.

3.7. **Um dado diz-se pelo nome e pelo número**: `potenciaAtivaMinimaDoDia` (15071), e não "a potência mínima". Assim não há dúvida sobre de que dado se fala.

## 4. Como se migra uma tarefa

4.1. Ler o `.ino` antigo da tarefa, o estado dela no `tipos.h` antigo, e quem lê esse estado.

4.2. Fazer a revisão dos dados (`arquitetura.md`, ponto 16), campo a campo, incluindo o que a função de mostrar antiga calculava.

4.3. Levantar as dúvidas e as pendências (regra 3.3) e discuti-las até não sobrar nenhuma.

4.4. Gerar só com ordem: `<tarefa>_dados.h`, `<tarefa>.h`, `<tarefa>.cpp`; o bloco, a pilha e os logs no `vocabulario.h`; o `dados.h`; o `mostrador.ino` (`arquitetura.md`, ponto 17).

4.5. Compilar, carregar, ensaiar na consola, atualizar o `arquitetura.md` e a tabela 1.4, e fazer commit.

4.6. **Uma conversa por tarefa**: cada tarefa começa numa conversa nova, aberta na pasta `Projeto`, para o contexto não crescer sem necessidade.
