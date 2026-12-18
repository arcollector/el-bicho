# Plan de implementación: BiCHO (antes "El Bicho Musical"; versión fea mínima)

Basado en [brainstorm_bicho_musical.md](brainstorm_bicho_musical.md) y en los mocks [el_bicho_dj_cola_winamp.html](mockups/el_bicho_dj_cola_winamp.html) (chat), [el_bicho_leyendo_tu_hdd.html](mockups/el_bicho_leyendo_tu_hdd.html) (escanear) y [el_bicho_ajustes.html](mockups/el_bicho_ajustes.html) (ajustes). El objetivo es que funcione esto, en Windows XP y en Linux, **con la ventana de los mocks desde el primer día**:

> Escribís `dame los mejores temas de As I Lay Dying` en la línea de abajo → el bicho contesta, muestra la lista → Winamp/Audacious suena → arriba dice qué está sonando → le preguntás "¿de dónde son estos forros?" y te contesta.

Todo lo que no sirva para eso queda en la sección **Para después**.

---

## Estado (2026-12-09)

**Fase 1: hecha, salvo la prueba en una XP real.**
- `./build.sh` (Docker) genera `bicho.exe` / `bicho-cli.exe` (XP, 32 bits, sin DLLs extra) y `bicho` / `bicho-cli` (Linux).
- El control de funciones de XP pasa: 102 funciones en `bicho.exe` y 113 en `bicho-cli.exe`, todas de DLLs que XP tiene. Por ahora se compara solo contra la lista negra: faltan las listas reales de XP (`tools/xp_dlls/README.md`).
- Las tres pantallas, en claro y oscuro, dan igual que los mocks en el navegador (comparadas con capturas de Edge). Capturas de referencia en `tests/golden/`.
- La ventana anda en Windows 10 (el `.exe` de XP) y en Linux/X11 (probada en Xvfb, sin gestor de ventanas). **Cambio (2026-12-08):** la barra de título dibujada por nosotros se reemplazó por el **marco nativo del sistema** (título, minimizar, maximizar, cerrar, bordes): Luna en XP, el de Windows 10, y el del gestor de ventanas en Linux. En Windows 10 y en GNOME la barra se pone oscura con el tema oscuro (`DwmSetWindowAttribute`, cargada a mano porque XP no tiene `dwmapi.dll`; `_GTK_THEME_VARIANT` en X11).
- `bicho-cli ping-llm`: TLS 1.3 con verificación de certificados contra OpenAI, OpenRouter y Anthropic, desde el `.exe` de XP y desde Linux.

**Probado en XP (2026-12-08)**, en una VM de VirtualBox (`bicho-xp`) con "Windows XP Professional SP3 Integral Edition 2019", que **no es un XP original**: trae actualizaciones integradas.
- La primera corrida falló: `bicho-cli.exe` no arrancaba (STATUS_ENTRYPOINT_NOT_FOUND) porque mbedTLS usaba `_vsnprintf_s`, que el `msvcrt.dll` de XP no tiene. Se arregló en `mbedtls_user_config.h` (usa `__mingw_snprintf`). La lista negra no la tenía: por eso hacen falta las listas reales.
- Las listas de funciones de XP (`tools/xp_exports/`) salen de las DLLs de esa VM. Como es un XP actualizado, pueden tener funciones de más; cuando haya un XP SP3 original conviene regenerarlas.
- En XP andan `bicho-cli selftest`, `bench` (con 300 mensajes: 6 ms el diagramado de todo, 1,3 ms un cuadro con scroll o arrastrando selección) y `ping-llm` (TLS 1.3 contra OpenAI, OpenRouter y Anthropic). `bicho.exe` abre con el marco de XP, en 800x600 (la ventana se achica para entrar) y en 1280x800.
- El ícono no se veía en XP: el `.ico` tenía las imágenes en PNG, que XP no lee. Ahora va en BMP.
- `./build.sh test-xp` (`tools/test_xp.ps1`) prueba todo eso solo, desde el host: copia los `.exe` a la VM, corre `bicho-cli --version`, `selftest`, `bench` y `ping-llm`, abre `bicho.exe` a 800x600 y 1280x800 y guarda capturas en `out/test-xp/`. Sale con error si algo falla, así sirve para integración continua. Necesita VirtualBox y la VM `bicho-xp` (usuario `Admin`; contraseña en `BICHO_XP_PASSWORD`, o `bicho`).

**Pendiente de la fase 1:** probar arrastrar, redimensionar y maximizar en un escritorio Linux de verdad.

**Cambios respecto del plan original (ya reflejados en el código):**
- El contenedor no trae Wine: los `.exe` se prueban directo en Windows (la máquina de desarrollo y la VM con XP).
- MinGW con el modelo de hilos `win32` (el de Debian), no `posix`: no arrastra winpthreads.
- Íconos: Material Symbols recortado a los 6 íconos usados (`assets/gen/icons.ttf`, 2 KB) y dibujado como fuente, en vez de PNG.
- DM Sans: el navegador usa la fuente variable con tamaño óptico, así que se genera una instancia estática por token (12/400, 12/500, 14/400, 16/400, 18/700) con `./build.sh assets` (`tools/prep_assets.py`).
- mbedTLS 3.6.8 (LTS). Además de la aleatoriedad propia, se reemplaza `gmtime_s` (el `msvcrt.dll` de XP no la tiene) con `MBEDTLS_PLATFORM_GMTIME_R_ALT`.

**Fase 2: la prueba inicial salió; falta la VM con XP y la cola de tareas.**
- El motor de texto (`rich_text`), el markup de las respuestas (`markup`), el editor (`textedit`) y la conversación (`conversation`) están hechos y se usan en las tres pantallas. Los datos son de muestra (`src/ui/demo.cpp`): el chat del mock, uno con formato y links, uno con un error y uno de 300 mensajes.
- `./build.sh test` corre `bicho-cli selftest` (markup, corte de línea, editor, deshacer, selección entre mensajes, links) y `bicho-cli bench`. Con 300 mensajes, en el `.exe` de XP sobre Windows 10: diagramado de todo 6 ms, un cuadro con scroll o arrastrando selección 1,3 ms.
- `./build.sh test-x11` prueba la ventana de Linux en Xvfb con `xdotool` y `xclip`: acentos, selección con el mouse, copiar y pegar con otro programa, y pegar y copiar 1 MB (INCR en las dos direcciones). Pasa todo.
- En Windows 10 se probó el `.exe` de XP mandándole mensajes de mouse y teclas: selección entre mensajes, doble y triple clic, Ctrl+A/C/V con acentos y "ł", Shift+Enter, Enter manda, ↑ trae el pedido anterior, modos clickeables, tema claro/oscuro desde ajustes y edición de campos.
- Las capturas de escanear y ajustes dan idénticas a las de la fase 1. El chat cambia unos píxeles en una palabra: el motor nuevo aplica kerning también junto a los espacios, como el navegador. Se actualizaron `tests/golden/chat-*.png`.
- Fuentes nuevas: DM Sans 14/700 y 16/700 para las negritas.

**Pendiente de la fase 2:**
- Escribir con el teclado en español en la VM con XP (`WM_CHAR` con teclas muertas), y probar selección y portapapeles a mano ahí.
- Probar las teclas muertas en un escritorio Linux de verdad. `xdotool` manda los caracteres ya compuestos, así que en Xvfb no se prueba la composición.
- `jobs.cpp` (cola de tareas en segundo plano). Recién hace falta con el escáner (fase 3) y el LLM (fase 5).
- Los links `bicho:artista/...` y `bicho:play/...`: solo andan `https://`, `bicho:ajustes` y `bicho:abrir/<carpeta>`. Los otros necesitan el índice (fase 3) y el reproductor (fase 4).

**Fase 3: hecha y probada en XP real; faltan los nombres reales de tu colección.**
- Dependencias nuevas, compiladas adentro: **SQLite 3.55.0** y **TagLib 2.3.2** (bajo MPL 1.1; ver `LICENCIAS.txt`). SQLite 3.55 usa `GetTickCount64` y `SRWLOCK`, que son de Vista: `src/scan/sqlite_xp.h` los reemplaza (un candado con `InterlockedCompareExchange` en el lugar del `SRWLOCK`). El control de funciones de XP pasa. SQLite va afuera del ejecutable: `sqlite3.dll` (XP) y `libsqlite3.so` (Linux, se busca en la carpeta del programa con `$ORIGIN`) se distribuyen al lado de `bicho`/`bicho-cli`; TagLib y mbedTLS siguen adentro (la libstdc++ también, en XP; en Linux es la del sistema).
- Capa del sistema nueva: `os/fs.h` (carpetas, archivos y rutas en UTF-8, con la API "W" en Windows y rutas de más de 260 caracteres), `os/thread.h` (`CreateThread` + `CRITICAL_SECTION` / pthreads) y `window_wake()` para que el hilo del escáner despierte la ventana (`PostMessage` / un pipe en X11).
- `bicho.ini` (`core/config`): al lado del `.exe` si se puede escribir ahí (portable, lo normal en XP); si no, `%APPDATA%\bicho` o `~/.config/bicho`. Conserva comentarios y claves que el programa no conoce. `bicho.db` va en la misma carpeta.
- El escáner (`src/scan/`): `walk` (primera pasada, junta CD1/CD2, saltea carpetas del sistema y symlinks), `foldername` (escena y nombres a mano), `nfo` (cp437/1252/UTF-8, campos y tracklist), `tags` (TagLib, archivo roto = error y sigue), `db` (esquema, incremental por `mtime`, transacciones de a 200 discos) y `scanner` (hilo aparte, dos pasadas, Esc corta). Cada campo sale de la primera fuente que lo tenga (`.nfo`, carpeta, tags), pero si un tag dice lo mismo con otra escritura ("AS I LAY DYING", "As_I_Lay_Dying") se usa la del tag.
- **Rutas en el índice:** raíz + ruta relativa con `/` (R11). Escanear una carpeta que ya está adentro de una raíz usa esa raíz; escanear una carpeta que contiene raíces viejas las absorbe sin volver a leer nada.
- Pantalla de escanear con datos reales: contando / leyendo / listo / cortado, registro con `ok`, `err` (en color Error) y `...` para el que se está leyendo, ruta actual recortada al medio. `escaneando… 54%` en la barra de reproducción (clic = vuelve a la pantalla). Ajustes: todo se guarda en `bicho.ini`, la clave va tapada salvo los últimos 4 caracteres, cada modo del LLM recuerda su valor, sacar una raíz pide confirmación en la misma línea y borra sus discos, avisos en color Error ("no encuentro winamp.exe").
- `bicho-cli scan [--db] carpeta...`, `stats` y `gen-muestra` (colección de prueba generada en C++: MP3 con ID3v2, FLAC, `.nfo` en cp437, CD1/CD2, acentos, un archivo roto, un RECYCLER).
- Pruebas: `selftest` suma ~40 casos del escáner (nombres, `.nfo`, raíces, escaneo completo de la muestra en una carpeta con `ñ`, incremental, borrados, raíz absorbida, cancelar). `test-x11` escanea desde la ventana y revisa el ini. `test-xp` corre todo eso en la VM con XP y además escanea desde la ventana (`bicho.exe --escanear` + Enter por el teclado de la VM). **Todo pasa en XP.**
- Velocidad (Linux, 1.800 discos de muestra): primera pasada 0,9 s, segunda 0,1 s. Falta medir con un disco de verdad en XP.
- Las capturas de escanear y ajustes siguen dando idénticas a `tests/golden/`.

