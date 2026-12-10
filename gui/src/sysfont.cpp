// Fuentes de reserva del sistema: cuando ninguna fuente del programa tiene un carácter (coreano, japonés,
// chino, símbolos), se busca en las fuentes instaladas, como hacen los navegadores.
//   Windows: la lista de respaldo del propio sistema (registro, FontLink\SystemLink) y algunas conocidas,
//            en la carpeta Fonts de Windows.
//   Linux:   las carpetas de fuentes de siempre (sin fontconfig: el programa solo pide libc y libX11).
// Una fuente se lee entera recién cuando hace falta. De cada archivo leído queda qué caracteres tiene (del
// plano básico) para no volver a leerlo; si tiene el carácter buscado, queda cargada.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "gui/font.h"
#include "stb/stb_truetype.h"

#ifdef _WIN32
#include "utf16.h"
#else
#include <dirent.h>
#include <sys/stat.h>
#include <cstdlib>
#endif

namespace {

bool g_enabled = true;

struct Candidate {
  std::string path;
  bool read = false;               // ya se leyó una vez
  bool broken = false;             // no se pudo leer o no es una fuente
  std::vector<uint8_t> bmp_cover;  // bit por carácter de U+0000 a U+FFFF, de todas sus caras
};

struct Loaded {
  std::vector<unsigned char> bytes;
  std::vector<std::unique_ptr<Font>> faces;
};

struct SystemFonts {
  bool listed = false;
  std::vector<Candidate> cands;
  std::vector<std::unique_ptr<Loaded>> loaded;  // vivas mientras dure el programa
  std::unordered_map<uint32_t, Font*> found;    // carácter -> fuente (nullptr: no está en ninguna)
};

SystemFonts& sys() {
  static SystemFonts s;
  return s;
}

std::string lower(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
  return s;
}

bool read_file(const std::string& path, std::vector<unsigned char>& out) {
#ifdef _WIN32
  FILE* f = _wfopen(widen(path).c_str(), L"rb");
#else
  FILE* f = std::fopen(path.c_str(), "rb");
#endif
  if (!f) return false;
  std::fseek(f, 0, SEEK_END);
  long n = std::ftell(f);
  std::fseek(f, 0, SEEK_SET);
  if (n <= 0 || n > (64L << 20)) {
    std::fclose(f);
    return false;
  }
  out.resize((size_t)n);
  bool ok = std::fread(out.data(), 1, out.size(), f) == out.size();
  std::fclose(f);
  return ok;
}

#ifdef _WIN32
void list_candidates(std::vector<std::string>& files) {
  wchar_t win[MAX_PATH];
  UINT n = GetWindowsDirectoryW(win, MAX_PATH);
  if (!n || n >= MAX_PATH) return;
  std::string dir = narrow(win, n) + "\\Fonts\\";
  std::vector<std::string> names;
  // La lista de respaldo de Windows: "ARCHIVO.TTC,Nombre" por línea, para cada fuente de la interfaz.
  HKEY k;
  if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\FontLink\\SystemLink", 0,
                    KEY_READ, &k) == ERROR_SUCCESS) {
    for (const wchar_t* face : {L"Segoe UI", L"Tahoma", L"Microsoft Sans Serif", L"Arial"}) {
      DWORD type = 0, bytes = 0;
      if (RegQueryValueExW(k, face, nullptr, &type, nullptr, &bytes) != ERROR_SUCCESS || type != REG_MULTI_SZ) continue;
      std::vector<wchar_t> buf(bytes / sizeof(wchar_t) + 2, 0);
      if (RegQueryValueExW(k, face, nullptr, nullptr, (LPBYTE)buf.data(), &bytes) != ERROR_SUCCESS) continue;
      for (const wchar_t* p = buf.data(); *p; p += wcslen(p) + 1) {
        std::string line = narrow(p, wcslen(p));
        names.push_back(line.substr(0, line.find(',')));
      }
    }
    RegCloseKey(k);
  }
  // Las de siempre, por si la lista no está (XP sin idiomas de Asia, por ejemplo).
  for (const char* f : {"segoeui.ttf", "seguisym.ttf", "seguiemj.ttf", "malgun.ttf", "gulim.ttc", "batang.ttc",
                        "meiryo.ttc", "msgothic.ttc", "msyh.ttc", "msyh.ttf", "simsun.ttc", "mingliu.ttc",
                        "arialuni.ttf", "l_10646.ttf", "tahoma.ttf", "arial.ttf", "micross.ttf"})
    names.push_back(f);
  for (const std::string& name : names) {
    if (name.empty()) continue;
    std::string path = name.find(':') != std::string::npos ? name : dir + name;  // la lista puede traer rutas enteras
    files.push_back(path);
  }
}
#else
void scan_dir(const std::string& dir, int depth, std::vector<std::string>& files) {
  if (depth > 5 || files.size() > 3000) return;
  DIR* d = opendir(dir.c_str());
  if (!d) return;
  while (dirent* e = readdir(d)) {
    if (e->d_name[0] == '.') continue;
    std::string p = dir + "/" + e->d_name;
    struct stat st;
    if (stat(p.c_str(), &st) != 0) continue;
    if (S_ISDIR(st.st_mode)) {
      scan_dir(p, depth + 1, files);
    } else {
      std::string l = lower(e->d_name);
      size_t dot = l.rfind('.');
      std::string ext = dot == std::string::npos ? "" : l.substr(dot);
      if (ext == ".ttf" || ext == ".ttc" || ext == ".otf" || ext == ".otc") files.push_back(p);
    }
  }
  closedir(d);
}

