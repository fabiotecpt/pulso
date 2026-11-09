#!/usr/bin/env bash
# A descarga da ota no meio da carga. Espera a imagem válida, faz o zero, arranca
# as quatro cargas, e pede a verificação ao fim de 60 s (só com a versão abaixo
# da publicada há descarga).
#   ensaio_ota.sh <segundos> <.elf> <pasta> <etiqueta> [limiar]
M=192.168.1.200
SEG=$1; ELF=$2; PASTA=$3; ETQ=$4; LIMIAR=$5
AQUI="$(cd "$(dirname "$0")" && pwd)"
ota() {
  curl -s -m 6 "http://$M/api/estados?tarefa=ota" | node -e "let s='';process.stdin.on('data',d=>s+=d).on('end',()=>{try{const j=JSON.parse(s);const v=n=>{const d=j.dados.find(x=>x.numero==n);return d?d.texto:''};console.log('imagem='+v(17017)+' | situacao='+v(17006)+' | bytes='+v(17014)+' | resultado='+v(17009)+' | disponivel='+v(17011)+' | marcada='+v(17013))}catch(e){console.log('?')}})"
}
for i in $(seq 1 100); do e=$(ota); case "$e" in *"imagem=Válida"*) break;; esac; sleep 5; done
echo "antes: $e"
[ -n "$LIMIAR" ] && curl -s "http://$M/api/diag?acao=limiar&n=$LIMIAR"
curl -s "http://$M/api/diag?acao=zero"
bash "$AQUI/carga.sh" "$SEG" tunel local logs rajada > "$PASTA/${ETQ}_carga.txt" &
sleep 60
curl -s "http://$M/api/diag?acao=ota"
T0=$(date +%s)
while [ $(( $(date +%s) - T0 )) -lt $(( SEG - 60 )) ]; do
  echo "$(( $(date +%s) - T0 )) s: $(ota)"
  sleep 15
done
wait
cat "$PASTA/${ETQ}_carga.txt"
node "$AQUI/relatorio.js" "$ELF" "$PASTA" "$ETQ"