**Pendiente de la fase 3:**
- Los tests de `foldername` con **100 nombres reales** de tu colección (pasame un `dir /s /b /ad` de la carpeta de música). Hoy son ~12 nombres inventados.
- El `.nfo` de *The Screams Of Widow's Son* de verdad: la muestra tiene uno parecido, armado a mano.
- Probar el escaneo de un disco grande de verdad en XP (con miles de carpetas y archivos rotos de verdad).

**Fase 4: hecha y probada en XP con Winamp 5.581; en Linux, con un Audacious de mentira.**
- Escribir "screams of windows son terror rises" en la ventana hace sonar *Terror Rises* en Winamp (XP). La barra muestra la tapa, "The Screams Of Widow's Son — Perverse Violence" y el tiempo, y pausa anda.
- `scan/library` (el índice en memoria, ruta → tema sin importar mayúsculas en Windows) y `scan/search`: trigramas + Levenshtein, artista primero y después tema o disco de ese artista; si no hay artista, solo tema o disco. Devuelve tema, disco, artista o nada.
- `play/`: `.m3u8` UTF-8 sin BOM con `#EXTINF` (también para Audacious), `Winamp` y `Audacious` detrás de una interfaz `Player`, y `PlayerMonitor`, un hilo que pregunta qué suena cada segundo y despierta la ventana solo si cambió.
- **Winamp:** si no está abierto se lanza `winamp.exe [/ADD] lista.m3u8`. Si ya está abierto, la lista va **por mensajes** (`IPC_DELETE` + `WM_COPYDATA`/`IPC_PLAYFILEW` + `IPC_STARTPLAY`), sin lanzar otro `winamp.exe`: así no le roba el foco al bicho, y si Winamp tiene un cartel abierto no quedan procesos colgados (se avisa "Winamp está abierto pero no responde"). Qué suena: `IPC_GETPLAYLISTFILEW` + `ReadProcessMemory`, si no el título de la ventana.
- **Audacious:** `audacious [-e] lista` y `audtool` con todos los datos en una sola llamada.
- `play/dj`: la respuesta sin LLM ("Puse **Shift** de Nasum (2004), 3 temas. Ya suena en Winamp.") con la lista de temas; "reemplazar lista / encolar" en cada lista del chat. Si falla el reproductor, el error lleva a ajustes.
- **Tapas:** `folder` / `cover` / `front` (.jpg/.png), cualquier imagen con "front" o "cover" en el nombre, la de los tags y, si no, cualquier imagen de la carpeta: en escena la tapa es `00-artista-disco-web-2023.jpg` (primero las que empiezan con 0, al final las que dicen "back"). Con tu carpeta `MP3 0Day 2023-04-06`: 16 de 19 discos con tapa; los otros 3 no traen ninguna. `bicho-cli cover carpeta [salida.png]` muestra cuál elige. Recorte cuadrado a 42 px (el CD de la barra), guardada en memoria por disco.
- `bicho-cli search|play [--enqueue]`, `sonando` y `control play|pausa|parar|siguiente|anterior`.
- La muestra ahora tiene tapas: `folder.png` en Nasum y la tapa adentro de los FLAC de Screams (PNG generado sin zlib), y FLACs que se pueden reproducir (silencio, con CRC).
- Pruebas: `selftest` suma búsqueda (mal escrita, disco, artista, tema solo, CD1/CD2, acentos, nada), ruta → tema, la respuesta, el `.m3u8` y las tres clases de tapa. `test-x11` pide un disco en la ventana con un `audacious`/`audtool` de mentira en el PATH y prueba la pausa desde la barra. `test-xp` hace play desde la consola y desde la ventana con el Winamp de la VM, y pausa. Las seis capturas siguen idénticas a `tests/golden/`.
- La VM necesitó placa de sonido (AC97 con driver nulo en el host): sin salida de audio, Winamp se cuelga al reproducir y no contesta los mensajes.

**Pendiente de la fase 4:**
- Probar con el Audacious de verdad en un Linux con escritorio.
- Guardar la miniatura de la tapa en `bicho.db` (hoy solo en memoria: se lee la imagen la primera vez que suena cada disco).
- Los temas de la lista como links `bicho:play/<id>` (clic en un tema = sonar ese tema).

**Fase 5: hecha, con Ollama y con NVIDIA, en XP y en Linux.**
- **Ollama y NVIDIA a la vez** (mocks nuevos en `mockups/`, 2026-12-09): ajustes tiene un bloque por proveedor. Ollama: url y "✓ conectado ⟳" (clic = probar de nuevo). NVIDIA: api key (tapada) y la lista de modelos que se usan (escribir + Enter agrega, × saca).
- **Selector de modelo** al lado del prompt ("qwen3 4B ⌄"), como un `<select>` con `<optgroup>`: OLLAMA con lo que tiene el servidor (con su tamaño) y NVIDIA con la lista de ajustes. Flechas, Enter y Esc; scroll si no entra. Vale para todo el programa y queda en `bicho.ini`.
- `bicho.ini`: `[ollama] url`, `[nvidia] key` y `modelos`, `[llm] modelo = ollama:qwen3-4b:latest` (vacío = automático: Ollama primero). Los ini de antes (`[llm] modo/host/key`) se leen y se pasan al formato nuevo al guardar.
- **Debajo de cada respuesta**: "ollama · qwen3 4B · hace 3 minutos" (o "búsqueda directa"). La hora es relativa y no cuenta segundos (hace un instante, hace un minuto, hace 10 minutos, hace una hora, ayer 23:41, hace 3 días, 12 nov, 12 nov 2025) y se redibuja sola. Se guarda en `messages.meta` y `created_at` (la columna se agrega sola a las bases viejas).
- **Pie de cada respuesta**, siempre visible: íconos de **copiar** (la respuesta con su lista, como texto), **editar** (tu pedido vuelve al prompt con "editando el pedido · esc cancela" arriba; al mandarlo se borra ese pedido y todo lo que vino después, y se rehace) y **borrar** (el pedido con su respuesta). Después, modelo y hora, y si hubo LLM, `⏲ 48 tok/s` y `◎ 824 tokens`: los tokens que generó el LLM sumando todos los pasos del pedido, y la velocidad con el tiempo que informa Ollama (`eval_duration`; con NVIDIA, lo que tardó cada llamada). Se guardan en `messages.tokens` y `messages.gen_ms`. Si no entra todo en el ancho, quedan solo modelo y hora.
- "fuente": carpetas / jellyfin / navidrome / plex. El servidor es para más adelante.
- Con NVIDIA (`nvidia/nemotron-3.5-bolt-e4b`) cada pedido tarda 1-2 s. Ese modelo es chico: a "¿de dónde son Nasum?" contestó "de Buenos Aires" (son suecos). La fase 6 le pasa los datos de los `.nfo` y tags.
- Íconos nuevos en `assets/gen/icons.ttf`: check, refresh, expand_more, expand_less.
- `net/https`: ahora también `http://` (Ollama), plazo total, cortar con Esc y `chunked`. `core/json`: parser con modo tolerante (saca el `{...}` del texto, comas de más).
- **El cerebro (`llm/brain`) con herramientas (tool calling, 2026-12-09):** sin modos, sin ejemplos y sin listas de palabras. El LLM recibe instrucciones cortas en inglés ("contestá en el idioma y la forma de hablar del usuario"), un resumen de la colección (cuánto hay y los géneros), lo que suena, los últimos 6 mensajes y seis herramientas, y decide solo qué usar:
  - `search` (artistas, discos y temas que coinciden, con ids; los temas con ese nombre muestran si hay otras versiones), `artist_songs` (todo lo de un artista, para elegir lo mejor), `genre_songs` (una muestra variada de un género), `album_info` (año, género, sello, carpeta, `.nfo`, temas, cuántos discos tenés de esa banda), `play` (ids `song:N`, `album:N`, `artist:Nombre`) y `player` (pausa, seguí, siguiente, anterior, pará).
  - El programa ejecuta y le devuelve el resultado, hasta 8 vueltas. Solo suena lo que existe en el índice: el LLM nunca ve la colección entera ni inventa temas.
  - El chat anterior va como pasó: una respuesta que puso música lleva antes su llamada a `play` y lo que devolvió. Si el LLM solo ve "ya suenan" sin la llamada, la próxima vez lo dice sin llamar a `play`.
  - Redes de seguridad que no dependen del idioma: si encontró música y no llamó a `play` ("te lo pongo" sin ponerlo), hasta dos vueltas más con un aviso; lo que devuelven `search`, `artist_songs` y `genre_songs` termina recordando que solo `play` hace sonar y que los datos de una banda están en `album_info`; si repite la misma herramienta con lo mismo, no se ejecuta y tiene que contestar; si actuó y no dijo nada, una vuelta sin herramientas; los ids (`song:7`) que se le escapen en la respuesta se sacan. Los links `[Artista](bicho:artista/...)` se verifican contra el índice.
  - Ollama, NVIDIA/OpenAI y Anthropic, cada uno con su formato de herramientas (`llm/client`). En NVIDIA el modelo razona (lightning necesita hasta 6000 tokens por vuelta); en Ollama no (`think: false`).
  - Sin LLM o si falla la primera vuelta: la búsqueda directa, y solo si encuentra algo seguro ("sos una basura" ya no pone el tema "basura").
  - Qué modelos sirven: `nemotron-3.5-lightning-30b-a3b` (NVIDIA, 5-20 s) y `qwen3.5-9b-hauhau` (Ollama, 30-100 s en una RX 5600 XT) hacen todo bien, incluido "¿de dónde son?" con el `.nfo`. `qwen3-4b`, `nemotron-3.5-bolt-e4b` y `llama3.3-8b` dicen "te lo pongo" sin ponerlo, preguntan en lugar de actuar o se quedan en un bucle. Por eso las pruebas usan el 9B (`BICHO_OLLAMA_MODEL` lo cambia) y, con NVIDIA, lightning.
- Con un modelo de menos de 8B, sobre el prompt dice "modelo chico (4B): puede contestar cualquier cosa". El modelo de NVIDIA por defecto pasa a `nemotron-3.5-lightning-30b-a3b` (`llama-3.3-70b` dejó de existir).
- **Chats guardados (`llm/chats`)** en `bicho.db` (`chats`, `messages` con la lista y el último modo reemplazar/encolar en `tracks_json`). Columna izquierda con el más reciente arriba, "+ nuevo chat" reusa uno vacío, se cargan al abrirlos. Título: las primeras palabras del pedido.
- En la ventana: "pensando… (Esc corta)" mientras trabaja; ajustes prueba Ollama y la clave de NVIDIA en segundo plano.
- `bicho-cli ask [-v] [--host|--key] [--model] pedido`, `modelos` y `chats [-v]`.
- **Tiempos con qwen3-4b en una RX 5600 XT** (Linux, Ollama en el host): metalcore/AILD 8,7 s, lluvia 14,5 s, Terror Rises 0 s, grindcore 3,4 s. El qwen3.5 9B no entra en la placa y es demasiado lento.
- Pruebas: `selftest` (JSON, chunked, clave → proveedor, nombres cortos de modelos, ini viejo → nuevo, hora relativa, título, links, cerebro sin LLM, guardar y cargar chats). `test-x11` y `test-xp` mandan pedidos al Ollama del host desde la ventana, revisan que el chat quede guardado con su modelo, y `test-x11` elige otro modelo con el selector. Con `NVIDIA_KEY` en el entorno (`docker run --env-file trash/.env`), `test-x11` también pide a NVIDIA. `bicho --demo` abre con los chats del mock en memoria (capturas y goldens; `render-mock selector` dibuja el menú abierto).

