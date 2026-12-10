#include "scan/nfo.h"

#include <cctype>
#include <cstdlib>

#include "core/strutil.h"

std::string nfo_decode(const std::string& raw0) {
  std::string raw = raw0;
  if (starts_with(raw, "\xEF\xBB\xBF")) return raw.substr(3);
  // UTF-8 válido con algún byte alto: ya está en UTF-8. (Puro ASCII también pasa por acá.)
  if (valid_utf8(raw)) return raw;
  // En un .nfo de DOS los bytes altos son casi todos dibujos (0xB0-0xDF: ░▒▓│┤╗╝ █▄▀).
  // En Windows-1252 son casi todos minúsculas con acento (0xE0-0xFF: á é í ó ú ñ).
  size_t draw = 0, latin = 0;
  for (unsigned char c : raw) {
    if (c >= 0xB0 && c <= 0xDF) ++draw;
    else if (c >= 0xE0) ++latin;
  }
  return draw >= latin ? cp437_to_utf8(raw) : cp1252_to_utf8(raw);
}

namespace {

// ¿Es un carácter de adorno? (marcos, bloques, puntos, flechas, barras)
bool decor(uint32_t cp) {
  if (cp >= 0x2500 && cp <= 0x25FF) return true;  // marcos y bloques
  if (cp >= 0x2580 && cp <= 0x259F) return true;
  switch (cp) {
    case ' ': case '\t': case '.': case ':': case '|': case '=': case '-': case '>': case '<': case '*':
    case '[': case ']': case '~': case '_': case '+': case '#': case 0xB7: case 0x2219: case 0xBB: case 0xAB:
    case 0xA0: case 0xFE: case 0x2022:
      return true;
  }
  return false;
}

// Recorta adornos de los dos lados.
std::string strip_decor(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b) {
    size_t i = a;
    if (!decor(utf8_next(s, i))) break;
    a = i;
  }
  while (b > a) {
    size_t k = b - 1;
    while (k > a && ((unsigned char)s[k] & 0xC0) == 0x80) --k;
    size_t i = k;
    if (!decor(utf8_next(s, i))) break;
    b = k;
  }
  return s.substr(a, b - a);
}

// Corta el valor donde empieza otro campo en la misma línea ("Genre: Metal    Year: 2004")
// o un adorno de cierre: tres o más espacios, o un carácter de marco.
std::string cut_value(const std::string& v) {
  std::string out;
  size_t i = 0, spaces = 0;
  while (i < v.size()) {
    size_t start = i;
    uint32_t cp = utf8_next(v, i);
    if (cp >= 0x2500 && cp <= 0x25FF) break;
    if (cp == '|') break;
    if (cp == ' ' || cp == '\t') {
      if (++spaces >= 3) break;
    } else {
      spaces = 0;
    }
    out.append(v, start, i - start);
  }
  return trim(strip_decor(out));
}

struct Key {
  const char* word;
  int field;  // 0 artista, 1 disco, 2 género, 3 año, 4 sello, 5 fuente
};
const Key kKeys[] = {
    {"artist", 0},       {"artista", 0},      {"band", 0},       {"performer", 0},    {"title", 1},
    {"album", 1},        {"disco", 1},        {"genre", 2},      {"genero", 2},       {"style", 2},
    {"year", 3},         {"date", 3},         {"rel. date", 3},  {"release date", 3}, {"released", 3},
    {"ripped", -1},      {"street date", 3},  {"label", 4},      {"company", 4},      {"source", 5},
    {"store date", 3},   {"rls date", 3},     {"rel.date", 3},   {"retail date", 3},  {"air date", 3},
};

// Si en `low` (la línea en minúsculas) aparece una clave como palabra seguida de un separador,
// devuelve dónde empieza el valor.
size_t find_key(const std::string& low, const char* word, size_t from) {
  std::string w = word;
  for (size_t p = low.find(w, from); p != std::string::npos; p = low.find(w, p + 1)) {
    bool left_ok = p == 0 || !std::isalnum((unsigned char)low[p - 1]);
    size_t e = p + w.size();
    if (!left_ok || (e < low.size() && std::isalnum((unsigned char)low[e]))) continue;
    // Separador: al menos un ':' '.' '=' '>' '-' o dos espacios.
    size_t k = e, seps = 0, spaces = 0;
    while (k < low.size()) {
      char c = low[k];
      if (c == ':' || c == '.' || c == '=' || c == '>' || c == '-' || c == '|' || c == '~') ++seps;
      else if (c == ' ' || c == '\t') ++spaces;
      else if ((unsigned char)c == 0xE2) {  // marcos y bloques (U+2500..U+25FF) y puntos (U+2219, U+2022)
        k += 3;
        ++seps;
        continue;
      } else if ((unsigned char)c == 0xC2 && k + 1 < low.size() && ((unsigned char)low[k + 1] == 0xB7 ||
                                                                       (unsigned char)low[k + 1] == 0xA0)) {
        k += 2;
        ++seps;
        continue;
      } else break;
      ++k;
    }
    if (seps == 0 && spaces < 2) continue;
    return k;
  }
  return std::string::npos;
}

