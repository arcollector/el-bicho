#pragma once
// Tags de un archivo de audio con TagLib. Tolerante: un archivo roto devuelve ok = false, nunca se cae.
#include <string>

struct FileTags {
  bool ok = false;
  std::string title, artist, album_artist, album, genre, label;
  int year = 0, track = 0, disc = 0, duration_s = 0;
};

FileTags read_tags(const std::string& path_utf8);

// Lyrics3v2: un bloque viejo de mp3 que va justo antes del ID3v1, con campos "extendidos" sin el
// límite de 30 letras del ID3v1 (ETT título, EAR artista, EAL disco). Winamp los lee; TagLib no.
// `block` va desde "LYRICSBEGIN" hasta antes del tamaño. Cada campo reemplaza al del tag si ese está
// vacío o es el comienzo del extendido (el ID3v1 cortado en 30 letras).
void apply_lyrics3(const std::string& block, FileTags& t);

// Extensiones que el escáner considera audio.
bool is_audio_file(const std::string& name);
// "flac", "mp3"... en minúsculas, o "" si no es audio.
std::string audio_format(const std::string& name);
