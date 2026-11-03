"""Junta o modelo.html e o linhas.json na página a publicar."""
import json, os
AQUI = os.path.dirname(os.path.abspath(__file__))
BITS = {"mono": 1, "tri": 2, "sexp": 4, "cexp": 8, "han0": 16, "han1": 32}
SAIDA = os.path.join(AQUI, "saida")
d = json.load(open(os.path.join(SAIDA, "linhas.json"), encoding="utf-8"))
tarefas = []
for l in d["linhas"]:
    if l["tarefa"] not in tarefas: tarefas.append(l["tarefa"])
linhas = []
for l in sorted(d["linhas"], key=lambda l: (tarefas.index(l["tarefa"]), l["numero"])):
    m = -1 if l["mascara"] is None else sum(BITS[o] for o in l["mascara"])
    linhas.append([tarefas.index(l["tarefa"]), l["numero"], l["nome"], l["rotulo"], l["grupo"], m,
                   l["origem"], l["duvida"]])
dados = json.dumps({"tarefas": tarefas, "linhas": linhas}, ensure_ascii=False, separators=(",", ":"))
dados = dados.replace("</", "<\\/")
html = open(os.path.join(AQUI, "modelo.html"), encoding="utf-8").read().replace("/*DADOS*/null", dados)
open(os.path.join(SAIDA, "existencia_por_mundo.html"), "w", encoding="utf-8").write(html)
print(len(linhas), "linhas,", len(html) // 1024, "KB")
