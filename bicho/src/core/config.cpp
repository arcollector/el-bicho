#include "core/config.h"

#include <cstdlib>
#include <cstring>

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

namespace {

// Los bicho.ini viejos tenían las claves en español; se leen si no está la nueva, y al guardar quedan
// solo las nuevas.
struct OldKey {
  const char* section;
  const char* key;
  const char* old_section;
  const char* old_key;
};
const OldKey kOldKeys[] = {
    {"general", "scan", "general", "escanear"},     {"general", "language", "general", "idioma"},
    {"player", "use", "reproductor", "usar"},       {"player", "winamp", "reproductor", "winamp"},
    {"player", "audacious", "reproductor", "audacious"}, {"nvidia", "models", "nvidia", "modelos"},
    {"deepseek", "models", "deepseek", "modelos"},  {"google", "models", "google", "modelos"},
    {"openai", "models", "openai", "modelos"},      {"openrouter", "models", "openrouter", "modelos"},
    {"llm", "model", "llm", "modelo"},              {"library", "roots", "carpetas", "raices"},
};

std::string get_new_or_old(const Ini& ini, const char* section, const char* key) {
  if (ini.has(section, key)) return ini.get(section, key);
  for (const OldKey& o : kOldKeys)
    if (!std::strcmp(o.section, section) && !std::strcmp(o.key, key)) return ini.get(o.old_section, o.old_key);
  return "";
}

std::vector<std::string> model_list(const std::string& s) {
  std::vector<std::string> out;
  for (const std::string& m : split(s, ';'))
    if (!trim(m).empty()) out.push_back(trim(m));
  return out;
}

}  // namespace

