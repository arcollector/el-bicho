<p align="center">
  <img src="web/site/public/bicho.png" width="140" alt="BiCHO">
</p>

<h1 align="center">BiCHO</h1>

<p align="center">
  <b>El disquero que conoce todos los discos que se prensaron alguna vez.</b><br>
  Le pedís música como se la pedirías a un amigo y te arma la lista.
</p>

<p align="center">
  <a href="https://bicho.fm"><b>bicho.fm</b></a> ·
  <a href="https://mosquita-software.itch.io/bicho">BiCHO Desktop en itch.io</a>
</p>

---

> **"metalcore para el consultorio del dentista"** → 25 temas de bandas que no conocés, sonando ahí mismo.
>
> **"grindcore argentino de los 2000"** → lo encuentra. De verdad.
>
> **"música para cometer un asesinato"** → no. Pero si querés murder ballads y gore metal para una noche de terror, eso sí.

Hay dos bichos, y los dos están en este repo:

| | **bicho.fm** | **BiCHO Desktop** |
|---|---|---|
| Qué es | Una página: escribís, te devuelve una lista de YouTube que suena ahí mismo | Un programa: le hablás y maneja tu Winamp o tu Audacious |
| La música | 2,6 millones de discos de Discogs con sus videos | Tus MP3 y FLAC |
| Dónde | Cualquier navegador; se instala como app en el celular | Windows XP en adelante y Linux, 32 y 64 bits |
| Carpeta | [`web/`](web/) + [`bicho/src/web/`](bicho/src/web/) | [`bicho/`](bicho/) |

---

## bicho.fm

### Cómo piensa

No hay un buscador con reglas escritas a mano. Hay un LLM (DeepSeek) con herramientas, que revuelve una base propia como lo haría un disquero:

```mermaid
flowchart LR
    V["Visitante<br/><i>shoegaze japonés de los 90</i>"] --> P["Página<br/>(Svelte)"]
    P -- "POST /api/ask" --> S["bicho-web<br/>(C++)"]
    S <--> L["LLM<br/>DeepSeek"]
    L -- "songs / sql" --> D[("web.db<br/>SQLite, 3,5 GB")]
    L -- "playlist" --> S
    S -- "quita repetidos<br/>(otra vuelta del LLM)" --> P
    P --> Y["Reproductor de YouTube<br/>embebido"]
```

1. **`songs`**: trae candidatos por estilo, género, país, años o sello. Una o dos llamadas suelen alcanzar.
2. **`sql`**: SQLite de solo lectura, para lo que `songs` no puede: bandas puntuales, miembros, biografías.
3. **`playlist`**: entrega de 15 a 30 videos en orden de escucha. El server verifica que cada id haya salido de sus búsquedas (no puede inventar) y corta a dos temas por artista.
4. **Repetidos**: una segunda llamada al LLM saca el mismo tema en vivo, en demo o en otro disco.
5. **`refuse`**: si el pedido es para lastimar a alguien, odio o no es de música, se niega antes de gastar.

Mientras busca, la página va mostrando lo que hace ("buscando shoegaze de Japón entre 1990 y 1999..."), con las palabras del propio LLM. Nada de frases armadas a mano: lo que dice el bicho lo escribe el bicho, en el idioma en que le hablaron.

### La base

`web.db` sale de los volcados públicos de Discogs (CC0): masters, releases y artists.

- 2.619.228 discos; 1.492.751 con al menos un video de YouTube.
- 5,8 millones de videos distintos, 2,1 millones de ellos oficiales ("Provided to YouTube by…").
- Estilos, géneros, países, sellos, años, miembros y biografías, con índices para lo que pregunta el LLM.

```
bicho-web build discogs_YYYYMMDD_masters.xml.gz discogs_YYYYMMDD_releases.xml.gz \
                discogs_YYYYMMDD_artists.xml.gz web.db
```

### Lo que cuesta y cómo no fundirse

- Un pedido sale unos **US$ 0,008** con `deepseek-chat` y tarda entre medio minuto y un minuto y pico.
- **3 listas por IP cada 24 h.** El pedido siguiente bloquea esa IP un día. Los rechazos y los fallos no cuentan.
- **Tope de gasto por día** para toda la página (US$ 5 por defecto): si se pasa, la página dice "volvé en un rato".
- **8 listas a la vez como máximo**; la novena espera.
- El dueño (con la cookie del panel) no tiene límite.

### El panel

`/admin`, escondido detrás de `?secret=…` (sin eso da 404) y con contraseña.

- **Overview**: pedidos, éxito, plata gastada contra el tope, visitas, el embudo (abrió → pidió → se llevó una lista), de dónde vienen y en qué.
- **Requests**: cada pedido con su lista, su respuesta y la traza completa de lo que hizo el LLM (cada consulta, qué volvió, cuánto tardó). Se califican con 👍/👎; los 👎 pasan a la prueba fija.
- **Settings**: prender y apagar la página, el modelo, los precios, los límites y la **prueba fija**: corre todos los pedidos de prueba con el modelo actual y compara con la corrida anterior.

Las visitas las cuenta el server mismo: sin cookies, sin cartel de consentimiento y sin que los bloqueadores de anuncios las escondan. De cada visitante se guarda solo un hash de la IP que cambia todos los días. Los países los da Cloudflare Web Analytics.

### Piezas