**Pendiente de la fase 5:**
- Que el LLM genere el título del chat ("as i lay dying / paredes"); hoy son las primeras palabras.
- Jellyfin / Navidrome / Plex como fuente (después).
- Renombrar y borrar chats desde la ventana (la base ya lo soporta).

**Fase 6: hecha, con Ollama y con NVIDIA, en XP y en Linux (2026-12-09).**
- **"¿De dónde son estos?"** y **"¿qué sabés de X?"** (modo `about`): de quién se pregunta sale del pedido (la banda que nombra) o, si no nombra ninguna, de lo que suena. El programa arma los datos y el LLM solo redacta:
  - el disco (el que suena si es de esa banda; si no, el más nuevo), la carpeta, género y sello;
  - el `.nfo` limpio (`nfo_for_llm`: sin dibujos ni rayas, sin la lista de temas ni bitrate/tamaño/URL), leído de `bicho.db` en el momento (`Db::album_notes`): no se carga en memoria;
  - cuántos discos tenés y cuáles ("el que está sonando y 4 más": la cuenta ya hecha, los modelos chicos restan mal);
  - los compilados donde aparece van aparte ("son de varios artistas: no dicen nada de la banda"): su `.nfo` no se usa;
  - parecidos: el paso A propone bandas parecidas (`similar`) y quedan solo las que tenés.
- El prompt de respuesta: el `.nfo` manda sobre lo que sabe el LLM, se dice de dónde salió el dato, "ni idea" antes que inventar, y nada de deducir el país por los parecidos o el sello.
- `bicho-cli ask --playing "tema" "de donde son estos?"` simula lo que suena; con `-v` muestra los datos que recibe el LLM.
- Con tu colección (qwen3 4B, tu qwen-heretic y nemotron): las respuestas son razonables, pero los modelos chicos todavía se contradicen a veces o se quedan cortos (nemotron es muy prudente). Con modelos más grandes debería andar mejor.
- Pruebas: `selftest` limpia un `.nfo`. `test-x11` pregunta "de donde son estos?" en la ventana con Terror Rises sonando y `test-xp` lo mismo con `pedir --playing`: The Screams Of Widow's Son no existe, así que la respuesta tiene que decir Rosario o Córdoba, que solo están en el `.nfo` de la muestra.

**Pendiente de la fase 6:**
- Preguntar por un artista de los compilados (Nitzer Ebb en los soundtracks de Saw) da poco: no hay `.nfo` propio. Con la fase 7 se etiqueta igual que una banda con disco propio (Discogs + el compilado donde aparece).

---

## 0. Decisiones técnicas

| Tema | Decisión | Por qué |
|---|---|---|
| Lenguaje | **C++17** | Compila a código de máquina (cuesta más robarlo) y anda en XP con un compilador moderno. TagLib y SQLite son nativos de C/C++. |
| Compilación | **Cross-compiling con Docker** desde la PC Linux: un contenedor genera los binarios de XP (32 bits) y de Linux | Un solo comando genera todo. Nadie instala compiladores a mano y el entorno es siempre el mismo. |
| Compilador XP | **MinGW-w64 i686** (variante con `msvcrt`, no `ucrt`), `-D_WIN32_WINNT=0x0501`, linkeado estático | `msvcrt.dll` viene con XP y `ucrt` no. El `.exe` no necesita ninguna DLL extra. |
| Build | **CMake** + un archivo de toolchain para MinGW | Es el estándar y todas las librerías lo soportan. |
| **GUI** | **Propia, dibujada por nosotros, igual al mock.** Ventana con el marco nativo del sistema; adentro el programa pinta cada píxel en un buffer en memoria y una capa mínima por sistema lo muestra: **Win32 + GDI** en XP, **X11** en Linux | Ninguna librería de GUI se ve como el mock. El mock es casi todo tipografía y espacio, así que hay pocas piezas que programar. Anda igual en XP y en Linux, sin licencias de terceros. |
| Fuentes | **DM Sans** (400/500/600/700) y **Space Mono** (400/700), metidas en el binario, dibujadas con **stb_truetype** | Las del mock. Las dos tienen licencia OFL, que permite incluirlas en un programa cerrado y vendido. Hay que adjuntar el texto de la OFL. |
| Imágenes | **stb_image** (logo, ícono, tapas) | Un solo header de dominio público. |
| Edición de texto | **stb_textedit** | Lógica de edición de varias líneas (cursor, selección, palabras, deshacer) ya resuelta. Un solo header de dominio público. |
| Tags | **TagLib** (estático) | La mejor librería de tags: lee todos los formatos y la duración. |
| Índice y chats | **SQLite** (amalgamation: un solo `.c`) | Compilado por nosotros como `sqlite3.dll` / `libsqlite3.so`, al lado del ejecutable. Guarda el índice de la música **y** las conversaciones de la columna izquierda. |
| HTTPS (XP directo a internet) | **mbedTLS 3.x** compilado adentro + **cliente HTTP/1.1 propio** (~300 líneas) | XP no tiene TLS 1.2 (Schannel), así que el TLS va dentro del binario. mbedTLS tiene TLS 1.2 y 1.3. No hay máquina puente. |
| Certificados | Bundle de CAs (Mozilla) metido en el binario, con opción `ca_file=` en el ini para pisarlo con uno más nuevo | Los certificados raíz de XP están vencidos. |
| JSON | **nlohmann/json** (un solo header) | Para hablar con el LLM. |
| Seriales | **Monocypher** (un solo `.c`, Ed25519) | Seriales firmados verificados sin internet (fase 9). |
| Texto | Adentro, todo en **UTF-8**. En los bordes de Windows (rutas, ventana, portapapeles), conversión a UTF-16 | Si no, se rompen los acentos en XP. |
| Hilos | Wrapper propio en `os/` (`CreateThread` + `CRITICAL_SECTION` en XP, pthreads en Linux) | El escaneo y las llamadas al LLM no pueden congelar la ventana. `std::thread` de MinGW no se usa (ver abajo). |
| Prohibido en XP | `std::filesystem`, `std::thread`/`std::mutex` de la libstdc++ de MinGW, cualquier API de Vista en adelante | Esas partes llaman a funciones que XP no tiene y el `.exe` ni arranca. |
| LLM | **Uno solo**, configurado en ajustes (URL, clave, modelo): **local o externo**, el que elija el usuario. Un adaptador para APIs **compatibles con OpenAI** (`/v1/chat/completions`) | El mismo LLM etiqueta los artistas y atiende el chat (sin modo híbrido). Con un solo adaptador se cubren los externos (OpenAI, OpenRouter) y los locales (Ollama, llama.cpp server, LM Studio). Anthropic se agrega como segundo adaptador si hace falta. **En XP no corre un LLM local**: un usuario de XP usa uno externo, o pone la URL de un Ollama en otra PC de su red. |
| Reproductor | Adaptadores: **Winamp** (XP) y **Audacious** (Linux): reproducir, encolar, controlar y **leer qué está sonando** | La barra de reproducción del mock necesita lo último, y también play/pausa. |
| Binarios | `bicho.exe` / `bicho` (la ventana) y `bicho-cli.exe` / `bicho-cli` (consola, para desarrollar y testear) | Comparten todo el núcleo. La versión de consola sirve para escanear, probar búsquedas y generar capturas sin abrir la ventana. |
| Configuración | `bicho.ini`, editable desde la pantalla **ajustes** | Reproductor y su ruta, LLM (local/red o externo), carpetas raíz. Lo que el mock no muestra (modelo, URL de la API externa, `ca_file`) queda solo en el ini. |
| Código | **Cerrado.** Repo privado. Se reparten solo los binarios. | La clave de la API nunca va dentro del binario: la pone cada usuario. |

---

## 1. Diseño: los mocks mandan

Los mocks son la referencia. Si la ventana no se ve igual, está mal la ventana, no el mock.

**Excepción: XP puede verse "más fea".** La versión de Linux tiene que ser igual al mock. La de XP tiene que **funcionar igual** (mismas pantallas y mismas funciones), pero puede verse peor donde haga falta para que ande. Degradaciones aceptadas en XP, de a una y solo si aparece un problema real:
- Campos para escribir con el control nativo de Windows (`EDIT`) en vez del propio (ver la prueba de la fase 2).
- Tapas achicadas con un método más simple (más pixeladas) si el escalado bueno es lento.
- Antialiasing del texto más simple o sin corrección gamma.
- Sin desplazamiento automático al arrastrar una selección.
- El marco de la ventana (título y botones) es el del sistema, no el del mock.

Cada degradación queda anotada en `molestias.md` con el motivo, para revisarla si después aparece una solución.

| Pantalla | Mock | Se entra desde |
|---|---|---|
| **Chat** | [el_bicho_dj_cola_winamp.html](mockups/el_bicho_dj_cola_winamp.html) | "+ nuevo chat" o un chat de la lista |
| **Escanear** | [el_bicho_leyendo_tu_hdd.html](mockups/el_bicho_leyendo_tu_hdd.html) | "escanear hdd" |
| **Ajustes** | [el_bicho_ajustes.html](mockups/el_bicho_ajustes.html) | "ajustes" |
| **Selector de modelo** | [selector_de_modelo_desplegado.html](mockups/selector_de_modelo_desplegado.html) | clic en el modelo, al lado del prompt |

La **barra de reproducción** y la columna izquierda son las mismas en todas las pantallas. Abajo de la columna van **"escanear hdd"** y **"ajustes"**, y la pantalla activa se marca con el color "Texto" del tema y peso 500.

**La barra de reproducción va en las tres pantallas.** Solo aparece en el mock del chat, que es el más nuevo, pero ocupa todo el ancho por encima de la columna, así que es parte del marco de la ventana y no del chat. Los mocks de escanear y ajustes se hicieron antes de que existiera.

### Pantalla de chat

```
┌──────────────────────────────────────────────────────────────┐
│ (marco nativo del sistema: "El Bicho Musical"     —   □   ✕) │  no lo dibujamos nosotros
├──────────────────────────────────────────────────────────────┤
│▓▓▓▓▓ (◎) Icon of Evil — Locust Worship  02:14    ⏮ ▶ ❚❚ ⏭ ▓▓│  barra de reproducción, oscura,
├──────────────┬───────────────────────────────────────────────┤    todo el ancho, contenido centrado
│ + nuevo chat │                                               │
│              │   > Quiero metalcore para romper las...       │  pedido (body 16)
│ CHATS        │     Armé 5 clásicos sin intros lentas...       │  respuesta (body 14, gris)
│ as i lay ... │     01  94 Hours — As I Lay Dying  03:11       │  lista de temas (mono 11)
│ día de lluvia│     ...                                       │
│ icon of evil │     reemplazar lista / encolar (/ADD)          │  acción sobre la lista (mono 11)
│ grind sueco  │                                               │
│──────────────│   > Che, alto tema el que está sonando...      │
│ escanear hdd │     Icon of Evil: death metal de Wrocław...    │
│ ajustes      │   > pedile algo al bicho...                    │  línea para escribir, Enter manda
└──────────────┴───────────────────────────────────────────────┘
   columna 224 px            contenido centrado, ancho máx. 672 px
```

