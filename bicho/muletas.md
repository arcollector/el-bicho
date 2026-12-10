# Muletas para los modelos chicos (sacadas)

Había código para que un modelo chico no se equivocara. Con un modelo bueno estorbaba, así que se sacó. Todo está en `bicho/src/llm/brain.cpp`.

## Qué se sacó

- Los avisos de "contestaste sin usar herramientas" y "encontraste temas y no pusiste nada": cada uno costaba otra vuelta con el LLM.
- El recordatorio "para que suene, llamá a play" pegado a cada lista de temas.
- `play` y `album_info` aceptaban un nombre en vez de un id. `play` ahora acepta solo `song:<tracks.id>` y `album:<albums.id>`.
- Los argumentos mal mandados (un número o una lista donde va texto) ya no se aceptan.
- El chat anterior iba sin las búsquedas y con los `play` sin nombres. Ahora va completo: cada respuesta se guarda con sus pasos (`messages.steps`) y el modelo los vuelve a ver.
- "Lo que suena" repetido al lado de cada pedido: ya está en el prompt del sistema.
- Las reglas obvias del prompt y los consejos sobre nombres mal escritos en la descripción de `sql`.
- Las herramientas `search`, `artist_songs`, `genre_songs` y `album_info`: todo eso se hace con `sql`. Quedan `sql`, `play`, `player`, `wikipedia` y `correct_band`.

## Qué queda (sirve con cualquier modelo)

| Qué hace | Por qué queda |
|---|---|
| Si repite una llamada igual, se le devuelve lo de antes; a la segunda vez, tiene que contestar. | corta bucles |
| Si después de usar herramientas contesta vacío, una vuelta más sin herramientas. | a los que razonan se les acaban los tokens |
| Borra los `song:123` que se cuelan en la respuesta. | el usuario no tiene que ver ids |
| Saca comillas o bloque de código alrededor de la respuesta y la corta en 900 caracteres. | formato |
| Los links a bandas que no existen quedan como texto. | link roto |
| Sin LLM, búsqueda directa, solo si encontró justo eso. | es para cuando no hay LLM |
| SQL de solo lectura, 5 segundos, 200 filas. | seguridad |
| Cartel "modelo chico" para modelos de menos de 8B. | avisa al usuario, no toca al modelo |

## Cómo probar

`bicho-cli probar --key ... --modelo ... bicho/tests/conversaciones.txt` corre conversaciones reales con el chat anterior incluido y muestra qué hizo el modelo en cada paso.

Resultado del 10/12/2026:
- **Nemotron Ultra (550B):** anduvo todo.
- **Nemotron Super (120B, 12B activos):** a veces encuentra los temas y no llama a `play`, y no busca en Wikipedia.
