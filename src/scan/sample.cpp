#include "scan/sample.h"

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

// FLAC mínimo: STREAMINFO + VORBIS_COMMENT (sin frames de audio; alcanza para tags y duración).
std::string make_flac(const Tags& t, int seconds) {
  std::string out = "fLaC";
  std::string si;
  si += std::string("\x10\x00\x10\x00", 4);        // bloque mín/máx 4096
  si += std::string("\x00\x00\x00\x00\x00\x00", 6);  // tamaño de frame desconocido
  uint64_t samples = (uint64_t)seconds * 44100;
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
  out += '\x84';  // último bloque, tipo 4
  out += (char)((vc.size() >> 16) & 0xFF);
  out += (char)((vc.size() >> 8) & 0xFF);
  out += (char)(vc.size() & 0xFF);
  out += vc;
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
  n += "   02. Gravedigger's Lament .......... 4:02\r\n";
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
       {"Perverse Violence", "Gravedigger's Lament", "Ca\xC3\xB1" "da Libre"}, false},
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
        std::string data = std::string(a.ext) == "flac" ? make_flac(t, 180 + (int)i * 10) : make_mp3(t, 3);
        if (!put(join_path(sub, fname), data, err)) return false;
      }
    }
  }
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
