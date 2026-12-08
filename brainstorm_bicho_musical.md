# El Bicho Musical: brainstorming

> Un LLM (local o externo) que conoce **tu** colección de música, te entiende cuando le hablás como a un amigo y le pasa lo elegido a Winamp.
>
> "Hoy quiero grindcore" → busca en tu disco → arma la playlist → Winamp suena.

---

## 1. La idea en una línea

El LLM ya sabe un montón de música, pero no sabe qué tenés en el disco. El programa lee tu disco, el LLM pone el conocimiento y Winamp reproduce.

| Pieza | Qué hace | Piensa |
|---|---|---|
| **Los ojos** (escáner) | Recorre carpetas, lee nombres, tags, `.nfo`, `.m3u` y tapas. Arma un índice propio. | No |
| **El cerebro** (LLM) | Entiende el pedido, cruza con lo que sabe de música y elige temas del índice. | Sí |
| **La boca** (Winamp) | Reproduce. Nada más. | No |
| **La memoria** | Qué pusiste, qué salteaste, qué te gustó, correcciones tuyas. | Aprende |

- **Sin Plex, Jellyfin ni Navidrome.** (Son programas para armar tu "Spotify casero"; casi todos los proyectos parecidos los necesitan. Este no.)
- **Sin la Media Library de Winamp**, que es una basura. El bicho tiene su propio índice.

---

## 2. Ejemplos de pedidos (casos de uso reales)

### "Quiero metalcore para romper las paredes, dame los mejores temas de As I Lay Dying"
- **Artista:** As I Lay Dying (manda el artista; el género es contexto)
- **"Los mejores":** una selección, no todo. Se arma con:
  - lo que sabe el LLM (clásicos: 94 Hours, Confined, Nothing Left, Through Struggle, The Sound of Truth...)
  - tu historial (lo que más ponés)
  - opcional: popularidad externa (Last.fm) para desempatar
- **"Romper paredes":** energía al palo, sin intros lentas ni temas melódicos
- **Extra:** te avisa qué te falta ("no tenés The Powerless Rise, así que Parallels no") y cómo seguir cuando se termina la banda ("¿sigo con Killswitch Engage o Unearth?")

### "Hoy está lloviendo, dame temas tristes"
- Es un **estado de ánimo**, no un género.
- "Triste" se busca **dentro de tu palo**: doom, post-metal, Katatonia, Paradise Lost, Agalloch, depressive black... Nada de baladas pop que ni tenés.
- Distinguir **temas** tristes, no solo bandas (el tema lento en medio de un disco a las patadas).
- ¿Hundirse o que te levanten? Puede preguntar, o arrancar triste e ir subiendo.
- **Idea:** el bicho puede saber el clima y la hora solo ("está lloviendo, ¿te tiro algo de Katatonia?").

### "Che, alto tema, ¿de dónde son estos forros?" (mientras suena Icon of Evil)
- El bicho **ya sabe qué está sonando** (se lo pregunta a Winamp o lee el título de la ventana).
- Responde origen, año y disco. Ej.: Icon of Evil es una banda polaca de death metal de Wrocław, formada en 2011, que antes se llamaba Evil.
- **Lección:** buscar a ciegas en internet falla. "Colossus" devolvió como cinco bandas distintas con ese nombre. Con el archivo, el bicho sabe artista + disco + año y no se confunde.
- Más preguntas: "¿qué más tienen?", "¿tengo algo parecido?" (ej.: Vader o Decapitated, también polacos), "contame algo de ellos".

### "Poneme Terror Rises de los Screams of Windows Son"
- La banda es **The Screams Of Widow's Son**. Por una letra, internet no encuentra nada.
- El `.nfo` del disco lo resolvió al toque: death metal, *Perverse Violence*, 2024, FLAC, 15 temas, 45:53. "Terror Rises" es el tema 13.
- **Lecciones:**
  1. Vas a escribir mal los nombres → **búsqueda difusa** contra la lista finita de bandas que tenés.
  2. **Tu disco sabe más que internet** en bandas under. El `.nfo` es la mejor fuente.
  3. **La tapa también es info** (un LLM con visión la puede "leer").
  4. Si no sabe nada, **"ni idea" honesto**, nunca inventar que son noruegos de 1994. Preguntar y anotar lo que le cuentes.

### Pedidos raros para probar los límites (pendiente)
- "Algo que suene a sótano húmedo"
- "Lo que escuchaba en 2008"
- "Lo que no escucho hace años"
- "Arrancá tranqui y terminá en blast beats" (curva de energía)
- "Algo para laburar, nada con voces"

---

## 3. El usuario: colección enorme, local y under

Miles de discos en el disco rígido, más una pila de DVDs.

### Lo que el bicho puede aprovechar de las carpetas
Cuando la música está bien organizada, cada disco ya trae mucha información:

```
Artista-Disco-FUENTE-AÑO/
  00-artista-disco.nfo   <- género, sello, tracklist, info
  00-artista-disco.m3u   <- playlist ya armada para Winamp
  01-artista-tema.mp3
  ...
```