**Barra de reproducción:**
- Fondo `#2E3132`, texto `#F0F1F3`, 64 px de alto (63 de contenido y una línea de 1 px abajo), 16 a los costados, todo centrado en vertical. El contenido va centrado con el mismo ancho máximo (672 px) que la conversación.
- A la izquierda: la **tapa como un CD** de 44 px (círculo con borde de 1 px en el color de las líneas y un agujero de 10 px en el medio), "Artista — Tema" en `body-sm`, tal cual dicen los tags del archivo (si no entra, se desplaza como un carrusel) y el tiempo en `mono-sm` al 75% de opacidad, separados por 16.
- **El CD gira** mientras suena (una vuelta cada 6 s, como el `animate-spin` del mock) y se queda quieto, donde quedó, en pausa o parado. El timer de la ventana pasa a 40 ms solo mientras suena; un cuadro entero cuesta ~1,3 ms en la VM de XP.
- A la derecha: **anterior**, **play**, **pausa** y **siguiente** (íconos de 15 px con peso 600, como los dibuja el navegador con `text-title-md`), que al pasar el mouse bajan al 75% de opacidad.
- **De dónde sale la tapa:** primero `folder.jpg`, `cover.jpg` o `front.jpg` en la carpeta del disco, después la imagen embebida en los tags (TagLib). Si no hay ninguna, el CD usa una tapa de mentira (degradé oscuro).
- **Sin nada sonando o sin reproductor abierto:** la barra queda, con el CD quieto y "nada sonando" al 75%.
- **Escaneo en segundo plano:** el texto de la derecha (antes de los botones) muestra `escaneando… 54%` en `mono-sm`. Lo mismo para el etiquetado de artistas (fase 7).
- Columna izquierda: "**+ nuevo chat**" con el ícono `add` (14 px, peso 700) y el texto en `body-sm` negrita; "**CHATS**" en `mono-sm` mayúsculas con tracking de 0,05em, 4 px abajo y una raya.

**Acción sobre la lista:** debajo de cada lista de temas va `reemplazar lista / encolar (/ADD)`, con el mismo componente de modos que escanear y ajustes. Por defecto el bicho **reemplaza** la lista de Winamp y empieza a sonar ("Ya suena en Winamp"), así que esa opción aparece activa. Si hacés clic en "encolar (/ADD)", esa misma lista se agrega al final de lo que está sonando y pasa a ser la activa. Hacer clic otra vez en "reemplazar lista" la vuelve a mandar de cero.

### Pantalla de escanear

```
┌──────────────┬───────────────────────────────────────────────┐
│ + nuevo chat │  leyendo tu hdd de mierda...                   │  contenido centrado vertical
│              │        escanear todo el hdd / leer tu folder de mierda │
│ CHATS        │  folder: C:\Musica\Grind          ✓ escaneado ⟳ │  campo + botón (escanear de nuevo)
│ ...          │  ─────────────────────────────────────────────│
│              │  escaneando archivos                       72% │  1. los archivos
│              │  ████████████████████░░░░░░░░░░░░░░░░          │
│              │  2.450 / 3.412 carpetas · 28.410 temas · 612 .nfo │
│              │  C:\Musica\Grind\Nasum-Shift-2004\00-nasum-shift.nfo │
│              │  ok   As I Lay Dying — Shadows Are Security (2005) · flac · .nfo │  registro: lo que entra
│              │  ...  Nasum — Shift (2004)                     │
│              │  ─────────────────────────────────────────────│
│              │  buscando info de las bandas               54% │  2. las bandas, al terminar
│ escanear hdd │  ████████████░░░░░░░░░░░░░░░░░░░░░░░░          │
│ ajustes      │  1.204 / 2.230 bandas · discogs y el llm       │
│              │  ... Backstreet Boys                           │
└──────────────┴───────────────────────────────────────────────┘
```

La primera barra es el escaneo. Al terminar, la segunda etiqueta las bandas nuevas: primero las busca en el volcado de Discogs (una pasada, "leyendo discogs 37%") y después el LLM las etiqueta ("discogs y el llm"). Sin escaneo, la segunda sección muestra cuántas bandas están etiquetadas y, si falló la última pasada, por qué.

### Pantalla de ajustes

```
┌──────────────┬───────────────────────────────────────────────┐
│ + nuevo chat │                                               │  contenido centrado vertical
│              │  ajustes                                       │  título (DM Sans 18 bold)
│ chats        │                                               │
│ ...          │  reproductor        winamp (xp) / audacious (linux) │  sección: etiqueta + dos modos
│              │  ruta: C:\Program Files\Winamp\winamp.exe      │  campo mono 11, sin línea abajo
│              │  ─────────────────────────────────────────────│  separador 1 px
│              │  cerebro (llm)          local / red / externo  │
│              │  host / key: http://192.168.1.40:11434         │
│              │  ─────────────────────────────────────────────│
│              │  carpetas                                      │
│              │  raíz: C:\Musica; D:\Flac_Under                │
│              │  ─────────────────────────────────────────────│
│ escanear hdd │  tema                         claro / oscuro   │  agregada: no está en el mock
│ ajustes      │                                               │
└──────────────┴───────────────────────────────────────────────┘
```

- Las secciones van separadas por líneas de 1 px (color "Línea" del tema) con 24 px arriba y abajo.
- La sección **tema** no está en el mock: se agrega al final con el mismo formato (etiqueta + modos, sin campo).
- Los modos (`winamp (xp) / audacious (linux)`, `local / red / externo`) son el mismo componente que los de escanear: el activo va en acento y subrayado.
- Los campos de ajustes son `mono-sm` (11) **sin** línea abajo. El `folder:` de escanear es `mono-md` (13) **con** línea abajo. Son dos variantes del mismo `text_field`.
- No hay botón de guardar: cada campo se guarda en `bicho.ini` al apretar Enter o al salir del campo.

### Temas: claro y oscuro

Los dos temas van **desde la fase 1**. Los colores salen de los tokens del mock (`light-*` y `dark-*`, que ya vienen en el HTML aunque el mock solo muestre el claro). **Desde 2026-12-09 la paleta es la crema y marrón del mock nuevo de escanear**, en todas las pantallas (los otros mocks siguen con la verde vieja: manda la de escanear).

| Rol | Claro | Oscuro | Dónde |
|---|---|---|---|
| Fondo | `#FFF8F5` | `#18120D` | contenido |
| Fondo columna | `#EDE0D7` | `#251E19` | columna izquierda |
| Hover / fondo de la barra de progreso | `#F3E6DD` | `#2F2923` | botones de la barra, barra de progreso vacía |
| Línea | `#D6C3B7` | `#51443B` | bordes de 1 px, separadores |
| Texto | `#201A15` | `#EDE0D7` | pedidos, chat activo, listas |
| Texto secundario | `#51443B` | `#D6C3B7` | respuestas, etiquetas, placeholder |
| Acento | `#5E340E` | `#F9B988` | hover de "+ nuevo chat", modo activo (subrayado, 4 px abajo), relleno de la barra de progreso |
| Cerrar (hover) | `#BA1A1A` fondo, `#FFFFFF` ícono | `#FFB4AB` fondo, `#690004` ícono | botón ✕ |
| Error | `#BA1A1A` | `#FFB4AB` | avisos de ajustes |
| Selección de texto | `#FFBE8D` fondo | `#7A4B23` fondo | texto seleccionado en la conversación y en los campos (el texto no cambia de color) |
| Barra de reproducción | `#692B00` fondo, `#FFFFFF` texto, línea `#84746A` abajo, CD con borde `#D6C3B7` | `#4D2602` fondo, `#EDE0D7` texto, línea `#51443B`, CD con borde `#9E8E83` | barra de arriba |

- **La barra de reproducción en oscuro:** según los tokens de Material, en oscuro se invertiría y quedaría **clara** (`#E1E2E4`), lo que en una ventana oscura queda como un mazazo de luz. La dejo **oscura en los dos temas** (en oscuro, del color de la columna). Si querés la versión invertida, es cambiar dos valores.
- **Cómo se elige:** sección **tema** en ajustes (`claro / oscuro`), con el mismo componente de modos que las demás. Por defecto, claro. Se guarda en `bicho.ini` y el cambio se ve al instante, sin reiniciar. No hay opción "según el sistema": XP no tiene modo oscuro y en Linux cada escritorio lo informa distinto.
- **Implementación:** `theme.h` define una estructura con los roles de arriba y dos instancias, `claro` y `oscuro`. Ningún widget usa un color fijo: todos leen del tema activo. Los íconos son PNG en blanco y negro que se tiñen al dibujar, así que sirven para los dos temas. El logo no cambia.
- **Texto claro sobre fondo oscuro** se ve más grueso con el mismo antialiasing. Se ajusta la corrección gamma del texto por tema hasta que se parezca al claro.
- Cuando haya mocks oscuros, mandan sobre esta tabla.

### Tokens comunes a los dos temas

| Token | Valor | Dónde |
|---|---|---|
| Íconos | Material Symbols Outlined (Apache 2.0) | `remove`, `crop_square`, `close`, `album`, `play_arrow`, `pause`. Se exportan una vez como PNG en blanco y negro a los tamaños usados (`assets/icons/`) y se tiñen al dibujar. |
| Espaciados | 4 / 8 / 16 / 24 / 32 / 48 px | `gutter-xs` … `section` |
| `title-lg` | DM Sans 18 / 24, bold (700) | títulos de pantalla ("leyendo tu hdd de mierda...") |
| `body-lg` | DM Sans 16 / interlineado 24 | pedidos, línea para escribir |
| `body-md` | DM Sans 14 / 21 | respuestas del bicho |
| `body-sm` | DM Sans 12 / 18 | lista de chats, "Artista — Tema" de la barra de reproducción |
| `mono-sm` | Space Mono 11 / 16 | tiempo de la barra de reproducción, listas de temas, "chats", "el bicho", modos (escanear, ajustes, reemplazar/encolar), progreso, registro |
| `mono-md` | Space Mono 13 / 18 | el `>` de la línea para escribir, campo `folder:` |

- **Tamaño de ventana:** el mock está pensado a 1024 px de alto, pero en XP las pantallas típicas son de 1024×768. Arranca en **1000×700**, se puede achicar hasta ~760×520 y la conversación tiene scroll.
- **Logo:** desde 2026-12-09, el bicho con auriculares sin fondo (`mockups/no background.png`, copiado a `assets/logo.png`); `prep_assets.py` le recorta el margen transparente y arma el `.ico` a mano (16 a 256 px, BMP de 32 bits con su máscara AND: el de Pillow no la trae y el Explorador no mostraba el ícono). Se escala a 20 px para la barra y se genera un `.ico` (16/32/48) para el `.exe`.

---

## 2. Estructura del proyecto

