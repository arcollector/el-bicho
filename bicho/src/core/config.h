#pragma once
// La configuración de la máquina, guardada en bicho.ini (ver data_dir()).
#include <string>
#include <vector>

#include "core/ini.h"

enum PlayerKind { PLAYER_WINAMP = 0, PLAYER_AUDACIOUS = 1 };

// Los proveedores se configuran a la vez; el modelo se elige al lado del prompt.
//   [ollama] url = http://localhost:11434
//   [nvidia] key = nvapi-...
//   [nvidia] modelos = nvidia/nemotron-3.5-lightning-30b-a3b; nvidia/nemotron-3.5-bolt-e4b
//   [deepseek] key = sk-...
//   [deepseek] modelos = deepseek-flash; deepseek-v4-pro
//   [google] key = AQ.... (o AIza...)
//   [google] modelos = gemini-3.1-flash-lite; gemini-3.5-flash
//   [openai] key = sk-...
//   [openai] modelos = gpt-5.4-mini
//   [openrouter] key = sk-or-v1-...
//   [openrouter] modelos = nvidia/nemotron-3.5-lightning:free
//   [llm] modelo = ollama:qwen3-4b:latest   (o nvidia:meta/..., deepseek:..., google:..., openai:..., openrouter:...; vacío = automático)
// Los bicho.ini viejos ([llm] modo / host / key) se leen y se pasan al formato nuevo al guardar.
struct Config {
  int scan_mode = 1;            // 0 = todo el hdd, 1 = la carpeta de "folder:"
  std::string folder;           // última carpeta escaneada a mano
  std::string lang;             // [general] idioma = es | en | ... (vacío = el del sistema)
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
  std::string llm_choice;       // "ollama:<modelo>" | "nvidia:<modelo>" | "deepseek:<modelo>" | "google:<modelo>" | "openai:<modelo>" | "openrouter:<modelo>" | ""
  std::vector<std::string> roots;

  // Lee el archivo. Si no existe deja los valores por defecto y devuelve true.
  bool load(const std::string& path);
  bool save() const;
  const std::string& path() const { return path_; }

 private:
  std::string path_;
  mutable Ini ini_;  // se conserva lo que el usuario escribió a mano
};

// Ruta por defecto del reproductor en este sistema (busca winamp.exe en Archivos de programa).
std::string default_player_path(int player);
// "nvapi-abcd...wxyz" → "nvapi-••••••••••••" (en pantalla la clave va tapada entera, salvo el prefijo).
std::string mask_key(const std::string& key);
// "C:\Musica; D:\Flac_Under" ↔ lista.
std::vector<std::string> parse_roots(const std::string& s);
std::string join_roots(const std::vector<std::string>& roots);