int parse_year(const std::string& v) {
  for (size_t i = 0; i + 4 <= v.size(); ++i) {
    if (i > 0 && std::isdigit((unsigned char)v[i - 1])) continue;
    bool d = true;
    for (int k = 0; k < 4; ++k) d = d && std::isdigit((unsigned char)v[i + k]);
    if (!d || (i + 4 < v.size() && std::isdigit((unsigned char)v[i + 4]))) continue;
    int y = std::atoi(v.substr(i, 4).c_str());
    if (y >= 1900 && y <= 2099) return y;
  }
  // "12/05/04", "05-2004" ya cubiertos; "'04" no.
  return 0;
}

std::string normalize_source(const std::string& v) {
  std::string l = lower_ascii(v);
  if (l.find("web") != std::string::npos) return "WEB";
  if (l.find("vinyl") != std::string::npos || l.find("vinilo") != std::string::npos || l == "lp") return "VINYL";
  if (l.find("tape") != std::string::npos || l.find("cass") != std::string::npos) return "TAPE";
  if (l.find("dvd") != std::string::npos) return "DVD";
  if (l.find("cd") != std::string::npos) return "CD";
  return "";
}

// "01. Tema 3:11", "01 - Artista - Tema (03:11)", "1) Tema ........ 3:11"
bool parse_track_line(const std::string& line0, NfoTrack& t) {
  std::string line = strip_decor(line0);
  size_t i = 0;
  while (i < line.size() && std::isdigit((unsigned char)line[i])) ++i;
  if (i == 0 || i > 2) return false;
  int num = std::atoi(line.substr(0, i).c_str());
  if (num < 1 || num > 99) return false;
  size_t k = i;
  bool sep = false;
  while (k < line.size() && (line[k] == '.' || line[k] == ')' || line[k] == '-' || line[k] == ' ' ||
                             line[k] == '\t' || line[k] == ':')) {
    sep = true;
    ++k;
  }
  if (!sep || k >= line.size()) return false;
  std::string rest = line.substr(k);
  // Duración al final: m:ss o mm:ss, con o sin paréntesis.
  int dur = 0;
  std::string r = trim(rest);
  if (!r.empty() && (r.back() == ')' || r.back() == ']')) r.pop_back();
  size_t colon = r.rfind(':');
  if (colon != std::string::npos && colon >= 1 && colon + 3 == r.size() &&
      std::isdigit((unsigned char)r[colon + 1]) && std::isdigit((unsigned char)r[colon + 2])) {
    size_t ms = colon;
    while (ms > 0 && std::isdigit((unsigned char)r[ms - 1]) && colon - ms < 3) --ms;
    if (ms < colon) {
      dur = std::atoi(r.substr(ms, colon - ms).c_str()) * 60 + std::atoi(r.substr(colon + 1).c_str());
      r = r.substr(0, ms);
      while (!r.empty() && (r.back() == '(' || r.back() == '[')) r.pop_back();
      r = strip_decor(r);
    }
  }
  r = trim(r);
  if (r.empty()) return false;
  // Una línea de tracklist casi siempre tiene letras.
  bool alpha = false;
  for (char c : r) alpha = alpha || std::isalpha((unsigned char)c) || (unsigned char)c >= 0xC0;
  if (!alpha) return false;
  t.num = num;
  t.title = r;
  t.duration_s = dur;
  return true;
}

}  // namespace

NfoInfo nfo_parse(const std::string& text) {
  NfoInfo info;
  AlbumGuess& g = info.guess;
  std::vector<std::string> lines = split(text, '\n');
  // Tracklist: el bloque más largo de líneas numeradas 1, 2, 3... seguidas.
  std::vector<NfoTrack> run, best;
  int expect = 1;
  for (std::string& l : lines) {
    if (!l.empty() && l.back() == '\r') l.pop_back();
    std::string low = lower_ascii(l);
    for (const Key& k : kKeys) {
      size_t v = find_key(low, k.word, 0);
      if (v == std::string::npos) continue;
      std::string val = cut_value(l.substr(v));
      if (val.empty()) continue;
      switch (k.field) {
        case 0: if (g.artist.empty()) g.artist = val; break;
        case 1: if (g.album.empty()) g.album = val; break;
        case 2: if (g.genre.empty()) g.genre = val; break;
        case 3: if (!g.year) g.year = parse_year(val); break;
        case 4: if (g.label.empty()) g.label = val; break;
        case 5: if (g.source.empty()) g.source = normalize_source(val); break;
        default: break;
      }
    }
    NfoTrack t;
    if (parse_track_line(l, t)) {
      if (t.num == 1 && !run.empty() && run.size() > best.size()) best = run;
      if (t.num == 1) {
        run.clear();
        expect = 1;
      }
      if (t.num == expect) {
        run.push_back(t);
        ++expect;
      }
    }
  }
  if (run.size() > best.size()) best = run;
  if (best.size() >= 2) info.tracks = best;
  // "Artista - Tema" en el tracklist de un disco de un solo artista: queda solo el tema.
  if (!g.artist.empty()) {
    std::string pre = norm_name(g.artist);
    for (NfoTrack& t : info.tracks) {
      size_t d = t.title.find(" - ");
      if (d != std::string::npos && norm_name(t.title.substr(0, d)) == pre) t.title = trim(t.title.substr(d + 3));
    }
  }
  return info;
}
