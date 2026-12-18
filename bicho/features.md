# El Bicho Musical: todo lo que hace

Un DJ con el que charlás (escribiendo o hablando), adentro de tu reproductor. Le pedís música como a un amigo ("dame grindcore!!!", "algo argentino", "¿de dónde son estos?") y él busca en tu colección, la pone en Winamp o Audacious y te contesta.

Anda en **Windows XP en adelante** y en **Linux** (32 y 64 bits). Es un solo programa, sin instalar nada aparte.

---

## Charlar con el bicho

- **Le pedís música con tus palabras** y la pone: una banda, un tema, un disco, un género, un país, "lo mejor de" una banda (15 a 20 temas conocidos), "dame más".
- **Si hay varias versiones** (en vivo, remix, otro disco), te avisa.
- **Si dejó temas afuera**, te dice cuántos hay en total y te ofrece el resto ("puse 15 de 82, ¿querés los demás?"). Una lista lleva hasta 100 temas.
- **Decís "sí" a lo que te ofreció** y lo pone al toque, sin volver a buscar.
- **Maneja el reproductor:** pausa, seguir, siguiente, anterior, parar.
- **Sabe qué está sonando:** "¿de dónde son estos?", "¿qué disco es este?".
- **Contesta sobre tus bandas** con lo que dice tu colección: tags, nombres de carpeta, el texto de los `.nfo`. Lo que no sabe, lo busca en **Wikipedia** antes de decir "ni idea".
- **Habla como vos:** en rioplatense si escribís así, corto (una a tres oraciones), con **negritas**.
- **Linkea bandas y discos:** cada banda o disco que nombra es un link que abre su panel.
- **Si no lo tenés**, te lo dice y te da un link para buscarlo en **YouTube**.
- **Solo hace música:** si le pedís otra cosa (código, la tarea), te lo dice con onda y vuelve a la música.
- **Varios chats pensando a la vez**, cada uno con su pedido.
- **Lo que escribís se usa tal cual:** el título del chat es tu pedido sin tocar, y al modelo le llega tu texto como lo escribiste.
- **"Mostrame" en vez de "poneme":** te arma la lista en el chat sin que suene, y vos elegís si ponerla.
- **Si tenés bandas sin etiquetar,** el chat vacío te avisa cuántas son y te lleva a etiquetarlas (etiquetadas, te encuentra mucho mejor lo que pedís).

## Hablarle (voz a texto)

- **Micrófono al lado del campo del chat:** lo mantenés apretado mientras hablás (o clic para empezar y otro para cortar) y lo que dijiste pasa a texto.
- **Un botón del mouse para hablar** (el de atrás, el de adelante o la ruedita): lo apretás aunque el bicho esté atrás de otras ventanas, y al soltarlo se manda solo. Un clic corto sigue haciendo lo de siempre.
- **Mientras hablás, la música baja** y después vuelve a como estaba.
- **Dos formas de pasarlo a texto:**
  - **whisper, en tu compu** y sin internet: los modelos se bajan desde Ajustes (small es el recomendado).
  - **Google (Gemini), en la nube:** rápido (2 a 4 s) y entiende mejor en compus sin placa de video. Le pasa los nombres de tus bandas para que los escriba bien. Usa la misma clave de Google de los cerebros; sin clave aparece en gris.
- **Mientras transcribe** se ven tres puntitos, y con la ✕ o Esc lo cancelás.

## Momentos: "esta parte está buenísima"

- Mientras suena algo, decile **"esta parte está buenísima"**, **"acá suena suburban train"** o **"acordate de esta parte"**: guarda qué tema era, en qué segundo iba y lo que dijiste.
- Después pedile **"poneme la parte buena del mix de Tiësto"** y lo pone **desde ese minuto**. Ideal para mixes de dos horas.
- Podés guardar muchos momentos del mismo tema. Si hay varios que sirven, te los lista con su minuto y lo que dijiste, y te pregunta cuál.
- Los momentos siguen guardados aunque vuelvas a escanear.

## Corregir tu colección charlando

- **"Esta banda es power metal"** o **"son de Rosario"**: lo guarda tal cual lo decís, sin discutir, y no se vuelve a pisar.
- Con el panel de una banda abierto, "esta banda" es esa.

## Navidrome (tu música por la red)

- Si tenés tu música en un **servidor Navidrome** (o cualquier Subsonic), ponés la dirección y la clave en Ajustes y el bicho baja el catálogo entero en un segundo.
- La dirección se puede escribir corta: `192.168.0.10` o `localhost` (el bicho agrega `http://` y el puerto 4533).
- Lo pedís igual que lo de tu disco y suena en Winamp por la red, incluido el FLAC (Navidrome lo pasa a MP3).
- Si el mismo disco está en tu disco rígido y en Navidrome, te pregunta cuál.
- Con la **×** lo desconectás: saca la dirección, la clave y sus discos del índice.