- El **nombre de la carpeta** ya puede traer artista, disco, fuente (CD/WEB/VINYL) y año.
- El **`.nfo`**, si está, trae género, duración y tracklist, y a veces más.
- El **`.m3u`**, si está, ya viene armado.
- Si no hay nada de eso, quedan los **tags** y el **nombre de los archivos**.

### El problema real: el volumen
Miles de discos que nunca escuchaste. Lo que el bicho tiene que hacer:
- **Filtrar lo nuevo:** "¿qué entró esta semana que sea grind o death?"
- **Excavar:** "sorprendeme con algo que nunca puse"
- **Opinar:** "¿esto vale la pena?" (qué es la banda antes de perder tiempo)
- **Resumen del mes:** "tirame lo mejor de lo que agregué este mes"
- **Detectar repetidos:** el mismo disco en dos versiones distintas (CD y WEB, MP3 y FLAC)
- **Esconder lo que no te interesa:** que no aparezca nada fuera de tu palo

### Catálogo de DVDs (offline)
Como WhereIsIt o Cathy en los 2000:
- Metés el DVD, lo lee en segundos (carpetas + `.nfo`) y lo guarda como "DVD #347".
- Numerás el DVD y anotás dónde está guardado.
- "Quiero grind sueco del 2006" → "Tenés tres discos, están en el DVD #212, caja verde."
- **Rescate:** qué DVDs tienen cosas que valen la pena copiar al disco **antes de que se pudran**, porque los DVDs grabados viejos se mueren.
- **Mapa del tesoro y estadísticas:** cuántos discos, géneros y años tenés. El museo personal.

---

## 4. Winamp: se deja manejar desde afuera

Desde la línea de comandos:

| Acción | Comando |
|---|---|
| Reproducir un archivo (reemplaza la lista) | `winamp.exe "C:\ruta\tema.mp3"` |
| Encolar archivo o carpeta | `winamp.exe /ADD "C:\ruta\tema.mp3"` |
| Reproducir una playlist | `winamp.exe "C:\ruta\lista.m3u"` |
| Play / Pausa / Stop / Siguiente / Anterior | `/PLAY` `/PAUSE` `/STOP` `/NEXT` `/PREV` |

- **Qué está sonando ahora:** Winamp tiene una interfaz para que otros programas le pregunten cosas (`wa_ipc.h`), y además pone el tema en el título de la ventana.
- Flujo: el bicho arma un `.m3u` → se lo tira a Winamp → suena con tu skin y tu ecualizador de siempre.

---

## 4b. Requisito: tiene que correr en Windows XP y en Linux

**Obligatorio:** el bicho funciona en **Windows XP** y en **Linux**.

### Windows XP
- **Lenguaje:** la mayoría de los lenguajes modernos ya no corren en XP. Hay que elegir uno con versiones que todavía funcionen ahí (por ejemplo, Python 3.4 fue la última versión oficial para XP) o algo compilado y liviano (C, C++, Go viejo, Free Pascal/Lazarus).
- **LLM local en XP: prácticamente imposible.** Ollama, LM Studio y llama.cpp modernos no corren en XP, y una máquina de esa época no tiene RAM para un modelo. En XP el bicho habla con un **LLM externo** o con un **LLM local que corre en otra máquina de la red** (por ejemplo, una PC con Linux).
- **Internet desde XP:** XP no maneja bien los certificados y cifrados HTTPS actuales, así que conectarse directo a las APIs de los LLM puede fallar. Opciones: llevar las librerías de cifrado incluidas en el programa, o pasar por la otra máquina de la red que hace de puente.
- **Winamp:** en XP corre perfecto (es su casa).

### Linux
- **Winamp no existe nativo.** Opciones:
  - **Audacious**: acepta skins clásicas de Winamp, se maneja por línea de comandos (`audacious lista.m3u`, `audacious -e` para encolar) y te dice qué está sonando.
  - **Winamp con Wine**: funciona, pero es más frágil.
  - Otros: mpv, XMMS, DeaDBeeF.
- **LLM local:** en Linux sí corre Ollama o llama.cpp sin problemas (con una máquina que tenga RAM suficiente).
- **Rutas:** `/home/vos/musica/...` en vez de `C:\Musica\...`. Las playlists `.m3u` tienen que generarse con la ruta y el formato de cada sistema.

### Cómo encaja todo
- El bicho habla con el reproductor a través de un **"adaptador"**: uno para Winamp (XP) y otro para Audacious (Linux). El resto del programa es igual en los dos.
- Una idea linda: **la PC con Linux hace de cerebro** (corre el LLM local y guarda el índice) y **la XP es la terminal con Winamp** que le pregunta. Así la XP no hace nada pesado.

---

## 5. Lo que ya existe (y por qué igual hay hueco)

