#!/bin/sh
# La prueba vencida, en la ventana X11 bajo Xvfb: arranca solo con la pantalla del serial; un serial malo
# no la abre; uno bueno sí (y queda en bicho.ini). Adentro de bicho-build: SERIAL=BICHO-... sh bicho/tools/test_serial.sh
set -u
: "${SERIAL:?falta SERIAL (uno bueno, de bicho-keygen make)}"
export LC_ALL=C.UTF-8
BIN=${BIN:-out/linux}
OUT=out
Xvfb :98 -screen 0 1280x800x24 >/dev/null 2>&1 &
XVFB=$!
export DISPLAY=:98
export XDG_CONFIG_HOME=$(mktemp -d)
INI=$XDG_CONFIG_HOME/bicho/bicho.ini
mkdir -p $XDG_CONFIG_HOME/bicho
# La prueba arrancó hace 20 días.
printf '[license]\nsince = %s\n' $(( $(date +%s) - 20 * 86400 )) > $INI
ZONAS=/tmp/zonas_serial
export BICHO_ZONAS=$ZONAS
$BIN/bicho-cli zones > /tmp/zone_ids_serial
zid() { awk -v n=$1 '$1 == n { print $2 }' /tmp/zone_ids_serial; }
has_zone() { awk -v id=$(zid $1) '$1 == id { f = 1 } END { print f ? "sí" : "no" }' $ZONAS 2>/dev/null || echo no; }
# Espera (hasta 10 s) a que la zona aparezca (sí) o no esté (no).
wait_zone() { for i in $(seq 1 50); do [ "$(has_zone $1)" = "$2" ] && break; sleep 0.2; done; }
fails=0
check() { if [ "$2" = "$3" ]; then echo "ok    $1"; else echo "FALLA $1: '$2' (esperaba '$3')"; fails=$((fails+1)); fi; }
$BIN/bicho &
APP=$!
for i in $(seq 1 50); do WIN=$(xdotool search --class bicho | head -1); [ -n "$WIN" ] && break; sleep 0.2; done
[ -n "${WIN:-}" ] || { echo "FALLA: no apareció la ventana"; kill $APP $XVFB; exit 1; }
xdotool windowfocus --sync "$WIN" 2>/dev/null || true
eval "$(xdotool getwindowgeometry --shell "$WIN")"
shot() { xwd -root -silent | convert xwd:- -crop "${WIDTH}x${HEIGHT}+${X}+${Y}" +repage "$OUT/x11_$1.png"; }
wait_zone Z_FIELD_SERIAL sí
check "vencida: la pantalla del serial" "$(has_zone Z_FIELD_SERIAL)" "sí"
check "vencida: sin chat" "$(has_zone Z_PROMPT)" "no"
check "vencida: sin columna" "$(has_zone Z_SETTINGS)" "no"
shot S1_vencida
# Un serial malo: Enter y sigue bloqueado, sin guardarse.
xdotool type --delay 5 "BICHO-$(echo "$SERIAL" | cut -c7- | tr 'A-Z' 'B-ZA')"
xdotool key Return
sleep 0.5
check "malo: sigue bloqueado" "$(has_zone Z_PROMPT)" "no"
check "malo: no se guarda" "$(grep -c '^serial' $INI)" "0"
shot S2_malo
# El bueno, pegado con el botón "activar".
xdotool key ctrl+a BackSpace
xdotool type --delay 5 "$SERIAL"
set -- $(awk -v id=$(zid Z_SERIAL_GO) '$1 == id { print int($2 + $4 / 2), int($3 + $5 / 2); exit }' $ZONAS)
xdotool mousemove --sync $((X + $1)) $((Y + $2)) click 1
wait_zone Z_PROMPT sí
check "bueno: se abre el chat" "$(has_zone Z_PROMPT)" "sí"
check "bueno: queda en bicho.ini" "$(grep '^serial' $INI | tr -d '\r')" "serial = $SERIAL"
shot S3_abierto
kill $APP 2>/dev/null; wait $APP 2>/dev/null
# Arranca de nuevo, ya con serial: directo al chat.
$BIN/bicho &
APP=$!
rm -f $ZONAS
wait_zone Z_PROMPT sí
check "con serial: arranca normal" "$(has_zone Z_PROMPT)" "sí"
kill $APP 2>/dev/null; wait $APP 2>/dev/null
# El reloj atrasado: arrancó hace 2 días, pero el bicho ya vio una fecha de dentro de un mes.
export XDG_CONFIG_HOME=$(mktemp -d)
mkdir -p $XDG_CONFIG_HOME/bicho
printf '[license]\nsince = %s\nseen = %s\n' $(( $(date +%s) - 2 * 86400 )) $(( $(date +%s) + 30 * 86400 )) > $XDG_CONFIG_HOME/bicho/bicho.ini
rm -f $ZONAS
$BIN/bicho &
APP=$!
wait_zone Z_FIELD_SERIAL sí
check "reloj atrasado: igual se termina" "$(has_zone Z_FIELD_SERIAL)" "sí"
kill $APP $XVFB 2>/dev/null
echo "$fails fallas"
[ $fails = 0 ]