## Panel de la banda

Clic en el nombre de una banda y se abre un panel a la derecha con:

- géneros, país y una nota;
- el comienzo de su artículo de **Wikipedia**, con foto;
- **tus discos** de esa banda (clic = suena) y los temas sueltos que tenés en compilados;
- los discos de **Discogs que no tenés**;
- un botón para **poner todo**.

## Panel del disco

Clic en un disco y aparecen:

- la **tapa**, la banda (con link), el año, el género, el sello, el formato y la duración;
- **poner disco**, **encolar** y **abrir carpeta**;
- Wikipedia y Discogs;
- la lista de temas: clic en uno y suena desde ahí.

## Leer tu disco rígido (escanear)

- Recorre tus carpetas y arma un índice. Cada carpeta con audio (`.mp3 .flac .ogg .m4a .wma`) es un disco, y `CD1`/`CD2` se juntan en uno.
- Lee los **tags** de los archivos, los **`.nfo`** de las releases (con sus dibujos ASCII bien decodificados) y los **nombres de carpeta**.
- Encuentra las **tapas**: `folder.jpg`, `cover.jpg` o la imagen dentro del archivo.
- Es **incremental**: la segunda vez solo lee lo que cambió.
- Escanea una carpeta o **todo el disco rígido**, con barra de avance y el registro de lo que va leyendo.
- **Compilados:** cada tema cuenta para su propia banda, así encontrás bandas que solo tenés en un soundtrack.

## Etiquetar bandas (géneros y países)

- Al terminar cada escaneo, el bicho **etiqueta solo, de fondo**, las bandas nuevas: géneros, país y una nota.
- Usa el **volcado de Discogs** (sin internet, leído de a pedazos) más el LLM, que decide en tandas. Sin el volcado, etiqueta solo con el LLM.
- Cada banda se etiqueta una vez y no se vuelve a tocar.

## La columna "sonando"

- A la izquierda, lo que suena: la **tapa**, el **formato y los kbps** ("FLAC · 942 kbps"), el tema, la banda y el avance.
- **Clic en la barra de avance para adelantar** o volver (archivos de tu disco; en los temas de Navidrome no se puede).
- Debajo, la **lista de temas**, con el que suena en amarillo.
- Los títulos largos pasan en **carrusel**.
- **Anterior, play, pausa, siguiente** y **volumen**.
- **La pausa no te hace perder el lugar:** en Winamp, apretar play estando en pausa sigue desde donde estaba, en vez de arrancar el tema de cero.
- **Sin tapa** (o sin nada sonando), la tapa es la imagen del bicho.
- En **Windows 7 en adelante**, anterior, play, pausa y siguiente aparecen también en la miniatura de la barra de tareas, como en Winamp.
- Funciona con **Winamp** (XP y Windows) y **Audacious** (Linux).

## El widget del escritorio (Windows)

- Una tira chiquita sin marco con lo que suena: el CD, artista — tema, el tiempo, anterior / play-pausa / siguiente, el volumen y el micrófono.
- **Le hablás desde ahí** sin abrir la ventana grande: si te contesta sin poner música, la respuesta queda unos segundos abajo del tema.
- Acostado o parado, al fondo o arriba de todo. Se arrastra de cualquier lado y recuerda dónde quedó. La rueda del mouse sube y baja el volumen.
- El bicho del widget abre la ventana grande.

## Tu lista, armada hablando

- En un chat vas armando **tu lista** de a poco: "dejá solo estos tres", "sumale Chateau", "sacale el segundo", "vaciala". Entiende los nombres mal escritos.
- **Queda fija:** podés preguntar qué tenés de otras bandas en el medio y la lista no se toca.
- Se guarda con el chat: al volver a abrir el bicho, sigue ahí.
- No suena hasta que lo pidas ("ponela"). Si ya está sonando y le sumás un tema, va a la cola sin cortar.
- En la columna se llama "tu lista", en amarillo. Necesita un LLM (con la búsqueda directa no se puede).

## Listas en el chat

- Cada respuesta con música lleva un botoncito ("5 temas · 18:24") que abre su lista en la columna. Una lista nueva se abre sola.
- Con las flechas **‹ ›** de la columna pasás por las otras listas del mismo chat.
- **Cada tema tiene su ▶:** va la lista entera al reproductor y suena desde ese tema.
- Debajo de cada lista elegís **reemplazar** lo que suena o **encolar**.

## Cerebros (LLM) para elegir

Se configuran en Ajustes, y en el chat se cambia de modelo con un menú:

| Proveedor | Para qué sirve |
|---|---|
| **Ollama** | Modelos en tu propia compu o en tu red, sin internet |
| **NVIDIA** | Modelos grandes gratis por internet |
| **DeepSeek** | `deepseek-flash`: rápido (~1 s por vuelta) y barato |
| **Google (Gemini)** | Los Gemini, incluidos los flash-lite |
| **OpenAI** | Los gpt |
| **OpenRouter** | Una sola clave para cientos de modelos, incluidos gratis |

