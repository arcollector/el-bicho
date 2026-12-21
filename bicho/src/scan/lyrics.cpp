#include "scan/lyrics.h"

#include <fileref.h>
#include <tag.h>
#include <tpropertymap.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "core/json.h"
#include "core/strutil.h"
#include "net/https.h"
#include "os/fs.h"
#ifdef _WIN32
#include "os/win32/utf16.h"
#endif

namespace {

// "[01:23.45]", "[1:23]", "[01:23:45]" (centésimas con ":", lo escriben así algunos programas) → ms.
bool lrc_time(const std::string& s, int* ms) {
  size_t colon = s.find(':');
  if (colon == std::string::npos || colon == 0) return false;
  for (size_t i = 0; i < colon; ++i)
    if (s[i] < '0' || s[i] > '9') return false;
  int min = std::atoi(s.substr(0, colon).c_str());
  std::string rest = s.substr(colon + 1);
  size_t dot = rest.find_first_of(".:");
  std::string sec = rest.substr(0, dot), frac = dot == std::string::npos ? "" : rest.substr(dot + 1);
  if (sec.empty() || sec.size() > 2) return false;
  for (char c : sec + frac)
    if (c < '0' || c > '9') return false;
  int f = 0;
  if (!frac.empty()) {
    std::string three = (frac + "00").substr(0, 3);  // 45 → 450 ms, 5 → 500 ms
    f = std::atoi(three.c_str());
  }
  *ms = (min * 60 + std::atoi(sec.c_str())) * 1000 + f;
  return true;
}

std::string to_utf8(std::string s) {
  if (s.size() >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF)
    s.erase(0, 3);
  return valid_utf8(s) ? s : cp1252_to_utf8(s);
}

std::string query_escape(const std::string& s) {
  static const char* hex = "0123456789ABCDEF";
  std::string out;
  for (unsigned char c : s) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
      out += (char)c;
    } else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 15];
    }
  }
  return out;
}

// Lo que trae una respuesta de LRCLIB: la sincronizada si hay; si no, la suelta. Instrumental: "".
std::string pick(const Json& j) {
  if (!j.is_object()) return "";
  if (j["syncedLyrics"].is_string() && !trim(j["syncedLyrics"].str()).empty()) return j["syncedLyrics"].str();
  if (j["plainLyrics"].is_string()) return j["plainLyrics"].str();
  return "";
}

}  // namespace

Lyrics lyrics_parse(const std::string& text) {
  Lyrics out;
  int offset = 0;
  std::vector<LyricLine> timed, plain;
  for (std::string line : split(to_utf8(text), '\n')) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    std::vector<int> times;
    size_t p = 0;
    bool meta = false;
    while (p < line.size() && line[p] == '[') {
      size_t close = line.find(']', p);
      if (close == std::string::npos) break;
      std::string tag = line.substr(p + 1, close - p - 1);
      int ms;
      if (lrc_time(tag, &ms)) {
        times.push_back(ms);
      } else {
        size_t colon = tag.find(':');
        if (colon == std::string::npos) break;  // "[Coro]": es parte del texto
        if (lower_ascii(trim(tag.substr(0, colon))) == "offset") offset = std::atoi(trim(tag.substr(colon + 1)).c_str());
        meta = true;
      }
      p = close + 1;
    }
    std::string rest = trim(line.substr(p));
    if (!times.empty()) {
      for (int t : times) timed.push_back({t, rest});
    } else if (!meta) {
      plain.push_back({0, trim(line)});
    }
  }
  if (!timed.empty()) {
    // [offset:+500] adelanta la letra medio segundo.
    for (LyricLine& l : timed) l.ms = std::max(0, l.ms - offset);
    std::stable_sort(timed.begin(), timed.end(), [](const LyricLine& a, const LyricLine& b) { return a.ms < b.ms; });
    out.synced = true;
    out.lines = std::move(timed);
  } else {
    // Sin tiempos: sin los renglones vacíos de las puntas.
    while (!plain.empty() && plain.back().text.empty()) plain.pop_back();
    size_t first = 0;
    while (first < plain.size() && plain[first].text.empty()) ++first;
    out.lines.assign(plain.begin() + (std::ptrdiff_t)first, plain.end());
  }
  bool any = false;
  for (const LyricLine& l : out.lines) any = any || !l.text.empty();
  if (!any) out.lines.clear();
  return out;
}

