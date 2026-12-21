# Plan: el bicho web

Decidido el 2026-12-20. Es una página donde cualquiera escribe "haceme música de mierda de los 90" y el bicho le devuelve una **lista de YouTube**. Por detrás hay un LLM (DeepSeek) que consulta una base propia armada con Discogs y MusicBrainz. Es también la **vidriera del bicho de escritorio**.

**La idea en una línea:** pedile lo que Spotify y YouTube no te muestran.

---

## Por qué así

- **Spotify y Apple Music quedan afuera.** Spotify prohíbe cobrar, prohíbe asistentes con IA que lo manejen y prohíbe pasarle sus datos a una IA. Además, una app nueva tiene como máximo 6 usuarios ([términos](https://developer.spotify.com/terms), diciembre de 2026). Apple prohíbe cobrar el acceso a Apple Music, aunque sea de forma indirecta. En las dos, el usuario tiene que pagar.
- **Con YouTube no hace falta pedir permiso.** La página no reproduce nada: arma un link `youtube.com/watch_videos?video_ids=id1,id2,...` (hasta 50 temas) y la lista suena en YouTube. No se usa la API de YouTube, así que no hay límite de búsquedas.
- **Los ids de los videos ya están en Discogs.** Medido el 2026-12-20 con `discogs_20261201_masters.xml.gz`:
  - 2.619.228 discos; 1.492.751 tienen al menos un video (57 %).
  - 6.501.090 videos, 5.876.624 distintos.
  - 2.106.887 son grabaciones oficiales ("Provided to YouTube by…").
- **Los datos se pueden usar, también para cobrar:** los volcados de Discogs y MusicBrainz son CC0.
- **Ya te ganaron en parte.** YouTube Music tiene "AI Playlist" desde febrero de 2026, pero solo para Premium y solo en el celular. Hay webs como Smart YouTube Playlist Generator y FreeYourMusic. Ninguna tiene una base como esta. Lo que puede ser tuyo es **lo raro**: lo under, lo viejo, el disco que nadie conoce, para cualquiera, sin Premium.

## Lo que no se hace hasta que haya gente

Cuentas, créditos, cobro, app de celular, Spotify y Apple. Primero hay que ver si alguien la usa y vuelve.

---

## Etapa 0: medir antes de construir

- [x] Cuántos discos de Discogs tienen video de YouTube (arriba).
- [ ] **Qué video es qué tema.** Los videos van por disco, cada uno con su título y su duración. Hay que medir en cuántos casos el título y la duración alcanzan para saber qué tema es, y en cuántos queda en duda.
- [ ] **Cuánto suma el volcado de releases** (~10 GB): videos y la lista de temas de cada disco, que el de masters no trae.
- [ ] **Prueba con 30 pedidos reales**, desde los fáciles ("Metallica de los 80") hasta los raros ("goregrind checo"): en cuántos sale una lista de 15 temas o más.

**Sigue si:** la mayoría de los pedidos da una lista larga y con sentido.

## Etapa 1: la base

- [ ] Un `bicho-cli` que arme `web.db` (SQLite) a partir del volcado. Reusa el lector de Discogs de la fase 7.
  - Tablas: artistas, discos (año, géneros, estilos), temas, videos (id, título, duración, si es oficial).
- [ ] Índices para lo que va a preguntar el LLM: por estilo, por año, por artista.
- [ ] Después: MusicBrainz, para el país, los miembros y las relaciones entre bandas. No es necesario para la primera versión.

## Etapa 2: el server

Todo en C++, como el bicho: ya están el JSON, el SQLite, el cliente HTTPS y el bucle del LLM con herramientas.

- [ ] **Un server HTTP mínimo** con un solo pedido: `POST /api/ask` con el texto → la lista (artista, tema, id del video). Lo de afuera (HTTPS, certificados) lo hace Caddy adelante.
- [ ] **El LLM:** el bucle de `brain.cpp` con la herramienta `sql` sobre `web.db`, en solo lectura. Le habla a DeepSeek. Todo lo que va al LLM, en inglés. Lo que contesta, en el idioma del pedido, escrito por el LLM, sin frases armadas a mano.
- [ ] **Topes para que no salga caro:**
  - N pedidos por día por IP;
  - un tope de gasto por día para toda la página: si se pasa, avisa "volvé mañana".
- [ ] **Cada pedido y su respuesta se guardan** con la fecha, sin IP ni nada de quién lo hizo, para ver qué piden y qué sale mal.

## Etapa 3: la página

Una sola página, liviana, sin cuenta.

- [ ] El campo para escribir y la lista que vuelve, con el título, el artista y el año de cada tema.
- [ ] Un botón grande, **"abrir en YouTube"**, con el link `watch_videos`.
- [ ] Un link para compartir esa lista (`/l/abc123`) y una imagen de la lista para mandar o subir a redes.
- [ ] Abajo, discreto: "¿tenés tu música en la compu? El bicho de escritorio hace esto con tu colección y Winamp", con el link a itch.io.
- [ ] El look del bicho: oscuro con amarillo, Nunito y Plex Mono.

## Etapa 4: salir

- [ ] Un server barato: un VPS de 1 o 2 núcleos alcanza.
- [ ] Dominio, aviso de privacidad (qué se guarda: el pedido, sin datos de quién), y textos legales mínimos.
- [ ] Mostrarla donde la gente busca lo raro: grupos chicos de Discord, Telegram o foros de un género (goregrind, crust, black metal, cumbia vieja…). Una invitación, no una publicidad: "hice esto, pedile algo raro". Reddit no.
- [ ] El bicho de escritorio pasa a ser gratis: se saca la prueba de 14 días y en itch.io queda en "pagá lo que quieras".

## Etapa 5: ver si sirve (4 semanas)

Solo números totales, sin espiar a nadie:

- pedidos por día;
- cuántos aprietan "abrir en YouTube";
- cuántas listas se comparten;
- cuánto cuesta el LLM por día;
- qué pedidos salen mal (para arreglar la base o el prompt).

**Sigue si:** hay gente que vuelve y comparte. **Si no:** se cambia algo y se prueba de nuevo, o se deja ahí. Solo se habrá gastado el server.

## Etapa 6: cobrar (solo si la etapa 5 sale bien)

- [ ] Cuentas y **créditos**: algunos pedidos gratis por día; después, la suscripción mensual con margen sobre el costo del LLM.
- [ ] El cobro con Paddle o Lemon Squeezy, que se encargan de los impuestos de cada país.
- [ ] Links a Spotify y Apple Music por tema, sin usar sus APIs, con song.link o la búsqueda de iTunes. Y quizás el programa de afiliados de Apple Music. Las reglas de cada uno hay que confirmarlas antes.

---

## Riesgos

| Riesgo | Qué hacer |
|---|---|
| Nadie la ve | Es el riesgo más grande. Por eso se sale chico y rápido, y se muestra donde está el público de lo raro. |
| YouTube cambia o saca `watch_videos` | Plan B: el reproductor de YouTube para páginas web, adentro de la página, tema por tema. |
| Videos borrados o bloqueados en algún país | Se prefiere el oficial ("Provided to YouTube"). Si hay varios, va el siguiente. |
| El LLM cuesta más de lo pensado | Topes por IP y por día; respuestas guardadas para pedidos repetidos. |
| Las listas salen iguales a las de YouTube | Entonces no sirve. El prompt y la base tienen que empujar a lo que la gente no conoce. |
| Abuso (bots) | Tope por IP y, si hace falta, una prueba simple antes de pedir. |