- **Al poner la clave** de DeepSeek o Google, la lista de modelos se llena sola.
- **El campo "+"** autocompleta nombres de modelos en gris, y Tab los acepta.
- **Las claves se ven tapadas** (`sk-••••`).
- **Debajo de cada respuesta:** modelo, hora, cuánto tardó, tokens por segundo y tokens leídos → escritos ("15.240 → 824 tokens").
- **Avisos claros:** "no tenés saldo", "revisá la clave", "el reloj de la PC está mal".
- **Si el LLM falla de entrada,** busca directo en tu colección. Si se corta a mitad de camino, lo reintenta una vez.
- **"Búsqueda directa", sin LLM:** se elige en el mismo menú de modelos. Funciona como un buscador: escribís "axel" y te muestra los artistas, los discos y los temas que empiezan así ("black sab" → Black Sabbath), sin poner nada a sonar. Es instantáneo.

## Ajustes

- **Reproductor:** Winamp o Audacious, con la ruta del programa.
- **Cerebro:** la URL de Ollama, y la clave y los modelos de cada proveedor.
- **Música:**
  - **local:** la carpeta de tu música (solo discos de la compu: un CD, una unidad de red o un pendrive no se aceptan);
  - **navidrome:** la dirección y la clave, con "✓ conectado" y la × para desconectarlo.
- **Voz a texto:** whisper (acá) o Google (en la nube), los modelos de whisper, el idioma, el botón del mouse y si se manda solo.
- **Widget:** no / al fondo / arriba de todo, acostado o parado.
- **Arrancar al prender la compu:** sí o no.
- **Idioma:** español o inglés. La primera vez, el del sistema. Los textos están en `lang/es.json` y `lang/en.json`, al lado del programa: se pueden editar, y un `.json` nuevo es un idioma más.

## La ventana

- **Un solo look oscuro** con acento amarillo: letra Nunito y los datos en IBM Plex Mono. En **Windows 10 y 11** la ventana no lleva la barra de Windows: los botones de minimizar, maximizar y cerrar son del bicho, y se arrastra desde la franja de arriba (doble clic: maximiza). En XP, 7 y Linux, la barra es la del sistema. Tu mensaje va en un globo a la derecha; las respuestas, con la cara del bicho; el tema que suena se resalta en amarillo en la lista.
- **Columna flotante con dos pestañas:** "sonando" y "chats"; abajo, escanear y ajustes. El fondo de la ventana termina en un degradado amarillo suave.
- **Pestaña "chats":** el más nuevo arriba. Con el mouse encima de un chat, **fijar** (alfiler), **renombrar** o **borrar**.
- **Debajo de cada respuesta:** copiar, editar el pedido o borrarlo. **Debajo de tu pedido:** copiar y volver a mandar (⟳).
- **Scroll con la rueda y barras finas** en el chat, la columna de chats y Ajustes.
- **Texto como en un editor de verdad:**
  - seleccionar con el mouse, también a lo largo de varios mensajes;
  - doble y triple clic;
  - Ctrl+C copia texto limpio, Ctrl+A selecciona todo, Ctrl+Z deshace;
  - acentos y teclas muertas.
- **El campo para escribir** crece hacia arriba hasta 6 líneas. Enter manda y Shift+Enter hace un salto de línea.
- **Cualquier idioma:** coreano, japonés, chino y símbolos. Si la letra del bicho no tiene un carácter, lo busca en las fuentes del sistema.
- **Rápido incluso en XP:** un chat de 300 mensajes scrollea sin trabarse.

## El serial (pago único)

- **14 días de prueba con todo.** En ajustes dice cuántos días quedan.
- **Después, el serial:** se compra una vez en itch.io y se pega en ajustes (o en la pantalla que aparece cuando termina la prueba). Sin serial, el bicho no hace nada más.
- **Sin internet:** el serial se verifica en tu máquina; anda también en XP sin conexión.
- **Se pega como venga:** con o sin guiones, en minúsculas, partido en dos renglones.

## Por dentro

- **Escrito en C++**, compilado con Docker para XP (32 bits) y Linux (32 y 64). En Linux solo pide la libc y libX11, y anda desde 2014 en adelante.
- **HTTPS adentro del programa** (mbedTLS): XP habla directo con las APIs de internet, sin máquina puente.
- **Todo en un solo archivo `bicho.db`** (SQLite): la colección, las bandas, los chats y los momentos. Es portable: si puede escribir al lado del `.exe`, guarda todo ahí.
- **`bicho-cli`** para la consola: escanear, preguntarle al bicho, buscar, probar modelos, etiquetar, corregir bandas, pasar audio a texto y manejar el reproductor.
- **Listo para repartir:** un `.zip` para XP (unos 10 MB) y paquetes para Linux de 32 y 64 bits.
