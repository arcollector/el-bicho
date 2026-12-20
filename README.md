# Monorepo

Dos proyectos, cada uno en su carpeta:

| Carpeta | Qué es | Leer |
|---|---|---|
| [`gui/`](gui/) | Librería de widgets propia (`gui.dll` / `libgui.so`): lienzo, fuentes, texto, campo de texto, botones, pestañas, barra de progreso. No sabe nada del bicho. | [gui/README.md](gui/README.md) |
| [`bicho/`](bicho/) | **BiCHO**: asistente de música con LLM para Windows XP y Linux, de código cerrado y con seriales. | [bicho/plan.md](bicho/plan.md) |

`gui/` nunca usa nada de `bicho/`. El bicho usa `gui` como cualquier otro programa.

## En la raíz

- `CMakeLists.txt`: compila los dos proyectos juntos.
- `build.sh`: compila y prueba dentro de Docker.
- `docker/`: la imagen de compilación (`bicho-build`).
- `cmake/`: el toolchain de Windows XP (MinGW i686).
- `AGENT.md`: reglas para los agentes (commits, cómo compilar).
- `TODO.md`: lo que falta hacer, de los dos proyectos.
- `out/`: lo compilado. No va al repo.
- `trash/`: claves, volcados de Discogs, ISOs. No va al repo.

## Compilar

Hace falta Docker. Desde la raíz:

```
./build.sh xp          # Windows XP: out/xp
./build.sh linux       # Linux (desarrollo): out/linux
./build.sh dist-linux  # Linux para entregar, 32 y 64 bits: out/dist
./build.sh test        # autotests del bicho
./build.sh demo        # el catálogo de los widgets: out/xp/gui-demo.exe y out/linux/gui-demo
```

Todo lo compilado queda junto en `out/xp` y `out/linux`: los programas con sus DLL al lado (`gui.dll` y `sqlite3.dll`; en Linux, `libgui.so` y `libsqlite3.so`). Los intermedios de cada proyecto van en `out/*/_gui` y `out/*/_bicho`.