```
bicho/
  CMakeLists.txt
  cmake/
    mingw-i686-xp.cmake       # toolchain para XP
    embed.cmake               # convierte fuentes/imágenes en arrays de C++
  docker/
    Dockerfile
  build.sh                    # ./build.sh xp | linux | all | test
  assets/
    fonts/  DMSans-*.ttf  SpaceMono-*.ttf  OFL.txt
    logo.png  bicho.ico
  third_party/                # vendorizado, versión fija
    sqlite/ taglib/ mbedtls/ nlohmann/ monocypher/ stb/ doctest/ cacert/
  src/
    app/
      main_gui.cpp            # bicho(.exe)
      main_cli.cpp            # bicho-cli(.exe)
    os/                       # TODO lo que depende del sistema
      os.h                    # archivos, carpetas, procesos, hilos, portapapeles, aleatoriedad
      window.h                # abrir ventana, eventos, mostrar buffer, timers
      win32/  os_win32.cpp  window_win32.cpp
      posix/  os_posix.cpp  window_x11.cpp
    ui/                       # GUI propia, igual en XP y Linux
      canvas.cpp              # buffer de píxeles: rectángulos, líneas, imágenes, recorte
      font.cpp                # stb_truetype, caché de glifos, kerning, UTF-8
      rich_text.cpp           # motor de texto: tramos con estilo, corte de línea, posición <-> carácter, selección
      markup.cpp              # **negrita**, `mono`, [links](...), {acento|...} -> tramos
      theme.h                 # tokens del mock: tema claro y oscuro
      widgets/
        sidebar.cpp           # "+ nuevo chat", lista de chats, "escanear hdd", "ajustes"
        progress_bar.cpp      # barra de 4 px
        link.cpp              # texto clickeable: hover, activo subrayado
        text_field.cpp        # campo editable de una o varias líneas (lo usan prompt, folder: y ajustes)
        log_list.cpp          # registro de líneas mono con las últimas N entradas
        playback_bar.cpp      # barra oscura: tapa, disco, tiempo, play/pausa, progreso de fondo
        conversation.cpp      # pedidos, respuestas, listas de temas, scroll
        prompt.cpp            # línea del chat, de varias líneas, crece hacia arriba (usa text_field)
      screens/
        chat_screen.cpp       # mock 1
        scan_screen.cpp       # mock 2
        settings_screen.cpp   # mock 3
    core/
      config.cpp              # bicho.ini
      jobs.cpp                # cola de tareas en segundo plano -> resultados a la ventana
    scanner/  walk.cpp  foldername.cpp  nfo.cpp  tags.cpp
    index/    db.cpp  search.cpp
    chats/    chats.cpp       # conversaciones guardadas en SQLite
    net/      tls.cpp  http.cpp
    llm/      client.cpp  prompts.cpp  intent.cpp  answer.cpp
    playlist/ m3u.cpp
    player/   player.h  winamp.cpp  audacious.cpp
    license/  serial.cpp      # fase 9
  tools/
    keygen/                   # SOLO en tu máquina
    check_xp_imports.sh
    xp_exports/               # listas de funciones de las DLLs de XP SP3
  tests/
    fixtures/                 # carpetas falsas, .nfo reales, nombres reales
    golden/                   # capturas de referencia de la ventana
    *.cpp
```

---

## 3. Cross-compiling con Docker

### Imagen

```dockerfile
# docker/Dockerfile
FROM debian:bookworm

RUN dpkg --add-architecture i386 && apt-get update && apt-get install -y --no-install-recommends \
      build-essential cmake ninja-build pkg-config \
      g++-mingw-w64-i686 mingw-w64-tools binutils-mingw-w64-i686 \
      libx11-dev \
      wine wine32:i386 \
    && rm -rf /var/lib/apt/lists/*

# Variante posix de MinGW (winpthreads): algunas librerías la esperan.
# Igual no usamos std::thread (ver "Prohibido en XP").
RUN update-alternatives --set i686-w64-mingw32-g++ /usr/bin/i686-w64-mingw32-g++-posix \
 && update-alternatives --set i686-w64-mingw32-gcc /usr/bin/i686-w64-mingw32-gcc-posix

WORKDIR /src
```

### Toolchain para XP

```cmake
# cmake/mingw-i686-xp.cmake
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR i686)
set(CMAKE_C_COMPILER   i686-w64-mingw32-gcc)
set(CMAKE_CXX_COMPILER i686-w64-mingw32-g++)
set(CMAKE_RC_COMPILER  i686-w64-mingw32-windres)
set(CMAKE_FIND_ROOT_PATH /usr/i686-w64-mingw32)
add_compile_definitions(_WIN32_WINNT=0x0501 WINVER=0x0501 UNICODE _UNICODE)
set(CMAKE_EXE_LINKER_FLAGS "-static -static-libgcc -static-libstdc++ -municode")
# bicho.exe se linkea además con -mwindows (sin consola); bicho-cli.exe no
```

### Script

```sh
# build.sh
docker build -t bicho-build docker/
docker run --rm -v "$PWD":/src -u "$(id -u):$(id -g)" bicho-build sh -c '
  cmake -S . -B out/xp    -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-i686-xp.cmake -DCMAKE_BUILD_TYPE=Release &&
  cmake --build out/xp &&
  tools/check_xp_imports.sh out/xp/bicho.exe out/xp/bicho-cli.exe &&
  cmake -S . -B out/linux -G Ninja -DCMAKE_BUILD_TYPE=Release &&
  cmake --build out/linux'
```

- **Binario de Linux:** la libstdc++ del sistema (compilado en CentOS 7, pide como mucho GLIBCXX 3.4.19: la tiene cualquier Linux desde 2014); libX11 se carga al abrir la ventana (está en cualquier escritorio Linux). Si tiene que correr en distros viejas, se compila con una imagen base más vieja.
- **Release:** `-O2 -s`, sin información de depuración.

### Control de APIs de XP (`check_xp_imports.sh`)

Lista lo que importa cada `.exe` (`i686-w64-mingw32-objdump -p`) y lo compara contra las funciones que exportan `kernel32`, `user32`, `gdi32`, `advapi32`, `ws2_32` y `msvcrt` **de XP SP3** (sacadas una vez de la VM y guardadas en `tools/xp_exports/`). Si aparece algo que XP no tiene (`GetTickCount64`, `InitializeSRWLock`, `BCryptGenRandom`, etc.), **el build falla**.

---

## 4. Fases

### Fase 1: base, Docker, HTTPS y la ventana vacía (4-6 días)

- [x] `Dockerfile`, toolchain, `build.sh` y `check_xp_imports.sh` andando.
- [x] VM con **Windows XP SP3 + Winamp 5.x** y carpeta compartida con `out/xp/`. Linux con Audacious.
- [x] **Muestra de la colección real** (50-100 discos variados: con `.nfo`, sin `.nfo`, sin tags, con acentos, FLAC y MP3).
- [x] Vendorizar todo en `third_party/` con versiones fijas. Extraer el logo del mock y armar el `.ico`.
- [x] Capa `os/`: archivos y carpetas con UTF-8 ↔ UTF-16, procesos, hilos, aleatoriedad.
- [x] **Prueba de HTTPS desde XP (bloqueante):** `bicho-cli.exe ping-llm` contra cada API que se piense usar. Que muestre la versión de TLS y el cifrado. En Windows, mbedTLS 3.x saca la aleatoriedad de `BCryptGenRandom`, que XP no tiene: hay que desactivar la fuente de la plataforma (`MBEDTLS_NO_PLATFORM_ENTROPY`) y registrar una propia con `RtlGenRandom` (`SystemFunction036` de `advapi32`).
- [x] **Ventana:**
  - **XP:** ventana normal (`WS_OVERLAPPEDWINDOW`): el sistema dibuja el marco y se encarga de arrastrar, redimensionar y maximizar. En `WM_PAINT` se muestra el buffer con `SetDIBitsToDevice`.
  - **Linux:** ventana X11 normal, decorada por el gestor de ventanas, y el buffer con `XPutImage`.
  - La ventana se redibuja solo cuando pasa algo (eventos o timers), no en un loop continuo, para no comerse el CPU de una XP.
- [x] `canvas.cpp` + `font.cpp`: rectángulos, líneas de 1 px, imagen escalada y texto antialiasado con DM Sans y Space Mono, con kerning y UTF-8.
- [x] **Showcase estático:** la ventana muestra **los tres mocks con el texto fijo** (la conversación de As I Lay Dying, el escaneo al 54% y ajustes). Se cambia de pantalla con la columna izquierda y de tema con una tecla (F12, solo en el showcase; después va en ajustes). Los botones — □ ✕ andan y la ventana se arrastra y se redimensiona.
- [x] `bicho-cli render-mock chat|escanear|ajustes claro|oscuro salida.png`: dibuja la pantalla en el buffer y la guarda en PNG, sin abrir ventana. Son seis capturas. Se compara a ojo contra el mock abierto en un navegador, y queda en `tests/golden/` como referencia para detectar cambios.

**Listo cuando:** `./build.sh` genera los cuatro binarios, el control de APIs pasa, `ping-llm` responde desde la XP real y **la ventana se ve como los tres mocks en Linux, en tema claro y oscuro, y en XP igual o con las degradaciones aceptadas de la sección 1**.

### Fase 2: la GUI de verdad (10-14 días)

Esta fase incluye tres cosas que no están en los mocks pero van desde el principio: **texto con formato**, **seleccionar y copiar la conversación** y **campos de varias líneas**. Las tres salen de **un solo motor de texto**: se programa una vez y lo usan la conversación (solo lectura, seleccionable) y los campos (editables).

**Prueba inicial (primera semana, bloqueante):** antes de armar el resto de la fase, se hace andar solo lo más riesgoso, en XP y en Linux:
- [x] Un campo de varias líneas encima de nuestro diagramado: cursor, ↑/↓ entre líneas, selección, deshacer. **Cambio:** no se usó `stb_textedit.h`; el editor es propio (`src/ui/textedit.cpp`, ~400 líneas) y trabaja directo sobre el diagramado de `rich_text`, así comparte el hit-test y la selección con la conversación, y el deshacer agrupa por palabras (stb_textedit deshace de a una letra).
- [x] Acentos: `WM_CHAR` en XP y, en Linux, **teclas muertas** con `XOpenIM` / `XCreateIC` + `Xutf8LookupString` (con teclado en español, la á no sale sin esto).
- [x] Portapapeles de ida y vuelta con otros programas (Notepad, Firefox): `CF_UNICODETEXT` en XP y el protocolo de selección `CLIPBOARD` de X11, incluido pegar textos largos (`INCR`).
- [x] Un párrafo con negrita, mono y un link, seleccionable con el mouse y copiable.
- [x] Medir en la VM con XP: un chat falso de 300 mensajes tiene que scrollear sin trabarse (diagramado guardado por mensaje). **Hecho:** `bicho-cli bench` en la VM, 1,3 ms un cuadro con scroll.

**Si la prueba sale:** se sigue con todo lo de abajo. **Si se complica:** en XP, los campos editables pasan a ser el control nativo de Windows (`EDIT` multilínea, con DM Sans cargada con `AddFontMemResourceEx`, que XP tiene). Se pierde algo de control sobre cómo se ve, pero anda seguro. La conversación (formato y selección) sigue siendo propia, porque es solo lectura y mucho más simple.

**El motor de texto (`rich_text.cpp`):**
- [x] **Modelo:** un párrafo es una lista de *tramos*, cada uno con texto y estilo: fuente (DM Sans o Space Mono), peso (400/500/700), rol de color del tema (texto, secundario, acento, error) y, si es link, a dónde lleva.
- [x] **Diagramado:** corte de línea por palabras **a través de tramos** (una palabra puede empezar en normal y seguir en negrita), al ancho de la columna (máx. 672 px). Guarda la posición de cada carácter, lo que permite dibujar, medir y saber qué carácter hay bajo el mouse.
- [x] **Posición ↔ carácter:** dado un punto (x, y), qué carácter hay ahí, y al revés. Es la base de la selección, del cursor y de los clics en links.
- [x] **Selección:** inicio y fin, dibujada como fondo detrás del texto, que puede abarcar varias líneas y varios párrafos.
- [x] Los números se alinean tipo `tabular-nums` (Space Mono ya es monoespaciada).