// Primero las de texto común y las que cubren mucho; las negritas, cursivas y raras, al final.
int rank(const std::string& path) {
  std::string l = lower(path.substr(path.rfind('/') + 1));
  int r = 50;
  if (l.find("notosanscjk") != std::string::npos || l.find("droidsansfallback") != std::string::npos ||
      l.find("wqy") != std::string::npos || l.find("unifont") != std::string::npos)
    r = 10;
  else if (l.find("dejavusans") != std::string::npos || l.find("notosans") != std::string::npos ||
           l.find("liberationsans") != std::string::npos || l.find("freesans") != std::string::npos)
    r = 20;
  else if (l.find("emoji") != std::string::npos || l.find("symbol") != std::string::npos)
    r = 30;
  for (const char* bad : {"bold", "italic", "oblique", "light", "thin", "black", "heavy", "medium", "semi", "extra",
                          "condensed", "mono", "serif"})
    if (l.find(bad) != std::string::npos) r += 100;
  return r;
}

void list_candidates(std::vector<std::string>& files) {
  std::vector<std::string> found;
  for (const char* d : {"/usr/share/fonts", "/usr/local/share/fonts", "/usr/X11R6/lib/X11/fonts"}) scan_dir(d, 0, found);
  if (const char* home = std::getenv("HOME")) {
    scan_dir(std::string(home) + "/.fonts", 0, found);
    scan_dir(std::string(home) + "/.local/share/fonts", 0, found);
  }
  std::stable_sort(found.begin(), found.end(), [](const std::string& a, const std::string& b) { return rank(a) < rank(b); });
  if (found.size() > 400) found.resize(400);
  files.insert(files.end(), found.begin(), found.end());
}
#endif

void list_once() {
  SystemFonts& s = sys();
  if (s.listed) return;
  s.listed = true;
  std::vector<std::string> files;
  list_candidates(files);
  std::set<std::string> seen;
  for (const std::string& f : files)
    if (seen.insert(lower(f)).second) {
      Candidate c;
      c.path = f;
      s.cands.push_back(std::move(c));
    }
}

bool covers(const Candidate& c, uint32_t cp) {
  return cp < 0x10000 && !c.bmp_cover.empty() && (c.bmp_cover[cp >> 3] >> (cp & 7) & 1);
}

// Lee el archivo, anota qué tiene y, si tiene `cp`, deja cargada la cara que lo dibuja.
Font* open_for(Candidate& c, uint32_t cp) {
  std::unique_ptr<Loaded> l(new Loaded);
  if (!read_file(c.path, l->bytes)) {
    c.read = c.broken = true;
    return nullptr;
  }
  int count = stbtt_GetNumberOfFonts(l->bytes.data());
  if (count <= 0) count = 1;
  if (count > 16) count = 16;
  bool first = !c.read;
  if (first) c.bmp_cover.assign(0x10000 / 8, 0);
  Font* hit = nullptr;
  for (int i = 0; i < count; ++i) {
    std::unique_ptr<Font> f(new Font);
    if (!f->load(l->bytes.data(), i)) continue;
    if (first)
      for (uint32_t u = 0x20; u < 0x10000; ++u)
        if (f->has(u)) c.bmp_cover[u >> 3] |= (uint8_t)(1 << (u & 7));
    if (!hit && f->has(cp)) {
      hit = f.get();
      l->faces.push_back(std::move(f));
    }
  }
  c.read = true;
  if (first && std::all_of(c.bmp_cover.begin(), c.bmp_cover.end(), [](uint8_t b) { return b == 0; })) c.broken = true;
  if (hit) sys().loaded.push_back(std::move(l));
  return hit;
}

}  // namespace

void font_system_fallback(bool on) { g_enabled = on; }

Font* font_system_find(uint32_t cp) {
  if (!g_enabled || cp < 0x20 || cp == 0xFFFD) return nullptr;
  SystemFonts& s = sys();
  auto it = s.found.find(cp);
  if (it != s.found.end()) return it->second;
  Font* hit = nullptr;
  // Primero las que ya están cargadas.
  for (auto& l : s.loaded)
    for (auto& f : l->faces)
      if (!hit && f->has(cp)) hit = f.get();
  if (!hit) {
    list_once();
    for (Candidate& c : s.cands) {
      if (c.broken) continue;
      // Un archivo ya leído se vuelve a abrir solo si tiene el carácter (o si está fuera del plano básico).
      if (c.read && cp < 0x10000 && !covers(c, cp)) continue;
      if ((hit = open_for(c, cp))) break;
    }
  }
  s.found[cp] = hit;
  return hit;
}