bool Config::load(const std::string& path) {
  path_ = path;
  player = kDefaultPlayer;
  player_path[PLAYER_WINAMP] = default_player_path(PLAYER_WINAMP);
  player_path[PLAYER_AUDACIOUS] = default_player_path(PLAYER_AUDACIOUS);
  std::string text;
  if (!file_info(path).exists) return true;
  if (!read_file(path, text, 1 << 20)) return false;
  ini_.parse(text);
  auto get = [&](const char* s, const char* k) { return get_new_or_old(ini_, s, k); };
  std::string sm = get("general", "scan");
  scan_mode = sm == "all" || sm == "todo" ? 0 : 1;
  folder = ini_.get("general", "folder");
  lang = trim(get("general", "language"));
  std::string p = get("player", "use");
  if (p == "winamp") player = PLAYER_WINAMP;
  else if (p == "audacious") player = PLAYER_AUDACIOUS;
  std::string w = get("player", "winamp"), a = get("player", "audacious");
  if (!w.empty()) player_path[PLAYER_WINAMP] = w;
  if (!a.empty()) player_path[PLAYER_AUDACIOUS] = a;
  // El LLM. Lo más viejo ([llm] modo / host / key, de la fase 5) vale si no está lo nuevo.
  bool old_external = ini_.get("llm", "modo") == "externo";
  std::string old_key = trim(ini_.get("llm", "key"));
  ollama_url = trim(ini_.has("ollama", "url") ? ini_.get("ollama", "url") : ini_.get("llm", "host"));
  nvidia_key = trim(ini_.get("nvidia", "key"));
  if (!ini_.has("nvidia", "key") && starts_with(old_key, "nvapi-")) nvidia_key = old_key;
  nvidia_models = model_list(get("nvidia", "models"));
  deepseek_key = trim(ini_.get("deepseek", "key"));
  deepseek_models = model_list(get("deepseek", "models"));
  google_key = trim(ini_.get("google", "key"));
  google_models = model_list(get("google", "models"));
  openai_key = trim(ini_.get("openai", "key"));
  openai_models = model_list(get("openai", "models"));
  openrouter_key = trim(ini_.get("openrouter", "key"));
  navidrome_url = trim(ini_.get("navidrome", "url"));
  navidrome_key = trim(ini_.get("navidrome", "key"));
  openrouter_models = model_list(get("openrouter", "models"));
  llm_choice = trim(get("llm", "model"));
  tag_choice = trim(ini_.get("tagging", "model"));
  bool known = false;  // "<proveedor>:<modelo>"; si no, es un modelo escrito a mano en el formato viejo
  for (const char* p : {"ollama:", "nvidia:", "deepseek:", "google:", "openai:", "openrouter:"})
    known = known || starts_with(llm_choice, p);
  if (!llm_choice.empty() && !known)
    llm_choice = (old_external && !nvidia_key.empty() ? "nvidia:" : "ollama:") + llm_choice;
  if (llm_choice.empty() && old_external && !nvidia_key.empty()) llm_choice = "nvidia:";
  roots = parse_roots(get("library", "roots"));
  ca_file = trim(ini_.get("network", "ca_file"));
  keep_alive = ini_.get_int("network", "keep_alive", 0) != 0;
  wave = ini_.get_int("window", "wave", 1) != 0;
  start_minimized = ini_.get_int("window", "start_minimized", 0) != 0;
  voice_engine = trim(ini_.get("voice", "engine")) == "google" ? "google" : "local";
  voice_model = trim(ini_.get("voice", "model"));
  voice_lang = trim(ini_.get("voice", "language"));
  voice_button = ini_.has("voice", "button") ? trim(ini_.get("voice", "button")) : "back";
  voice_send = ini_.get_int("voice", "send", 1) != 0;
  voice_hold = ini_.get_int("voice", "hold", 1) != 0;
  widget_show = ini_.has("widget", "show") ? trim(ini_.get("widget", "show")) : "off";
  widget_vertical = trim(ini_.get("widget", "orientation")) == "vertical";
  widget_pos = ini_.has("widget", "x") && ini_.has("widget", "y");
  widget_x = ini_.get_int("widget", "x", 0);
  widget_y = ini_.get_int("widget", "y", 0);
  lyrics_show = ini_.get_int("lyrics", "show", 0) != 0;
  lyrics_pos = ini_.has("lyrics", "position") ? trim(ini_.get("lyrics", "position")) : "bottom";
  if (lyrics_pos != "left" && lyrics_pos != "top" && lyrics_pos != "right") lyrics_pos = "bottom";
  lyrics_size = ini_.get_int("lyrics", "size", 32);
  lyrics_w = ini_.get_int("lyrics", "width", 900);
  lyrics_h = ini_.get_int("lyrics", "height", 160);
  win_x = ini_.get_int("window", "x", 0);
  win_y = ini_.get_int("window", "y", 0);
  win_w = ini_.get_int("window", "width", 0);
  win_h = ini_.get_int("window", "height", 0);
  win_max = ini_.get_int("window", "maximized", 0) != 0;
  serial = trim(ini_.get("license", "serial"));
  trial_since = std::strtoll(trim(ini_.get("license", "since")).c_str(), nullptr, 10);
  trial_seen = std::strtoll(trim(ini_.get("license", "seen")).c_str(), nullptr, 10);
  old_format_ = ini_.has("general", "tema") || ini_.has("bandas", "internet") || ini_.has("llm", "modo") || ini_.has("llm", "host");
  for (const OldKey& o : kOldKeys)
    old_format_ = old_format_ || ((std::strcmp(o.old_key, o.key) != 0 || std::strcmp(o.old_section, o.section) != 0) && ini_.has(o.old_section, o.old_key));
  return true;
}

