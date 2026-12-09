#include "core/config.h"

#include "core/strutil.h"
#include "os/fs.h"

#ifdef _WIN32
constexpr int kDefaultPlayer = PLAYER_WINAMP;
#else
constexpr int kDefaultPlayer = PLAYER_AUDACIOUS;
#endif

std::string default_player_path(int player) {
  if (player == PLAYER_AUDACIOUS) return "audacious";
#ifdef _WIN32
  // XP en castellano: "Archivos de programa". Se prueba primero el que existe.
  const char* dirs[] = {"C:\\Program Files\\Winamp\\winamp.exe", "C:\\Archivos de programa\\Winamp\\winamp.exe",
                        "C:\\Program Files (x86)\\Winamp\\winamp.exe"};
  for (const char* d : dirs)
    if (file_info(d).exists) return d;
  return dirs[0];
#else
  return "winamp.exe";
#endif
}

std::string mask_key(const std::string& key) {
  size_t n = 0, i = 0;
  while (i < key.size()) {
    utf8_next(key, i);
    ++n;
  }
  if (n <= 4) return key;
  std::string out;
  for (size_t k = 0; k < n - 4 && k < 24; ++k) out += "\xE2\x80\xA2";  // •
  size_t cut = key.size();
  for (int k = 0; k < 4; ++k) {
    do --cut;
    while (cut > 0 && ((unsigned char)key[cut] & 0xC0) == 0x80);
  }
  return out + key.substr(cut);
}

std::vector<std::string> parse_roots(const std::string& s) {
  std::vector<std::string> out;
  for (const std::string& p : split(s, ';')) {
    std::string t = trim(p);
    if (t.empty()) continue;
    t = clean_path(t);
    bool dup = false;
    for (const std::string& o : out) dup = dup || path_equal(o, t);
    if (!dup) out.push_back(t);
  }
  return out;
}

std::string join_roots(const std::vector<std::string>& roots) {
  std::string s;
  for (const std::string& r : roots) {
    if (!s.empty()) s += "; ";
    s += r;
  }
  return s;
}

bool Config::load(const std::string& path) {
  path_ = path;
  player = kDefaultPlayer;
  player_path[PLAYER_WINAMP] = default_player_path(PLAYER_WINAMP);
  player_path[PLAYER_AUDACIOUS] = default_player_path(PLAYER_AUDACIOUS);
  std::string text;
  if (!file_info(path).exists) return true;
  if (!read_file(path, text, 1 << 20)) return false;
  ini_.parse(text);
  dark = ini_.get("general", "tema") == "oscuro";
  scan_mode = ini_.get("general", "escanear") == "todo" ? 0 : 1;
  folder = ini_.get("general", "folder");
  std::string p = ini_.get("reproductor", "usar");
  if (p == "winamp") player = PLAYER_WINAMP;
  else if (p == "audacious") player = PLAYER_AUDACIOUS;
  std::string w = ini_.get("reproductor", "winamp"), a = ini_.get("reproductor", "audacious");
  if (!w.empty()) player_path[PLAYER_WINAMP] = w;
  if (!a.empty()) player_path[PLAYER_AUDACIOUS] = a;
  llm = ini_.get("llm", "modo") == "externo" ? LLM_EXTERNAL : LLM_LOCAL;
  llm_host = ini_.get("llm", "host");
  llm_key = ini_.get("llm", "key");
  llm_model = trim(ini_.get("llm", "modelo"));
  roots = parse_roots(ini_.get("carpetas", "raices"));
  return true;
}

bool Config::save() const {
  if (path_.empty()) return false;
  ini_.set("general", "tema", dark ? "oscuro" : "claro");
  ini_.set("general", "escanear", scan_mode == 0 ? "todo" : "folder");
  ini_.set("general", "folder", folder);
  ini_.set("reproductor", "usar", player == PLAYER_WINAMP ? "winamp" : "audacious");
  ini_.set("reproductor", "winamp", player_path[PLAYER_WINAMP]);
  ini_.set("reproductor", "audacious", player_path[PLAYER_AUDACIOUS]);
  ini_.set("llm", "modo", llm == LLM_EXTERNAL ? "externo" : "local");
  ini_.set("llm", "host", llm_host);
  ini_.set("llm", "key", llm_key);
  ini_.set("carpetas", "raices", join_roots(roots));
  return write_file_atomic(path_, ini_.serialize());
}
