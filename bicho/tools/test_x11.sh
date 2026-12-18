#!/bin/sh
# Prueba de la ventana X11 bajo Xvfb (dentro del contenedor): teclado con acentos,
# selección con el mouse, portapapeles en las dos direcciones (también textos grandes, por INCR).
# Uso: ./build.sh test-x11   (deja capturas en out/x11_*.png). Con Ollama del host: BICHO_TEST_LLM=1.
set -u
export LC_ALL=C.UTF-8   # xdotool type necesita UTF-8 para los acentos
OUT=out
# Binarios a probar: el de desarrollo (out/linux) o los de entregar (BIN=out/linux64 o out/linux32).
BIN=${BIN:-$OUT/linux}
Xvfb :99 -screen 0 1280x800x24 >/dev/null 2>&1 &
XVFB=$!
export DISPLAY=:99
# Config e índice en una carpeta de prueba (no los de la máquina).
export XDG_CONFIG_HOME=$(mktemp -d)
# Audacious de mentira en el PATH: guarda la lista que le pasan; audtool contesta desde ahí.
FAKE=$(mktemp -d)
export FAKE_AUD=$FAKE/estado
mkdir -p "$FAKE_AUD"
cat > "$FAKE/audacious" <<'EOF'
#!/bin/sh
[ "$1" = "-e" ] && shift && { cat "$1" >> "$FAKE_AUD/lista"; exit 0; }
cp "$1" "$FAKE_AUD/lista"; echo 1 > "$FAKE_AUD/idx"; echo playing > "$FAKE_AUD/st"
EOF
cat > "$FAKE/audtool" <<'EOF'
#!/bin/sh
st=$(cat "$FAKE_AUD/st" 2>/dev/null || echo stopped)
idx=$(cat "$FAKE_AUD/idx" 2>/dev/null || echo 1)
inf=$(grep '^#EXTINF' "$FAKE_AUD/lista" 2>/dev/null | sed -n "${idx}p")
case $1 in
  playlist-jump) echo "$1 $2" >> "$FAKE_AUD/saltos"; echo "$2" > "$FAKE_AUD/idx"; exit 0 ;;
  playback-seek) echo "$1 $2" >> "$FAKE_AUD/saltos"; exit 0 ;;
esac
for c in "$@"; do case $c in
  playlist-length) grep -c '^#EXTINF' "$FAKE_AUD/lista" ;;
  get-volume) echo 70 ;;
  current-song-bitrate-kbps) echo 320 ;;
  playback-status) echo "$st" ;;
  current-song-filename) grep -v '^#' "$FAKE_AUD/lista" | sed -n "${idx}p" | tr -d '\r' ;;
  current-song-output-length-seconds) echo 12 ;;
  current-song-length-seconds) echo "$inf" | sed 's/^#EXTINF:\([0-9]*\),.*/\1/' ;;
  current-song) echo "$inf" | sed 's/^[^,]*,//' | tr -d '\r' ;;
  playback-pause) [ "$st" = playing ] && echo paused > "$FAKE_AUD/st" || echo playing > "$FAKE_AUD/st" ;;
  playback-play) echo playing > "$FAKE_AUD/st" ;;
  playback-stop) echo stopped > "$FAKE_AUD/st" ;;
  playlist-advance|playlist-reverse) echo "$c" >> "$FAKE_AUD/saltos" ;;
esac; done
EOF
chmod +x "$FAKE/audacious" "$FAKE/audtool"
export PATH="$FAKE:$PATH"
rm -rf /tmp/muestra && $BIN/bicho-cli gen-sample /tmp/muestra >/dev/null
# Los clics van a las zonas que la ventana deja en BICHO_ZONAS ("id x y w h"), no a coordenadas fijas:
# así no se rompen cuando cambia el look. Los números de las zonas, de `bicho-cli zones`.
ZONAS=/tmp/zonas
export BICHO_ZONAS=$ZONAS
$BIN/bicho-cli zones > /tmp/zone_ids
zid() { awk -v n=$1 '$1 == n { print $2 }' /tmp/zone_ids; }
# El centro de una zona (zona [desplazamiento]), relativo a la ventana.
zone_at() {
  id=$(( $(zid $1) + ${2:-0} ))
  awk -v id=$id '$1 == id { print int($2 + $4 / 2), int($3 + $5 / 2); exit }' $ZONAS
}
click_zone() {
  set -- $(zone_at "$@")
  [ -n "${1:-}" ] || { echo "      (no está la zona)"; return; }
  mv_to $1 $2; xdotool click 1; sleep 0.3
}
# Las esperas: sin LLM la ventana contesta enseguida; con Ollama (BICHO_TEST_LLM=1), hasta 5 minutos.
WAIT=${BICHO_TEST_WAIT:-30}
sleep 1
$BIN/bicho-demo --demo &   # los chats del mock, en memoria (el bicho que se entrega no lo tiene)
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