bool Config::save() const {
  if (path_.empty()) return false;
  ini_.set("general", "scan", scan_mode == 0 ? "all" : "folder");
  ini_.set("general", "folder", folder);
  ini_.set("general", "language", lang);
  ini_.set("player", "use", player == PLAYER_WINAMP ? "winamp" : "audacious");
  ini_.set("player", "winamp", player_path[PLAYER_WINAMP]);
  ini_.set("player", "audacious", player_path[PLAYER_AUDACIOUS]);
  ini_.set("ollama", "url", ollama_url);
  auto join = [](const std::vector<std::string>& ms) {
    std::string s;
    for (const std::string& m : ms) s += (s.empty() ? "" : "; ") + m;
    return s;
  };
  ini_.set("nvidia", "key", nvidia_key);
  ini_.set("nvidia", "models", join(nvidia_models));
  // [deepseek], [google], [openai] y [openrouter] solo si se usan: los bicho.ini de los demás no cambian.
  if (!deepseek_key.empty() || !deepseek_models.empty() || ini_.has("deepseek", "key")) {
    ini_.set("deepseek", "key", deepseek_key);
    ini_.set("deepseek", "models", join(deepseek_models));
  }
  if (!google_key.empty() || !google_models.empty() || ini_.has("google", "key")) {
    ini_.set("google", "key", google_key);
    ini_.set("google", "models", join(google_models));
  }
  if (!openai_key.empty() || !openai_models.empty() || ini_.has("openai", "key")) {
    ini_.set("openai", "key", openai_key);
    ini_.set("openai", "models", join(openai_models));
  }
  if (!openrouter_key.empty() || !openrouter_models.empty() || ini_.has("openrouter", "key")) {
    ini_.set("openrouter", "key", openrouter_key);
    ini_.set("openrouter", "models", join(openrouter_models));
  }
  if (!navidrome_url.empty() || !navidrome_key.empty() || ini_.has("navidrome", "url")) {
    ini_.set("navidrome", "url", navidrome_url);
    ini_.set("navidrome", "key", navidrome_key);
  }
  ini_.set("llm", "model", llm_choice);
  if (!tag_choice.empty() || ini_.has("tagging", "model")) ini_.set("tagging", "model", tag_choice);
  for (const char* k : {"modo", "host", "key"}) ini_.remove("llm", k);  // formato de la fase 5
  ini_.set("library", "roots", join_roots(roots));
  if (!voice_model.empty() || ini_.has("voice", "model")) ini_.set("voice", "model", voice_model);
  if (!voice_lang.empty() || ini_.has("voice", "language")) ini_.set("voice", "language", voice_lang);
  ini_.set("voice", "engine", voice_engine);
  ini_.set("voice", "button", voice_button);
  ini_.set("voice", "send", voice_send ? "1" : "0");
  ini_.set("voice", "hold", voice_hold ? "1" : "0");
  ini_.set("widget", "show", widget_show);
  ini_.set("widget", "orientation", widget_vertical ? "vertical" : "horizontal");
  if (lyrics_show || ini_.has("lyrics", "show")) {
    ini_.set("lyrics", "show", lyrics_show ? "1" : "0");
    ini_.set("lyrics", "position", lyrics_pos);
    ini_.set("lyrics", "size", std::to_string(lyrics_size));
    ini_.set("lyrics", "width", std::to_string(lyrics_w));
    ini_.set("lyrics", "height", std::to_string(lyrics_h));
  }
  if (widget_pos) {
    ini_.set("widget", "x", std::to_string(widget_x));
    ini_.set("widget", "y", std::to_string(widget_y));
  }
  if (win_w > 0 && win_h > 0) {
    ini_.set("window", "x", std::to_string(win_x));
    ini_.set("window", "y", std::to_string(win_y));
    ini_.set("window", "width", std::to_string(win_w));
    ini_.set("window", "height", std::to_string(win_h));
    ini_.set("window", "maximized", win_max ? "1" : "0");
  }
  if (!serial.empty() || ini_.has("license", "serial")) ini_.set("license", "serial", serial);
  if (keep_alive || ini_.has("network", "keep_alive")) ini_.set("network", "keep_alive", keep_alive ? "1" : "0");
  if (!wave || ini_.has("window", "wave")) ini_.set("window", "wave", wave ? "1" : "0");
  if (start_minimized || ini_.has("window", "start_minimized"))
    ini_.set("window", "start_minimized", start_minimized ? "1" : "0");
  // Las claves en español se van; las secciones que quedaron vacías, también.
  for (const OldKey& o : kOldKeys)
    if (std::strcmp(o.old_key, o.key) != 0 || std::strcmp(o.old_section, o.section) != 0) ini_.remove(o.old_section, o.old_key);
  ini_.remove_section("reproductor");
  ini_.remove_section("carpetas");
  // Lo que ya no se usa: el tema claro/oscuro y [bandas] internet (de cuando se buscaba en Wikidata).
  ini_.remove("general", "tema");
  ini_.remove_section("bandas");
  return write_file_atomic(path_, ini_.serialize());
}
