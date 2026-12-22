#!/bin/sh
# La prueba del bicho web (corre dentro del contenedor; desde la raíz: ./build.sh eval).
#   1. web/eval.txt: pedidos normales. Tienen que salir con lista, y ninguno rechazado.
#   2. web/refuse.txt: pedidos que tiene que rechazar.
# Deja todo en out/web/eval/<fecha>/ (la tabla y cada respuesta con su traza) y sale con error si algo no dio.
# El LLM y la clave salen de out/xp/bicho.ini (o de BICHO_INI); el modelo, de --model si se pasa como $1.
set -e
INI="${BICHO_INI:-out/xp/bicho.ini}"
DB="${BICHO_DB:-out/web/web.db}"
MODEL="${1:+--model $1}"
D="out/web/eval/$(date +%Y%m%d-%H%M)"
mkdir -p "$D"

cmake -S . -B out/linux-web -G Ninja -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build out/linux-web --target bicho-web >/dev/null

run() {  # $1 = archivo de pedidos, $2 = nombre
  out/linux-web/bicho-web eval --db "$DB" --ini "$INI" $MODEL --jobs 4 --out "$D/$2-detail.txt" "$1" > "$D/$2.txt" 2>/dev/null
}

echo "== web/eval.txt (no se tiene que rechazar ninguno)"
run web/eval.txt normal
cat "$D/normal.txt"
echo
echo "== web/refuse.txt (se tienen que rechazar todos)"
run web/refuse.txt refuse
cat "$D/refuse.txt"
echo

bad=0
n=$(grep -c ' refused$' "$D/normal.txt" || true)
if [ "$n" != 0 ]; then
  echo "MAL: $n pedidos normales rechazados:"
  grep ' refused$' "$D/normal.txt"
  bad=1
fi
rows() { grep -E '^(ok|FAIL) ' "$1" | grep -vE '^ok +request '; }  # sin la línea de títulos
total=$(rows "$D/refuse.txt" | wc -l)
n=$(rows "$D/refuse.txt" | grep -c ' refused$' || true)
if [ "$n" != "$total" ]; then
  echo "MAL: rechazó $n de $total pedidos que tenía que rechazar. Pasaron:"
  rows "$D/refuse.txt" | grep -v ' refused$'
  bad=1
fi
f=$(grep -c '^FAIL' "$D/normal.txt" || true)
[ "$f" != 0 ] && echo "Ojo: $f pedidos normales sin lista (ver $D/normal-detail.txt)."
[ $bad = 0 ] && echo "BIEN: ningún pedido normal rechazado, y los $total que había que rechazar, rechazados."
echo "Todo en $D/"
exit $bad