# "reemplazar lista" debajo de la lista de la columna (sin LLM, la búsqueda directa la muestra sin ponerla).
list_zone() { awk '$1 >= 1000 && $1 < 400000 { print int($2 + $4 / 2), int($3 + $5 / 2); exit }' $ZONAS; }
click_replace() {
  for i in $(seq 1 50); do [ -n "$(list_zone)" ] && break; sleep 0.1; done
  set -- $(list_zone); [ -n "${1:-}" ] && { mv_to $1 $2; xdotool click 1; }
}

# 1. Arrastrar en la conversación de un mensaje a otro y copiar (arriba de todo de la conversación).
mv_to 600 300; xdotool click --repeat 40 4
sleep 0.3
mv_to 470 54; xdotool mousedown 1
for i in 1 2 3 4 5 6 7 8 9 10; do mv_to $((470 + i * 24)) $((54 + i * 11)); sleep 0.02; done
xdotool mouseup 1
sleep 0.2
xdotool key ctrl+c
sleep 0.3
shot 2_seleccion
sel=$(xclip -selection clipboard -o | head -c 39)
check "selección entre mensajes" "$sel" "Quiero metalcore para romper las parede"

# 2. Escribir con acentos y Shift+Enter en el prompt. xdotool pierde a veces el primer carácter que no
#    está en el teclado (mapea una tecla de más y la ventana la lee tarde): uno de calentamiento, y se borra.
xdotool type --delay 20 "ó"
sleep 0.2
xdotool key ctrl+a BackSpace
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
click_zone Z_PROMPT
xdotool key ctrl+v
sleep 3
xdotool key ctrl+a ctrl+c
sleep 2
n=$(xclip -selection clipboard -o | wc -c)
check "pegar y copiar 1 MB (INCR)" "$n" "1000000"

# 5. Abrir el chat de 300 mensajes (el cuarto de la columna) y hacer scroll con la rueda.
xdotool key Escape
click_zone Z_TAB_CHATS
click_zone Z_CHAT_ROW 3
mv_to 600 264; xdotool click --repeat 10 4
sleep 0.3
shot 3_scroll

# 6. La carpeta se elige en ajustes ("raíz:"; en Linux no hay cuadro: se escribe) y se escanea sola.
click_zone Z_SETTINGS
# "raíz:" queda abajo: rueda hasta que se vea (las zonas fuera de la vista no están).
for i in 1 2 3 4 5 6 7 8 9 10; do [ -n "$(zone_at Z_FIELD_ROOTS)" ] && break; mv_to 600 400; xdotool click --repeat 3 5; sleep 0.2; done
click_zone Z_FIELD_ROOTS
xdotool type --delay 10 "/tmp/muestra"
xdotool key Return
sleep 2
click_zone Z_SCAN
sleep 0.3
shot 4_escaneo
check "escaneo desde la ventana" "$($BIN/bicho-cli stats --db $XDG_CONFIG_HOME/bicho/bicho.db | cut -d" " -f1-4)" "6 albums · 18"
check "raíz guardada en bicho.ini" "$(grep roots $XDG_CONFIG_HOME/bicho/bicho.ini | tr -d "\r")" "roots = /tmp/muestra"

# 7. Ajustes, con la raíz.
click_zone Z_SETTINGS
shot 5_ajustes

