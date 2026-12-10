#include "scan/foldername.h"

#include <cctype>

#include "core/strutil.h"

namespace {

bool all_digits(const std::string& s) {
  if (s.empty()) return false;
  for (char c : s)
    if (c < '0' || c > '9') return false;
  return true;
}

int year_of(const std::string& t) {
  if (t.size() != 4 || !all_digits(t)) return 0;
  int y = std::stoi(t);
  return y >= 1900 && y <= 2099 ? y : 0;
}

// Etiquetas de la escena que dicen de dónde salió el disco. Devuelve la fuente normalizada,
// "" si es una etiqueta que no es fuente (FLAC, PROMO...), o nullptr si no es etiqueta.
const char* scene_tag(const std::string& t0) {
  std::string t = lower_ascii(t0);
  for (char& c : t)
    if (c == ' ') c = '_';
  struct Tag { const char* name; const char* source; };
  static const Tag kTags[] = {
      {"cd", "CD"},       {"cdr", "CD"},     {"cdm", "CD"},     {"cds", "CD"},       {"cdep", "CD"},
      {"cdda", "CD"},     {"2cd", "CD"},     {"3cd", "CD"},     {"4cd", "CD"},       {"web", "WEB"},
      {"vinyl", "VINYL"}, {"vls", "VINYL"},  {"lp", "VINYL"},   {"2lp", "VINYL"},    {"7inch", "VINYL"},
      {"12inch", "VINYL"},{"tape", "TAPE"},  {"cass", "TAPE"},  {"cassette", "TAPE"},{"dvd", "DVD"},
      {"bd", "DVD"},      {"sacd", "CD"},    {"flac", ""},      {"mp3", ""},         {"promo", ""},
      {"bootleg", ""},    {"retail", ""},    {"advance", ""},   {"remastered", ""},  {"reissue", ""},
      {"deluxe_edition", ""}, {"limited_edition", ""}, {"ltd", ""}, {"proper", ""}, {"repack", ""},
      {"dirfix", ""},     {"24bit", ""},     {"16bit", ""},     {"hr", ""},          {"ep", ""},
      {"single", ""},     {"demo", ""},      {"split", ""},     {"bonus", ""},       {"digipak", ""},
      {"(web)", "WEB"},   {"(cd)", "CD"},    {"(vinyl)", "VINYL"},
  };
  for (const Tag& k : kTags)
    if (t == k.name) return k.source;
  return nullptr;
}

std::string unscene(std::string s) {
  for (char& c : s)
    if (c == '_') c = ' ';
  return trim(s);
}

// Saca "(2004)" o "[2004]" del final y lo devuelve como año.
int strip_year_suffix(std::string& s) {
  std::string t = trim(s);
  if (t.size() >= 6 && (t.back() == ')' || t.back() == ']')) {
    char open = t.back() == ')' ? '(' : '[';
    size_t o = t.rfind(open);
    if (o != std::string::npos) {
      int y = year_of(trim(t.substr(o + 1, t.size() - o - 2)));
      if (y) {
        s = trim(t.substr(0, o));
        return y;
      }
    }
  }
  return 0;
}

// Saca etiquetas entre corchetes del final: "Shift [FLAC]", "Shift (WEB)".
void strip_bracket_tags(std::string& s, AlbumGuess& g) {
  for (;;) {
    std::string t = trim(s);
    if (t.size() < 3 || (t.back() != ']' && t.back() != ')')) return;
    char open = t.back() == ')' ? '(' : '[';
    size_t o = t.rfind(open);
    if (o == std::string::npos || o == 0) return;
    std::string inner = trim(t.substr(o + 1, t.size() - o - 2));
    const char* src = scene_tag(inner);
    int y = year_of(inner);
    if (!src && !y) {
      // "[320]", "[320kbps]", "[v0]": calidad de MP3.
      std::string l = lower_ascii(inner);
      if (!(all_digits(l) || ends_with_icase(l, "kbps") || l == "v0" || l == "v2")) return;
    }
    if (src && *src && g.source.empty()) g.source = src;
    if (y && !g.year) g.year = y;
    s = trim(t.substr(0, o));
  }
}

}  // namespace

bool generic_folder_name(const std::string& name) {
  std::string n = norm_name(name);
  if (n.size() <= 1) return true;  // "A", "B", "#"
  static const char* kGeneric[] = {"mp3", "mp3s", "flac", "musica", "music", "musik", "audio", "discos",
                                   "albums", "albumes", "varios", "various", "va", "various artists",
                                   "compilados", "compilations", "downloads", "descargas", "incoming",
                                   "my music", "mi musica", "new", "nuevo", "temp", "tmp", "0 9", "otros",
                                   "misc", "rips", "rip", "torrents", "complete", "completed", "share",
                                   "shared", "documents and settings", "mis documentos", "my documents",
                                   "home", "media", "mnt", "metal", "rock", "punk", "grind", "jazz"};
  for (const char* g : kGeneric)
    if (n == g) return true;
  return false;
}