int lyrics_line_at(const Lyrics& l, int ms, int len_ms) {
  if (l.lines.empty()) return -1;
  if (!l.synced) {
    if (len_ms <= 0 || ms <= 0) return 0;
    return std::min((int)l.lines.size() - 1, (int)((int64_t)ms * (int64_t)l.lines.size() / len_ms));
  }
  int i = -1;
  for (size_t k = 0; k < l.lines.size() && l.lines[k].ms <= ms; ++k) i = (int)k;
  return i;
}

std::string lyrics_from_file(const std::string& path, std::string* source) {
  // El .lrc de al lado: "tema.mp3" → "tema.lrc".
  std::string base = path;
  size_t dot = base.rfind('.');
  size_t slash = base.find_last_of("/\\");
  if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) base.resize(dot);
  for (const char* ext : {".lrc", ".LRC"}) {
    std::string s;
    if (read_file(base + ext, s, 1u << 20) && !lyrics_parse(s).empty()) {
      if (source) *source = "lrc";
      return s;
    }
  }
  try {
#ifdef _WIN32
    std::wstring w = widen(path);
    TagLib::FileRef f(w.c_str(), false);
#else
    TagLib::FileRef f(path.c_str(), false);
#endif
    if (f.isNull() || !f.tag()) return "";
    TagLib::PropertyMap p = f.tag()->properties();
    for (const char* key : {"LYRICS", "UNSYNCEDLYRICS"}) {
      auto it = p.find(key);
      if (it == p.end()) continue;
      for (const TagLib::String& v : it->second) {
        std::string s = v.to8Bit(true);
        if (!lyrics_parse(s).empty()) {
          if (source) *source = "tags";
          return s;
        }
      }
    }
  } catch (...) {
  }
  return "";
}

bool lyrics_from_lrclib(const std::string& artist, const std::string& title, const std::string& album,
                        int duration_s, std::string* out, std::string* err) {
  out->clear();
  if (trim(artist).empty() || trim(title).empty()) return true;
  // El que coincide justo (artista, tema, disco y duración, ±2 s).
  std::string url = "https://lrclib.net/api/get?artist_name=" + query_escape(artist) +
                    "&track_name=" + query_escape(title);
  if (!album.empty()) url += "&album_name=" + query_escape(album);
  if (duration_s > 0) url += "&duration=" + std::to_string(duration_s);
  HttpsResult r = https_request("GET", url, {}, "", 1u << 20, 20000);
  if (!r.ok) {
    *err = r.error;
    return false;
  }
  Json j;
  if (r.status == 200 && Json::parse(r.body, j)) {
    *out = pick(j);
    if (!out->empty() || j["instrumental"].type() == Json::Bool) return true;
  }
  // Si no: la búsqueda, y de lo que devuelve, el de duración más parecida (con letra sincronizada, mejor).
  r = https_request("GET", "https://lrclib.net/api/search?artist_name=" + query_escape(artist) +
                               "&track_name=" + query_escape(title), {}, "", 4u << 20, 20000);
  if (!r.ok) {
    *err = r.error;
    return false;
  }
  if (r.status != 200 || !Json::parse(r.body, j) || !j.is_array()) return true;
  int best = -1;
  double best_score = 1e9;
  for (size_t i = 0; i < j.size(); ++i) {
    const Json& e = j[i];
    if (pick(e).empty()) continue;
    double d = duration_s > 0 && e["duration"].type() == Json::Number ? std::abs(e["duration"].num() - duration_s) : 0;
    // Aunque la duración no coincida (otra edición, silencio al final), la letra es la misma: la más parecida.
    double score = d + (e["syncedLyrics"].is_string() && !e["syncedLyrics"].str().empty() ? 0 : 5);
    if (score < best_score) {
      best_score = score;
      best = (int)i;
    }
  }
  if (best >= 0) *out = pick(j[best]);
  return true;
}
