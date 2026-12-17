# TODO

Lo que falta, para ir liquidándolo. El detalle de cada fase está en [bicho/plan.md](bicho/plan.md).

## bicho: lo próximo

**Orden (2026-12-15):** 1) probar en la VM de XP todo lo último (nada de lo nuevo se probó ahí: Navidrome, widget, escanear nuevo, el cuadro de carpeta); 2) Fase 8: usarlo un mes con la colección entera y Navidrome, anotando lo que moleste; 3) el resto, según lo que salga de usarlo.

- [ ] **Elegir modelo por defecto:** con las muletas sacadas ([bicho/muletas.md](bicho/muletas.md)), Nemotron Ultra pasa las pruebas y Super falla a veces. Correr `bicho-cli try` con cada modelo antes de recomendar uno. Primera pasada, un solo pedido: [bicho/modelos-nvidia.md](bicho/modelos-nvidia.md) (9 de 32 sirven).
- [ ] **Probar en la VM de XP lo nuevo** (`./build.sh test-xp`): Discogs, Wikipedia y SQL en el chat, el botón "etiquetar" con su modelo, la ventana desde `gui.dll`, el volumen, el carrusel del título, la versión en las propiedades del .exe, el widget, Navidrome (TLS no: es http), la pantalla de escanear nueva y el cuadro para elegir la carpeta en ajustes (SHBrowseForFolder).
- [ ] **`test_x11.sh` con Ollama (BICHO_TEST_LLM=1, 2026-12-15):** la ventana pasa todo; fallan los pasos del LLM con qwen3.5-9b: encuentra los temas con sql pero no llama a play ("dame grindcore", "Terror Rises"), no usa el .nfo para "de dónde son", y en 5 min no etiquetó las 6 bandas de la muestra (ver por qué el etiquetado no arrancó o no terminó). Es el mismo tema que "Elegir modelo por defecto".
- [x] **Limpieza de assets:** fuera 10 textos, 3 íconos (album, crop_square, remove) y la lista de códigos de Material Symbols, que nada usaba.
- [x] **`test_x11.sh`:** los clics van a las zonas de BICHO_ZONAS (con `bicho-cli zones`), no a coordenadas fijas; la carpeta se pone en ajustes; Ollama solo con `BICHO_TEST_LLM=1` (sin eso, 2,5 min y esperas de 30 s). Pasa todo sin LLM. La ventana de Linux ahora atiende MappingNotify (XRefreshKeyboardMapping).
- [x] **Rediseño (mock `bicho/mockups/el_bicho_dj_cola_winamp.html`):** columna flotante con dos pestañas: "sonando" (tapa, formato y kbps, avance, botones, volumen, la lista con ▶ y flechas ‹ › para las otras listas del chat) y "chats". Sacada la barra de arriba. En el chat, cada lista es un botoncito "5 temas · 18:24" que la abre en la columna; una lista nueva se abre sola. Clic en el avance para adelantar (no en Navidrome). Degradado en el fondo de toda la ventana.
- [x] Columna "sonando": play y pausa en un solo botón, como el widget; las flechas ‹ › siempre a la vista, amarillas si hay otra lista para ese lado y negras si no.
- [x] Flechas ‹ › más chicas y con un espacio entre ellas.
- [x] La columna ocupa 1/4 de la ventana y el chat 3/4 (nunca menos de 340: se nota desde unos 1.450 de ancho).
- [x] Pestaña "chats" como el mock `bicho/mockups/sidebar_pesta_a_chats.html`: una tarjeta con "todos tus chats" y "+ nuevo chat" en el mismo renglón, filas más juntas y el chat abierto en amarillo.
- [x] Las flechas ‹ ›, al estilo de "+ nuevo chat": negras con la flecha amarilla (gris si no hay otra lista para ese lado).
- [x] **Tu lista, armada hablando:** herramienta `playlist` del LLM (set, add, remove, show, play). Vale por chat: es el último mensaje de lista con `own` en `tracks_json` (borrar o rehacer un pedido la vuelve atrás sola) y va en cada pedido con los ids. Los ids van con su título y el programa los compara: DeepSeek a veces copiaba el id del renglón de al lado. Las listas que lee el LLM, un tema por renglón. Probado con deepseek-flash (3 de 3) y Gemini flash-lite; los pedidos, en `bicho/tests/conversaciones.txt`.
- [x] **Tu lista, sin insistirle (2026-12-17):** "quiero una playlist de grindcore" la arma en el momento, sin preguntar cuáles. "Agregá todos esos a la lista original", cuando solo se había mostrado, junta las dos. Y al armarla, el LLM mira cómo quedó antes de terminar (antes se cortaba ahí y se olvidó 15 temas). Probado 5 veces con DeepSeek.
- [x] **Reintento al empezar (2026-12-17):** si el LLM corta la conexión o está ocupado (5xx) en el primer pedido, se repite una vez antes de pasar a la búsqueda directa. Clave mala, demasiados pedidos, esperas largas y Ollama, no. Prueba: `bicho/tools/test_retry.sh`.
- [ ] **Tu lista, lo que falta:** un "+" en cada tema de las otras listas para sumarlo con un clic (sirve también sin LLM); sacarlos con un clic; guardarla como .m3u8.
- [x] **Barra de título propia en Windows 10 y 11** (mock del usuario, 2026-12-17): `WindowSpec::own_title` en gui (WM_NCCALCSIZE saca la barra y deja los bordes de los costados: sombra, estirar y pegar a los lados siguen siendo de Windows); la franja de 32 px arrastra y los botones los dibuja el bicho. Probado en Windows 10: arrastre, bordes, doble clic, maximizar, minimizar y cerrar. En XP, 7 y Linux queda la del sistema.
- [ ] Barra propia, lo que falta probar: Windows 11 (esquinas, los diseños al pasar por maximizar), dos monitores y la barra de tareas que se esconde sola.
- [ ] **Rediseño, lo que falta probar:** todo en XP. Con el Winamp de verdad ya se vieron bien los kbps y adelantar (2026-12-17: anda, con una demora chica).
- [x] **Búsqueda directa = buscador:** muestra todo lo que coincide y no pone nada a sonar: artistas (link al panel), discos (link al panel) y los temas (los de esos discos primero, con ▶ y reemplazar/encolar). Coincide si cada palabra escrita es el principio de una palabra del nombre ("axel" → Axel Rudi Pell, "black sab" → Black Sabbath). Si falla el LLM, sigue la de antes (la mejor, solo si es segura). `bicho-cli browse <texto>`.
- [x] **Búsqueda directa en el menú de modelos del chat:** grupo "sin llm" → "búsqueda directa" (`[llm] model = none`): el pedido va directo a la búsqueda en la colección, sin LLM. No aparece en el menú de etiquetar; con el chat en búsqueda directa, etiquetar usa el automático.
- [x] **Debajo de cada pedido del chat:** copiar (el texto tal cual) y volver a mandar (⟳: como editarlo sin cambiar nada; se borra desde ahí y se rehace; lo escrito en el campo queda).
- [x] **Chat vacío con bandas sin etiquetar:** arriba, "Tenés N bandas sin etiquetar. Etiquetadas (género, país, años) te encuentro mucho mejor lo que me pidas." y el link "etiquetarlas en escanear →". No es un mensaje: no se guarda ni va al LLM, y se va al escribir.
- [x] **XP de verdad (2026-12-16):** suena (Navidrome por la red de la casa, con la regla del firewall para el puerto 4533 en perfil privado) y el LLM por internet con google anda (a veces "server busy"). Falta Ollama desde el XP.
- [x] **Sin tapa:** la imagen del usuario (`bicho/mockups/not cover.png`, embebida como `assets/gen/no-cover.jpg` de 256 px) en el CD de la barra y del widget (el centro agrandado, que se distinga en 42 px), también sin nada sonando, y en el panel del disco.
- [x] **El ▶ de un tema en una lista del chat:** va la lista entera al reproductor y suena desde ese tema (antes se perdían los de arriba). Winamp carga la lista a su ritmo y arranca del primero: el monitor salta (IPC_SETPLAYLISTPOS y el botón play; IPC_STARTPLAY vuelve al primero) hasta que suena el pedido, hasta 10 s. Audacious: audtool playlist-jump. `bicho-cli play-at <lista> <n>` lo prueba (con Winamp: anda).
- [x] **Botón del mouse para hablar (Windows):** un clic de menos de 1 s se le devuelve al sistema (SendInput desde el hilo del hook): la ruedita abre links en otra pestaña, los de costado van atrás/adelante. En Linux no (haría falta XTest).
- [ ] **Micrófono, lo que falta:** que corte solo tras 1-2 s de silencio (hoy: botón apretado o clic). Después, si sirve: que escuche siempre hasta que digas "bicho…" (gasta procesador todo el tiempo).
- [ ] **Widget, lo que falta:** Linux (hoy solo Windows); probarlo en XP; que "al fondo" sobreviva a Win+D (mostrar escritorio lo esconde).
- [x] **Navidrome / Subsonic:** en ajustes, "fuente" tiene navidrome con URL y clave (tapada, en bicho.ini) y "✓ conectado ⟳" como el de ollama (solo prueba que contesta y acepta la clave; no baja nada). El catálogo entero baja al mismo bicho.db (1.238 discos y 5.876 temas en ~1 s): albums.root = "subsonic:<url>", rel_path = el id del disco o del tema. Se baja al escanear, al cambiar la URL o la clave, y al arrancar si Navidrome escaneó algo nuevo (getScanStatus.lastScan). A Winamp le llega el link de cada tema (FLAC y todo lo que no es MP3, pasado a MP3 320 por Navidrome) y el resultado de play se lo dice al LLM para que avise. En el chat, los momentos y el historial se guarda "subsonic:<url>#<id>", sin la clave. La barra reconoce el tema por el id del link y la duración sale del índice. Tapa: getCoverArt (si no tiene, Navidrome da un WebP de relleno y queda sin tapa). Sin "abrir carpeta" ni .nfo. El mismo disco en las dos fuentes: el LLM pregunta cuál (dura lo que dura el chat). La clave va a la vista en el link que recibe Winamp (y en bicho.m3u8 / winamp.m3u): decisión del usuario (2026-12-15), sin intermediario local. Jellyfin, descartado (no leyó los tags; POC en `bicho-cli jellyfin`).
- [ ] **Más reproductores: foobar2000 y MusicBee** (hoy: Winamp y Audacious). En Ajustes → reproductor, con su ruta, y en la clase Player (abrir lista, encolar, saltar a un tema, pausa/siguiente/anterior, volumen, qué suena y en qué segundo va).
  - **foobar2000:** anda en XP (hasta la 1.6; la 2.x pide Windows 7). La línea de comandos alcanza para abrir, encolar y pausa/siguiente (`/add`, `/play`, `/pause`, `/next`, `/prev`), pero no dice qué suena. Para eso, ver el componente foo_beefweb (API por HTTP) o leer el título de su ventana. Probar si anda con los links de Navidrome.
  - **MusicBee:** solo Windows 7 en adelante (pide .NET), no XP. La línea de comandos maneja la reproducción (`/Play`, `/PlayPause`, `/Next`, `/Previous`, `/QueueLast`). Para qué suena y el volumen, el plugin MusicBeeIPC (mensajes de Windows). Ver si se puede sin que el usuario instale un plugin.
  - Probar cada uno en la máquina real antes de darlo por hecho.