| | |
|---|---|
| [`bicho/src/web/main_web.cpp`](bicho/src/web/main_web.cpp) | El server HTTP: `/api/ask` (con streaming), `/api/hi`, el panel, los límites, el log |
| [`bicho/src/web/agent.cpp`](bicho/src/web/agent.cpp) | El bucle del LLM con sus herramientas, el filtro de repetidos |
| [`web/site/`](web/site/) | La página pública (Svelte 5 + Tailwind), PWA instalable |
| [`web/admin/`](web/admin/) | El panel (Svelte 5 + Tailwind) |
| [`web/eval.txt`](web/eval.txt) | Los pedidos de la prueba fija |
| [`web/plan.md`](web/plan.md), [`web/admin.md`](web/admin.md) | Por qué es así |

---

## BiCHO Desktop

> Escribís `dame los mejores temas de As I Lay Dying` → el bicho contesta, Winamp suena, arriba dice qué está sonando → le preguntás "¿de dónde son estos?" y te contesta.

- **Corre en Windows XP.** De verdad: un `.exe` de 32 bits que solo usa funciones que XP tiene, verificado contra las DLL de una VM con XP. TLS 1.3 adentro del binario (mbedTLS), sin máquina puente.
- **Y en Linux**, 32 y 64 bits, glibc 2.17 en adelante; del sistema solo usa libc y libX11.
- **Ventana propia**, dibujada con [`gui/`](gui/): un tema oscuro con amarillo, texto seleccionable entre mensajes, markup en las respuestas.
- **Lee tu colección** (MP3, FLAC) y la cruza con Discogs para saber qué es cada cosa.
- **El LLM que quieras**: Ollama local, NVIDIA, DeepSeek, OpenRouter.

Detalles en [`bicho/plan.md`](bicho/plan.md) y [`bicho/features.md`](bicho/features.md).

---

## El repo

| Carpeta | Qué es |
|---|---|
| [`gui/`](gui/) | Submódulo: la librería de widgets propia (`gui.dll` / `libgui.so`), en su propio repo, [shittyware/gui](https://github.com/shittyware/gui) (MIT). Lienzo, fuentes, texto, campos, botones, Tab. No sabe nada del bicho ([README](gui/README.md)). |
| [`bicho/`](bicho/) | El bicho de escritorio y el server de bicho.fm (`bicho/src/web/`), que comparten el JSON, el SQLite, el HTTPS y el cliente del LLM. |
| [`web/`](web/) | El frente de bicho.fm: la página, el panel y la prueba fija. |

`gui/` nunca usa nada de `bicho/`.

Como `gui/` es un submódulo, el repo se clona con `git clone --recursive` (o, ya clonado, `git submodule update --init`). Los cambios a la gui se hacen en su repo; después, en este, `git -C gui pull` y commit de `gui`.

En la raíz:

- `CMakeLists.txt`: compila todo junto.
- `build.sh`: compila y prueba dentro de Docker.
- `docker/`: la imagen de compilación (`bicho-build`).
- `cmake/`: el toolchain de Windows XP (MinGW i686).
- `AGENT.md`: reglas para los agentes (commits, cómo compilar).
- `TODO.md`: lo que falta.
- `out/` y `trash/` (compilados, claves, volcados) no van al repo.

## Compilar

Solo hace falta Docker. Desde la raíz:

```
./build.sh xp          # BiCHO Desktop para Windows XP: out/xp
./build.sh linux       # BiCHO Desktop para Linux (desarrollo): out/linux
./build.sh dist-linux  # Linux para entregar, 32 y 64 bits: out/dist
./build.sh test        # autotests del bicho
./build.sh demo        # catálogo de widgets: out/xp/gui-demo.exe y out/linux/gui-demo (con gui-demo-fonts/ al lado)

./build.sh web         # el server de bicho.fm: out/linux/bicho-web
./build.sh front       # la página y el panel: web/public
```

### Probar bicho.fm en tu máquina

```
export DEEPSEEK_KEY=...          # o la clave en bicho.ini
export BICHO_ADMIN_PASS=...      # contraseña del panel
export BICHO_ADMIN_SECRET=...    # el ?secret= del panel

out/linux/bicho-web serve --db web.db --public web/public --log web-log.db --tests web/eval.txt
```

Y abrí http://localhost:8080. Sin servidor: `bicho-web ask "doom para un martes de lluvia"`.

### Ponerlo en un servidor

Así está bicho.fm: un VPS con Ubuntu 24.04 (1 CPU, 2 GB de RAM alcanzan).

- **Caddy** adelante, con HTTPS de Let's Encrypt automático, pasando todo a `127.0.0.1:8080` (con `flush_interval -1`, para que el streaming llegue al momento).
- **`bicho-web serve`** como servicio de systemd, con su propio usuario, `ProtectSystem=strict` y escritura solo en `/var/lib/bicho`.
- **Las claves** en `/etc/bicho/env` (solo root y el servicio pueden leerlo): `DEEPSEEK_KEY`, `BICHO_ADMIN_PASS`, `BICHO_ADMIN_SECRET`. Nunca en el código.
- **`web.db`** se arma en tu máquina y se sube. Es más rápido que bajar 11 GB de volcados en el servidor.

Para actualizar: subir `out/linux/bicho-web` y `web/public/`, y `systemctl restart bicho-web`. El log, los límites y los ajustes viven en `web-log.db` y sobreviven a los reinicios.

---

<p align="center"><sub>Código cerrado. Los datos de Discogs son CC0.</sub></p>
