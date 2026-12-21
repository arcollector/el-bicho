#pragma once
// La configuración de la máquina, guardada en bicho.ini (ver data_dir()).
#include <cstdint>
#include <string>
#include <vector>

#include "core/ini.h"

enum PlayerKind { PLAYER_WINAMP = 0, PLAYER_AUDACIOUS = 1 };

// Los proveedores se configuran a la vez; el modelo se elige al lado del prompt.
//   [ollama] url = http://localhost:11434
//   [nvidia] key = nvapi-...
//   [nvidia] models = nvidia/nemotron-3.5-lightning-30b-a3b; nvidia/nemotron-3.5-bolt-e4b
//   [deepseek] key = sk-...
//   [deepseek] models = deepseek-flash; deepseek-v4-pro
//   [google] key = AQ.... (o AIza...)
//   [google] models = gemini-3.1-flash-lite; gemini-3.5-flash
//   [openai] key = sk-...
//   [openai] models = gpt-5.4-mini
//   [openrouter] key = sk-or-v1-...
//   [openrouter] models = nvidia/nemotron-3.5-lightning:free
//   [llm] model = ollama:qwen3-4b:latest   (o nvidia:meta/..., deepseek:..., google:..., openai:..., openrouter:...; vacío = automático)
//   [general] scan = all | folder, folder = ..., language = es | en (vacío = el del sistema)
//   [player] use = winamp | audacious, winamp = ruta, audacious = ruta
//   [library] roots = C:\Musica; D:\Flac
//   [navidrome] url = http://localhost:4533, key = ... (la clave de API de OpenSubsonic)
//   [network] ca_file = cacert.pem (opcional: otra lista de CA raíz)
// Los bicho.ini viejos (claves en español, o [llm] modo / host / key) se leen y se pasan al formato nuevo al guardar.
struct Config {
  int scan_mode = 1;            // 0 = todo el hdd, 1 = la carpeta de "folder:"
  std::string folder;           // última carpeta escaneada a mano
  std::string lang;             // [general] language = es | en | ... (vacío = el del sistema)
  int player = 0;               // PlayerKind
  std::string player_path[2];   // una ruta por reproductor
  std::string ollama_url;
  std::string nvidia_key;
  std::vector<std::string> nvidia_models;
  std::string deepseek_key;
  std::vector<std::string> deepseek_models;
  std::string google_key;
  std::vector<std::string> google_models;
  std::string openai_key;
  std::vector<std::string> openai_models;
  std::string openrouter_key;
  std::vector<std::string> openrouter_models;
  std::string tag_choice;       // [tagging] model: con qué modelo se etiquetan las bandas (vacío = el del chat)
  std::string llm_choice;       // "ollama:<modelo>" | "nvidia:<modelo>" | "deepseek:<modelo>" | "google:<modelo>" | "openai:<modelo>" | "openrouter:<modelo>" | ""
  std::vector<std::string> roots;
  std::string navidrome_url;    // un servidor Subsonic / OpenSubsonic: sus discos entran al índice
  std::string navidrome_key;
  std::string ca_file;          // [network] ca_file: otra lista de CA raíz para HTTPS (vacío = la de adentro)
  bool keep_alive = false;      // [network] keep_alive: reusar la conexión al LLM entre pedidos (feature flag, apagado)
  bool wave = true;             // [window] wave: el avance del tema en barritas (0 = la barra lisa)
  bool start_minimized = false; // [window] start_minimized: abrir la ventana minimizada
  std::string voice_engine = "local";  // [voice] engine: local (whisper, en esta máquina) | google (Gemini, en la nube)
  std::string voice_model;      // [voice] model: el modelo de voz a texto que se usa ("small"; vacío = ninguno)
  std::string voice_lang;       // [voice] language: en qué idioma se habla ("es", "en"; vacío = automático)
  std::string voice_button = "back";  // [voice] button: back | forward | middle | none: mantener apretado para hablar
  bool voice_send = true;       // [voice] send = 1: lo dicho con ese botón se manda solo
  bool voice_hold = true;       // [voice] hold = 1: el micrófono del chat graba mientras está apretado
  // [widget] show: off | desktop (al fondo) | top (arriba de todo); x, y: dónde quedó (sin x: abajo a la derecha).
  std::string widget_show = "off";
  bool widget_vertical = false;  // [widget] orientation = vertical: parado, 60 x 540 (si no, acostado)
  int widget_x = 0, widget_y = 0;
  bool widget_pos = false;
  // [lyrics] show = 1: la letra del tema arriba de todo en el escritorio; position: left | top | right | bottom
  // (centrada en ese borde); size: el tamaño de la letra; width, height: la caja.
  bool lyrics_show = false;
  std::string lyrics_pos = "bottom";
  int lyrics_size = 32, lyrics_w = 900, lyrics_h = 160;
  // [window] x, y, width, height, maximized: dónde quedó la ventana al cerrar (width 0 = centrada).
  int win_x = 0, win_y = 0, win_w = 0, win_h = 0;
  bool win_max = false;
  // [license] serial: el que compró en itch.io; since: el primer arranque (segundos desde 1970), para la prueba.
  // seen: la fecha más nueva que vio el bicho (si el reloj vuelve para atrás, la prueba no regala días).
  std::string serial;
  int64_t trial_since = 0, trial_seen = 0;

  // Lee el archivo. Si no existe deja los valores por defecto y devuelve true.
  bool load(const std::string& path);
  bool save() const;
  const std::string& path() const { return path_; }
  // Tenía claves viejas (en español, o de antes): conviene guardarlo para pasarlo al formato nuevo.
  bool old_format() const { return old_format_; }

 private:
  std::string path_;
  mutable Ini ini_;  // se conserva lo que el usuario escribió a mano
  bool old_format_ = false;
};

// Ruta por defecto del reproductor en este sistema (busca winamp.exe en Archivos de programa).
std::string default_player_path(int player);
// "nvapi-abcd...wxyz" → "nvapi-••••••••••••" (en pantalla la clave va tapada entera, salvo el prefijo).
std::string mask_key(const std::string& key);
// "C:\Musica; D:\Flac_Under" ↔ lista.
std::vector<std::string> parse_roots(const std::string& s);
std::string join_roots(const std::vector<std::string>& roots);
