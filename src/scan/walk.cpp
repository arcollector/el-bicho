#include "scan/walk.h"

#include <algorithm>
#include <cctype>

#include "core/strutil.h"
#include "os/fs.h"
#include "scan/tags.h"

bool is_disc_subfolder(const std::string& name) {
  std::string l = lower_ascii(trim(name));
  for (const char* p : {"cd", "disc", "disco", "disk", "dvd", "vol", "volume"}) {
    if (!starts_with(l, p)) continue;
    size_t i = std::string(p).size();
    while (i < l.size() && (l[i] == ' ' || l[i] == '_' || l[i] == '-' || l[i] == '.')) ++i;
    size_t d = i;
    while (i < l.size() && std::isdigit((unsigned char)l[i])) ++i;
    if (i == d || i - d > 2) continue;
    // "CD1", "CD 1 - Título del disco"
    if (i == l.size() || l[i] == ' ' || l[i] == '-' || l[i] == '_' || l[i] == '(' || l[i] == '[') return true;
  }
  return false;
}

bool skip_folder(const std::string& parent, const std::string& name) {
  std::string l = lower_ascii(name);
  static const char* kAlways[] = {"$recycle.bin", "recycler", "recycled", "system volume information",
                                  "$windows.~bt", "$windows.~ws", "found.000", "lost+found", ".trash",
                                  ".trash-1000", ".cache", ".git", "__macosx", ".thumbnails", "node_modules"};
  for (const char* a : kAlways)
    if (l == a) return true;
#ifdef _WIN32
  // Solo en la raíz de una unidad: C:\WINDOWS, C:\Archivos de programa...
  if (parent.size() == 3 && parent[1] == ':') {
    static const char* kRoot[] = {"windows", "winnt", "program files", "program files (x86)",
                                  "archivos de programa", "programdata", "msocache", "i386",
                                  "$avg", "boot", "config.msi",
                                  "recovery", "perflogs", "intel", "amd", "nvidia", "drivers"};
    for (const char* r : kRoot)
      if (l == r) return true;
  }
  if (l == "application data" || l == "appdata" || l == "local settings" || l == "temporary internet files")
    return true;
#else
  if (parent == "/") {
    static const char* kRoot[] = {"proc", "sys", "dev", "run", "usr", "bin", "sbin", "lib", "lib32", "lib64",
                                  "libx32", "boot", "etc", "var", "tmp", "snap", "opt", "srv", "root"};
    for (const char* r : kRoot)
      if (l == r) return true;
  }
  if (!name.empty() && name[0] == '.') return true;  // ocultas de Linux (~/.local, ~/.wine...)
#endif
  return false;
}

namespace {

struct DirScan {
  int audio = 0;
  int64_t mtime = 0;
  std::vector<std::string> subdirs;
};

bool scan_dir(const std::string& path, DirScan& out, std::string* err) {
  std::vector<DirEntry> es;
  if (!list_dir(path, es, err)) return false;
  for (const DirEntry& e : es) {
    if (e.is_dir) {
      if (e.is_link) continue;
      if (!skip_folder(path, e.name)) out.subdirs.push_back(e.name);
      continue;
    }
    if (is_audio_file(e.name)) {
      ++out.audio;
      out.mtime = std::max(out.mtime, e.mtime);
    } else if (ends_with_icase(e.name, ".nfo")) {
      out.mtime = std::max(out.mtime, e.mtime);
    }
  }
  // Orden estable (FindFirstFile y readdir no prometen ninguno): igual que el explorador.
  std::sort(out.subdirs.begin(), out.subdirs.end(),
            [](const std::string& a, const std::string& b) { return lower_ascii(a) < lower_ascii(b); });
  return true;
}

}  // namespace

bool walk_albums(const std::string& root0, const WalkCallbacks& cb, const std::atomic<bool>& cancel) {
  std::string root = clean_path(root0);
  std::vector<std::string> stack{root};
  while (!stack.empty()) {
    if (cancel.load()) return false;
    std::string dir = stack.back();
    stack.pop_back();
    if (cb.visiting) cb.visiting(dir);
    DirScan ds;
    std::string err;
    if (!scan_dir(dir, ds, &err)) {
      if (cb.error) cb.error(WalkError{dir, err});
      continue;
    }
    AlbumDir album;
    album.path = dir;
    album.mtime = std::max(ds.mtime, file_info(dir).mtime);
    std::vector<std::string> rest;
    for (const std::string& sub : ds.subdirs) {
      if (!is_disc_subfolder(sub)) {
        rest.push_back(sub);
        continue;
      }
      std::string sp = join_path(dir, sub);
      DirScan sd;
      if (scan_dir(sp, sd, nullptr) && sd.audio > 0) {
        album.discs.push_back(sub);
        album.mtime = std::max({album.mtime, sd.mtime, file_info(sp).mtime});
        // Lo que haya adentro de un CD1 que no sea audio (Covers, Scans) no se recorre.
      } else {
        rest.push_back(sub);
      }
    }
    if (ds.audio > 0 || !album.discs.empty()) {
      if (cb.album) cb.album(album);
    }
    // En orden inverso para que la pila saque primero la primera alfabéticamente.
    for (size_t i = rest.size(); i-- > 0;) stack.push_back(join_path(dir, rest[i]));
  }
  return true;
}
