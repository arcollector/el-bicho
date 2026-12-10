#pragma once
// Tags de un archivo de audio con TagLib. Tolerante: un archivo roto devuelve ok = false, nunca se cae.
#include <string>

struct FileTags {
  bool ok = false;
  std::string title, artist, album_artist, album, genre, label;
  int year = 0, track = 0, disc = 0, duration_s = 0;
};

FileTags read_tags(const std::string& path_utf8);

// Extensiones que el escáner considera audio.
bool is_audio_file(const std::string& name);
// "flac", "mp3"... en minúsculas, o "" si no es audio.
std::string audio_format(const std::string& name);
