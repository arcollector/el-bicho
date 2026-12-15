#pragma once
// Jellyfin como fuente y reproductor (prueba de concepto): entrar con usuario y contraseña, ver los
// reproductores conectados (sesiones) y qué suena en cada uno, buscar temas y mandarle a un
// reproductor que toque una lista o un comando (pausa, siguiente...). Jellyfin no recibe archivos:
// recibe sus propios códigos de tema (Id).
#include <cstdint>
#include <string>
#include <vector>

struct JfItem {
  std::string id, name, artist, album, path;
  int64_t ticks = 0;  // duración (1 tick = 100 ns)
};

struct JfSession {
  std::string id, client, device, user;
  bool remote = false;     // se lo puede manejar desde afuera
  bool has_item = false;   // está tocando algo
  JfItem now;
  int64_t pos_ticks = 0;
  bool paused = false;
  int volume = -1;
};

class Jellyfin {
 public:
  // `url`: "http://localhost:8096". Entra con usuario y contraseña; guarda el token.
  bool login(const std::string& url, const std::string& user, const std::string& pass, std::string* err);
  // Con una clave de API (Panel → Claves API): no es de ningún usuario, así que se usa el primero.
  bool use_key(const std::string& url, const std::string& key, std::string* err);
  std::string server_name;

  bool counts(int* songs, int* albums, int* artists, std::string* err);
  bool sessions(std::vector<JfSession>* out, std::string* err);
  bool search(const std::string& text, int limit, std::vector<JfItem>* out, std::string* err);
  // play_command: "PlayNow" (reemplaza) o "PlayLast" (encola).
  bool play(const std::string& session, const std::vector<std::string>& ids, const std::string& play_command,
            std::string* err);
  // "Pause", "Unpause", "PlayPause", "NextTrack", "PreviousTrack", "Stop".
  bool command(const std::string& session, const std::string& cmd, std::string* err);
  bool set_volume(const std::string& session, int pct, std::string* err);

 private:
  bool call(const std::string& method, const std::string& path, const std::string& body, std::string* out,
            std::string* err);
  std::string url_, token_, user_id_;
};
