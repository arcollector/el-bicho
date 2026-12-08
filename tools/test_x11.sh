#!/bin/sh
# Prueba de la ventana X11 bajo Xvfb (dentro del contenedor): teclado con acentos,
# selección con el mouse, portapapeles en las dos direcciones (también textos grandes, por INCR).
# Uso: ./build.sh test-x11   (deja capturas en out/x11_*.png)
set -u
OUT=out
Xvfb :99 -screen 0 1280x800x24 >/dev/null 2>&1 &
XVFB=$!
export DISPLAY=:99
# Config e índice en una carpeta de prueba (no los de la máquina).
export XDG_CONFIG_HOME=$(mktemp -d)
rm -rf /tmp/muestra && $OUT/linux/bicho-cli gen-muestra /tmp/muestra >/dev/null
sleep 1
$OUT/linux/bicho &
APP=$!
sleep 1.5
WIN=$(xdotool search --class bicho | head -1)
if [ -z "$WIN" ]; then echo "FALLA: no apareció la ventana"; kill $APP $XVFB; exit 1; fi
xdotool windowfocus --sync "$WIN" 2>/dev/null || true
eval "$(xdotool getwindowgeometry --shell "$WIN")"   # X, Y, WIDTH, HEIGHT
fails=0
check() { if [ "$2" = "$3" ]; then echo "ok    $1"; else echo "FALLA $1: '$2' (esperaba '$3')"; fails=$((fails+1)); fi; }
shot() { xwd -root -silent | convert xwd:- -crop "${WIDTH}x${HEIGHT}+${X}+${Y}" +repage "$OUT/x11_$1.png"; }
mv_to() { xdotool mousemove --sync $((X + $1)) $((Y + $2)); }

# 1. Arrastrar en la conversación de un mensaje a otro y copiar.
mv_to 330 92; xdotool mousedown 1
for i in 1 2 3 4 5 6 7 8 9 10; do mv_to $((330 + i * 27)) $((92 + i * 9)); sleep 0.02; done
xdotool mouseup 1
sleep 0.2
xdotool key ctrl+c
sleep 0.3
shot 2_seleccion
sel=$(xclip -selection clipboard -o | head -c 39)
check "selección entre mensajes" "$sel" "uiero metalcore para romper las paredes"

# 2. Escribir con acentos y Shift+Enter en el prompt.
xdotool type --delay 20 "campeón ñandú ¿qué?"
xdotool key shift+Return
xdotool type --delay 20 "segunda línea"
sleep 0.3
shot 1_prompt
xdotool key ctrl+a ctrl+c
sleep 0.3
check "acentos y copiar del prompt" "$(xclip -selection clipboard -o)" "campeón ñandú ¿qué?
segunda línea"

# 3. Pegar desde otro programa (xclip es el dueño del portapapeles).
xdotool key ctrl+End Return  # manda el pedido
printf 'pegado: Wrocław' | xclip -selection clipboard -i
sleep 0.2
xdotool key ctrl+v
sleep 0.5
xdotool key ctrl+a ctrl+c
sleep 0.3
check "pegar desde X" "$(xclip -selection clipboard -o)" "pegado: Wrocław"
xdotool key Escape

# 4. Texto grande (INCR) desde otro programa: 1 MB.
head -c 1000000 /dev/zero | tr '\0' 'x' | xclip -selection clipboard -i
sleep 0.2
mv_to 500 619; xdotool click 1
xdotool key ctrl+v
sleep 3
xdotool key ctrl+a ctrl+c
sleep 2
n=$(xclip -selection clipboard -o | wc -c)
check "pegar y copiar 1 MB (INCR)" "$n" "1000000"

# 5. Abrir el chat de 300 mensajes y hacer scroll con la rueda.
xdotool key Escape
mv_to 60 232; xdotool click 1
sleep 0.3
mv_to 600 264; xdotool click --repeat 10 4
sleep 0.3
shot 3_scroll

# 6. Escanear la colección de muestra desde la pantalla de escanear.
mv_to 60 641; xdotool click 1
sleep 0.3
xdotool type --delay 10 "/tmp/muestra"
xdotool key Return
sleep 2
shot 4_escaneo
check "escaneo desde la ventana" "$($OUT/linux/bicho-cli stats --db $XDG_CONFIG_HOME/bicho/bicho.db | cut -d" " -f1-4)" "6 discos · 18"
check "raíz guardada en bicho.ini" "$(grep raices $XDG_CONFIG_HOME/bicho/bicho.ini | tr -d "\r")" "raices = /tmp/muestra"

# 7. Ajustes: la raíz aparece sola; el tema oscuro se guarda.
mv_to 60 671; xdotool click 1
sleep 0.3
shot 5_ajustes
xdotool key F12
sleep 0.3
check "tema guardado" "$(grep tema $XDG_CONFIG_HOME/bicho/bicho.ini | tr -d "\r")" "tema = oscuro"

kill $APP; wait $APP 2>/dev/null
kill $XVFB
echo "$fails fallas"
[ $fails -eq 0 ]