**Formato en la conversación:**
- [x] Formato mínimo, tipo markdown, que el LLM puede usar en las respuestas (fase 5) y que se guarda tal cual en `messages.text`:
  - `**negrita**` → DM Sans 700.
  - `` `mono` `` → Space Mono (rutas, años, nombres de archivo).
  - `[texto](bicho:artista/Nasum)` → **link interno**: al hacer clic, el bicho pregunta por esa banda en el chat. También `bicho:play/<id de tema>` (reproduce) y `bicho:disco/<id>` (pregunta por el disco).
  - `[texto](https://...)` → **link externo**: se abre en el navegador (`ShellExecuteW` en XP, `xdg-open` en Linux).
  - `{acento|texto}` y `{error|texto}` → color del tema en medio de la frase. Solo colores del tema, nunca hexadecimales, para que funcione en claro y oscuro.
  - Todo lo que no sea esto se muestra como texto plano: si el LLM manda markdown raro, no se rompe nada.
- [x] Los links van en color acento. Con el mouse encima se subrayan y el puntero cambia a la manito (`IDC_HAND` en XP, `XC_hand2` en X11).
- [ ] La lista de temas de cada respuesta también usa el motor: cada tema es un link `bicho:play/<id>`, así que hacer clic en un tema lo reproduce.

**Seleccionar y copiar la conversación:**
- [x] Arrastrar con el mouse selecciona, incluso a lo largo de varios mensajes. Si arrastrás por encima o por debajo del borde, la conversación se desplaza sola.
- [x] Doble clic selecciona una palabra y triple clic el párrafo entero.
- [x] Ctrl+C copia **texto plano**, sin los símbolos de formato: los links quedan como su texto y la lista de temas como líneas `01  94 Hours — As I Lay Dying  03:11`.
- [x] Ctrl+A con el foco en la conversación selecciona todo el chat.
- [x] El puntero cambia a la barra de texto (`IDC_IBEAM` / `XC_xterm`) sobre el texto.
- [x] Hacer clic en un link no empieza una selección, pero arrastrar desde un link sí.
- [x] El color de selección es un rol nuevo del tema: claro `#A3FAEF` de fondo, oscuro `#0F766E` de fondo, con el texto sin cambiar.

**Campos de texto (`text_field.cpp`), ahora de varias líneas:**
- [x] Mismo motor, en modo editable. Lo usan la línea del chat, el `folder:` de escanear y los campos de ajustes. Cada uno elige si es de **una línea** o de **varias**.
- [x] Texto con acentos: `WM_CHAR` en XP (UTF-16, incluidos pares sustitutos) y `Xutf8LookupString` en X11.
- [x] Cursor que titila. Flechas (↑/↓ se mueven entre líneas cortadas y recuerdan la columna), Inicio/Fin (de la línea), Ctrl+Inicio/Fin (de todo el texto), Ctrl+flechas por palabra, Backspace/Supr, Ctrl+Backspace (borra una palabra).
- [x] Selección con Shift y con el mouse, doble y triple clic, Ctrl+A/C/X/V. Portapapeles: `CF_UNICODETEXT` en XP y la selección `CLIPBOARD` en X11. Pegar texto con saltos de línea respeta los saltos en los campos de varias líneas y los cambia por espacios en los de una.
- [x] Ctrl+Z / Ctrl+Y para deshacer y rehacer, agrupando lo que escribiste seguido.
- [x] **La línea del chat (`prompt.cpp`)** es de varias líneas: arranca en una línea como en el mock, **crece hacia arriba** a medida que escribís hasta 6 líneas y después hace scroll adentro. **Enter manda, Shift+Enter hace salto de línea**, Esc la borra. ↑ con la línea vacía trae el pedido anterior.
- [x] Placeholder "pedile algo al bicho..." en gris.
- [x] Los campos de una línea (`folder:`, ruta del reproductor) hacen scroll horizontal si el texto no entra.
- [x] Lo que se escribe en el chat es texto plano: el formato es solo para las respuestas del bicho.
- [x] `sidebar.cpp`: "+ nuevo chat", lista de chats (activo en negrita y el resto en gris, con hover, recortando con "…" los títulos largos) y "escanear hdd" / "ajustes" abajo, con la pantalla activa marcada.
- [x] `progress_bar.cpp`, `link.cpp` (hover, activo en acento con subrayado) y `log_list.cpp` (líneas mono, la última más oscura, recorte con "…" de las rutas largas).
- [x] ~~`titlebar.cpp`~~: reemplazada por el marco nativo del sistema.
- [ ] `jobs.cpp`: cola de tareas en segundo plano. La ventana nunca espera al disco ni a internet. Mientras el bicho piensa, se muestra un "…" en la conversación.
- [x] Ícono del `.exe` y de la ventana.

**Listo cuando:** en XP y en Linux, con datos falsos: la conversación muestra negritas, mono, colores y links en medio de frases; se puede seleccionar con el mouse a lo largo de varios mensajes y copiar como texto plano; la línea del chat crece al escribir varias líneas, Shift+Enter hace salto y Enter manda; copiar, pegar y deshacer andan con acentos; y se puede cambiar de chat y de pantalla.

### Fase 3: escáner, índice y pantallas de escanear y ajustes (5-7 días)

**Esquema SQLite (música):**

```sql
albums(id, root, rel_path, artist, album, year, source, genre, nfo_text, folder_mtime, scanned_at,
       UNIQUE(root, rel_path))
tracks(id, album_id, rel_path, tracknum, title, artist, duration_s, genre)
artists(id, name, norm_name UNIQUE, genres, country, notes, locked)  -- genres/country: fase 7
```

**Cómo se lee un disco** (de mejor a peor fuente, y cada campo se completa con la primera que lo tenga):
1. `.nfo` → género, año, sello, tracklist.
2. Nombre de la carpeta → artista, disco, fuente (CD/WEB/VINYL), año. Formato de escena: `Artista-Disco-(CAT)-FUENTE-AÑO-GRUPO`, con `_` en lugar de espacios.
3. Tags (TagLib).
4. Nombre del archivo (`01-artista-tema.mp3`).

**Tareas:**
- [x] `walk.cpp`: una carpeta con audio (`.mp3 .flac .ogg .m4a .wma`) cuenta como disco. Las subcarpetas `CD1/CD2` se juntan en un solo disco.
- [ ] `foldername.cpp` + tests con **100 nombres reales** de la colección. (Hecho con nombres inventados; faltan los reales.)
- [x] `nfo.cpp`: tabla cp437 → UTF-8 y, si no parece texto, Windows-1252. Buscar `Genre`, `Year`, `Label` y el tracklist. Caso estrella: el `.nfo` de *The Screams Of Widow's Son*.
- [x] `tags.cpp`: TagLib con rutas `wchar_t` en Windows, tolerante a archivos rotos.
- [x] **Escaneo incremental** por `mtime` de carpeta, con inserts en transacciones por lotes.
- [x] `norm_name`: minúsculas, sin acentos, sin `the`, sin puntuación.
- [x] **El escaneo va en dos pasadas**, porque el mock muestra "1.842 / **3.412** carpetas":
  1. **Contar:** recorrer el árbol y juntar las carpetas que tienen audio. Es rápido porque no abre archivos. Mientras tanto la pantalla dice "contando carpetas… 1.204" y la barra no avanza.
  2. **Leer:** abrir cada carpeta de la lista (nombre, `.nfo`, tags) y guardarla. Esta pasada mueve la barra, los contadores (carpetas · temas · `.nfo`) y el porcentaje.
- [x] **Pantalla de escanear** ([el_bicho_leyendo_tu_hdd.html](mockups/el_bicho_leyendo_tu_hdd.html)):
  - **"leer tu folder de mierda"** (modo por defecto): se escanea la ruta del campo `folder:`. Enter o volver a hacer clic en el modo arranca el escaneo.
  - **"escanear todo el hdd"**: en XP, todas las unidades fijas (`GetLogicalDrives` + `GetDriveTypeW == DRIVE_FIXED`); en Linux, `$HOME` + lo montado en `/mnt` y `/media`. Se saltean las carpetas del sistema: `C:\WINDOWS`, `Archivos de programa`/`Program Files`, `RECYCLER`, `System Volume Information` y, en Linux, `/proc`, `/sys`, `/dev`, `/run`, `/usr`, etc.
  - **Registro:** cada disco leído agrega una línea `ok   Artista — Disco (año) · flac · .nfo`. El que se está leyendo va con `...` y en color más oscuro. Si falla: `err  C:\ruta\rota — motivo`. Se muestran las últimas ~8 líneas.
  - **Archivo actual:** la ruta que se está leyendo, recortada con "…" si no entra.
  - **Seguir en segundo plano:** si te vas a un chat mientras escanea, el escaneo sigue. La barra de reproducción muestra `escaneando… 54%`, y al volver a "escanear hdd" se ve el progreso.
  - **Cortar:** Esc corta el escaneo (el mock no tiene botón de cancelar). Lo leído hasta ahí queda guardado y la próxima vez sigue de donde quedó, gracias al escaneo incremental.
  - Cada carpeta escaneada queda registrada como **raíz** (ver R11), para poder volver a escanearla y para mapear rutas entre máquinas.
  - Al terminar: `listo: 3.412 carpetas · 52.118 temas · 1.130 .nfo · 14 errores`.
- [x] **Pantalla de ajustes** ([el_bicho_ajustes.html](mockups/el_bicho_ajustes.html)):
  - **reproductor:** `winamp (xp) / audacious (linux)`. Por defecto, el del sistema en el que corre. `ruta:` es la del ejecutable del reproductor elegido (default: `C:\Program Files\Winamp\winamp.exe` o `C:\Archivos de programa\Winamp\winamp.exe` en XP, `audacious` en Linux).
  - **cerebro (llm):** `local / red / externo`, con un solo campo `host / key:`:
    - **local / red:** el campo es la dirección del servidor (`http://192.168.1.40:11434`), que puede estar en la misma PC o en otra de la red. Sin clave. El modelo se elige solo: el primero que devuelva `/v1/models` (o `/api/tags` en Ollama), y se puede cambiar en el ini.
    - **externo:** el campo es **la clave**. El proveedor se deduce del prefijo (`sk-or-` → OpenRouter, `sk-ant-` → Anthropic, `sk-` → OpenAI) con su URL y un modelo por defecto. URL y modelo se pueden pisar en el ini.
    - Cada modo recuerda su propio valor: si cambiás de `externo` a `local / red` y volvés, la clave sigue ahí. En pantalla la clave se muestra tapada salvo los últimos 4 caracteres.
  - **carpetas:** `raíz:` es la lista de raíces separadas por `;` (`C:\Musica; D:\Flac_Under`). Las carpetas que escaneás en "escanear hdd" se agregan solas. Si borrás una raíz de la lista, sus discos salen del índice (se pide confirmación en la misma línea: "¿sacar D:\Flac_Under del índice? Enter / Esc").
  - **tema:** `claro / oscuro`, se aplica al instante.
  - **Validación:** si la ruta del reproductor o una raíz no existe, o el LLM no responde, se muestra un aviso corto en `mono-sm` y el color "Error" del tema al lado de la etiqueta de la sección ("no encuentro winamp.exe", "no responde"). El mock no muestra errores: es el mínimo para no dejarte a ciegas.
  - Todo se guarda en `bicho.ini`.
- [x] En `bicho-cli`: `scan`, `stats`.

**Listo cuando:** la pantalla de escanear lee la muestra en XP y en Linux con barra, contadores y registro andando, sin congelar la ventana; Esc corta y la segunda pasada tarda segundos.

### Fase 4: búsqueda, reproductor y barra de reproducción (4-6 días)