AlbumGuess parse_folder_name(const std::string& name0, const std::string& parent) {
  AlbumGuess g;
  std::string name = trim(name0);
  std::string parent_artist = generic_folder_name(parent) ? "" : unscene(parent);

  bool has_space = name.find(' ') != std::string::npos;
  bool spaced_dash = name.find(" - ") != std::string::npos;

  if (!spaced_dash && !has_space && name.find('-') != std::string::npos) {
    // --- Escena ---
    std::vector<std::string> tok = split(name, '-');
    std::vector<std::string> keep;
    for (std::string& t : tok)
      if (!t.empty()) keep.push_back(t);
    tok = keep;
    // Desde el final: GRUPO, AÑO, FUENTE/etiquetas, (CAT).
    int year_at = -1;
    for (int i = (int)tok.size() - 1; i >= 1; --i) {
      if (year_of(tok[i])) {
        year_at = i;
        break;
      }
    }
    size_t end = tok.size();
    if (year_at >= 1) {
      g.year = year_of(tok[year_at]);
      if (year_at + 1 < (int)tok.size()) g.group = tok.back();
      end = (size_t)year_at;
    } else if (tok.size() >= 3) {
      // Sin año: el último es el grupo si es corto y sin minúsculas raras (RNS, gRP, ENTiTLE).
      const std::string& last = tok.back();
      if (last.size() <= 10 && last.find('_') == std::string::npos) {
        g.group = last;
        end = tok.size() - 1;
      }
    }
    while (end > 1) {
      const std::string& t = tok[end - 1];
      if (const char* src = scene_tag(t)) {
        if (*src && g.source.empty()) g.source = src;
        --end;
      } else if (t.size() > 2 && t.front() == '(' && t.back() == ')') {
        g.catalog = t.substr(1, t.size() - 2);
        --end;
      } else {
        break;
      }
    }
    if (end >= 2) {
      g.artist = unscene(tok[0]);
      std::string album;
      for (size_t i = 1; i < end; ++i) {
        if (!album.empty()) album += " - ";
        album += unscene(tok[i]);
      }
      g.album = album;
    } else if (end == 1) {
      g.album = unscene(tok[0]);
      g.artist = parent_artist;
    }
    if (g.artist == "VA" || g.artist == "Va" || g.artist == "va") g.artist = "Varios";
    return g;
  }

  // --- A mano ---
  std::vector<std::string> parts;
  if (spaced_dash) {
    size_t start = 0;
    for (;;) {
      size_t p = name.find(" - ", start);
      parts.push_back(trim(name.substr(start, p == std::string::npos ? std::string::npos : p - start)));
      if (p == std::string::npos) break;
      start = p + 3;
    }
  } else {
    parts.push_back(name);
  }
  for (std::string& p : parts) strip_bracket_tags(p, g);
  // Un año suelto entre las partes ("Nasum - 2004 - Shift") o al principio ("2004 - Shift").
  std::vector<std::string> rest;
  for (std::string& p : parts) {
    std::string inner = p;
    if (inner.size() == 6 && (inner[0] == '(' || inner[0] == '[')) inner = inner.substr(1, 4);
    if (int y = year_of(inner)) {
      if (!g.year) g.year = y;
    } else if (!p.empty()) {
      rest.push_back(p);
    }
  }
  if (rest.empty()) return g;
  if (rest.size() == 1) {
    g.album = rest[0];
    g.artist = parent_artist;
  } else {
    g.artist = rest[0];
    std::string album;
    for (size_t i = 1; i < rest.size(); ++i) {
      if (!album.empty()) album += " - ";
      album += rest[i];
    }
    g.album = album;
  }
  if (int y = strip_year_suffix(g.album)) {
    if (!g.year) g.year = y;
  }
  return g;
}

TrackGuess parse_track_name(const std::string& stem) {
  TrackGuess t;
  size_t i = 0;
  while (i < stem.size() && i < 4 && std::isdigit((unsigned char)stem[i])) ++i;
  std::string rest = stem;
  if (i > 0 && (i == stem.size() || !std::isalpha((unsigned char)stem[i]))) {
    int n = std::stoi(stem.substr(0, i));
    if (i == 3 && n >= 101) {  // 101 = disco 1, tema 01
      t.disc = n / 100;
      t.tracknum = n % 100;
    } else {
      t.tracknum = n;
    }
    rest = stem.substr(i);
    size_t k = 0;
    while (k < rest.size() && (rest[k] == ' ' || rest[k] == '-' || rest[k] == '.' || rest[k] == '_' ||
                               rest[k] == ')'))
      ++k;
    rest = rest.substr(k);
  }
  bool scene = rest.find(' ') == std::string::npos && rest.find('-') != std::string::npos;
  if (scene) {
    size_t d = rest.find('-');
    t.artist = unscene(rest.substr(0, d));
    t.title = unscene(rest.substr(d + 1));
  } else {
    // "Artista - Tema": solo se separa si hay " - ".
    size_t d = rest.find(" - ");
    if (d != std::string::npos) {
      t.artist = trim(rest.substr(0, d));
      t.title = trim(rest.substr(d + 3));
    } else {
      t.title = unscene(rest);
    }
  }
  if (t.title.empty()) t.title = trim(stem);
  return t;
}