- [ ] **Navidrome, lo que falta:** saltar a un segundo en un tema por la red (momentos: Winamp no adelanta un stream; habría que pedirlo con timeOffset). Guardar entre chats cuál fuente eligió el usuario cuando un disco está en las dos. La tapa se pide en el hilo de la ventana (2 s como mucho, una vez por disco).
- [x] **Pantalla de escanear (mock 2026-12-15):** se llama "escanear"; sin "todo el hdd". Dos fuentes, cada una con su "✓ escaneado ⟳": folder (el campo) y navidrome (la URL de ajustes, apagada; el renglón solo si está configurado). El folder también apagado: la carpeta se elige en ajustes ("raíz:", clic = el cuadro de Windows; una sola, reemplaza a la anterior previa confirmación "¿sacar … del índice?" y se escanea de cero; a mano con ";" siguen andando varias, escondido). La primera vez, escanear dice "elegí la carpeta en ajustes" (link). "archivos": un renglón por fuente al terminar ("— sin cambios" / "— N discos leídos"). "info de las bandas": "✓ etiquetado", el modelo para etiquetar (el mismo menú del chat, aparte: [tagging] model en bicho.ini; vacío = el del chat) y el botón "etiquetar" (solo las bandas nuevas).
- [ ] **Discogs: el país de las bandas.** El volcado de masters no lo trae; está en el de artists (en el texto del perfil) o en el de releases.
- [ ] **Discogs: bandas que no están en masters** (Despoil, Inhumation): solo aparecen en el volcado de releases (10,6 GB). Ver si conviene leerlo también.

