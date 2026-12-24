// System fallback fonts: when none of the program's fonts has a character (Korean, Japanese, Chinese,
// symbols), it is looked up in the installed fonts, like browsers do.
//   Windows: the system's own fallback list (registry, FontLink\SystemLink) and some well-known ones,
//            in the Windows Fonts folder.
//   Linux:   the usual font folders (no fontconfig: the program only needs libc and libX11).
// A font is read whole only when needed. For each file read we keep which characters it has (basic
// plane) so it is not read again; if it has the wanted character, it stays loaded.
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
#include "gui/win_text.h"
#else
#include <dirent.h>
#include <sys/stat.h>
#include <cstdlib>
#endif

namespace {

bool g_enabled = true;

struct Candidate {
  std::string path;
  bool read = false;               // already read once
  bool broken = false;             // could not be read or is not a font
  std::vector<uint8_t> bmp_cover;  // one bit per character from U+0000 to U+FFFF, across all its faces
};

struct Loaded {
  std::vector<unsigned char> bytes;
  std::vector<std::unique_ptr<Font>> faces;
};

struct SystemFonts {
  bool listed = false;
  std::vector<Candidate> cands;
  std::vector<std::unique_ptr<Loaded>> loaded;  // alive for the whole program
  std::unordered_map<uint32_t, Font*> found;    // character -> font (nullptr: in none)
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
  // NT: the path in UTF-16. 9x: in ANSI (_wfopen does not work there).
  FILE* f = win_is_nt() ? _wfopen(widen(path).c_str(), L"rb") : std::fopen(to_ansi(path).c_str(), "rb");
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
  // A functions: they work on 9x and NT (Windows paths and font names are ASCII).
  char win[MAX_PATH];
  UINT n = GetWindowsDirectoryA(win, MAX_PATH);
  if (!n || n >= MAX_PATH) return;
  std::string dir = from_ansi(win, n) + "\\Fonts\\";
  std::vector<std::string> names;
  // The Windows fallback list: "FILE.TTC,Name" per line, for each UI font (NT only).
  HKEY k;
  if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\FontLink\\SystemLink", 0,
                    KEY_READ, &k) == ERROR_SUCCESS) {
    for (const char* face : {"Segoe UI", "Tahoma", "Microsoft Sans Serif", "Arial"}) {
      DWORD type = 0, bytes = 0;
      if (RegQueryValueExA(k, face, nullptr, &type, nullptr, &bytes) != ERROR_SUCCESS || type != REG_MULTI_SZ) continue;
      std::vector<char> buf(bytes + 2, 0);
      if (RegQueryValueExA(k, face, nullptr, nullptr, (LPBYTE)buf.data(), &bytes) != ERROR_SUCCESS) continue;
      for (const char* p = buf.data(); *p; p += strlen(p) + 1) {
        std::string line = from_ansi(p, strlen(p));
        names.push_back(line.substr(0, line.find(',')));
      }
    }
    RegCloseKey(k);
  }
  // The usual ones, in case the list is missing (XP without Asian languages, for example).
  for (const char* f : {"segoeui.ttf", "seguisym.ttf", "seguiemj.ttf", "malgun.ttf", "gulim.ttc", "batang.ttc",
                        "meiryo.ttc", "msgothic.ttc", "msyh.ttc", "msyh.ttf", "simsun.ttc", "mingliu.ttc",
                        "arialuni.ttf", "l_10646.ttf", "tahoma.ttf", "arial.ttf", "micross.ttf"})
    names.push_back(f);
  for (const std::string& name : names) {
    if (name.empty()) continue;
    std::string path = name.find(':') != std::string::npos ? name : dir + name;  // the list may contain full paths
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

// First the regular text ones and those that cover a lot; bold, italic and odd ones last.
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

// Reads the file, notes what it has and, if it has `cp`, keeps the face that draws it loaded.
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
  // First the ones already loaded.
  for (auto& l : s.loaded)
    for (auto& f : l->faces)
      if (!hit && f->has(cp)) hit = f.get();
  if (!hit) {
    list_once();
    for (Candidate& c : s.cands) {
      if (c.broken) continue;
      // A file already read is opened again only if it has the character (or it is outside the basic plane).
      if (c.read && cp < 0x10000 && !covers(c, cp)) continue;
      if ((hit = open_for(c, cp))) break;
    }
  }
  s.found[cp] = hit;
  return hit;
}
