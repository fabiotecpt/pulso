"""Confere os dados citados na documentação com as linhas DADO do código.

Uso: python -I conferir.py [--sem-numero]

Um dado cita-se pelo nome e pelo número: `criterioEmFalta` (17021), ou
`bytesGravados`, 17014. Os números podem mudar no código, e a documentação não
dá por isso. Aqui procura-se cada citação nos .md e compara-se com o código.

As linhas DADO vêm da extração da existencia_por_mundo (o pré-processador do
LLVM, com as macros expandidas), para os dados compostos entrarem também.

Sai com 1 se houver erros, para se poder usar antes de um commit.
"""
import glob, json, os, re, subprocess, sys

AQUI = os.path.dirname(os.path.abspath(__file__))
RAIZ = os.path.normpath(os.path.join(AQUI, "..", ".."))
EXTRACAO = os.path.join(AQUI, "..", "existencia_por_mundo")
ARQUIVO = "000. "  # a pasta do que já não vale: não se lê

# --- os dados do código ---------------------------------------------------------
# Corre-se sempre a extração: o linhas.json que lá estiver pode ser de outro dia.
sys.stdout.reconfigure(encoding="utf-8")
r = subprocess.run([sys.executable, "-I", os.path.join(EXTRACAO, "extrair.py")],
                   capture_output=True, text=True, encoding="utf-8", errors="replace")
if r.returncode != 0:
    sys.exit("A extração falhou:\n" + r.stderr)
linhas = json.load(open(os.path.join(EXTRACAO, "saida", "linhas.json"), encoding="utf-8"))["linhas"]

porNome, porNumero = {}, {}
for l in linhas:
    porNome.setdefault(l["nome"], []).append(l)
    porNumero.setdefault(l["numero"], []).append(l)

def onde(l):
    return f"`{l['nome']}` ({l['numero']}), da {l['tarefa']}"

# --- as citações ------------------------------------------------------------------
# O nome entre acentos graves, e o número logo a seguir, entre parênteses ou depois
# de uma vírgula. O que vem depois do número tem de o fechar: assim "(7,3 KB" ou
# "(8 KB)" não passam por números de dados.
CITACAO = re.compile(r"`(\w+)`\s*(?:\(|,\s)\s*(\d{1,5})(?=[);:]|,\s|\.\s|\.$|\s+e\s(?!\d)|\s*$)")
# Dois dados seguidos com os números juntos: `a` e `b` (11012 e 11013).
DUPLA = re.compile(r"`(\w+)` e `(\w+)` \((\d{1,5}) e (\d{1,5})\)")
NOME = re.compile(r"`(\w+)`")

def citacoes(texto):
    for m in DUPLA.finditer(texto):
        yield m.group(1), int(m.group(3))
        yield m.group(2), int(m.group(4))
    for m in CITACAO.finditer(texto):
        yield m.group(1), int(m.group(2))

ficheiros = [os.path.join(RAIZ, "CLAUDE.md")]
ficheiros += sorted(glob.glob(os.path.join(RAIZ, "documentacao", "**", "*.md"), recursive=True))
ficheiros = [f for f in ficheiros if ARQUIVO not in os.path.relpath(f, RAIZ)]

erros, semNumero, certas = [], [], 0
for f in ficheiros:
    relativo = os.path.relpath(f, RAIZ)
    for n, texto in enumerate(open(f, encoding="utf-8").read().split("\n"), 1):
        citados = set()
        for nome, numero in citacoes(texto):
            doNome, doNumero = porNome.get(nome, []), porNumero.get(numero, [])
            if not doNome and not doNumero:
                continue  # nem o nome nem o número são de dados: é outra coisa
            if not doNome and nome.upper() == nome:
                continue  # uma constante com o número de um dado (NUMERO_DA_REGIAO)
            citados.add(nome)
            if any(l["numero"] == numero for l in doNome):
                certas += 1
            elif doNome:
                erros.append(f"{relativo}:{n}: `{nome}` ({numero}): no código é "
                             + " ou ".join(onde(l) for l in doNome))
            else:
                erros.append(f"{relativo}:{n}: `{nome}` ({numero}): o nome não existe; o número é de "
                             + " ou ".join(onde(l) for l in doNumero))
        # Um dado citado só pelo nome. Numa linha (um parágrafo) basta o número uma vez.
        # Os nomes que todas as tarefas têm (a `cadenciaMs`) ficam de fora: sem a
        # tarefa não há um número só.
        for m in NOME.finditer(texto):
            nome = m.group(1)
            if len(porNome.get(nome, [])) == 1 and nome not in citados:
                citados.add(nome)
                semNumero.append(f"{relativo}:{n}: `{nome}` sem número: "
                                 + " ou ".join(str(l["numero"]) for l in porNome[nome]))

print(f"{len(linhas)} dados no código, {len(ficheiros)} ficheiros lidos, {certas} citações certas.")
print(f"{len(erros)} erros:")
for e in erros:
    print("  " + e)
print(f"{len(semNumero)} dados citados sem número" + (":" if "--sem-numero" in sys.argv else " (--sem-numero mostra-os)."))
if "--sem-numero" in sys.argv:
    for s in semNumero:
        print("  " + s)
sys.exit(1 if erros else 0)
