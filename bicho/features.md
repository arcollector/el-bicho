# El Bicho Musical: todo lo que hace

Un DJ con el que charlás, adentro de tu reproductor. Le pedís música como a un amigo ("dame grindcore!!!", "algo argentino", "¿de dónde son estos?") y él busca en tu colección, la pone en Winamp o Audacious y te contesta.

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
- **Si no lo tenés**, te lo dice y te da links para buscarlo en **YouTube Music · Spotify · YouTube**.
- **Solo hace música:** si le pedís otra cosa (código, la tarea), te lo dice con onda y vuelve a la música.
- **Varios chats pensando a la vez**, cada uno con su pedido.
- **Lo que escribís se usa tal cual:** el título del chat es tu pedido sin tocar, y al modelo le llega tu texto como lo escribiste.

## Momentos: "esta parte está buenísima"

- Mientras suena algo, decile **"esta parte está buenísima"**, **"acá suena suburban train"** o **"acordate de esta parte"**: guarda qué tema era, en qué segundo iba y lo que dijiste.
- Después pedile **"poneme la parte buena del mix de Tiësto"** y lo pone **desde ese minuto**. Ideal para mixes de dos horas.
- Podés guardar muchos momentos del mismo tema. Si hay varios que sirven, te los lista con su minuto y lo que dijiste, y te pregunta cuál.
- Los momentos siguen guardados aunque vuelvas a escanear.

## Corregir tu colección charlando

- **"Esta banda es power metal"** o **"son de Rosario"**: lo guarda tal cual lo decís, sin discutir, y no se vuelve a pisar.
- Con el panel de una banda abierto, "esta banda" es esa.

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

## La barra de reproducción

- Qué suena (artista — tema, como dicen los tags), el tiempo y un **CD** que gira mientras suena y se queda quieto en pausa.
- Los títulos largos pasan en **carrusel**.
- **Anterior, play, pausa, siguiente** y **volumen**.
- **La pausa no te hace perder el lugar:** en Winamp, apretar play estando en pausa sigue desde donde estaba, en vez de arrancar el tema de cero.
- Funciona con **Winamp** (XP y Windows) y **Audacious** (Linux).

## Listas en el chat

- Cada respuesta con música muestra la lista de temas.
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
- **Sin ningún LLM** también anda: busca "artista tema" o "artista disco" a lo bruto.

## Ajustes

- **Reproductor:** Winamp o Audacious, con la ruta del programa.
- **Cerebro:** la URL de Ollama, y la clave y los modelos de cada proveedor.
- **Fuente:** las carpetas de tu música.
- **Arrancar al prender la compu:** sí o no.
- **Idioma:** español o inglés. La primera vez, el del sistema. Los textos están en `idiomas/es.json` y `idiomas/en.json`, al lado del programa: se pueden editar, y un `.json` nuevo es un idioma más.

## La ventana

- **Un solo look oscuro** con acento amarillo: letra Nunito y los datos en IBM Plex Mono. La barra de título de Windows queda oscura. Tu mensaje va en un globo a la derecha; las respuestas, con la cara del bicho; el tema que suena se resalta en amarillo en la lista.
- **Chats en la columna izquierda:** el más nuevo arriba. Con el botón ⋮ de cada chat, **pinnear** (alfiler), **renombrar** o **borrar**.
- **Scroll con la rueda y barras finas** en el chat, la columna de chats y Ajustes.
- **Texto como en un editor de verdad:**
  - seleccionar con el mouse, también a lo largo de varios mensajes;
  - doble y triple clic;
  - Ctrl+C copia texto limpio, Ctrl+A selecciona todo, Ctrl+Z deshace;
  - acentos y teclas muertas.
- **El campo para escribir** crece hacia arriba hasta 6 líneas. Enter manda y Shift+Enter hace un salto de línea.
- **Cualquier idioma:** coreano, japonés, chino y símbolos. Si la letra del bicho no tiene un carácter, lo busca en las fuentes del sistema.
- **Rápido incluso en XP:** un chat de 300 mensajes scrollea sin trabarse.

## Por dentro

- **Escrito en C++**, compilado con Docker para XP (32 bits) y Linux (32 y 64). En Linux solo pide la libc y libX11, y anda desde 2014 en adelante.
- **HTTPS adentro del programa** (mbedTLS): XP habla directo con las APIs de internet, sin máquina puente.
- **Todo en un solo archivo `bicho.db`** (SQLite): la colección, las bandas, los chats y los momentos. Es portable: si puede escribir al lado del `.exe`, guarda todo ahí.
- **`bicho-cli`** para la consola: escanear, preguntarle al bicho, probar modelos, etiquetar, corregir bandas y manejar el reproductor.