# 8. Pedir un disco en el chat: va a Audacious y la columna pasa sola a "sonando", con la lista; la pausa le llega.
click_zone Z_CHAT_ROW 3
click_zone Z_PROMPT
xdotool type --delay 10 "nasum shift"
xdotool key Return
click_replace
for i in $(seq 1 50); do grep -q playing $FAKE_AUD/st 2>/dev/null && break; sleep 0.1; done
sleep 1.5  # que la ventana se entere
shot 6_sonando
check "play desde la ventana" "$(grep -ci 'nasum.*.mp3' $FAKE_AUD/lista 2>/dev/null)" "3"
check "qué suena" "$($BIN/bicho-cli now --player audacious | head -1 | cut -d, -f1)" "Audacious: playing"
click_zone Z_PAUSE
sleep 0.5
check "pausa desde la columna" "$(cat $FAKE_AUD/st)" "paused"
# Clic en el segundo tema de la lista: suena ese (la lista va entera).
track() { awk -v n=$1 '$1 >= 500000000 && ($1 - 500000000) % 10000 == n { print int($2 + $4 / 2), int($3 + $5 / 2); exit }' $ZONAS; }
: > $FAKE_AUD/saltos
set -- $(track 1); mv_to $1 $2; xdotool click 1
for i in $(seq 1 50); do grep -q 'playlist-jump 2' $FAKE_AUD/saltos && break; sleep 0.1; done
check "clic en un tema de la lista" "$(grep 'playlist-jump' $FAKE_AUD/saltos | sort -u)" "playlist-jump 2"
check "la lista va entera" "$(grep -ci 'nasum.*.mp3' $FAKE_AUD/lista)" "3"
sleep 1.5  # que la ventana se entere del tema nuevo
# La barra de avance: clic en la mitad.
click_zone Z_SEEK
sleep 0.8
shot 6b_adelantar
check "adelantar" "$(grep -c 'playback-seek' $FAKE_AUD/saltos)" "1"
: > $FAKE_AUD/saltos
click_zone Z_NEXT
click_zone Z_PREV
sleep 0.5
# Otra lista en el mismo chat: las flechas pasan de una a otra.
click_zone Z_PROMPT
xdotool type --delay 10 "terror rises"
xdotool key Return
sleep 2
a=$(awk '$1 >= 500000000 { print int(($1 - 500000000) / 10000); exit }' $ZONAS)
shot 6c_dos_listas
click_zone Z_LIST_PREV
sleep 0.3
b=$(awk '$1 >= 500000000 { print int(($1 - 500000000) / 10000); exit }' $ZONAS)
check "flecha a la lista anterior" "$([ -n "$b" ] && [ "$b" -lt "$a" ] && echo si || echo "$a $b")" "si"
check "siguiente y anterior" "$(tr '\n' ' ' < $FAKE_AUD/saltos 2>/dev/null)" "playlist-advance playlist-reverse "
kill $APP; wait $APP 2>/dev/null