### Proyectos parecidos
| Proyecto | Qué hace | Problema para vos |
|---|---|---|
| **MediaSage** | Playlists con LLM a partir de lenguaje natural | Necesita Plex |
| **PlexMix** | Playlists por mood, LLM local u externo, curva de energía | Necesita Plex |
| **AudioMuse-AI** | Análisis sónico + chat para playlists | Necesita Jellyfin, Navidrome, etc. |
| **Plugin Volumio** | Prompt → LLM → biblioteca local → reproduce | Necesita Volumio |
| **navidrome-mcp / Selecta** | El LLM maneja tu biblioteca con herramientas | Necesita Navidrome / Apple Music |
| **playlist-mcp-server** | Escanea archivos sueltos y arma `.m3u` por mood | Muy básico, depende de los tags |

### Los grandes
- **Apple Music:** Playlist Playground (iOS 26.4). Describís un mood y te arma 25 temas.
- **ChatGPT + Spotify** (desde octubre 2025): le pedís playlists y controla Spotify.
- **Spotify y YouTube Music:** playlists con IA propias.

**Todos lo hacen para su catálogo, no para tus archivos.** Su negocio es el abono mensual; una colección local no les deja nada. Y medio under ni está en Spotify.

### El hueco
1. Funciona **directo sobre la carpeta**, sin servidor.
2. El LLM **sabe más que tus tags**: que Napalm Death es grind aunque diga "Unknown".
3. Te dice **qué te falta** y **cómo seguir**.
4. **Personalidad y nicho:** distingue grind, powerviolence y goregrind. Nada de "chill evening playlist".
5. Pensado para el que tiene **20 años de MP3/FLAC en el disco** y usa **Winamp**.

*(Ojo: fueron unas pocas búsquedas, no una investigación a fondo. Puede haber algo chico en GitHub.)*

---

## 6. Personalidad

- Habla con onda: "Uh, tenés 3 discos de Nasum y nunca le diste play a Shift, arrancamos por ahí".
- Modos posibles: **disquero snob** que te bardea los gustos o **amigo que recomienda**.
- Entiende que hablás puteando, con contexto ("está lloviendo", "para romper paredes") y sin géneros técnicos. Las puteadas pueden subir la intensidad de la respuesta.
- Lo valioso no es el buscador, es **traducir cómo habla una persona a qué música poner**.

---

## 7. Decisiones abiertas

- **LLM local u externo:**
  - Local (Ollama, LM Studio): privado, gratis, offline, pero sabe menos de bandas under.
  - Externo: sabe mucho más, cuesta plata y manda tu lista de bandas afuera.
  - Híbrido: el grande etiqueta la biblioteca una vez y el local atiende los pedidos del día a día.
- **Búsqueda en internet:** solo para bandas que el LLM no conoce, y lo que aprende queda guardado. No en cada pedido.
- **Interfaz:** terminal, ventanita con chat, bot de Telegram (manejar la PC desde el celu) o voz.
- **Análisis de audio** (tempo, tonalidad) para el mood fino, o identificar archivos sin tags (AcoustID/MusicBrainz). Esto es para más adelante.

### Riesgos
- **Alucinaciones:** el LLM dice que una banda es grind cuando es deathcore → hay que poder corregirlo y que aprenda.
- **Bibliotecas enormes:** no entran en un prompt → índice pre-etiquetado, hecho una sola vez.
- **Nombres mal escritos:** búsqueda difusa sí o sí.

---

## 8. ¿Se puede vender?

- Ya hay cosas gratis parecidas (open source).
- Nicho chico pero fanático: gente con colecciones locales grandes, Windows, Winamp y música under.

**Modelos posibles:**
1. Gratis + open source + donaciones (Ko-fi, Patreon, **cafecito.app**). Lo más realista.
2. Base gratis + versión "pro" (DVDs, estadísticas, voz, personalidades).
3. Pago único barato, estilo shareware (USD 10-15).

**Costos:** con LLM local, cero. Con externo, cada usuario pone su clave y paga su consumo. Sin servidores que te fundan.

**Conclusión:** la idea nació para **vos**, no para vender. El problema existe y nadie te lo va a resolver. Si después le sirve a otros, mejor.

---

## 9. Próximo paso: la versión fea mínima

Solo esto:

1. **Escanear** carpetas → leer nombre de carpeta + `.nfo` + tags → índice propio.
2. **LLM** traduce "dame grindcore" → elige temas del índice.
3. **Armar `.m3u`** → `winamp.exe lista.m3u` en XP, `audacious lista.m3u` en Linux.
4. **Probarlo en las dos** desde el día uno: Windows XP y Linux.

Y después:
1. Usarlo **un mes** con la colección real y anotar qué molesta.
2. Pasárselo a un par de amigos metaleros.
3. Si lo usan sin que los obligues, recién ahí pensar en cobrar.

**Para después (no en la versión fea):** "¿de dónde son?", catálogo de DVDs, clima, memoria de lo que salteás, personalidades, voz, detector de repetidos, resumen del mes.
