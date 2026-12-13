# Para los agentes que trabajan en este repo

Es un monorepo: cada carpeta de la raíz es un proyecto.

| Carpeta | Qué es |
|---|---|
| `gui/` | Los widgets: lienzo, fuentes, texto, imágenes, campo de texto, botones, pestañas, barra de progreso, zonas clickeables. Es una librería compartida (`gui.dll` / `libgui.so`) y no sabe nada del bicho. Los colores le llegan en un `Theme`, las fuentes en `TextStyle` y los íconos como códigos de carácter. La idea es reusarla en otros programas. Headers en `gui/include/gui/`. |
| `bicho/` | El Bicho Musical: el programa, sus assets, tests, herramientas y `plan.md` (el plan y las decisiones). |

En la raíz quedan las cosas de todos: `CMakeLists.txt` (compila los dos proyectos), `build.sh`, `docker/` (la imagen de compilación) y `cmake/` (el toolchain de XP).

`gui/` nunca incluye nada de `bicho/`. El bicho usa `gui` como cualquier otro programa.

## Commits

- Se commitea al terminar cada cosa, aunque después vengan más cambios. Push solo si se pide.
- Cada commit lleva su tag de git con el número de versión (la cantidad de commits): `git tag $(git rev-list --count HEAD)`.
- Autor: Claude.

  ```
  git -c user.name=Claude -c user.email=noreply@anthropic.com commit
  ```

- El mensaje, en castellano, termina con:

  ```
  Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>
  ```

- `trash/` nunca va al repo. Ahí están la clave de NVIDIA (`trash/.env`), los volcados de Discogs, ISOs y otras cosas grandes. Lo mismo `out/` (los compilados y `bicho.db`).
- Repo: `git@github.com:arcollector/el-bicho.git` (rama `main`).

## Versiones

Nada de X.Y.Z. La versión es el número de commits más cuándo se compiló: `22 (2026-12-10 14:07 UTC)`, con `+` después del número si se compiló con cambios sin commitear. La arma `bicho/cmake/version_run.cmake` en cada compilación. Se ve en `bicho-cli --version`, arriba a la derecha de ajustes y en las propiedades de `bicho.exe`.

## Compilar y probar

En Docker (imagen `bicho-build`), desde la raíz. Antes de compilar hay que cerrar `bicho.exe`, si está abierto (`taskkill /F /IM bicho.exe`): si no, no se puede escribir el `.exe`.

```
MSYS_NO_PATHCONV=1 docker run --rm -v "$(pwd -W):/src" -w /src bicho-build sh -c "cmake --build out/linux; cmake --build out/xp"
sh bicho/tools/check_xp_imports.sh out/xp/bicho.exe out/xp/bicho-cli.exe out/xp/gui.dll out/xp/sqlite3.dll
HOME=/tmp out/linux/bicho-cli selftest      # la última línea tiene que ser "ok"
```

O `./build.sh` (ver las opciones adentro). `gui` también se compila sola: `cmake -S gui -B out/gui`.

Todo lo compilado queda junto en `out/xp` y `out/linux` (los intermedios de cada proyecto, en `_gui` y `_bicho`). Los .exe van con dos DLL al lado: `gui.dll` y `sqlite3.dll`; en Linux, `libgui.so` y `libsqlite3.so`.

Voz a texto: `bicho-whisper` (whisper.cpp, en `bicho/voice/`) es un programa aparte, en dos variantes (AVX2 y SSE 4.2). Se compila con `./build.sh voice` y queda al lado de `bicho.exe` / `bicho`; en Windows es de 64 bits (con el MinGW x86_64 de hilos POSIX, `cmake/mingw-x86_64.cmake`). No cambia seguido: el comando de arriba no lo recompila. Probarlo sin micrófono: `bicho-cli voice get small` y `bicho-cli voice archivo.wav [modelo [idioma]]`.