# 9. Chats de verdad (sin --demo) y, si se llega a Ollama, con el LLM: el pedido se guarda en
#    bicho.db y está al volver a abrir. Ollama del host: BICHO_OLLAMA o host.docker.internal.
OLLAMA=${BICHO_OLLAMA:-http://host.docker.internal:11434}
INI=$XDG_CONFIG_HOME/bicho/bicho.ini
# El paso a paso del cerebro (herramientas que usó el LLM): se muestra si algo falla.
export BICHO_LOG=/tmp/cerebro.log
: > $BICHO_LOG
HAVE_OLLAMA=0
# Con Ollama solo si se pide (BICHO_TEST_LLM=1): cada paso puede tardar minutos.
if [ "${BICHO_TEST_LLM:-0}" = 1 ] && $BIN/bicho-cli models --host "$OLLAMA" >/tmp/modelos.txt 2>/dev/null; then
  WAIT=300
  HAVE_OLLAMA=1
  sed -i "s|^url = .*|url = $OLLAMA|" "$INI"
  # Con herramientas hace falta un modelo mediano: el 4B dice "te lo pongo" y no lo pone.
  MODEL=${BICHO_OLLAMA_MODEL:-qwen3.5-9b-hauhau:latest}
  grep -q "$MODEL" /tmp/modelos.txt || MODEL=qwen3-4b:latest
  sed -i "s|^model = .*|model = ollama:$MODEL|" "$INI"
  REQ="dame grindcore"
  REQ2="Poneme Terror Rises de los Screams of Windows Son"
  MORE="ya"
  echo "--    con Ollama en $OLLAMA ($MODEL)"
else
  REQ="nasum shift"
  REQ2="terror rises"
  MORE="screams"
  echo "--    sin Ollama: búsqueda directa"
fi
: > $FAKE_AUD/lista
$BIN/bicho &
APP=$!
sleep 1.5
xdotool windowfocus --sync "$(xdotool search --class bicho | head -1)" 2>/dev/null || true
xdotool type --delay 10 "$REQ"
xdotool key Return
sleep 0.5
shot 7_pensando
eval "$(xdotool getwindowgeometry --shell "$(xdotool search --class bicho | head -1)")"
[ $HAVE_OLLAMA = 1 ] || click_replace
# El LLM puede tardar (varias vueltas con herramientas, un 9B que no entra entero en la placa): hasta 300 s.
for i in $(seq 1 $WAIT); do [ "$(grep -ci 'nasum.*.mp3' $FAKE_AUD/lista)" = "3" ] && break; sleep 1; done
check "pedido con el cerebro ($REQ)" "$(grep -ci 'nasum.*.mp3' $FAKE_AUD/lista)" "3"
click_zone Z_PROMPT
xdotool type --delay 10 "$REQ2"
xdotool key Return
# Se espera a que la respuesta quede guardada.
for i in $(seq 1 $WAIT); do $BIN/bicho-cli chats --db $XDG_CONFIG_HOME/bicho/bicho.db | head -1 | grep -q "· 6 messages" && break; sleep 1; done
[ $HAVE_OLLAMA = 1 ] || { click_replace; for i in $(seq 1 30); do grep -q terror_rises $FAKE_AUD/lista && break; sleep 0.1; done; }
check "tema puntual" "$(grep -c terror_rises $FAKE_AUD/lista)" "1"
sleep 0.5
shot 8_chat
kill $APP; wait $APP 2>/dev/null
check "chat guardado" "$($BIN/bicho-cli chats --db $XDG_CONFIG_HOME/bicho/bicho.db | head -1)" "$REQ · 6 messages"
$BIN/bicho-cli chats -v --db $XDG_CONFIG_HOME/bicho/bicho.db | sed 's/^/      /'
$BIN/bicho &
APP=$!
sleep 1.5
shot 9_reabierto
[ $HAVE_OLLAMA = 1 ] && check "modelo y hora debajo de la respuesta" \
  "$($BIN/bicho-cli chats -v --db $XDG_CONFIG_HOME/bicho/bicho.db | grep -c '{ollama · ')" "2"
[ $HAVE_OLLAMA = 1 ] && check "tok/s y tokens de la respuesta" \
  "$($BIN/bicho-cli chats -v --db $XDG_CONFIG_HOME/bicho/bicho.db | grep -cE '\{ollama · [^}]*\} [0-9.,]+ tok/s, [0-9]+ tokens')" "2"

# 9b. Los íconos del pie de la última respuesta: copiar, editar el pedido (se rehace) y borrar.
#     Las zonas salen de BICHO_ZONAS: Z_MSG_ACT (1000000) + 4 * mensaje + acción (0 copiar, 1 editar, 2 borrar);
#     desde 400000000 son las listas y sus temas (Z_LIST_SHOW, Z_TRACK_PLAY), no van.
foot() {  # foot <acción>: centro del ícono en la última respuesta
  awk -v a=$1 '$1 >= 1000000 && $1 < 400000000 && ($1 - 1000000) % 4 == a { if ($1 > best) { best = $1; x = int($2 + $4 / 2); y = int($3 + $5 / 2) } }
               END { print x, y }' $ZONAS
}
click_foot() { set -- $(foot $1); mv_to $1 $2; xdotool click 1; }
msgs() { $BIN/bicho-cli chats --db $XDG_CONFIG_HOME/bicho/bicho.db | head -1 | sed 's/.* · //'; }
eval "$(xdotool getwindowgeometry --shell "$(xdotool search --class bicho | head -1)")"
click_foot 0
sleep 0.3
check "copiar la respuesta (texto y lista)" "$(xclip -o -selection clipboard 2>/dev/null | grep -c '^01 Terror Rises')" "1"
click_foot 1
sleep 0.3
xdotool key End
xdotool type --delay 10 " $MORE"
xdotool key Return
for i in $(seq 1 $WAIT); do $BIN/bicho-cli chats -v --db $XDG_CONFIG_HOME/bicho/bicho.db | grep -q "$REQ2 $MORE$" && [ "$(msgs)" = "6 messages" ] && break; sleep 1; done
sleep 0.5
shot 9b_editado
check "editar el pedido y rehacerlo" "$(msgs) / $($BIN/bicho-cli chats -v --db $XDG_CONFIG_HOME/bicho/bicho.db | grep -c "> $REQ2")" \
  "6 messages / 1"
click_foot 2
sleep 0.5
check "borrar pedido y respuesta" "$(msgs)" "3 messages"

# 9c. "¿De dónde son estos?" con Terror Rises sonando: The Screams Of Widow's Son no existe, así que el
#     único lugar de donde sacar el dato es el .nfo de la muestra ("grabado en Rosario ñ Córdoba").
if [ $HAVE_OLLAMA = 1 ]; then
  xdotool type --delay 10 "de donde son estos?"
  xdotool key Return
  for i in $(seq 1 $WAIT); do [ "$(msgs)" = "5 messages" ] && break; sleep 1; done
  sleep 0.5
  shot 9c_de_donde
  $BIN/bicho-cli chats -v --db $XDG_CONFIG_HOME/bicho/bicho.db | sed -n '/de donde son estos/,$p' | sed 's/^/      /'
  n=$($BIN/bicho-cli chats -v --db $XDG_CONFIG_HOME/bicho/bicho.db | sed -n '/de donde son estos/,$p' | grep -ciE 'rosario|c.rdoba')
  check "de dónde son: usa el .nfo" "$([ "$n" -ge 1 ] && echo si || echo no)" "si"

  # 9d. Fase 7: la ventana etiquetó las bandas sola (el LLM; acá no hay volcado de Discogs) mientras tanto. Ningún mp3 de la
  #     muestra dice el país: "algo argentino" solo puede salir de las etiquetas.
  for i in $(seq 1 $WAIT); do [ "$($BIN/bicho-cli bands --db $XDG_CONFIG_HOME/bicho/bicho.db | grep -c '^?')" = "0" ] && break; sleep 1; done
  $BIN/bicho-cli bands --db $XDG_CONFIG_HOME/bicho/bicho.db | sed 's/^/      /'
  check "bandas etiquetadas" "$($BIN/bicho-cli bands --db $XDG_CONFIG_HOME/bicho/bicho.db | grep -c '^?')" "0"
  check "Nasum es de Suecia" "$($BIN/bicho-cli bands --db $XDG_CONFIG_HOME/bicho/bicho.db | grep -c '^  Nasum .*Sweden')" "1"
  : > $FAKE_AUD/lista
  xdotool type --delay 10 "poneme algo argentino"
  xdotool key Return
  for i in $(seq 1 $WAIT); do [ "$(grep -ci 'screams' $FAKE_AUD/lista)" -ge 1 ] && break; sleep 1; done
  check "algo argentino (por las etiquetas)" "$([ "$(grep -ci 'screams' $FAKE_AUD/lista)" -ge 1 ] && echo si || echo no)" "si"
  [ "$(grep -ci 'screams' $FAKE_AUD/lista)" -ge 1 ] || tail -40 $BICHO_LOG
fi

# 10. El selector de modelo (al lado del prompt): clic, flecha abajo y Enter cambia [llm] model.
#     La ventana mide 1000x700: el botón queda a la derecha del prompt, abajo de todo.
if [ $HAVE_OLLAMA = 1 ]; then
  before=$(grep '^model =' "$INI")
  eval "$(xdotool getwindowgeometry --shell "$(xdotool search --class bicho | head -1)")"
  click_zone Z_MODEL_PICK
  sleep 0.2
  shot 10_selector
  xdotool key Down Return
  sleep 0.5
  after=$(grep '^model =' "$INI")
  [ "$before" != "$after" ] && check "elegir otro modelo" ok ok || check "elegir otro modelo" "$after" "distinto de $before"
fi
kill $APP; wait $APP 2>/dev/null

# 11. NVIDIA, si la clave viene en el entorno (NVIDIA_KEY; nunca en este archivo).
if [ -n "${NVIDIA_KEY:-}" ]; then
  echo "--    con NVIDIA"
  sed -i "s|^key = .*|key = $NVIDIA_KEY|; s|^models = .*|models = nvidia/nemotron-3.5-lightning-30b-a3b|; s|^model = .*|model = nvidia:nvidia/nemotron-3.5-lightning-30b-a3b|" "$INI"
  $BIN/bicho &
  APP=$!
  sleep 1.5
  xdotool type --delay 10 "dame grindcore"
  xdotool key Return
  for i in $(seq 1 $WAIT); do
    $BIN/bicho-cli chats -v --db $XDG_CONFIG_HOME/bicho/bicho.db | grep -q '{nvidia · nemotron3.5-lightning' && break
    sleep 1
  done
  shot 11_nvidia
  check "pedido con NVIDIA" "$($BIN/bicho-cli chats -v --db $XDG_CONFIG_HOME/bicho/bicho.db | grep -c '{nvidia · nemotron3.5-lightning')" "1"
  kill $APP; wait $APP 2>/dev/null
fi
kill $XVFB
rm -rf "$FAKE"
[ $fails -gt 0 ] && [ -s $BICHO_LOG ] && { echo "--    el cerebro paso a paso:"; cut -c1-220 $BICHO_LOG | sed "s/^/      /"; }
echo "$fails fallas"
[ $fails -eq 0 ]
