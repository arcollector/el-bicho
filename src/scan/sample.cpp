#include "scan/sample.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "os/fs.h"

namespace {

void be32(std::string& s, uint32_t v) {
  for (int i = 3; i >= 0; --i) s += (char)((v >> (8 * i)) & 0xFF);
}
void le32(std::string& s, uint32_t v) {
  for (int i = 0; i < 4; ++i) s += (char)((v >> (8 * i)) & 0xFF);
}
// Tamaño "synchsafe" de ID3v2 (7 bits por byte).
void synchsafe(std::string& s, uint32_t v) {
  for (int i = 3; i >= 0; --i) s += (char)((v >> (7 * i)) & 0x7F);
}

struct Tags {
  std::string title, artist, album, year, genre, track;
};

// ID3v2.3 con textos en UTF-16 (lo que escribe casi todo en Windows) + frames MPEG de silencio.
std::string make_mp3(const Tags& t, int seconds) {
  std::string frames;
  auto frame = [&](const char* id, const std::string& utf8) {
    if (utf8.empty()) return;
    // UTF-8 → UTF-16LE con BOM (encoding 1).
    std::string body("\x01\xFF\xFE", 3);
    for (size_t i = 0; i < utf8.size();) {
      unsigned char c = (unsigned char)utf8[i];
      uint32_t cp;
      int n = c < 0x80 ? 0 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
      cp = n == 0 ? c : c & (0x3F >> n);
      ++i;
      for (int k = 0; k < n && i < utf8.size(); ++k) cp = (cp << 6) | ((unsigned char)utf8[i++] & 0x3F);
      body += (char)(cp & 0xFF);
      body += (char)(cp >> 8);
    }
    frames += id;
    be32(frames, (uint32_t)body.size());
    frames += std::string("\0\0", 2);
    frames += body;
  };
  frame("TIT2", t.title);
  frame("TPE1", t.artist);
  frame("TALB", t.album);
  frame("TYER", t.year);
  frame("TCON", t.genre);
  frame("TRCK", t.track);
  std::string out = "ID3";
  out += std::string("\x03\x00\x00", 3);
  synchsafe(out, (uint32_t)frames.size());
  out += frames;
  // MPEG-1 Layer III, 128 kbps, 44.1 kHz, sin padding: 417 bytes y 1152 muestras por frame.
  int n = seconds * 44100 / 1152;
  std::string fr("\xFF\xFB\x90\x64", 4);
  fr.resize(417, '\0');
  for (int i = 0; i < n; ++i) out += fr;
  return out;
}

uint8_t crc8(const std::string& s, size_t from) {
  uint8_t c = 0;
  for (size_t i = from; i < s.size(); ++i) {
    c ^= (uint8_t)s[i];
    for (int k = 0; k < 8; ++k) c = (uint8_t)(c & 0x80 ? (c << 1) ^ 0x07 : c << 1);
  }
  return c;
}

uint16_t crc16(const std::string& s, size_t from) {
  uint16_t c = 0;
  for (size_t i = from; i < s.size(); ++i) {
    c ^= (uint16_t)((uint8_t)s[i] << 8);
    for (int k = 0; k < 8; ++k) c = (uint16_t)(c & 0x8000 ? (c << 1) ^ 0x8005 : c << 1);
  }
  return c;
}

// Número de frame en el "UTF-8" de FLAC (hasta 36 bits; acá alcanza con el UTF-8 normal).
void flac_utf8(std::string& s, uint32_t v) {
  if (v < 0x80) {
    s += (char)v;
  } else if (v < 0x800) {
    s += (char)(0xC0 | (v >> 6));
    s += (char)(0x80 | (v & 0x3F));
  } else {
    s += (char)(0xE0 | (v >> 12));
    s += (char)(0x80 | ((v >> 6) & 0x3F));
    s += (char)(0x80 | (v & 0x3F));
  }
}

uint32_t crc32(const std::string& s, size_t from) {
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = from; i < s.size(); ++i) {
    c ^= (uint8_t)s[i];
    for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
  }
  return ~c;
}

