# Plan: partir main_gui.cpp y main_cli.cpp

Hoy:

| Archivo | Líneas | Qué tiene |
|---|---|---|
| `src/app/main_gui.cpp` | 4655 | casi todo es **una sola clase**, `App` (líneas 224 a 4614): 164 métodos y más de 100 campos |
| `src/app/main_cli.cpp` | 2368 | 25 comandos, los tests (`selftest_scan` solo ya son 700 líneas) y `render-mock` |

La regla de todo el plan: **el programa hace exactamente lo mismo**. No se arregla ni se mejora nada en el camino. Cada paso es un commit chico que compila y pasa las pruebas. Si un paso rompe algo, se vuelve atrás ese commit y listo.

Lo que se escriba nuevo va en inglés (nombres, archivos y comentarios). Los comentarios en castellano de las partes que se mueven se traducen al moverlas.

---

## Paso 0: la red de seguridad (antes de tocar nada)

Sin esto no se refactoriza. Hoy las imágenes de `tests/golden/` existen, pero nadie las compara solas.

1. **`bicho/tools/test_golden.sh`:** corre `bicho-cli render-mock` para cada pantalla (`chat0`–`chat3`, `chats`, `selector`, `voice`, `thinking`, `widget`, `widget-v`, `scan`, `settings`, `serial`), en inglés y en castellano. Compara cada imagen con la de `tests/golden/` píxel por píxel y falla si cambió una sola.
   - Primero se generan las goldens que falten con el código de hoy y se commitean.
2. **`./build.sh check`:** un solo comando que hace todo lo que hay que pasar después de cada paso.
   - compilar `xp`, `linux` y `dist-linux`;
   - `selftest` y `bench`;
   - `test_golden.sh`;
   - `check_xp_imports.sh`, que avisa si se coló una función que XP no tiene;
   - `check_glibc.sh`.
3. **Prueba a mano en la VM de XP,** una sola vez al final de cada fase y no en cada paso: abrir, escanear, pedir una lista, que suene en Winamp, que se vea la letra y el widget.

---

## Fase 1: `main_cli.cpp` (la fácil, para calentar)

Las funciones ya están separadas: solo hay que moverlas de archivo. No cambia ninguna lógica.

| Archivo nuevo | Lo que se lleva |
|---|---|
| `src/app/cli/tests_scan.cpp` | `selftest_scan` y sus ayudantes (`expect_folder`, `find_album`, `run_scan`, `load_albums`, `gzip_stored`, `guess_str`) |
| `src/app/cli/tests.cpp` | `selftest`, `bench`, `expect` y `g_fails` |
| `src/app/cli/render.cpp` | `render_mock`, `render_widget`, `write_png` |
| `src/app/cli/library_cmds.cpp` | `scan`, `stats`, `browse`, `search`, `bands`, `fix`, `cover`, `tag`, `discogs` |
| `src/app/cli/player_cmds.cpp` | `now`, `control`, `play_at`, `cli_player` |
| `src/app/cli/llm_cmds.cpp` | `models`, `ask`, `try`, `chats`, `ping_llm`, `cli_llm` |
| `src/app/cli/remote_cmds.cpp` | `jellyfin`, `navidrome` |
| `src/app/cli/voice_cmds.cpp` | `stt`, `voice`, `gen_sample` |
| `src/app/cli/args.h/.cpp` | `take_opt`, `take_flag`, `arg_db` |
| `src/app/main_cli.cpp` | solo `usage()` y `main()`: la tabla de comandos, unas 100 líneas |

Se mueve un archivo por commit, y después de cada uno se corre `./build.sh check`.

---

## Fase 2: `main_gui.cpp`, sacar lo que no es de `App`

Antes de partir la clase, lo que está afuera:

- `program_exists`, `now_ms`, `backup_stamp`, `ini_ok`, `copy_over`, `backup_folders`, `backup_data`, `RestoreWin` y `check_data` van a `src/app/gui/data_backup.cpp`. Es todo lo del backup de `bicho.db` y `bicho.ini` al abrir.

---

## Fase 3: `main_gui.cpp`, partir la clase `App` por temas

Se parte en dos tiempos, para que nada cambie de comportamiento.

