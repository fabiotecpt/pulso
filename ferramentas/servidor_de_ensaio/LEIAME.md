# Servidor de ensaio da ligação remota

1. **O que é**: o carteiro do túnel em ponto pequeno, no PC, para ensaiar a `ligacao_remota` sem o servidor verdadeiro (`arquitetura.md`, ponto 27). Um só ficheiro, em Node, sem bibliotecas. Não tem TLS nem contas, e a associação vive em memória.

2. **Como se corre**, num terminal de **administrador**, na pasta `Projeto`:
   ```
   node ferramentas\servidor_de_ensaio\servidor.js
   ```

3. **A porta abre e fecha sozinha**:
   - 3.1. Ao arrancar, junta à firewall uma regra só para o `node.exe`, só para o porto 8765 e só para o IP do Mostrador (`--mostrador`, de origem `192.168.1.200`).
   - 3.2. Numa rede pública, desliga também o bloqueio do Node nesse perfil (a regra "Node.js JavaScript Runtime"), que ganharia à permissão. O Node não fica aberto: a política das redes públicas continua a barrar tudo o que não tenha regra.
   - 3.3. Ao sair (Ctrl+C, a janela fechada, o endereço `/parar`, ou ao fim de 60 min), repõe as duas coisas.
   - 3.4. Só uma falha de energia, ou matar o processo à força, as deixa como estão. Nesse caso, à mão:
     ```
     netsh advfirewall firewall delete rule name="Ensaio do tunel do Mostrador"
     netsh advfirewall firewall set rule name="Node.js JavaScript Runtime" dir=in profile=public new enable=yes
     ```

4. **No Mostrador** (em desenvolvimento, porque usa `ws://`), a apontar para o IP do PC:
   ```
   curl -X POST http://<mostrador>/api/configuracao -d "{\"18002\": \"ws://<PC>:8765/tunel\"}"
   curl -X POST "http://<mostrador>/api/remota?acao=ativar"
   ```
   Cada um reinicia o produto.

5. **No browser, ou com o curl** (só neste PC):

| N.º | Endereço | O quê |
|---|---|---|
| 5.1 | `http://localhost:8080/d/teste/api` | as rotas que a origem remota pode usar |
| 5.2 | `http://localhost:8080/d/teste/api/estados?tarefa=rede` | um pedido pelo túnel |
| 5.3 | `http://localhost:8080/estado` | o túnel, a versão e o código de emparelhamento |
| 5.4 | `http://localhost:8080/associar?codigo=XXXXXX` | associa, como o site faria |
| 5.5 | `http://localhost:8080/desassociar` | desfaz a associação |
| 5.6 | `http://localhost:8080/rajada?n=8` | `n` pedidos de uma vez: mostra a fila de 4 e o 429 |
| 5.7 | `http://localhost:8080/parar` | sai, e fecha a porta |

6. **No fim**, apaga-se a chave e o endereço do Mostrador:
   ```
   curl -X POST "http://<mostrador>/api/remota?acao=desativar&autorizado=1"
   curl -X POST http://<mostrador>/api/configuracao -d "{\"18002\": \"\"}"
   ```