- [x] `bicho.ini` en inglés: `[general] scan/folder/language`, `[player] use/winamp/audacious`, `[<proveedor>] key/models`, `[llm] model`, `[library] roots`, y `[network] ca_file` (nuevo: otra lista de CA raíz). Los ini viejos se leen y al arrancar se reescriben con las claves nuevas (se van también `tema` y `[bandas]`, que ya no se usaban). Las fotos de las bandas no se guardan en ningún lado: se piden cada vez que se abre el panel (la carpeta `fotos` vieja se borra sola).
- [x] La consola (`bicho-cli`) en inglés: comandos (`ask`, `search`, `try`, `models`, `tag`, `bands`, `fix`, `now`, `cover`, `gen-sample`; `control pause|stop|next|prev`), opciones (`--player`, `--path`, `--enqueue`, `--model`, `--provider`, `--playing`, `--at`, `--no-llm`), mensajes y nombres de las pruebas. `render-mock chat|selector|scan|settings`; capturas `tests/golden/{chat,selector,scan,settings}.png`. El selftest sigue probando los textos en español. Los paquetes de Linux y la prueba de XP llevan la carpeta `lang/`.
- [x] i18n: los errores también (LLM, red y certificados, carpetas, reproductor, escaneo, etiquetado, Discogs, base) y las respuestas cortas del cerebro. La carpeta de los idiomas se llama `lang/`. Los errores del parser de JSON y los logs internos, en inglés.
- [x] i18n (español e inglés), como i18next: `t("chats.new")`, con los textos en `bicho/assets/i18n/{es,en}.json` (se copian a `lang/` al lado del .exe; si no están, va la copia de adentro). Plurales `_one`/`_other`, datos `{{nombre}}`, miles y decimales por idioma. Ajustes → idioma; la primera vez, el del sistema. Pasados: la ventana, los paneles, el escaneo y las respuestas fijas del DJ. `render-mock ... --lang en` avisa las claves que faltan.
- [x] El CD que gira de la barra va sin borde.
- [x] Logo nuevo (el bicho con la punta amarilla): ícono del .exe y la cara en las respuestas.
- [x] Look nuevo (los mocks de `bicho/mockups`): un solo tema oscuro con acento amarillo #FFE600, Nunito + IBM Plex Mono, barra de título de Windows oscura (en Windows 11, del color de la columna del bicho: `window_set_title_colors`). Globos para tus mensajes, la cara del bicho en las respuestas, la lista en una tarjeta con el tema que suena en amarillo, botón amarillo de enviar, menú ⋮ por chat (pinnear, renombrar, borrar; el ⋮ aparece con el mouse encima, el menú sin sombra y un clic afuera lo cierra). Se fueron el tema claro, F12 y DM Sans/Space Mono. Goldens: `tests/golden/{chat,selector,scan,settings}.png`.
- [x] Al abrir el bicho se abre el último chat que se usó (no el primero de la lista, que puede ser uno fijado).
- [x] Windows 7+: anterior, play, pausa y siguiente en la miniatura de la barra de tareas, como Winamp (`window_set_thumb_buttons`; en XP no hace nada).
- [x] Listas: cada tema en un solo renglón; si no entra, "…" en el medio (se ven el principio, la banda y la duración).
- [x] Debajo de cada lista, "reemplazar lista / encolar" (antes "encolar (/ADD)") como dos links, iguales a los del texto del bicho.
- [x] La ventana abre donde quedó al cerrar (posición, tamaño y si estaba maximizada; `[window]` en `bicho.ini`). Si ese lugar ya no está en ningún monitor, centrada. Solo Windows; en Linux la pone el escritorio.
- [x] Voz a texto local, como OpenClaw: micrófono a la izquierda del campo del chat (clic graba, otro clic corta y lo transcripto va al campo, para revisarlo). Ajustes → "voz a texto": los modelos de whisper.cpp de small para arriba (small, medium, large-v3, turbo y turbo comprimido; tiny y base se sacaron: se equivocan demasiado) para bajar, usar y borrar, con "(recomendado)" en small; el primero que se baja queda en uso. Idioma: automático (más lento) o uno fijo. `bicho-whisper` (whisper.cpp 1.9.6) va aparte y de 64 bits en Windows (en Windows de 32 bits no hay voz); el bicho elige la variante AVX2 o SSE. Micrófono: waveIn (XP en adelante) y ALSA en Linux, cargadas al grabar. En un Ryzen 5 1600, small con idioma fijo: 1,6 s para un pedido de 4 s.
- [x] Botón del mouse para hablar: mantenerlo apretado graba (aunque el bicho esté atrás), al soltarlo pasa a texto y, si se elige, se manda solo. Ajustes → voz: ninguno / atrás / adelante / ruedita (de fábrica: atrás, y se manda solo). En Windows un hook de bajo nivel (WH_MOUSE_LL) que se queda con ese botón; en Linux XGrabButton en la raíz. Ese botón deja de andar en los demás programas mientras el bicho está abierto. `[voice] button`, `[voice] send` en bicho.ini.
- [x] Ajustes, sección "música": "local" (ruta: solo discos de la compu; un CD, una unidad de red o un pendrive no se aceptan) y "navidrome" (url, api key), cada uno con su raya como los llm providers. Navidrome: una × a la derecha de "✓ conectado ⟳"; pregunta en la línea de "fuente" (Enter / Esc) y saca la url, la clave y sus discos del índice (al volver a conectarlo, se baja todo).
- [x] Voz a texto con Google (Gemini), porque whisper en una máquina sin placa de video entiende mal: en ajustes, "quién lo pasa a texto: whisper (acá) / google (en la nube)" (`[voice] engine`). Usa la api key de google de llm providers y, de [google] models, el primer flash que no sea lite (si no hay, gemini-3.5-flash), sin "pensar" (thinkingLevel minimal: 2-4 s en vez de 20). Le pasa el idioma y los nombres de las bandas de la colección para que los escriba bien. Si está saturado (503) o sin cuota (429), prueba con gemini-flash-lite-latest. `bicho-cli stt <wav> [idioma]` lo prueba (clave en GOOGLE_KEY o el ini). Sin api key de google, "google" va grisado y abajo dice qué falta (si estaba elegido, vuelve a whisper).
- [x] Micrófono del chat: "clic" (uno graba, otro corta) o "mantener apretado" (graba mientras lo apretás; de fábrica). Al soltar, igual que el botón del mouse: a texto y, si se eligió, se manda solo. `[voice] hold` en bicho.ini.
- [x] Mientras se graba, la música baja a un quinto (si está sonando) y al cortar vuelve a como estaba. Si movés el volumen mientras grabás, queda el tuyo.
- [x] Pasando a texto (mock `bicho/mockups/input_con_mic_enviando_audio_a_la_ia.html`): tres puntitos amarillos en el lugar del micrófono, el campo bloqueado con "transcribiendo…" (lo escrito vuelve al terminar), el modelo a media luz; en el chat, tu globo con los tres puntitos y la ✕, sin texto (se va al terminar; sin chat abierto, los puntitos y la ✕ quedan en el campo) y una ✕ gris en lugar de mandar; la ✕ o Esc matan bicho-whisper. `render-mock voice` lo dibuja.
- [x] Pedidos por género o estilo ("dame grindcore"): el bicho elige al azar cada vez (ORDER BY RANDOM()) y mezcla bandas; por banda o disco, en orden. Antes ordenaba por banda y siempre salían Fatal y Fuck on the Beach primero.
- [x] Cada tema de una lista del chat tiene su ▶ a la derecha: suena la lista desde ese tema (reemplaza la de Winamp); el renglón "… y N más" no lleva.
- [x] Rendimiento: el CD que gira redibuja solo la barra de arriba (window_invalidate_rect; antes, la ventana entera 25 veces por segundo: un núcleo). El hook del botón del mouse va en su propio hilo: en el de la ventana, mientras dibujaba, trababa el mouse de toda la PC. Con música: de ~50-100 % de un núcleo a ~6 %.
- [x] Nada de "Ya suena en Winamp" / "Now playing in Winamp" al final de las respuestas (ni el bicho ni el LLM: la lista en pantalla ya lo dice); a los mensajes viejos se les saca al mandarlos como historial, para que el LLM no la copie.
- [x] Pensando: en lugar de "pensando… (Esc corta)", el bicho bailando (bicho/mockups/loading.mp4 → assets/gen/bicho-baila.png, los 124 cuadros de 48 a 24 por segundo, como el video; fondo sacado desde los bordes) con los tres puntitos y la ✕. `render-mock thinking` lo dibuja.
- [x] Herramienta show: "buscame / mostrame" muestra la lista en el chat sin que suene (abajo, reemplazar lista / encolar); play, para escucharla. El LLM decía "te armé una lista" sin mandarla: ahora se le pide que no lo diga sin play o show.
- [x] Widget del escritorio (mock `bicho/mockups/widget_para_windows_el_bicho.html`), en ajustes: no / al fondo / arriba de todo. Una tira de 420 x 60 sin marco, con esquinas redondeadas (ventana en capas, anda desde XP), fuera de la barra de tareas y sin robar el foco: la rayita del tema, el CD, artista — tema, tiempo / duración, anterior / play-pausa / siguiente, el micrófono (como el del chat, clic o mantener; al soltar se manda solo) y el bicho, que abre la ventana grande. Grabando: borde amarillo, barritas con tu voz y los segundos. Pasando a texto o pensando: el bicho bailando, los puntitos y la ✕. Si contesta sin poner música, la respuesta queda 8 s abajo del tema. El volumen como en la barra (parlante para silenciar y la barrita), y la rueda del mouse en cualquier lado del widget lo sube o baja; con eso pasó a 540 de ancho. También parado (ajustes: horizontal / vertical): 60 x 540, con el texto, los botones de reproducción y el parlante girados 90° (de arriba hacia abajo, como la acostada girada); el volumen, una barrita vertical que se llena desde arriba (abajo = más fuerte); el micrófono y el bicho, derechos. `render-mock widget-v` lo dibuja. El título hace carrusel como en la barra (quieto con "…" 2,5 s, después se corre), acostado y parado. Avanza 1 px justo por cuadro (25 px/s): con el tiempo real eran 1,2 px y al redondear iba a los tirones (también en la barra). El widget suma menos del 1 % de un núcleo. Se arrastra de cualquier lado y recuerda dónde quedó ([widget] x, y). `render-mock widget` dibuja los cuatro estados. Solo Windows por ahora.
- [x] Al LLM, todo en inglés: sin ejemplos en castellano en el prompt; los links son bicho:artist / album / moment / open / settings (los viejos en castellano se siguen pudiendo clickear y se pasan a inglés en el historial); del historial va solo lo que escribió el LLM (lo último de los pasos), nunca los avisos, errores ni respuestas sin LLM que escribe el bicho.
- [x] Arreglado: desde la voz (tag 91), App::data_dir() tapaba la de os/fs.h y el bicho buscaba bicho.ini y bicho.db en la carpeta actual. Al arrancar con Windows (carpeta actual: SysWOW64) abría vacío. Ahora se llama data_folder().
- [x] Winamp: a veces no abría la .m3u8 y la agregaba como si fuera un tema ("1. bicho") y se tildaba. Ahora, después de mandarla, el bicho mira qué quedó: si es la lista misma, saca ese renglón y le pasa los temas uno por uno, antes de darle play.
- [x] El modelo puede pasarle a play la consulta en vez de copiar los números de los temas: "dame todo el metal" bajó de 4 minutos a 40 segundos con Ultra.
- [x] El pie de cada respuesta va en dos líneas: arriba modelo y hora; abajo "15 s en responder", tok/s y tokens.
- [x] Chats: con el mouse encima aparecen fijar, renombrar y borrar. Los fijados van arriba con un alfiler; renombrar es en el mismo renglón (Enter o un clic en cualquier otro lado guarda, Esc no); borrar pregunta "¿borrar? sí / no".
- [x] Pie de las respuestas: los íconos centrados con el texto y más aire entre la respuesta y el pie.
- [x] Pie de las respuestas como space-between: íconos a la izquierda; modelo, hora y los datos de abajo contra el borde derecho.
- [x] Etiquetas basura: ya no queda ninguna banda con "grindcore, Suecia"; las 147 sospechosas re-etiquetadas, y las 29 sin géneros re-hechas con Ultra (quedan 3 vacías: el modelo no las conoce).
- [x] Panel de la banda: clic en el link de una banda → panel a la derecha con géneros, país y nota; el comienzo de su artículo de Wikipedia (solo si el título es el nombre de la banda; se busca una vez y queda en la base); sus discos (clic = suena) y los temas sueltos en compilados; los de Discogs que no tenés; "poner todo". La foto de la banda (entera, como "contain"), de su artículo de Wikipedia (no se guarda: se pide cada vez que se abre el panel; en la base queda solo su URL). Para bandas, el artículo con el nombre solo va primero, y no valen los "(album)", "(song)" ni "(film)". Esc lo cierra. `BICHO_BANDA=nombre` lo abre al arrancar, para probarlo.
- [x] Panel del disco: el modelo linkea siempre bandas y discos (antes los ponía en negrita) ([Meteora](bicho:disco/20)); clic → tapa, artista (link a su banda), año, género, sello, formato, duración; "poner disco", "encolar", "abrir carpeta"; Wikipedia (título = el disco y el artículo nombra a la banda); los temas (clic = suena desde ahí); Discogs. En el panel de la banda, clic en un disco abre su panel y el ▶ lo pone. `BICHO_DISCO=id` lo abre al arrancar.
- [x] Corregir una banda desde el chat ("esta banda es power metal"): con un panel abierto, "esta banda" es la del panel (va junto al pedido); el modelo guarda lo que decís sin discutir; el panel se actualiza solo y dice "corregido por vos".
- [x] El "sí" a "¿te pongo X?" tarda ~2 s en vez de 10-15: el modelo usa los ids que ya buscó, y si lo primero que hace es poner música (o pasar de tema) no hay otra vuelta solo para decir "te puse…". `play` solo cuando se lo pidieron, no mientras pregunta. Las celdas del SQL cortadas a 2000 no parten una letra.
- [x] Varios chats pensando a la vez: un pedido por chat (antes uno para todo el programa: el Enter de otro chat no hacía nada). Si uno cambia la colección, se recarga cuando terminen todos.
- [x] DeepSeek en ajustes, como tercer proveedor (clave y lista de modelos, como NVIDIA); su grupo en el selector de modelo; `bicho-cli ... --provider deepseek`. `deepseek-flash` contesta en ~1 s por vuelta ([bicho/modelos-nvidia.md](bicho/modelos-nvidia.md)).
- [x] Géneros: el modelo busca por la etiqueta de la banda (`artists.genres`), no por el tag del disco, que suele ser genérico ("Death Metal" en una banda de grindcore); el resumen de la colección avisa que la lista de géneros está cortada. En la última vuelta, sin herramientas, no dice "te pongo…" si no puso nada. El selftest revisa que el JSON de las herramientas se lea.
- [x] Ajustes: los títulos de los proveedores (ollama, nvidia, deepseek) en negrita.
- [x] Google AI (Gemini) como cuarto proveedor: clave (`AQ.` o `AIza`) y modelos en ajustes, grupo "google" en el selector. Usa la puerta estilo OpenAI de Gemini y le devuelve la firma de cada llamada a herramientas (Gemini 3 la pide). Probado: `gemini-3.1-flash-lite` contesta en 3–6 s y pone grindcore; los flash grandes daban 503 (saturados) ese día.
- [x] Modelos solos: al poner la clave de DeepSeek o Google, si su lista está vacía se llena con lo que tiene el proveedor (Google por su puerta propia, filtrado por `createCachedContent`: solo los de charlar, sin voz/imagen/música). El campo "+" de los dos autocompleta en gris: lo que empieza igual, o "3.8 → gemini-3.8-flash"; Tab, → o Enter lo aceptan. La clave de Google se ve como `AQ.••••`.
- [x] OpenAI como quinto proveedor (clave y modelos en ajustes, grupo en el selector). Los gpt-5 en adelante: el tope va como `max_completion_tokens` y, si el modelo no acepta otra temperatura, se reintenta sin ella y se recuerda. "Sin saldo" (OpenAI 429 `insufficient_quota`, DeepSeek 402) se avisa como tal, no como "demasiados pedidos". Los cuatro de internet salen de una tabla en la ventana; el "+" de NVIDIA y OpenAI también autocompleta (sin llenarse solos: tienen cientos mezclados). Sin probar charlando: la cuenta de OpenAI no tiene crédito.
- [x] OpenRouter como sexto proveedor (`sk-or-v1-...`): una clave para cientos de modelos. Su lista se filtra con lo que dice OpenRouter: que acepte herramientas y conteste texto (369 de 432); no se llena sola, autocompleta ("free" encuentra los gratis). La lista de modelos puede pesar hasta 4 MB (la de OpenRouter ronda 1). `llm_config` y el formato viejo del ini, con tabla. Probado: `nvidia/nemotron-3.5-lightning:free` pone "my curse" y grindcore; los gratis a veces dan 429.
- [x] Debajo de cada respuesta, los tokens que leyó el modelo (sumando todas las vueltas: instrucciones, chat y resultados) además de los que escribió: "15.240 → 824 tokens". Se guardan con el mensaje (columna `tokens_in`). El input es lo que más se paga en los de internet.
- [x] Título del chat: "dame grindcore!!!!!!!!" quedaba "dame" (la palabra con tantos signos no entraba en 32 letras); los signos repetidos del final de una palabra quedan en uno. Autocompletar modelos: si lo escrito ya es un modelo que existe no sugiere otro ("openai/gpt-6-luna" no pasa a "-pro"), y entre los que empiezan igual sugiere el más corto. Probado por OpenRouter: `openai/gpt-6-luna` pone "my curse" y grindcore en ~6 s, ~6.700 tokens leídos por pedido.
- [x] Título del chat: el pedido tal cual, sin minúsculas ni cortes ni signos sacados (la columna lo corta con "…" al dibujar). Los títulos automáticos de los chats viejos pasaron al pedido original.
- [x] La columna de chats se mueve con la rueda cuando no entran (antes se veían solo los primeros, y había un tope de 98). "+ nuevo chat" lo deja a la vista.
- [x] Prueba de los modelos de OpenAI por OpenRouter ([bicho/modelos-openai.md](bicho/modelos-openai.md)): `gpt-5.4-nano` y `gpt-6-luna` ponen las dos cosas en 4–6 s por menos de un tercio de centavo; los gpt-4.x fallan; los que razonan tardan 14–30 s.
- [x] Barra de scroll fina (como la de la conversación) en la columna de chats y en ajustes, cuando no entra todo.
- [x] El bicho solo hace música: si le piden otra cosa (código, tareas...) lo dice con onda y vuelve a la música (lo decide el LLM, por el prompt).
- [x] Momentos: "esta parte está buenísima" guarda el tema y el segundo (save_moment, tabla moments); "poneme la parte buena" lo pone desde ahí (play moment:N, salta cuando arranca). Winamp: play en pausa ya no vuelve el tema a cero (sigue), y pausar algo pausado no lo hace seguir (Audacious igual).
- [x] Momentos: lo que el usuario dice de la parte que suena ("acá suena suburban train") también se guarda; si varios momentos sirven para lo que pide, los lista y pregunta cuál (dos del mismo tema no pueden arrancar juntos).
- [x] Momentos: la hora de cada uno va como link (`[1:04:02](bicho:momento/<id>)`): clic = suena ese tema desde ese segundo.
- [x] Ajustes: "arrancar al prender la compu: no / sí". Windows: valor "El Bicho Musical" en HKCU\...\Run (anda en XP, sin admin); Linux: ~/.config/autostart/bicho.desktop.
- [x] Lo que no está en la colección: link para buscarlo en YouTube (YouTube Music y Spotify sacados) (bicho:web/servicio/pedido; el LLM los escribe, y la búsqueda directa también los da, con el pedido tal cual).
- [x] [bicho/features.md](bicho/features.md): todo lo que hace el bicho, en castellano llano.
## Hecho (2026-12-10)

