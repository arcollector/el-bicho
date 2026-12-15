#pragma once
// Un servidor de música con la API de Subsonic / OpenSubsonic (Navidrome, Gonic, Airsonic...): entrar con
// una clave de API (la extensión apiKeyAuthentication), cuánto tiene, buscar temas, bajar el catálogo
// entero al índice (sync) y el link de cada tema. El bicho no toca nada: le pasa esos links a Winamp.
#include <atomic>
#include <functional>
#include <string>
#include <vector>

class Db;

struct SubSong {
  std::string id, title, artist, album, suffix, path;
  int year = 0, duration_s = 0, track = 0;
};

class Subsonic {
 public:
  // `url`: "http://localhost:4533". false si no contesta o la clave no sirve.
  bool connect(const std::string& url, const std::string& api_key, std::string* err);
  std::string server;  // "navidrome 0.65.0"
  bool open_subsonic = false;

  bool stats(int* songs, int* artists, bool* scanning, std::string* err);
  bool search(const std::string& text, int limit, std::vector<SubSong>* out, std::string* err);
  // El link para escucharlo. `mp3_kbps` > 0: que el servidor lo pase a MP3 (para reproductores que no
  // toman FLAC por la red).
  std::string stream_url(const std::string& id, int mp3_kbps = 0) const;

  // Baja todos los discos y temas al índice como albums.root = "subsonic:<url>" (scan/remote.h) y saca
  // los que el servidor ya no tiene. `if_changed`: no hace nada si el servidor no escaneó desde la última
  // vez (meta "subsonic_scan:<url>"). `album` se llama con cada disco guardado ("Nasum — Shift (2004)").
  struct SyncResult {
    bool skipped = false;   // sin cambios desde la última vez
    int albums = 0, tracks = 0, removed = 0;
  };
  bool sync(Db& db, bool if_changed, const std::atomic<bool>& cancel,
            const std::function<void(int done, int total, const std::string& album)>& album, SyncResult* out,
            std::string* err);

 private:
  bool call(const std::string& method, const std::string& params, std::string* body, std::string* err);
  std::string url_, key_;
};
