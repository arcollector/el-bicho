#pragma once
// Un servidor de música con la API de Subsonic / OpenSubsonic (Navidrome, Gonic, Airsonic...), prueba de
// concepto: entrar con una clave de API (la extensión apiKeyAuthentication), cuánto tiene, buscar temas y
// el link de cada uno para escucharlo. El bicho no toca nada: le pasa esos links a Winamp en la lista.
#include <string>
#include <vector>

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

 private:
  bool call(const std::string& method, const std::string& params, std::string* body, std::string* err);
  std::string url_, key_;
};