- [x] El LLM busca con SQL, sin muletas para modelos chicos ([bicho/muletas.md](bicho/muletas.md)); el chat anterior va completo; `bicho-cli try` con conversaciones de prueba.
- [x] Versiones: número de commits + fecha, con su tag de git en cada commit.
- [x] Si el LLM se cuelga a mitad de camino (NVIDIA que no contesta), repite esa vuelta una vez; si vuelve a fallar dice "se cortó a mitad de camino", sin decir que buscó directo.
- [x] Cuando el modelo pone un LIMIT, el bicho le dice cuántos hay sin él, y el modelo avisa "puse 15 de 82, ¿querés el resto?"; si no entran en la lista (tope 100), lo dice en vez de inventar una cola.
- [x] Coreano, japonés, chino y símbolos: si las fuentes del bicho no tienen un carácter, se busca en las del sistema (Windows: su lista de respaldo; Linux: las carpetas de fuentes).
- [x] Nada de "Varios": la barra muestra artista y tema como dicen los tags; se leen los títulos largos de Lyrics3v2.
- [x] Barra: carrusel para títulos largos y control de volumen.
- [x] La ventana en `gui`; en Linux libX11 se carga al abrir la ventana.
- [x] Etiquetado: se conserva lo que etiquetó lfm3; solo se re-etiquetan las 147 bandas sospechosas de tener el ejemplo copiado ("Suecia" o "grindcore").
- [x] `bicho/plan.md` con las casillas al día (la Fase 1 entera y el chat de 300 mensajes en XP estaban hechos).
- [x] Paquetes de Linux (`./build.sh dist-linux`): con la libstdc++ del sistema (con una copia propia en `libgui.so` y otra en el programa, `bicho-cli` reventaba). Probados en Debian limpio de 64 y 32 bits: `bicho-cli` anda sin escritorio, `bicho` avisa que falta libX11, y con Xvfb abre la ventana.