// Tapa de muestra: PNG de size×size con un degradé de dos colores. Deflate sin comprimir
// (bloques "stored"), que alcanza para unos pocos KB y no necesita zlib.
std::string make_png(int size, uint32_t from, uint32_t to) {
  std::string raw;
  for (int y = 0; y < size; ++y) {
    raw += '\0';  // filtro: ninguno
    for (int x = 0; x < size; ++x) {
      int k = (x + y) * 255 / (2 * size - 2);
      for (int ch = 16; ch >= 0; ch -= 8) {
        int a = (from >> ch) & 0xFF, b = (to >> ch) & 0xFF;
        raw += (char)(a + (b - a) * k / 255);
      }
    }
  }
  std::string z = "\x78\x01";
  for (size_t off = 0; off < raw.size() || off == 0; off += 65535) {
    size_t n = std::min<size_t>(65535, raw.size() - off);
    z += (char)(off + n >= raw.size() ? 1 : 0);
    z += (char)(n & 0xFF);
    z += (char)(n >> 8);
    z += (char)(~n & 0xFF);
    z += (char)((~n >> 8) & 0xFF);
    z += raw.substr(off, n);
  }
  uint32_t a = 1, b = 0;
  for (unsigned char c : raw) {
    a = (a + c) % 65521;
    b = (b + a) % 65521;
  }
  be32(z, (b << 16) | a);
  std::string png = "\x89PNG\r\n\x1A\n";
  auto chunk = [&](const char* type, const std::string& data) {
    be32(png, (uint32_t)data.size());
    size_t start = png.size();
    png += type;
    png += data;
    be32(png, crc32(png, start));
  };
  std::string ihdr;
  be32(ihdr, (uint32_t)size);
  be32(ihdr, (uint32_t)size);
  ihdr += std::string("\x08\x02\x00\x00\x00", 5);  // 8 bits, RGB
  chunk("IHDR", ihdr);
  chunk("IDAT", z);
  chunk("IEND", "");
  return png;
}

// FLAC de silencio que se puede reproducir: STREAMINFO + VORBIS_COMMENT (+ PICTURE) + frames de
// 4096 muestras con subframes CONSTANT (dos bytes por canal), así pesa ~14 bytes por frame.
std::string make_flac(const Tags& t, int seconds, const std::string& png = "") {
  const uint32_t kBlock = 4096;
  uint32_t frames = (uint32_t)(((uint64_t)seconds * 44100 + kBlock - 1) / kBlock);
  std::string out = "fLaC";
  std::string si;
  si += std::string("\x10\x00\x10\x00", 4);        // bloque mín/máx 4096
  si += std::string("\x00\x00\x00\x00\x00\x00", 6);  // tamaño de frame desconocido
  uint64_t samples = (uint64_t)frames * kBlock;
  // 20 bits de frecuencia, 3 de canales-1, 5 de bits-1, 36 de muestras.
  uint64_t packed = ((uint64_t)44100 << 44) | ((uint64_t)1 << 41) | ((uint64_t)15 << 36) | samples;
  for (int i = 7; i >= 0; --i) si += (char)((packed >> (8 * i)) & 0xFF);
  si += std::string(16, '\0');  // MD5
  out += '\x00';
  out += (char)0;
  out += (char)0;
  out += (char)si.size();
  out += si;
  std::string vc;
  std::string vendor = "bicho";
  le32(vc, (uint32_t)vendor.size());
  vc += vendor;
  std::vector<std::string> c;
  if (!t.title.empty()) c.push_back("TITLE=" + t.title);
  if (!t.artist.empty()) c.push_back("ARTIST=" + t.artist);
  if (!t.album.empty()) c.push_back("ALBUM=" + t.album);
  if (!t.year.empty()) c.push_back("DATE=" + t.year);
  if (!t.genre.empty()) c.push_back("GENRE=" + t.genre);
  if (!t.track.empty()) c.push_back("TRACKNUMBER=" + t.track);
  le32(vc, (uint32_t)c.size());
  for (const std::string& s : c) {
    le32(vc, (uint32_t)s.size());
    vc += s;
  }
  auto block = [&](int type, bool last, const std::string& data) {
    out += (char)((last ? 0x80 : 0) | type);
    out += (char)((data.size() >> 16) & 0xFF);
    out += (char)((data.size() >> 8) & 0xFF);
    out += (char)(data.size() & 0xFF);
    out += data;
  };
  block(4, png.empty(), vc);
  if (!png.empty()) {
    std::string pic;
    be32(pic, 3);  // tapa (front cover)
    be32(pic, 9);
    pic += "image/png";
    be32(pic, 0);  // sin descripción
    for (int i = 0; i < 4; ++i) be32(pic, 0);  // ancho, alto, bits, colores: opcionales
    be32(pic, (uint32_t)png.size());
    pic += png;
    block(6, true, pic);
  }
  for (uint32_t f = 0; f < frames; ++f) {
    size_t start = out.size();
    out += (char)0xFF;
    out += (char)0xF8;          // sincronismo, tamaño de bloque fijo
    out += (char)0xC9;          // bloque 4096, 44,1 kHz
    out += (char)0x18;          // 2 canales independientes, 16 bits
    flac_utf8(out, f);
    out += (char)crc8(out, start);
    for (int ch = 0; ch < 2; ++ch) out += std::string(3, (char)0);  // subframe CONSTANT, valor 0
    uint16_t c = crc16(out, start);
    out += (char)(c >> 8);
    out += (char)(c & 0xFF);
  }
  return out;
}

