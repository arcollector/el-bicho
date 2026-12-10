# Para los agentes que trabajan en este repo

## Commits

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

## Compilar y probar

En Docker (imagen `bicho-build`). Antes de compilar hay que cerrar `bicho.exe`, si está abierto (`taskkill /F /IM bicho.exe`): si no, no se puede escribir el `.exe`.

```
MSYS_NO_PATHCONV=1 docker run --rm -v "$(pwd -W):/src" -w /src bicho-build sh -c "cmake --build out/linux; cmake --build out/xp"
sh tools/check_xp_imports.sh out/xp/bicho.exe out/xp/bicho-cli.exe out/xp/sqlite3.dll
HOME=/tmp out/linux/bicho-cli selftest      # la última línea tiene que ser "ok"
```

El plan y las decisiones están en `plan.md`.
