#pragma once
// La configuración de la máquina, guardada en bicho.ini (ver data_dir()).
#include <string>
#include <vector>

#include "core/ini.h"

enum PlayerKind { PLAYER_WINAMP = 0, PLAYER_AUDACIOUS = 1 };
enum LlmMode { LLM_LOCAL = 0, LLM_EXTERNAL = 1 };

struct Config {
  bool dark = false;
  int scan_mode = 1;            // 0 = todo el hdd, 1 = la carpeta de "folder:"
  std::string folder;           // última carpeta escaneada a mano
  int player = 0;               // PlayerKind
  std::string player_path[2];   // una ruta por reproductor
  int llm = LLM_LOCAL;          // LlmMode
  std::string llm_host;         // local / red: http://192.168.1.40:11434
  std::string llm_key;          // externo: la clave
  std::string llm_model;        // [llm] modelo = ... (opcional; solo a mano en el ini)
  std::vector<std::string> roots;

  // Lee el archivo. Si no existe deja los valores por defecto y devuelve true.
  bool load(const std::string& path);
  bool save() const;
  const std::string& path() const { return path_; }

  // Lo que se muestra en el campo "host / key:" según el modo.
  std::string& llm_value() { return llm == LLM_LOCAL ? llm_host : llm_key; }

 private:
  std::string path_;
  mutable Ini ini_;  // se conserva lo que el usuario escribió a mano
};

// Ruta por defecto del reproductor en este sistema (busca winamp.exe en Archivos de programa).
std::string default_player_path(int player);
// "sk-or-v1-abcd...wxyz" → "••••••••••wxyz" (en pantalla la clave va tapada).
std::string mask_key(const std::string& key);
// "C:\Musica; D:\Flac_Under" ↔ lista.
std::vector<std::string> parse_roots(const std::string& s);
std::string join_roots(const std::vector<std::string>& roots);
