#include "core/i18n.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include "os/thread.h"
#include <unordered_map>

#include "assets/assets.h"
#include "core/json.h"
#include "os/fs.h"

namespace {

struct Table {
  Language lang;
  std::unordered_map<std::string, std::string> text;
};

std::vector<Table> g_tables;
std::vector<Language> g_languages;
size_t g_cur = 0;   // índice en g_tables
size_t g_base = 0;  // el español, para lo que falta
std::string g_cur_code = "es";
std::vector<std::string> g_missing;
Mutex g_missing_mu;  // t() se llama también desde los hilos que arman respuestas

void flatten(const Json& j, const std::string& prefix, std::unordered_map<std::string, std::string>& out) {
  for (const auto& kv : j.items()) {
    std::string k = prefix.empty() ? kv.first : prefix + "." + kv.first;
    if (kv.second.is_object()) flatten(kv.second, k, out);
    else if (kv.second.is_string()) out[k] = kv.second.str();
  }
}

bool load(const std::string& code, const std::string& json, std::vector<Table>& into) {
  Json j;
  if (!Json::parse(json, j) || !j.is_object()) {
    std::fprintf(stderr, "bicho: %s.json no es un JSON v\xC3\xA1lido\n", code.c_str());
    return false;
  }
  Table tb;
  tb.lang.code = code;
  flatten(j, "", tb.text);
  auto n = tb.text.find("_name");
  tb.lang.name = n != tb.text.end() ? n->second : code;
  for (Table& old : into)
    if (old.lang.code == code) {  // el de la carpeta reemplaza al de adentro
      old = std::move(tb);
      return true;
    }
  into.push_back(std::move(tb));
  return true;
}

size_t find(const std::string& code) {
  for (size_t i = 0; i < g_tables.size(); ++i)
    if (g_tables[i].lang.code == code) return i;
  return (size_t)-1;
}

void note_missing(const std::string& what) {
  Lock l(g_missing_mu);
  if (std::find(g_missing.begin(), g_missing.end(), what) == g_missing.end()) g_missing.push_back(what);
}

const std::string* lookup(const std::string& key) {
  if (g_tables.empty()) return nullptr;
  const Table& cur = g_tables[g_cur];
  auto it = cur.text.find(key);
  if (it != cur.text.end()) return &it->second;
  note_missing(cur.lang.code + ":" + key);
  if (g_cur != g_base) {
    const Table& base = g_tables[g_base];
    auto b = base.text.find(key);
    if (b != base.text.end()) return &b->second;
  }
  return nullptr;
}

std::string fill(const std::string& s, I18nArgs args, const std::string* count) {
  std::string out;
  out.reserve(s.size() + 16);
  for (size_t i = 0; i < s.size();) {
    if (s.compare(i, 2, "{{") == 0) {
      size_t e = s.find("}}", i + 2);
      if (e != std::string::npos) {
        std::string name = s.substr(i + 2, e - i - 2);
        const std::string* v = nullptr;
        if (count && name == "count") v = count;
        for (const auto& a : args)
          if (name == a.first) v = &a.second;
        if (v) {
          out += *v;
          i = e + 2;
          continue;
        }
      }
    }
    out += s[i++];
  }
  return out;
}

std::string sep(const char* key, const char* def) {
  if (g_tables.empty()) return def;
  const Table& cur = g_tables[g_cur];
  auto it = cur.text.find(key);
  return it != cur.text.end() ? it->second : def;
}

}  // namespace

void i18n_init(const std::string& dir, const std::string& code) {
  g_tables.clear();
  for (const char* c : {"es", "en"}) {
    std::string name = std::string(c) + ".json";
    if (const Asset* a = asset_find(name.c_str())) load(c, std::string((const char*)a->data, a->size), g_tables);
  }
  std::vector<DirEntry> files;
  std::string folder = join_path(dir, "idiomas");
  if (!dir.empty() && list_dir(folder, files)) {
    std::sort(files.begin(), files.end(), [](const DirEntry& a, const DirEntry& b) { return a.name < b.name; });
    for (const DirEntry& f : files) {
      if (f.is_dir || f.name.size() < 6 || f.name.compare(f.name.size() - 5, 5, ".json") != 0) continue;
      std::string body;
      if (read_file(join_path(folder, f.name), body)) load(f.name.substr(0, f.name.size() - 5), body, g_tables);
    }
  }
  g_languages.clear();
  for (const Table& tb : g_tables) g_languages.push_back(tb.lang);
  g_base = find("es");
  if (g_base == (size_t)-1) g_base = 0;
  std::string want = code;
  if (find(want) == (size_t)-1) want = system_language();
  if (find(want) == (size_t)-1) want = "en";
  i18n_set(want);
}

void i18n_set(const std::string& code) {
  size_t i = find(code);
  if (i == (size_t)-1) return;
  g_cur = i;
  g_cur_code = code;
}

const std::string& i18n_lang() { return g_cur_code; }
const std::vector<Language>& i18n_languages() { return g_languages; }

std::string t(const char* key, I18nArgs args) {
  const std::string* s = lookup(key);
  if (!s) return key;
  return args.size() ? fill(*s, args, nullptr) : *s;
}

std::string t(const char* key, int64_t count, I18nArgs args) {
  std::string k = std::string(key) + (count == 1 ? "_one" : "_other");
  const std::string* s = lookup(k);
  if (!s) return k;
  std::string n = num(count);
  return fill(*s, args, &n);
}

std::string num(int64_t n) {
  std::string th = sep("_thousands", ".");
  std::string digits = std::to_string(n < 0 ? -n : n), out;
  for (size_t i = 0; i < digits.size(); ++i) {
    if (i && (digits.size() - i) % 3 == 0) out += th;
    out += digits[i];
  }
  return (n < 0 ? "-" : "") + out;
}

std::string num1(double x) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "%.1f", x);
  std::string s(buf);
  size_t dot = s.find('.');
  if (dot != std::string::npos) s.replace(dot, 1, sep("_decimal", ","));
  return s;
}

const std::vector<std::string>& i18n_missing() { return g_missing; }
void i18n_clear_missing() {
  Lock l(g_missing_mu);
  g_missing.clear();
}

std::vector<std::string> i18n_keys(const std::string& code) {
  std::vector<std::string> out;
  size_t i = find(code);
  if (i == (size_t)-1) return out;
  for (const auto& kv : g_tables[i].text) out.push_back(kv.first);
  std::sort(out.begin(), out.end());
  return out;
}