// .nfo de escena en cp437: marcos con bytes 0xC9 0xCD 0xBB 0xBA, bloques 0xDB 0xB1.
std::string make_nfo() {
  std::string n;
  n += "\xDB\xDB\xB1\xB1\xB0\xB0  E N T i T L E  \xB0\xB0\xB1\xB1\xDB\xDB\r\n";
  n += "\xC9\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xBB\r\n";
  n += "\xBA  Artist....: The Screams Of Widow's Son          \xBA\r\n";
  n += "\xBA  Title.....: Perverse Violence                  \xBA\r\n";
  n += "\xBA  Genre.....: Death Metal                        \xBA\r\n";
  n += "\xBA  Label.....: Self-Released     Source...: WEB   \xBA\r\n";
  n += "\xBA  Rel. Date.: 2024-03-15                         \xBA\r\n";
  n += "\xC8\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xBC\r\n";
  n += "\r\n   Tracklist:\r\n\r\n";
  n += "   01. Perverse Violence ............. 3:41\r\n";
  n += "   02. Terror Rises .................. 4:02\r\n";
  n += "   03. Ca\xA4" "da Libre ................... 2:58\r\n";  // ñ en cp437
  n += "\r\n   Notes: grabado en Rosario \xA4 C\xA2rdoba\r\n";
  return n;
}

bool put(const std::string& path, const std::string& data, std::string* err) {
  if (!make_dirs(path_parent(path)) || !write_file_atomic(path, data)) {
    if (err) *err = "no pude escribir " + path;
    return false;
  }
  return true;
}

}  // namespace