- [x] `search.cpp`: trigramas sobre `norm_name` para sacar candidatos y Levenshtein para ordenarlos. Primero artistas, después temas del artista. Tiene que encontrar "screams of windows son terror rises".
- [x] `m3u.cpp`: rutas absolutas (raíz de la máquina + ruta relativa). `.m3u8` UTF-8 para Winamp 5.x (si no anda, `.m3u` en Windows-1252) y `.m3u` UTF-8 en Linux, con `#EXTINF`.
- [x] `winamp.cpp`: `CreateProcessW` con `winamp.exe lista.m3u8`, `/ADD`, `/PLAY /PAUSE /STOP /NEXT /PREV`.
- [x] `audacious.cpp`: `audacious lista.m3u`, `audacious -e`, `audtool`.
- [x] **Qué está sonando:**
  - **Winamp:** `FindWindowW(L"Winamp v1.x")`. Posición con `SendMessage(WM_USER, 0, IPC_GETOUTPUTTIME)`. Archivo actual con `IPC_GETLISTPOS` + `IPC_GETPLAYLISTFILEW`: devuelve un puntero dentro de Winamp, así que se lee con `ReadProcessMemory`. Si eso falla, se parsea el título de la ventana (`"123. Artista - Tema - Winamp"`).
  - **Audacious:** `audtool current-song-filename` y `current-song-output-length`.
  - Con el archivo se busca en el índice para saber artista, disco y tema de verdad, no adivinando por el título.
- [x] `playback_bar.cpp`: "Artista — Disco" + tiempo transcurrido, actualizado cada segundo con un timer. **Play** y **pausa** mandan `/PLAY` y `/PAUSE` a Winamp (`audtool playback-play` y `playback-pause` en Audacious).
- [x] **Tapas:** buscar `folder.jpg`, `cover.jpg` o `front.jpg` en la carpeta del disco y, si no hay, la imagen de los tags (TagLib). Decodificar con stb_image (JPEG/PNG), achicar a 28×28 y guardar la miniatura en caché (en memoria y en `bicho.db`), para no leer la imagen grande cada vez que cambia el tema.
- [x] **reemplazar lista / encolar (/ADD)** debajo de cada lista de temas del chat: reemplazar es `winamp.exe lista.m3u8` y encolar es `winamp.exe /ADD lista.m3u8` (`audacious` / `audacious -e`). Se guarda en el mensaje cuál fue la última acción, para mostrarla activa al volver al chat.
- [x] Sin LLM todavía: si el pedido no se entiende como "artista tema", se hace una búsqueda difusa directa y se reproduce.

**Listo cuando:** escribir "screams of windows son terror rises" en la ventana hace sonar el tema en XP y en Linux, la barra de reproducción muestra la tapa, el disco y el tiempo, y play/pausa andan.

### Fase 5: el cerebro (LLM) y los chats guardados (5-7 días)

**Esquema SQLite (chats):**

```sql
chats(id, title, created_at, updated_at)
messages(id, chat_id, role,        -- 'user' | 'bicho'
         text, tracks_json,        -- la lista de temas que se muestra en mono
         created_at)
```

El LLM **nunca ve el índice entero**.

**Paso A: interpretar el pedido → JSON de intención**

```json
{
  "mode": "best_of | genre | mood | specific_track | about_now_playing | about_artist | control",
  "artists": ["As I Lay Dying"],
  "genres": ["metalcore"],
  "mood": "agresivo",
  "energy": "alta",
  "suggested_tracks": [{"artist": "As I Lay Dying", "title": "94 Hours"}],
  "similar_artists": [],
  "count": 20
}
```

Al LLM se le pasan los últimos mensajes del chat, para que entienda cosas como "¿sigo con Killswitch?".

**Paso B: resolver contra el índice (código, sin LLM)**
- Artistas y `suggested_tracks` → búsqueda difusa. Los temas que faltan se juntan en "te falta X".
- Géneros → filtrar por el género del disco, del tema y del artista.
- Si quedan más de ~150 candidatos: **paso C opcional**, el LLM elige y ordena de una lista corta.

**Paso D: contestar.** El LLM redacta la respuesta corta con personalidad ("Armé 5 clásicos sin intros lentas. No tenés The Powerless Rise, así que Parallels quedó afuera. Ya suena en Winamp.") y la lista de temas va aparte, en `tracks_json`. La respuesta puede usar el formato de la fase 2 (`**negrita**`, `` `mono` ``, `{acento|...}`) y links internos a las bandas y discos que nombra (`[Vader](bicho:artista/Vader)`), para seguir preguntando con un clic.

**Tareas:**
- [x] `http.cpp` + `tls.cpp`: POST con la clave del usuario, timeout y reintento.
- [x] Prompts: **solo JSON** en el paso A, "ni idea" antes que inventar, español rioplatense con puteadas incluidas. En el paso D, se le explica el formato permitido y que solo puede linkear artistas y discos **que están en el índice** (el código verifica cada link y saca los que no existen, para que no aparezcan links a la nada).
- [x] Parser tolerante: sacar el primer `{...}` de la respuesta.
- [x] `chats.cpp`: crear, listar (el más reciente arriba) y cargar. "+ nuevo chat" abre uno vacío. El **título** se genera con las primeras palabras del pedido o con un pedido corto al LLM ("as i lay dying / paredes").
- [x] Errores visibles en la conversación, con el mismo estilo ("no llego a la API: revisá la clave en ajustes", "el reloj de la PC está mal, el certificado no valida").
- [x] Pruebas manuales fijas:
  1. "Quiero metalcore para romper las paredes, dame los mejores temas de As I Lay Dying"
  2. "Hoy está lloviendo, dame temas tristes"
  3. "Poneme Terror Rises de los Screams of Windows Son"
  4. "dame grindcore"

**Listo cuando:** los 4 pedidos arman una playlist razonable, suenan y quedan guardados en la columna izquierda, en XP y en Linux.

### Fase 6: "¿de dónde son estos forros?" (2-3 días)

- [x] Modo `about_now_playing`: archivo que suena (fase 4) → disco en el índice → `.nfo` + nombre de carpeta + año.
- [x] El LLM contesta con lo que sabe **más el `.nfo`**, y el `.nfo` manda si se contradicen. Si no sabe, dice "ni idea".
- [x] Datos de tu colección, calculados por el código: "tenés dos discos más de ellos".
- [x] "¿Tengo algo parecido?": el LLM propone `similar_artists` y el código muestra solo los que tenés ("Vader / Decapitated").
- [x] Modo `about_artist` para preguntar por cualquier banda del índice, aunque no esté sonando.

**Listo cuando:** con Icon of Evil sonando, la pregunta del mock devuelve una respuesta como la del mock.

### Fase 7: etiquetado de bandas con Discogs + LLM (2-3 días)

**Decidido (2026-12-09): los datos salen del volcado de Discogs, no de Wikidata ni de MusicBrainz.** MusicBrainz cobra el uso comercial y sus géneros tienen licencia no comercial. Wikidata (lo que se usó primero) no tiene las bandas under: Flesh Grinder, Gurglectomy y Desvirginizagore no estaban, y "dame grindcore" no encontraba nada. Discogs sí: estilos por disco (Goregrind, Grindcore, Crust...). La API de Discogs no deja guardar los datos mucho tiempo; los **volcados mensuales** (data.discogs.com) son CC0 y sí. Se usa el de **masters** (~600 MB en .gz: artistas, año, título, géneros y estilos de cada disco).

- [x] **Una sola pasada por el volcado, sin internet** (`scan/discogs.cpp`): se descomprime de a pedazos con zlib (nunca entero en memoria), se leen los `<master>` y se guardan los discos de los artistas que se llaman igual que una banda de la colección (tabla `discogs`). Con la colección real: 1897 bandas buscadas en 2,6 millones de discos en 36 s; 1196 con datos. El "(2)" de Discogs (artistas con el mismo nombre) se saca para comparar y se le pasa al LLM para que elija.
- [x] Las bandas nuevas se buscan solas antes de etiquetar (`artists.dg_at`). El volcado se busca en el índice (el último usado) o al lado del programa / de `bicho.db` (`discogs_*_masters.xml.gz`). `bicho-cli discogs archivo.xml.gz` lo lee para todas las bandas. Las bandas con datos nuevos se vuelven a etiquetar solas.
- [x] Al terminar cada escaneo (y al abrir, si quedó algo pendiente) arranca solo, de fondo; el avance se ve solo en la pantalla de escanear (no en la barra de reproducción). Solo las bandas sin etiquetar: después nunca más. Si se corta, sigue donde quedó. Un pedido del chat tiene prioridad: el etiquetado espera.
- [x] El LLM decide en tandas de 12 bandas (entran en los 8192 tokens de Ollama) con: los discos que tenés (año, tag de género, sello), el `.nfo` y, por cada artista de Discogs con ese nombre, una línea: "Flesh Grinder: 4 releases 1997-2005 · styles: Goregrind 4, Death Metal 4 · genres: Rock 4 · e.g. ...", con los títulos que coinciden con tus discos primero. Elige el que coincide o ninguno. Devuelve géneros (en inglés, en minúsculas), país y una nota. Si no sabe, queda vacío: no inventa. Sin LLM, solo lo seguro: un único artista de Discogs con ese nombre → sus estilos más usados.
- [x] Sin volcado, etiqueta solo el LLM (y cuando aparece el volcado, las que tienen datos se vuelven a etiquetar).
- [ ] Lo que el volcado de masters no tiene: el país de la banda (está en el de artists, en el texto del perfil, o en el de releases) y las bandas que solo tienen lanzamientos sueltos sin "master" (Despoil, Inhumation: están solo en releases, 10,6 GB).
- [x] Queda en `bicho.db` (`artists.genres`, `country`, `notes`, `tagged_at`). Corrección a mano con `bicho-cli fix banda genero=... pais=...` o pidiéndoselo al bicho en el chat (herramienta `correct_band`): queda `locked`, el etiquetado no la pisa y no se borra aunque se saque la raíz.
- [x] El cerebro lo usa: `genre_songs` mira el tag del disco y los géneros de la banda, y filtra por país ("algo argentino"). Cada disco que ve el LLM dice "the band: grindcore, Sweden", y `album_info` trae la nota. El resumen de la colección suma los géneros de las bandas y los países.
- [x] Herramienta `wikipedia` en el chat (2026-12-10): un solo pedido a la API de Wikipedia trae el comienzo de los 3 artículos que mejor coinciden. Para lo que la colección no dice (de dónde es una banda, su historia, los éxitos de una época). Solo da texto: lo que suena sale de la colección.
- [x] **El LLM busca solo, con SQL** (2026-12-10): la herramienta `sql` corre una consulta SELECT que escribe el LLM sobre `bicho.db` (solo lectura, una sentencia, 5 s y 200 filas como mucho). La descripción le cuenta las tablas. Ya no hay herramienta `search`: el programa no adivina qué es banda y qué es tema ni corrige typos; eso lo decide el LLM ("likin park" → `LIKE '%linkin%'`). Los ids `song:N` / `album:N` son los de la base (`tracks.id` / `albums.id`), los mismos en todas las herramientas.
- [x] **Sin muletas para modelos chicos** (2026-12-10): las herramientas quedan en `sql`, `play`, `player`, `wikipedia` y `correct_band`; el chat anterior va completo, con las herramientas que usó cada respuesta y lo que devolvieron (`messages.steps`); `bicho-cli try bicho/tests/conversaciones.txt` corre conversaciones de prueba con un modelo. Detalle en [muletas.md](muletas.md).
- [x] `artists.tag_v`: versión de las instrucciones del etiquetado (3 = Discogs; 4 = sin el ejemplo "grindcore, Sweden" que el modelo copiaba). Al subirla, las bandas se vuelven a etiquetar solas.
- [x] **Los compilados cuentan, banda por banda** (ahí hay una veta: bandas que solo tenés en un soundtrack o en un compilado). Cada tema guarda su artista (`tracks.artist_id`); las bases viejas se completan solas al abrir, sin volver a escanear. Nitzer Ebb en el soundtrack de Saw se etiqueta con "on the compilation Saw (2004) · Soundtrack: Let Beauty Loose"; "Various Artists" no, porque no tiene temas propios. `genre_songs` mira la banda de cada tema: "dame EBM" saca el tema de Nitzer Ebb del compilado.
- [x] `bicho-cli tag [-v] [--no-llm]` y `bicho-cli bands` ("?" = sin etiquetar, "*" = corregida).