**3a. La misma clase en varios archivos.** `App` se declara en `src/app/gui/app.h`, y sus métodos se reparten en varios `.cpp`, todos de la misma clase. Es lo más seguro: no cambia ninguna llamada ni ningún campo, solo dónde está escrito cada método.

| Archivo | Métodos |
|---|---|
| `gui/app.cpp` | `init`, `start_background`, `on_event`, `on_paint`, `timer`, `timer_ms`, `place`/`save_place` |
| `gui/input.cpp` | mouse, teclado y foco: `mouse_*`, `wheel`, `drag_to`, `key`, `key_to_field`, `input_char`, `paste`, `set_hover`, `set_focus`, `update_cursor`… |
| `gui/clicks.cpp` | `click` (280 líneas), hoy un `if` gigante por zona. Se parte en `click_chat`, `click_settings`, `click_player`… según el rango de `Z_` |
| `gui/chat.cpp` | `send_prompt`, `finish_brain`, `msg_action`, `chat_action`, `open_chat`, `history`, `update_hint`, `load_chat_list`… |
| `gui/playback.cpp` | `now_playing`, `play_tracks`, `seek_*`, `set_volume`, `relist_without`, `remove_from_player`, `added_to_playing` |
| `gui/band_panel.cpp` | `start_wiki`, `finish_wiki`, `open_album`, `album_click`, `band_click`, `band_view`, `band_tracks` |
| `gui/settings.cpp` | `commit_field` (130 líneas), `save_config`, `load_config_into_ui`, `validate_*`, `set_language` |
| `gui/models.cpp` | todo lo de proveedores y modelos: `refresh_models`, `*_model_menu`, `net_*`, `add_model`, `start_llm_check`… |
| `gui/scan.cpp` | `start_scan`, `scan_progress`, `maybe_tag`, `tag_progress`, `start_remote_sync`, lo de Navidrome |
| `gui/voice.cpp` | micrófono, grabar y pasar a texto, descargar los modelos de voz, `duck`/`unduck` |
| `gui/lyrics.cpp` | `lyrics_*`, `apply_lyrics`, `commit_lyrics_number` |
| `gui/widget.cpp` | `widget_*`, `apply_widget` |
| `gui/license.cpp` | `trial_*`, `refresh_serial`, `activate_serial` |
| `main_gui.cpp` | solo `run()`, unas 50 líneas |

Ningún archivo debería pasar de unas 600 líneas.

**3b. Sacar el estado de cada tema a su propio `struct`** (solo donde sirve). Los temas que tienen su grupo de campos propio se vuelven una clase chica, con sus datos adentro, que `App` tiene como miembro:

- **`LyricsController`:** los 12 campos `lyr_*` y los métodos `lyrics_*`. Es el más claro, y conviene empezar por acá.
- **`VoiceController`:** `mic_`, `stt_`, `hot_recording_`, `mic_held_`, `ducked_from_`, `dl_`, `voice_err_`.
- **`ModelsController`:** `net_err_`, `remote_`, `fill_`, `suggestion_`, `ollama_models_`, `check_`, `check_pending_`.
- **`License`:** `locked_`, `trial_seen_`, `serial_checked_`.

Lo que toca todo, como `data_`, `chats_` y `lib_`, se queda en `App`. Partir eso no vale el riesgo.

---

## Orden y tamaño

| Fase | Commits | Riesgo |
|---|---|---|
| 0. Red de seguridad | 2–3 | ninguno, no toca el programa |
| 1. `main_cli.cpp` | ~10 | muy bajo, solo se mueven funciones |
| 2. backup fuera de `App` | 1 | muy bajo |
| 3a. `App` en varios archivos | ~14 | bajo: misma clase, mismos campos |
| 3b. controladores | 4, uno por tema | medio: acá sí cambian llamadas |

Se puede parar después de cualquier fase y el código queda mejor que antes. Con 0 a 3a ya se resuelve el 90 % del problema: ningún archivo gigante. La 3b es opcional.

## Lo que este plan NO hace

- No cambia cómo se ve ni cómo anda nada.
- No toca `ui/`, `scan/`, `llm/`, `play/` ni `web/`.
- No reescribe la lógica de clics ni de teclas: solo la reparte.
- No mezcla arreglos de bugs. Si aparece uno en el camino, se anota y se arregla en un commit aparte.
