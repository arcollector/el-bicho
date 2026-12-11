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
  if (key.empty()) return key;
  // El prefijo ("nvapi-") dice qué clave es y no es secreto; el resto va tapado.
  size_t dash = key.find('-');
  std::string out = dash != std::string::npos && dash < 10 ? key.substr(0, dash + 1) : "";
  if (starts_with(key, "AQ.")) out = "AQ.";  // Google: "AQ." o "AIza"
  else if (starts_with(key, "AIza")) out = "AIza";
  else if (starts_with(key, "sk-or-v1-")) out = "sk-or-v1-";  // OpenRouter
  size_t n = 0, i = out.size();
  while (i < key.size()) {
    utf8_next(key, i);
    ++n;
  }
  for (size_t k = 0; k < n && k < 24; ++k) out += "\xE2\x80\xA2";  // •
  return out;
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
  // El LLM. Lo viejo ([llm] modo / host / key, de la fase 5) vale si no está lo nuevo.
  bool old_external = ini_.get("llm", "modo") == "externo";
  std::string old_key = trim(ini_.get("llm", "key"));
  ollama_url = trim(ini_.has("ollama", "url") ? ini_.get("ollama", "url") : ini_.get("llm", "host"));
  nvidia_key = trim(ini_.get("nvidia", "key"));
  if (!ini_.has("nvidia", "key") && starts_with(old_key, "nvapi-")) nvidia_key = old_key;
  nvidia_models.clear();
  for (const std::string& m : split(ini_.get("nvidia", "modelos"), ';'))
    if (!trim(m).empty()) nvidia_models.push_back(trim(m));
  deepseek_key = trim(ini_.get("deepseek", "key"));
  deepseek_models.clear();
  for (const std::string& m : split(ini_.get("deepseek", "modelos"), ';'))
    if (!trim(m).empty()) deepseek_models.push_back(trim(m));
  google_key = trim(ini_.get("google", "key"));
  google_models.clear();
  for (const std::string& m : split(ini_.get("google", "modelos"), ';'))
    if (!trim(m).empty()) google_models.push_back(trim(m));
  openai_key = trim(ini_.get("openai", "key"));
  openai_models.clear();
  for (const std::string& m : split(ini_.get("openai", "modelos"), ';'))
    if (!trim(m).empty()) openai_models.push_back(trim(m));
  openrouter_key = trim(ini_.get("openrouter", "key"));
  openrouter_models.clear();
  for (const std::string& m : split(ini_.get("openrouter", "modelos"), ';'))
    if (!trim(m).empty()) openrouter_models.push_back(trim(m));
  llm_choice = trim(ini_.get("llm", "modelo"));
  bool known = false;  // "<proveedor>:<modelo>"; si no, es un modelo escrito a mano en el formato viejo
  for (const char* p : {"ollama:", "nvidia:", "deepseek:", "google:", "openai:", "openrouter:"})
    known = known || starts_with(llm_choice, p);
  if (!llm_choice.empty() && !known)
    llm_choice = (old_external && !nvidia_key.empty() ? "nvidia:" : "ollama:") + llm_choice;
  if (llm_choice.empty() && old_external && !nvidia_key.empty()) llm_choice = "nvidia:";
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
  ini_.set("ollama", "url", ollama_url);
  ini_.set("nvidia", "key", nvidia_key);
  std::string models;
  for (const std::string& m : nvidia_models) models += (models.empty() ? "" : "; ") + m;
  ini_.set("nvidia", "modelos", models);
  // [deepseek], [google], [openai] y [openrouter] solo si se usan: los bicho.ini de los demás no cambian.
  if (!deepseek_key.empty() || !deepseek_models.empty() || ini_.has("deepseek", "key")) {
    std::string ds;
    for (const std::string& m : deepseek_models) ds += (ds.empty() ? "" : "; ") + m;
    ini_.set("deepseek", "key", deepseek_key);
    ini_.set("deepseek", "modelos", ds);
  }
  if (!google_key.empty() || !google_models.empty() || ini_.has("google", "key")) {
    std::string go;
    for (const std::string& m : google_models) go += (go.empty() ? "" : "; ") + m;
    ini_.set("google", "key", google_key);
    ini_.set("google", "modelos", go);
  }
  if (!openai_key.empty() || !openai_models.empty() || ini_.has("openai", "key")) {
    std::string oa;
    for (const std::string& m : openai_models) oa += (oa.empty() ? "" : "; ") + m;
    ini_.set("openai", "key", openai_key);
    ini_.set("openai", "modelos", oa);
  }
  if (!openrouter_key.empty() || !openrouter_models.empty() || ini_.has("openrouter", "key")) {
    std::string orr;
    for (const std::string& m : openrouter_models) orr += (orr.empty() ? "" : "; ") + m;
    ini_.set("openrouter", "key", openrouter_key);
    ini_.set("openrouter", "modelos", orr);
  }
  ini_.set("llm", "modelo", llm_choice);
  for (const char* k : {"modo", "host", "key"}) ini_.remove("llm", k);  // formato viejo
  ini_.set("carpetas", "raices", join_roots(roots));
  return write_file_atomic(path_, ini_.serialize());
}
