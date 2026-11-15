"""Extrai as linhas DADO de todas as tarefas, com o .existeSe de cada uma.

Uso: python -I extrair.py

Lê o projeto (mostrador) pelo pré-processador do LLVM, tal
como o compilador o vê (com as macros expandidas), e escreve saida/linhas.json.
A origem de cada máscara diz de onde vem: a própria linha, e, nas primárias do
codec_mundo, as tramas que a trazem em cada lista.
"""
import itertools, json, os, re, subprocess, tempfile, glob

AQUI = os.path.dirname(os.path.abspath(__file__))
PASTA = os.path.normpath(os.path.join(AQUI, "..", "..", "mostrador"))
SAIDA = os.path.join(AQUI, "saida")
CLANG = r"C:\Program Files\LLVM\bin\clang.exe"

# --- as constantes, para avaliar os números ----------------------------------
fontes = ""
for f in ["vocabulario.h", "opcoes_partilhadas.h", "comum.h"]:
    p = os.path.join(PASTA, f)
    if os.path.exists(p):
        fontes += open(p, encoding="utf-8").read() + "\n"
fontes = re.sub(r"//[^\n]*", "", fontes)
brutos = {}
for m in re.finditer(r"\b([A-Z][A-Z0-9_]+)\s*=\s*([^,;}\n]+)", fontes):
    brutos.setdefault(m.group(1), m.group(2).strip())
for m in re.finditer(r"OPCAO(?:_COM_VALOR)?\(\s*([A-Z0-9_]+)\s*,\s*(\d+)\s*,", fontes):
    brutos.setdefault(m.group(1), m.group(2).strip())

C = {}
def numeroDoIndicadorEletrico(a, s, i):
    return C["INICIO_DOS_INDICADORES_ELETRICOS"] + a * C["NUMEROS_POR_AMBITO_ELETRICO"] + s * C["NUMEROS_POR_SERIE_ELETRICA"] + i
def numeroDaEnergia(a, s, c, k):
    return C["INICIO_DAS_GRANDEZAS_DA_ENERGIA"] + a * C["NUMEROS_POR_AMBITO_DA_ENERGIA"] + s * C["NUMEROS_POR_SERIE_DA_ENERGIA"] + c * C["NUMEROS_POR_CONTA_DA_ENERGIA"] + k
def numeroDoIndicadorDaEnergia(a, s, i):
    return C["INICIO_DAS_GRANDEZAS_DA_ENERGIA"] + a * C["NUMEROS_POR_AMBITO_DA_ENERGIA"] + s * C["NUMEROS_POR_SERIE_DA_ENERGIA"] + i
def numeroDoIndicadorDoAmbiente(a, i):
    return C["INICIO_DOS_INDICADORES_DO_AMBIENTE"] + a * C["NUMEROS_POR_AMBITO_DO_AMBIENTE"] + i
FUN = dict(numeroDoIndicadorEletrico=numeroDoIndicadorEletrico, numeroDaEnergia=numeroDaEnergia,
           numeroDoIndicadorDaEnergia=numeroDoIndicadorDaEnergia,
           numeroDoIndicadorDoAmbiente=numeroDoIndicadorDoAmbiente)

def avaliar(expr):
    expr = re.sub(r"\(\s*u?int\d+_t\s*\)", "", expr)
    expr = re.sub(r"\b0x([0-9A-Fa-f]+)\b", lambda m: str(int(m.group(1), 16)), expr)
    return int(eval(expr, {"__builtins__": {}}, {**C, **FUN}))

for _ in range(10):
    for k, v in brutos.items():
        if k in C: continue
        try: C[k] = avaliar(v)
        except Exception: pass

# --- as linhas -----------------------------------------------------------------
OPCOES = ["mono", "tri", "sexp", "cexp", "han0", "han1"]

def literais(txt):
    return "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', txt))

linhas = []
temporaria = tempfile.mkdtemp(prefix="existencia_")
for f in sorted(glob.glob(os.path.join(PASTA, "*_dados.h"))):
    tarefa = os.path.basename(f)[:-len("_dados.h")]
    tmp = os.path.join(temporaria, "pre_" + tarefa + ".cpp")
    open(tmp, "w", encoding="utf-8").write(
        "#define OPCOES_LISTA(...)\n"
        "#define DADO(tipo, nome, numero, elementos, inicial, ...) @@D nome @@N numero @@P __VA_ARGS__ @@E\n"
        f'#include "{os.path.basename(f)}"\n')
    out = subprocess.run([CLANG, "-E", "-P", "-x", "c++", "-I", PASTA, tmp],
                         capture_output=True, text=True, encoding="utf-8").stdout
    for m in re.finditer(r"@@D\s*(\w+)\s*@@N(.*?)@@P(.*?)@@E", out, re.S):
        nome, num, props = m.group(1), m.group(2), m.group(3)
        rot = re.search(r"\.rotulo\s*=\s*((?:\"(?:[^\"\\]|\\.)*\"\s*)+)", props)
        grp = re.search(r"\.grupo\s*=\s*((?:\"(?:[^\"\\]|\\.)*\"\s*)+)", props)
        exi = re.search(r"\.existeSe\s*=\s*([A-Z0-9_ |]+)", props)
        if exi is None or exi.group(1).strip() == "INDEPENDENTE":
            mascara = None
        else:
            mascara = [o for o in OPCOES if o.upper() in re.findall(r"\w+", exi.group(1))]
        linhas.append(dict(tarefa=tarefa, nome=nome, numero=avaliar(num), mascara=mascara,
                           rotulo=literais(rot.group(1)) if rot else "",
                           grupo=literais(grp.group(1)) if grp else "",
                           origem="Linha: .existeSe" if mascara is not None else "Não depende do mundo",
                           duvida=""))

# --- as tramas que trazem cada primária do codec_mundo ---------------------------
codec = open(os.path.join(PASTA, "codec_mundo.cpp"), encoding="utf-8").read()
campos = {}
for m in re.finditer(r"CODEC_CAMPOS_(MX_\d\d)\[\]\s*=\s*\{(.*?)\};", codec, re.S):
    campos[m.group(1)] = [C[r] for r in re.findall(r"\{\s*(REGISTO_\w+)", m.group(2))]
campos["MX_01"] = [C["REGISTO_RELOGIO"]]
listas = {}
for m in re.finditer(r"CODEC_LISTA_(\w+)\[\]\s*=\s*\{(.*?)\};", codec, re.S):
    listas[m.group(1)] = re.findall(r"MX_\d\d", m.group(2))
traz = {}
for m in re.finditer(r"\{FASES_\w+,\s*CODEC_\w+_EXPORTACAO,\s*CODEC_HAN_V\d,\s*CODEC_ENTRADAS\(CODEC_LISTA_(\w+)\)\}", codec):
    for t in listas[m.group(1)]:
        for r in campos[t]:
            traz.setdefault(r, set()).add(t)
for l in linhas:
    if l["tarefa"] == "codec_mundo" and l["numero"] < 1000:
        tramas = sorted(traz.get(l["numero"], []))
        l["origem"] = "Linha: .existeSe; tramas " + (", ".join(tramas) if tramas else "nenhuma")

os.makedirs(SAIDA, exist_ok=True)
json.dump(dict(linhas=linhas), open(os.path.join(SAIDA, "linhas.json"), "w", encoding="utf-8"),
          ensure_ascii=False, indent=0)
print(len(linhas), "linhas;", sum(1 for l in linhas if l["mascara"] is not None), "com máscara")