## bicho: detalles viejos del plan

- [ ] Cola de tareas de fondo (`jobs.cpp`) y el "…" en la conversación mientras el bicho piensa.
- [ ] Probar los nombres de carpeta (`foldername.cpp`) con 100 nombres reales de la colección (hoy, con nombres inventados).

## bicho: fases que faltan

- [ ] **Fase 8 — usarlo un mes:** colección completa escaneada, uso diario, anotar en `molestias.md` qué falla.
- [ ] **Fase 9 — seriales y venta:**
  - [ ] Serial firmado con Ed25519 (Monocypher); el binario lleva solo la clave pública.
  - [ ] `tools/keygen` para firmar seriales (solo en tu máquina; la clave privada, fuera del repo y con backup).
  - [ ] Sección "serial" en ajustes, con verificación sin internet.
  - [ ] Lista de seriales bloqueados en cada versión.
  - [ ] Cobro: Gumroad / Lemon Squeezy / Paddle con webhook que manda el serial; Mercado Pago para Argentina.
  - [ ] Definir qué es gratis y qué es pro.
  - [ ] EULA y licencias completas en `LICENCIAS.txt`.
- [ ] **Fase 10 — la base de bandas en un server propio:**
  - [ ] Armarla con los volcados de Wikidata y Discogs (CC0).
  - [ ] Sumar el volcado de MusicBrainz (dominio público, se baja entero como el de Discogs; no su API: 1 pedido por segundo). Trae países, años, miembros y relaciones entre bandas.
  - [ ] Que el bicho le pregunte en tandas (así el usuario no baja el volcado de 600 MB).
  - [ ] Cada banda se etiqueta una sola vez para todos.
  - [ ] Actualizarla con los volcados nuevos.