Con la muestra (qwen3.5 9B): Nasum → grindcore, Sweden; As I Lay Dying → metalcore, United States; Ñu → hard rock, Spain; The Screams Of Widow's Son (inventada) → Argentina, del `.nfo`; Icon of Evil → sin país. 5 bandas en 35-70 s, casi todo el LLM.

**Listo cuando:** "dame grindcore" encuentra bandas cuyos tags dicen "Unknown", y "algo argentino" encuentra las bandas argentinas.

### Los widgets en su propia librería (2026-12-10)

- [x] **Monorepo:** `gui/` (la librería) y `bicho/` (el programa), cada uno con su CMake; el de la raíz compila los dos. `gui/` compila aparte como `gui.dll` (XP) / `libgui.so` (Linux): lienzo, fuentes, texto, imágenes, texto con formato, el campo de texto, las teclas y los widgets (`gui/widgets.h`: zonas clickeables, texto, íconos, opciones "a / b", campo, botón "✓ texto ⟳", barra de progreso). No sabe nada del bicho: colores en un `Theme`, fuentes en `TextStyle`, íconos como códigos de carácter.
- [x] Las pantallas del bicho (`src/ui/`) los usan. Las 8 imágenes de referencia dan igual, píxel a píxel.
- [x] La DLL lleva su libstdc++ adentro y exporta solo lo suyo; importa solo de kernel32 y msvcrt (anda en XP).
- [x] La ventana (`gui/window.h`, Win32 y X11) está en la librería. En Linux, libX11 se carga con `dlopen` al abrir la ventana: ni `libgui.so`, ni `bicho`, ni `bicho-cli` la piden. Sin pantalla, `bicho` dice "no hay pantalla" y sale.
- [ ] El framework es para reusar en otro proyecto (un IDE con IA para Windows 3.1, 16 bits). Para eso hay que reescribirlo en un C++ que compile con Open Watcom: sin STL pesada, sin excepciones, con su propio string y arrays.

### Fase 8: usarlo un mes

- [ ] Colección completa escaneada, uso diario y anotar en `molestias.md` qué falla.

### Fase 9: seriales y venta

> **2026-12-18:** cambió el plan: pago único en itch.io (sin webhook ni server; los seriales se pegan en External keys), prueba de 14 días y después solo la pantalla del serial, ECDSA P-256 con el mbedTLS de adentro en vez de Ed25519. Lo hecho y lo que falta, en el TODO.

- [ ] **Serial firmado con Ed25519 (Monocypher):** el serial lleva el nombre o mail del comprador, la versión y la fecha, más la firma, todo en Base32 en grupos (`BICHO-XXXXX-XXXXX-...`).
- [ ] El binario lleva **solo la clave pública**. La privada vive en tu máquina, fuera del repo, con backup.
- [ ] `tools/keygen`: corre solo en tu máquina y firma seriales.
- [ ] Sección **serial** en ajustes (el mock actual no la tiene: se agrega con el mismo formato, etiqueta + un campo), con verificación offline. La versión gratis tiene un límite de pedidos al LLM por día. Con serial no hay límite y se habilitan las funciones pro.
- [ ] Lista de seriales filtrados (bloqueados) en cada versión nueva.
- [ ] Cobro: Gumroad, Lemon Squeezy o Paddle (tarjeta, mundo) con webhook que genera y manda el serial. Mercado Pago para Argentina (al principio, serial a mano).
- [ ] Definir qué es gratis y qué es pro (propuesta: gratis = escaneo + búsqueda + play + N pedidos/día; pro = ilimitado + DVDs + estadísticas + personalidades).
- [ ] EULA simple + texto de la OFL de las fuentes + licencias de las librerías (MIT, Apache, dominio público) en un `LICENCIAS.txt`.

### Fase 10: la base de bandas (el corazón del producto)

**Decidido (2026-12-09): lo que importa no es el modelo, es la base de datos.** El LLM solo sabe lo que le dan o lo que ya conoce. Con las bandas under de la colección (Flesh Grinder, Gurglectomy, Desvirginizagore) ni Nemotron 120B sabía nada: los tags y el `.nfo` dicen "Death Metal" (la lista de géneros ID3 no tiene grindcore ni goregrind) y Wikidata no las tiene. Ningún modelo arregla eso; los datos sí. Con buenos datos hasta un modelo chico contesta bien "dame grindcore".

- [ ] **Base de bandas propia en un server nuestro**, armada con volcados completos de fuentes que se pueden usar en un programa que se vende:
  - **Wikidata** (CC0): volcado JSON semanal en dumps.wikimedia.org. Se queda con los artistas (los que tienen id de MusicBrainz o Discogs, P434 / P1953), géneros, país, lugar donde se formaron, año, y los nombres de esos géneros y países.
  - **Discogs** (volcados mensuales de datos, CC0): fuerte justo en lo under. Estilos por disco ("Goregrind", "Grindcore", "Crust"...), sellos y países de los lanzamientos. Hoy el bicho ya lee el de masters en la máquina del usuario (fase 7); en el server irían los cuatro (artists, labels, masters, releases).
  - Antes de empezar: revisar las licencias y el formato actual de los volcados de cada fuente.
- [ ] **El bicho le pregunta a la base en tandas**: nada de pedidos de a uno a sitios de terceros, nada de 429, nada de tokens por usuario. Así el usuario no tiene que bajar el volcado de 600 MB.
- [ ] **Cada banda se etiqueta una sola vez para todos:** lo que decide el LLM para una banda queda en el server; el próximo usuario que la tenga recibe la etiqueta al instante, sin gastar LLM. (Qué se manda al server: solo nombres de bandas y discos, nunca rutas ni nada del usuario.)
- [ ] Se actualiza desde los volcados nuevos cada tanto.

---

## 5. Riesgos y qué hacer

| # | Riesgo | Plan |
|---|---|---|
| R1 | Una librería o la libstdc++ de MinGW usa APIs que XP no tiene | `check_xp_imports.sh` frena el build. Se arregla con la capa `os/` propia, flags de la librería o una versión anterior. |
| R2 | mbedTLS en XP: aleatoriedad (`BCryptGenRandom`) | Fuente de entropía propia con `RtlGenRandom`, en la fase 1. |
| R3 | XP no se conecta por HTTPS | Causas probables: **reloj de XP mal** (avisar claro en la conversación), **CA faltante** (`ca_file=`), cifrado no soportado (mbedTLS tiene TLS 1.3, así que no debería pasar). No hay máquina puente. |
| R4 | **La GUI propia se come el tiempo** | Pocas piezas y bien definidas por el mock. Lo más caro es el motor de texto (formato, selección, edición de varias líneas), que se hace **una sola vez** y lo usan la conversación y todos los campos. Si se complica, el orden para recortar es: deshacer/rehacer → triple clic → scroll automático al arrastrar. Lo que no se recorta: formato, selección y copiado, y la línea del chat de varias líneas. En XP, además, se aplican las degradaciones aceptadas de la sección 1 antes de recortar funciones. No se agregan widgets que el mock no tenga. Si algo del mock es caro y no suma (por ejemplo, el maximizado perfecto en X11), se simplifica. |
| R5 | El texto se ve distinto al navegador (antialiasing, interlineado) | Se ajusta hasta que la captura de `render-mock` se parezca al mock. "Igual" quiere decir mismo layout, tamaños y colores, no los mismos píxeles que Chrome. |
| R6 | ~~Ventana sin bordes en X11~~ | Ya no aplica: se usa el marco nativo. |
| R7 | Leer qué suena en Winamp falla (`ReadProcessMemory`, versión de Winamp) | Plan B: parsear el título de la ventana. Plan C: la barra muestra solo el título que da Winamp, sin tapa. |
| R8 | Rutas, ventana y portapapeles con acentos en XP | UTF-16 en todos los bordes de Windows y `.m3u8`. Tests con `Ñu/Canción.mp3` desde la fase 3. |
| R9 | El LLM devuelve JSON roto o con texto alrededor (pasa más con modelos locales chicos) | Parser tolerante + reintento + esquema chico. |
| R15 | Un modelo local chico sabe poco de bandas under y etiqueta mal | El `.nfo` manda, se permite "desconocido" y existe la corrección manual. En ajustes se avisa que con un modelo local el etiquetado sale peor. |
| R10 | El LLM inventa datos de bandas under | El prompt permite "ni idea", el `.nfo` manda y existe la corrección manual. |
| R11 | La misma colección tiene rutas distintas en cada máquina | Raíz + ruta relativa en el índice y raíces por máquina en el ini (`M:\Musica` ↔ `/mnt/musica`). Se decide en la fase 3. |
| R12 | Wine dice que anda y XP no | Wine solo se usa para los tests rápidos. Cada fase se da por terminada solo cuando anda en la **VM con XP real**. |
| R13 | Crackean el serial modificando el `.exe` | No se puede evitar del todo. Con el serial firmado alcanza: sin tu clave privada no hay keygens, y los filtrados se bloquean. |
| R14 | Se pierde la clave privada de los seriales | Backup offline en dos lugares. |

---

## 6. Para después (fuera de la versión fea)

- Catálogo de DVDs offline y reporte de rescate.
- Memoria: historial, temas salteados, favoritos → ranking de "los mejores".
- Lo nuevo de la semana, excavar lo nunca escuchado y el resumen del mes.
- Detector de repetidos (CD vs WEB, MP3 vs FLAC).
- Clima y hora para sugerir.
- Personalidades (disquero snob o amigo).
- Tapas con un LLM con visión, mostradas en la conversación.
- Menú de clic derecho en un tema (encolar solo ese, abrir la carpeta, preguntar por el disco). El clic izquierdo para reproducir ya está en la fase 2.
- Bot de Telegram y voz.
- Análisis de audio y AcoustID/MusicBrainz.
- Popularidad de Last.fm.
- Instalador para XP (NSIS).
- La base de bandas en un server propio pasó a ser la fase 10 (el corazón del producto).

---

## 7. Orden de trabajo resumido

1. Docker + control de APIs de XP + HTTPS desde XP + **la ventana del mock con texto fijo**.
2. Prueba del motor de texto (campo de varias líneas, acentos, portapapeles) → GUI de verdad: formato, selección, conversación con scroll, línea del chat de varias líneas, columna de chats.
3. Escáner + SQLite + pantallas de escanear (mock 2) y ajustes (mock 3).
4. Búsqueda + Winamp/Audacious + barra de reproducción (tapa, tiempo, play/pausa) + reemplazar/encolar.
5. LLM en el chat + chats guardados.
6. "¿De dónde son estos forros?".
7. Etiquetado de artistas por LLM.
8. Un mes de uso real.
9. Seriales + venta.
