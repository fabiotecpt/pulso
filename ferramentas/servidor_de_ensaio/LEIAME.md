# Servidor de ensaio da ligação remota

1. **O que é**: o carteiro do túnel em ponto pequeno, no PC, para ensaiar a `ligacao_remota` sem o servidor verdadeiro (documentação da ligacao_remota, `documentacao/18_ligacao_remota`). Um só ficheiro, em Node, sem bibliotecas. Não tem TLS nem contas, e a associação e a subscrição vivem em memória.

2. **Como se corre**, na pasta `Projeto`, sem ser administrador:
   ```
   node ferramentas\servidor_de_ensaio\servidor.js
   ```
   Os registos vão para `%TEMP%\servidor_de_ensaio.log`.

3. **Não mexe na firewall**: conta com a rede de casa marcada como privada no Windows, e com o Node aceite nas redes privadas.
   - 3.1. Recusa quem não venha do IP do Mostrador (`--mostrador`, de origem `192.168.1.200`), e a parte do browser só ouve dentro do PC.
   - 3.2. Sai com o endereço `/parar`, ou sozinho ao fim de 60 min. Sem ele a correr, não há nada à escuta.

4. **No Mostrador** (em desenvolvimento, porque usa `ws://`), a apontar para o IP do PC:
   ```
   curl -X POST http://<mostrador>/api/configuracao -d "{\"18002\": \"ws://<PC>:8765/tunel\"}"
   curl -X POST "http://<mostrador>/api/remota?acao=ativar"
   ```
   O primeiro reinicia o produto; o `ativar` liga logo, sem reiniciar.

5. **No browser, ou com o curl** (só neste PC):

| N.º | Endereço | O quê |
|---|---|---|
| 5.1 | `http://localhost:8080/d/teste/api` | as rotas que a origem remota pode usar |
| 5.2 | `http://localhost:8080/d/teste/api/estados?tarefa=rede` | um pedido pelo túnel |
| 5.3 | `http://localhost:8080/estado` | o túnel, a versão e o código de emparelhamento |
| 5.4 | `http://localhost:8080/associar?codigo=XXXXXX` | associa, como o site faria |
| 5.5 | `http://localhost:8080/desassociar` | desfaz a associação |
| 5.6 | `http://localhost:8080/remover` | remove-a, como o dono no site: manda o `13` |
| 5.7 | `http://localhost:8080/rajada?n=8` | `n` pedidos de uma vez: mostra a fila de 4 e o 429 |
| 5.8 | `http://localhost:8080/subscricao?dias=30` | a subscrição da chave ligada, até daqui a `dias` (frações e negativos aceites; `0`, sem). Desce logo, se estiver associada, e a cada ligação a seguir ao associado |
| 5.9 | `http://localhost:8080/parar` | sai |

6. **No fim**, apaga-se a chave e o endereço do Mostrador:
   ```
   curl -X POST "http://<mostrador>/api/remota?acao=desativar&autorizado=1"
   curl -X POST http://<mostrador>/api/configuracao -d "{\"18002\": \"\"}"
   ```
