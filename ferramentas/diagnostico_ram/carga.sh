#!/usr/bin/env bash
# Carga do ensaio da RAM: pedidos seguidos, por N segundos.
#   carga.sh <segundos> <clientes...>
# Clientes: tunel local logs rajada (cada um é um curl em ciclo), e keepalive:
# a mesma "local", mas com a ligação reutilizada. Corre sempre um ping ao
# Mostrador ao lado (redeDeCasa).
M=${MOSTRADOR:-192.168.1.200}
S=${SERVIDOR:-localhost:8080}
SEG=$1; shift
FIM=$(( $(date +%s) + SEG ))
cliente() {
  local nome=$1 url=$2 n=0 bons=0 maus=0
  while [ "$(date +%s)" -lt "$FIM" ]; do
    c=$(curl -s -m 30 -o /dev/null -w '%{http_code}' "$url")
    n=$((n+1)); if [ "$c" = "200" ]; then bons=$((bons+1)); else maus=$((maus+1)); fi
  done
  echo "$nome: $n pedidos, $bons a 200, $maus outros"
}
keepalive() {
  # O curl reutiliza a ligação entre os URL da mesma linha de comandos.
  local nome=$1 url=$2 n=0
  while [ "$(date +%s)" -lt "$FIM" ]; do
    urls=(); for i in 1 2 3 4 5 6 7 8 9 10; do urls+=("$url"); done
    curl -s -m 60 -o /dev/null "${urls[@]}"; n=$((n+10))
  done
  echo "$nome: $n pedidos"
}
redeDeCasa() {
  # Um ping por segundo ao Mostrador, sempre ao lado da carga: se o túnel cair,
  # diz se a rede de casa (a powerline, o Wi-Fi) falhou à mesma hora. Escreve
  # os segundos perdidos, juntos em intervalos, com a hora UTC.
  local n=0 perdidos=0 inicio="" ultimo="" intervalos=""
  while [ "$(date +%s)" -lt "$FIM" ]; do
    agora=$(date -u +%T)
    if ping -n 1 -w 1000 "$M" | grep -q "TTL="; then
      [ -n "$inicio" ] && intervalos="$intervalos $inicio-$ultimo" && inicio=""
      sleep 1
    else
      perdidos=$((perdidos+1)); [ -z "$inicio" ] && inicio=$agora; ultimo=$agora
    fi
    n=$((n+1))
  done
  [ -n "$inicio" ] && intervalos="$intervalos $inicio-$ultimo"
  echo "ping: $n enviados, $perdidos perdidos${intervalos:+, sem resposta (UTC):$intervalos}"
}
redeDeCasa &
for c in "$@"; do
  case $c in
    tunel)  cliente tunel  "http://$S/d/teste/api/estados" & ;;
    local)  cliente local  "http://$M/api/estados" & ;;
    logs)   cliente logs   "http://$M/api/logs" & ;;
    rajada) cliente rajada "http://$S/rajada?n=8" & ;;
    keepalive) keepalive keepalive "http://$M/api/estados" & ;;
    pequeno) cliente pequeno "http://$M/api/estados?tarefa=rede" & ;;
  esac
done
wait
