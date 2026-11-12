"""Carrega o firmware pela API do Mostrador e espera pela confirmação da imagem.

Uso: python -I carregar_pela_api.py <pasta da compilação>

É o caminho do compilar.cmd quando a COM4 não dá. Envia o .bin pelo
/api/carregar, que o instala e reinicia, e fica à espera de que a imagem nova
esteja em execução e confirmada (o estadoDaImagem, 17017, em Válida). Só então
sai com 0: uma gravação da configuração antes disso reiniciava o produto e
fazia a ota voltar à versão anterior (o porquê: documentação da ota, 17).
"""
import glob, os, re, sys, time, urllib.error, urllib.request

MOSTRADOR = "http://192.168.1.200"
# A confirmação tem 45 min no produto; dá-se-lhe mais um pouco, para o arranque.
PRAZO_S = 50 * 60
PASSO_S = 10

sys.stdout.reconfigure(encoding="utf-8")

def estados():
    """Os dados da ota, pelo número: {17017: "Válida (2)", ...}. None se não responder."""
    try:
        with urllib.request.urlopen(MOSTRADOR + "/api/estados?tarefa=ota&formato=texto", timeout=8) as r:
            texto = r.read().decode("utf-8")
    except OSError:
        return None
    return {int(m.group(1)): m.group(2).strip()
            for m in re.finditer(r"^\s*(\d+)\*?\s+\S+\s*:\s*(.*)$", texto, re.M)}

def enviar(pasta):
    """Envia o .bin da pasta e devolve a partição que estava em execução antes."""
    binarios = glob.glob(os.path.join(pasta, "*.ino.bin"))
    if len(binarios) != 1:
        sys.exit(f"Esperava um .ino.bin em {pasta}, e há {len(binarios)}.")
    imagem = open(binarios[0], "rb").read()

    antes = estados()
    if antes is None:
        sys.exit(f"O Mostrador não responde em {MOSTRADOR}.")
    particao = antes.get(17015)
    if particao is None:
        # Sem a partição de antes não se saberia dizer se a imagem nova ficou.
        sys.exit("Não li a particaoEmExecucao (17015) nos estados da ota: não se envia nada.")
    print(f"Em execução: {particao}, versão {antes.get(17016)}, imagem {antes.get(17017)}.")

    # O nome só tem de começar por "firmware" e acabar em ".bin": o corpo é o ficheiro.
    pedido = urllib.request.Request(MOSTRADOR + "/api/carregar?nome=firmware_da_compilacao.bin", data=imagem,
                                    method="POST", headers={"Content-Type": "application/octet-stream"})
    try:
        with urllib.request.urlopen(pedido, timeout=180) as r:
            print("Enviado:", r.read().decode("utf-8").strip())
    except urllib.error.HTTPError as e:
        sys.exit(f"O Mostrador recusou ({e.code}): {e.read().decode('utf-8', 'replace').strip()}")
    except OSError as e:
        sys.exit(f"O envio falhou: {e}")
    return particao

# Com --esperar não se envia nada: retoma-se a espera de um envio já feito,
# dizendo a partição que corria antes dele.
if len(sys.argv) == 3 and sys.argv[1] == "--esperar":
    particaoAntes = sys.argv[2]
elif len(sys.argv) == 2:
    particaoAntes = enviar(sys.argv[1])
else:
    sys.exit("Uso: carregar_pela_api.py <pasta da compilação>\n     carregar_pela_api.py --esperar <partição de antes>")

# A imagem nova corre na outra partição. Se o Mostrador voltar a responder na
# de antes, a ota voltou atrás.
inicio, mudou, ultimo = time.time(), False, None
while time.time() - inicio < PRAZO_S:
    time.sleep(PASSO_S)
    e = estados()
    if e is None:
        continue  # a reiniciar
    particao, imagemEm, falta = e.get(17015), e.get(17017, ""), e.get(17021)
    if particao != particaoAntes:
        mudou = True
        if imagemEm.startswith("Válida"):
            print(f"Confirmada ao fim de {int(time.time() - inicio)} s: {particao}, versão {e.get(17016)}.")
            sys.exit(0)
        if falta != ultimo:
            print(f"  {int(time.time() - inicio)} s: imagem {imagemEm}; critério em falta: {falta}")
            ultimo = falta
    elif mudou or time.time() - inicio > 120:
        sys.exit(f"A imagem nova não ficou: o Mostrador está na {particao}, a de antes. "
                 f"Versão que falhou: {e.get(17026)}.")
sys.exit(f"Passaram {PRAZO_S // 60} min sem confirmação; critério em falta: {ultimo}.")