- [ ] **Fase 11 — Mac** (para vender; los de Mac pagan: Roon, Audirvana, Swinsian, Doppler siguen sacando versiones). Todo lo que hace falta:
  - [ ] **Cuentas y máquinas:**
    - [ ] Una Mac para compilar y probar: propia (mejor una con chip M), alquilada en la nube (MacStadium, AWS EC2 Mac) o las de GitHub Actions (macos-14) para compilar solo. Desde Docker en Windows no se puede: el SDK de Apple solo se puede usar en hardware de Apple.
    - [ ] Apple Developer Program: 99 USD por año. Da el certificado "Developer ID Application" para firmar y deja notarizar. Sin eso, la Mac dice "no se puede abrir porque es de un desarrollador no identificado".
    - [ ] Probar en una Mac vieja con chip Intel y en el macOS más viejo que se soporte (decidir: macOS 11 o 12).
  - [ ] **Compilar:**
    - [ ] CMake con clang de Xcode; binario universal (arm64 + x86_64, con `lipo` o `CMAKE_OSX_ARCHITECTURES`).
    - [ ] `bicho-whisper` para Mac con Metal (la placa de video del chip M: mucho más rápido que en una PC sin placa).
    - [ ] Las dependencias (sqlite, zlib, TLS, monocypher) compiladas para las dos arquitecturas.
  - [ ] **gui: la ventana para Mac** (`window_cocoa.mm`, Objective-C++), como window_win32 y window_x11:
    - [ ] NSWindow con una vista que dibuja el lienzo (CGImage); pantallas Retina (backingScaleFactor: el doble de píxeles).
    - [ ] Teclado: con los acentos y la ñ por el sistema de Mac (NSTextInputClient); atajos con Cmd en vez de Ctrl (Cmd+C, Cmd+V, Cmd+Q, Cmd+,).
    - [ ] Mouse, rueda y trackpad (scroll suave, con inercia), cursores (mano en los links).
    - [ ] Portapapeles (NSPasteboard), abrir links (NSWorkspace), elegir carpeta (NSOpenPanel).
    - [ ] Timer y despertar el hilo de la ventana (CFRunLoop).
    - [ ] La barra de menú de arriba de todo (en Mac es obligatoria): bicho → Acerca de, Ajustes, Salir; Edición → Copiar, Pegar.
    - [ ] El ícono en el Dock (.icns) y, si sirve, uno en la barra de arriba (NSStatusItem).
    - [ ] El widget: NSPanel sin borde, en el escritorio o arriba de todo.
    - [ ] Botón del mouse para hablar desde cualquier programa: CGEventTap; pide permiso de "Accesibilidad" y "Monitoreo de entrada" (hay que explicarle al usuario dónde se da).
    - [ ] Las letras: Nunito y Plex Mono van adentro; la del sistema (para los emoji y otros idiomas) por CoreText.
  - [ ] **os: lo de Mac** (casi todo lo de posix sirve):
    - [ ] Datos en `~/Library/Application Support/bicho` (el ini, el db, los modelos de whisper).
    - [ ] Micrófono con CoreAudio (AudioQueue); el permiso lo pide macOS la primera vez (NSMicrophoneUsageDescription en el Info.plist).
    - [ ] Arrancar al prender la compu: SMAppService (macOS 13+) o un LaunchAgent (.plist en ~/Library/LaunchAgents).
  - [ ] **El reproductor** (decidir):
    - [ ] Apple Music (la app Música) por AppleScript: play, pausa, siguiente, volumen, qué suena. Contra: para tocar un archivo lo agrega a la biblioteca del usuario. Pide permiso de "Automatización" (NSAppleEventsUsageDescription).
    - [ ] O VLC / IINA, si están instalados.
    - [ ] O que el bicho toque solo (AVFoundation): sin depender de nadie, pero hay que hacer el reproductor (cola, barra, volumen; FLAC lo lee macOS).
  - [ ] **La colección:** leer la biblioteca de Apple Music (framework iTunesLibrary) para que el usuario de Mac no tenga que elegir carpeta; las carpetas y Navidrome, igual que en Windows.
  - [ ] **Simplificar para el de Mac** (no configura nada): un LLM que ande sin pegar claves (¿uno nuestro, incluido en el precio?), y el primer arranque que lo deje todo listo.
  - [ ] **Armar el .app:**
    - [ ] `bicho.app/Contents/` con Info.plist (nombre, versión, ícono, los textos de los permisos), `MacOS/` (bicho y bicho-whisper), `Resources/` (letras, idiomas, imágenes).
    - [ ] Firmar todo con el Developer ID, de adentro hacia afuera (primero bicho-whisper, después el .app), con "hardened runtime" y los permisos (entitlements): micrófono y Automatización.
    - [ ] Notarizar: subirlo a Apple con `xcrun notarytool` (tarda minutos) y "abrochar" el resultado con `xcrun stapler`, para que abra sin internet.
    - [ ] Un .dmg (con la flechita para arrastrar a Aplicaciones), también firmado y notarizado.
  - [ ] **Venta y actualizaciones:**
    - [ ] Afuera de la App Store: adentro, el "sandbox" no deja leer cualquier carpeta ni manejar otros programas, y Apple se queda con el 15-30 %. Se cobra igual que en Windows (fase 9: Paddle / Lemon Squeezy, que cobran el IVA de cada país).
    - [ ] Actualizaciones con Sparkle (el estándar en Mac afuera de la App Store; firmadas con EdDSA).
    - [ ] Una página con capturas en Mac (el de Mac compra por cómo se ve).

## gui

- [ ] **Widgets para un IDE:** barra de menú, barras de scroll, divisores entre paneles, lista con selección, editor de código.
- [ ] **Windows 3.1 (16 bits)** para el IDE con IA (mínimo: Windows 3.11 para Trabajo en Grupo):
  - [ ] Reescribir en un C++ que compile con Open Watcom 2.0, MinGW y gcc: sin STL pesada, sin excepciones ni RTTI.
  - [ ] Capa de "pintor" con versión GDI para Windows 3.1 y el lienzo actual para XP y Linux.
  - [ ] Editor de texto en pedazos (en 16 bits ningún bloque pasa de 64 KB).
  - [ ] Decidir cómo habla con el LLM (Winsock 1.1, sin HTTPS práctico: proxy en la red local o LLM local por HTTP).
  - [ ] Open Watcom en Docker y una VM con Windows 3.11 para probar.
- [ ] (Opcional) Achicar los .exe: `-Os` y `--gc-sections`, menos pesos de Nunito, el ícono de 256 en PNG. De 5,4 MB a unos 2,5-3 MB.
