#!/usr/bin/env bash
# (Re)arranca o servidor de ensaio e associa o túnel, para os ensaios da RAM.
AQUI="$(cd "$(dirname "$0")" && pwd)"
curl -s -m 2 -o /dev/null localhost:8080/parar
sleep 1
(node "$AQUI/../servidor_de_ensaio/servidor.js" >/dev/null 2>&1 &)
for i in $(seq 1 60); do
  r=$(curl -s -m 2 localhost:8080/estado)
  case "$r" in *'"aberto": true'*) break;; esac
  sleep 5
done
c=$(echo "$r" | node -e "let s='';process.stdin.on('data',d=>s+=d).on('end',()=>console.log(JSON.parse(s).codigo||''))")
[ -n "$c" ] && curl -s -m 5 "localhost:8080/associar?codigo=$c" | tr -d '\n'
curl -s -m 2 localhost:8080/estado | tr -d '\n'; echo
