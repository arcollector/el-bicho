#pragma once
// La letra del tema que suena, para el overlay del escritorio. De dónde sale, en orden:
//   1. un .lrc al lado del tema (mismo nombre),
//   2. la letra que trae el archivo (USLT en mp3, LYRICS en flac/ogg, ©lyr en m4a),
//   3. LRCLIB (lrclib.net: gratis, sin clave), por artista, tema, disco y duración.
// Se guarda como texto LRC ("[01:23.45] verso") o, si no tiene tiempos, como texto suelto.
#include <string>
#include <vector>

struct LyricLine {
  int ms = 0;        // cuándo se canta (sin tiempos: 0)
  std::string text;  // puede estar vacía (una pausa)
};

struct Lyrics {
  bool synced = false;  // las líneas tienen tiempos
  std::vector<LyricLine> lines;
  bool empty() const { return lines.empty(); }
};

// LRC (con [mm:ss.xx], varios tiempos por línea y [offset:]) o texto suelto, una línea por renglón.
// Las líneas de metadatos ([ar:], [ti:], ...) no van.
Lyrics lyrics_parse(const std::string& text);

// La línea que se está cantando en `ms`: la última que ya empezó (-1: todavía ninguna). Sin tiempos, se
// reparte el tema entero entre las líneas (`len_ms`: lo que dura; 0 = no se sabe, la primera).
int lyrics_line_at(const Lyrics& l, int ms, int len_ms);

// Del archivo: el .lrc de al lado o la letra de los tags. Vacío si no hay. `path` local (no una URL).
std::string lyrics_from_file(const std::string& path, std::string* source);

// De LRCLIB. true si contestó (aunque no la tenga: `out` vacío); false si no hubo conexión (`err`).
bool lyrics_from_lrclib(const std::string& artist, const std::string& title, const std::string& album,
                        int duration_s, std::string* out, std::string* err);