bool make_sample_collection(const std::string& dir, std::string* err) {
  struct Album {
    const char* folder;
    const char* ext;
    Tags album;
    std::vector<std::string> titles;
    bool tags = true;
  };
  std::string ay = "\xC3\xBA";  // ú
  std::vector<Album> albums = {
      {"Metalcore/As_I_Lay_Dying-Shadows_Are_Security-2005-RNS", "flac",
       {"", "As I Lay Dying", "Shadows Are Security", "2005", "Metalcore", ""},
       {"Meaning in Tragedy", "Confined", "Losing Sight", "The Darkest Nights"}},
      {"Grind/Nasum/Shift (2004)", "mp3",
       {"", "Nasum", "Shift", "2004", "Grindcore", ""},
       {"Particles", "Wrath", "Fear of the Future"}},
      {"Death/The_Screams_Of_Widows_Son-Perverse_Violence-WEB-2024-ENTiTLE", "flac",
       {"", "", "", "", "", ""},
       {"Perverse Violence", "Terror Rises", "Ca\xC3\xB1" "da Libre"}, false},
      {"Death/Icon_Of_Evil-Locust_Worship-2CD-2011-GRP", "mp3",
       {"", "Icon of Evil", "Locust Worship", "2011", "Death Metal", ""},
       {"Locust", "Worship"}},
      {"\xC3\x91u/Canci\xC3\xB3n de cuna (1999)", "mp3",
       {"", "\xC3\x91u", "Canci\xC3\xB3n de cuna", "1999", "Rock", ""},
       {"Ma\xC3\xB1" "ana", "Coraz\xC3\xB3n", "Ra" + ay + "l"}},
  };
  for (const Album& a : albums) {
    std::string base = join_path(dir, a.folder);
    bool two_cd = std::string(a.folder).find("2CD") != std::string::npos;
    for (int cd = 1; cd <= (two_cd ? 2 : 1); ++cd) {
      std::string sub = two_cd ? join_path(base, "CD" + std::to_string(cd)) : base;
      for (size_t i = 0; i < a.titles.size(); ++i) {
        Tags t = a.album;
        if (a.tags) {
          t.title = a.titles[i];
          t.track = std::to_string(i + 1);
        }
        char num[16];
        std::snprintf(num, sizeof num, "%02d", (int)i + 1);
        std::string fname = std::string(num) + "-" + a.titles[i] + "." + a.ext;
        if (std::string(a.folder).find("Screams") != std::string::npos) {
          // Nombre de escena: 01-the_screams_of_widows_son-perverse_violence.flac
          std::string ti = a.titles[i];
          for (char& c : ti) c = c == ' ' ? '_' : (char)std::tolower((unsigned char)c);
          fname = std::string(num) + "-the_screams_of_widows_son-" + ti + "." + a.ext;
        }
        // Screams no tiene tapa en la carpeta: va adentro de cada FLAC (como bajado de la web).
        bool screams = std::string(a.folder).find("Screams") != std::string::npos;
        std::string data = std::string(a.ext) == "flac"
                               ? make_flac(t, 180 + (int)i * 10, screams ? make_png(64, 0x5A0F0F, 0x0B0B0B) : "")
                               : make_mp3(t, 3);
        if (!put(join_path(sub, fname), data, err)) return false;
      }
    }
  }
  // As I Lay Dying: tapa con nombre de escena y una contratapa que no hay que elegir.
  std::string aild = "Metalcore/As_I_Lay_Dying-Shadows_Are_Security-2005-RNS/";
  if (!put(join_path(dir, aild + "00-as_i_lay_dying-shadows_are_security-2005.png"), make_png(32, 0x1E5AC8, 0x1E5AC8), err) ||
      !put(join_path(dir, aild + "00-as_i_lay_dying-shadows_are_security-2005-back.png"), make_png(32, 0xC81E1E, 0xC81E1E), err))
    return false;
  // Nasum tiene folder.png.
  if (!put(join_path(dir, "Grind/Nasum/Shift (2004)/folder.png"), make_png(96, 0xC8B464, 0x283C50), err))
    return false;
  if (!put(join_path(dir, "Death/The_Screams_Of_Widows_Son-Perverse_Violence-WEB-2024-ENTiTLE/00-the_screams_of_widows_son-perverse_violence-web-2024.nfo"), make_nfo(), err))
    return false;
  // Archivo roto: dice ser MP3 pero es basura.
  if (!put(join_path(dir, "Roto/01-basura.mp3"), std::string(64, 'x'), err)) return false;
  // Carpetas que no se recorren.
  if (!put(join_path(dir, "RECYCLER/S-1-5-21/01-borrado.mp3"), make_mp3({"x", "x", "x", "", "", "1"}, 1), err))
    return false;
  // Carpeta sin audio (solo tapas): no es un disco.
  if (!put(join_path(dir, "Metalcore/Scans/cover.jpg"), std::string("\xFF\xD8\xFF\xD9", 4), err)) return false;
  return true;
}
