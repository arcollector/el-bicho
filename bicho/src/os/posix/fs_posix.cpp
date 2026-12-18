// Archivos, carpetas e hilos en Linux.
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "core/i18n.h"
#include "os/fs.h"
#include "os/thread.h"

namespace {

std::string errno_text(int e) {
  switch (e) {
    case ENOENT: return t("os.not_found");
    case EACCES:
    case EPERM: return t("os.no_permission");
    case ENOTDIR: return t("os.not_folder");
    case ELOOP: return t("os.too_many_links");
    default: return std::strerror(e);
  }
}

}  // namespace

bool list_dir(const std::string& path, std::vector<DirEntry>& out, std::string* err) {
  out.clear();
  DIR* d = opendir(path.c_str());
  if (!d) {
    if (err) *err = errno_text(errno);
    return false;
  }
  int dfd = dirfd(d);
  while (dirent* e = readdir(d)) {
    const char* n = e->d_name;
    if (n[0] == '.' && (n[1] == 0 || (n[1] == '.' && n[2] == 0))) continue;
    struct stat st;
    if (fstatat(dfd, n, &st, AT_SYMLINK_NOFOLLOW) != 0) continue;
    DirEntry de;
    de.name = n;
    de.is_link = S_ISLNK(st.st_mode);
    if (de.is_link) {
      struct stat tgt;
      if (fstatat(dfd, n, &tgt, 0) == 0) de.is_dir = S_ISDIR(tgt.st_mode);
    } else {
      de.is_dir = S_ISDIR(st.st_mode);
    }
    de.hidden = n[0] == '.';
    de.size = st.st_size;
    de.mtime = st.st_mtime;
    out.push_back(std::move(de));
  }
  closedir(d);
  return true;
}

FileInfo file_info(const std::string& path) {
  FileInfo fi;
  struct stat st;
  if (stat(path.c_str(), &st) != 0) return fi;
  fi.exists = true;
  fi.is_dir = S_ISDIR(st.st_mode);
  fi.size = st.st_size;
  fi.mtime = st.st_mtime;
  return fi;
}

std::string absolute_path(const std::string& p) {
  if (p.empty() || p[0] == '/') return p;
  char buf[PATH_MAX];
  if (!getcwd(buf, sizeof buf)) return p;
  return join_path(buf, p);
}

bool FileReader::open(const std::string& path) {
  close();
  int flags = O_RDONLY | O_CLOEXEC;
#ifdef O_LARGEFILE
  flags |= O_LARGEFILE;  // Linux de 32 bits: los volcados pasan de 2 GB
#endif
  int fd = ::open(path.c_str(), flags);
  if (fd < 0) return false;
  h_ = fd;
  return true;
}

long FileReader::read(char* buf, size_t n) {
  if (h_ < 0) return -1;
  for (;;) {
    ssize_t got = ::read((int)h_, buf, n);
    if (got < 0 && errno == EINTR) continue;
    return (long)got;
  }
}

void FileReader::close() {
  if (h_ >= 0) ::close((int)h_);
  h_ = -1;
}

bool FileWriter::open(const std::string& path) {
  close();
  int flags = O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC;
#ifdef O_LARGEFILE
  flags |= O_LARGEFILE;  // los modelos grandes pasan de 2 GB
#endif
  int fd = ::open(path.c_str(), flags, 0644);
  if (fd < 0) return false;
  h_ = fd;
  return true;
}

bool FileWriter::write(const char* data, size_t n) {
  if (h_ < 0) return false;
  while (n > 0) {
    ssize_t put = ::write((int)h_, data, n);
    if (put < 0 && errno == EINTR) continue;
    if (put <= 0) return false;
    data += put;
    n -= (size_t)put;
  }
  return true;
}

void FileWriter::close() {
  if (h_ >= 0) ::close((int)h_);
  h_ = -1;
}

bool rename_file(const std::string& from, const std::string& to) { return ::rename(from.c_str(), to.c_str()) == 0; }

bool read_file(const std::string& path, std::string& out, size_t max) {
  out.clear();
  int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  char buf[65536];
  bool ok = true;
  while (out.size() < max) {
    size_t want = std::min(sizeof buf, max - out.size());
    ssize_t got = read(fd, buf, want);
    if (got < 0) {
      if (errno == EINTR) continue;
      ok = false;
      break;
    }
    if (got == 0) break;
    out.append(buf, (size_t)got);
  }
  close(fd);
  return ok;
}

bool write_file_atomic(const std::string& path, const std::string& data) {
  std::string tmp = path + ".tmp";
  int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (fd < 0) return false;
  size_t off = 0;
  bool ok = true;
  while (off < data.size()) {
    ssize_t n = write(fd, data.data() + off, data.size() - off);
    if (n < 0) {
      if (errno == EINTR) continue;
      ok = false;
      break;
    }
    off += (size_t)n;
  }
  ok = fsync(fd) == 0 && ok;
  close(fd);
  if (ok) ok = rename(tmp.c_str(), path.c_str()) == 0;
  if (!ok) unlink(tmp.c_str());
  return ok;
}

bool append_file(const std::string& path, const std::string& data) {
  int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
  if (fd < 0) return false;
  size_t off = 0;
  bool ok = true;
  while (off < data.size()) {
    ssize_t n = write(fd, data.data() + off, data.size() - off);
    if (n < 0) {
      if (errno == EINTR) continue;
      ok = false;
      break;
    }
    off += (size_t)n;
  }
  close(fd);
  return ok;
}

bool make_dirs(const std::string& path) {
  std::string p = clean_path(path);
  if (p.empty()) return false;
  FileInfo fi = file_info(p);
  if (fi.exists) return fi.is_dir;
  std::string parent = path_parent(p);
  if (!parent.empty() && parent != p && !make_dirs(parent)) return false;
  return mkdir(p.c_str(), 0755) == 0 || errno == EEXIST;
}

bool remove_file(const std::string& path) { return unlink(path.c_str()) == 0; }

std::string exe_dir() {
  char buf[PATH_MAX];
  ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
  if (n <= 0) return ".";
  return path_parent(std::string(buf, (size_t)n));
}

std::string home_dir() {
  const char* h = std::getenv("HOME");
  return h && *h ? clean_path(h) : "/";
}

std::string data_dir() {
  std::string dir = exe_dir();
  // Portable si hay un bicho.ini al lado del ejecutable; si no, ~/.config/bicho.
  if (file_info(join_path(dir, "bicho.ini")).exists) return dir;
  const char* x = std::getenv("XDG_CONFIG_HOME");
  std::string base = x && *x ? std::string(x) : join_path(home_dir(), ".config");
  std::string d = join_path(base, "bicho");
  make_dirs(d);
  return d;
}

std::vector<std::string> all_disk_roots() {
  std::vector<std::string> out{home_dir()};
  for (const char* base : {"/mnt", "/media"}) {
    std::vector<DirEntry> es;
    if (!list_dir(base, es)) continue;
    for (const DirEntry& e : es) {
      if (!e.is_dir) continue;
      std::string p = join_path(base, e.name);
      // /media/usuario/DISCO: un nivel más.
      if (std::strcmp(base, "/media") == 0) {
        std::vector<DirEntry> sub;
        if (list_dir(p, sub)) {
          bool any = false;
          for (const DirEntry& s : sub)
            if (s.is_dir) {
              out.push_back(join_path(p, s.name));
              any = true;
            }
          if (any) continue;
        }
      }
      out.push_back(p);
    }
  }
  return out;
}

std::string clean_path(const std::string& in) {
  std::string p;
  p.reserve(in.size());
  for (char c : in) {
    if (c == '/' && !p.empty() && p.back() == '/') continue;
    p += c;
  }
  while (p.size() > 1 && p.back() == '/') p.pop_back();
  return p;
}

std::string join_path(const std::string& a, const std::string& b) {
  if (a.empty()) return b;
  if (a.back() == '/') return a + b;
  return a + '/' + b;
}

std::string path_name(const std::string& p) {
  size_t e = p.size();
  while (e > 0 && p[e - 1] == '/') --e;
  size_t s = e;
  while (s > 0 && p[s - 1] != '/') --s;
  return p.substr(s, e - s);
}

std::string path_parent(const std::string& p) {
  size_t e = p.size();
  while (e > 0 && p[e - 1] == '/') --e;
  while (e > 0 && p[e - 1] != '/') --e;
  if (e == 0) return "";
  while (e > 1 && p[e - 1] == '/') --e;
  return p.substr(0, e);
}

bool path_equal(const std::string& a, const std::string& b) { return clean_path(a) == clean_path(b); }

bool path_under(const std::string& p0, const std::string& root0, std::string* rel) {
  std::string p = clean_path(p0), root = clean_path(root0);
  if (p.compare(0, root.size(), root) != 0) return false;
  size_t cut = root.size();
  if (p.size() > cut) {
    if (root != "/") {
      if (p[cut] != '/') return false;
      ++cut;
    }
  }
  if (rel) *rel = p.substr(cut);
  return true;
}

std::vector<std::string> utf8_args(int argc, char** argv) { return std::vector<std::string>(argv, argv + argc); }

void console_utf8() {}

// --- Hilos ----------------------------------------------------------------------

static_assert(sizeof(pthread_mutex_t) <= 64, "Mutex::storage_ chico");

Mutex::Mutex() { pthread_mutex_init(new (storage_) pthread_mutex_t, nullptr); }
Mutex::~Mutex() { pthread_mutex_destroy(reinterpret_cast<pthread_mutex_t*>(storage_)); }
void Mutex::lock() { pthread_mutex_lock(reinterpret_cast<pthread_mutex_t*>(storage_)); }
void Mutex::unlock() { pthread_mutex_unlock(reinterpret_cast<pthread_mutex_t*>(storage_)); }

struct ThreadEntry {
  static void* run(void* p) {
    Thread::entry(static_cast<Thread*>(p));
    return nullptr;
  }
};

bool Thread::start(std::function<void()> fn) {
  join();
  fn_ = std::move(fn);
  pthread_t* t = new pthread_t;
  if (pthread_create(t, nullptr, ThreadEntry::run, this) != 0) {
    delete t;
    return false;
  }
  handle_ = t;
  return true;
}

void Thread::join() {
  if (!handle_) return;
  pthread_t* t = static_cast<pthread_t*>(handle_);
  pthread_join(*t, nullptr);
  delete t;
  handle_ = nullptr;
}

Thread::~Thread() { join(); }

void sleep_ms(int ms) { usleep((useconds_t)ms * 1000); }

bool remove_tree(const std::string& path) {
  std::vector<DirEntry> es;
  if (list_dir(path, es)) {
    for (const DirEntry& e : es) {
      std::string p = join_path(path, e.name);
      if (e.is_dir && !e.is_link) remove_tree(p);
      else unlink(p.c_str());
    }
  }
  return rmdir(path.c_str()) == 0;
}

std::string temp_dir() {
  const char* t = std::getenv("TMPDIR");
  return t && *t ? clean_path(t) : "/tmp";
}

namespace {
std::string autostart_file() {
  const char* x = std::getenv("XDG_CONFIG_HOME");
  std::string dir = x && *x ? std::string(x) : join_path(home_dir(), ".config");
  return join_path(join_path(dir, "autostart"), "bicho.desktop");
}
}  // namespace

bool autostart_enabled() { return file_info(autostart_file()).exists; }

std::string app_value(const char*) { return ""; }
bool set_app_value(const char*, const std::string&) { return false; }

bool set_autostart(bool on) {
  std::string f = autostart_file();
  if (!on) return !file_info(f).exists || remove_file(f);
  if (!make_dirs(path_parent(f))) return false;
  std::string exe = join_path(exe_dir(), "bicho");
  return write_file_atomic(f, "[Desktop Entry]\nType=Application\nName=BiCHO\nExec=\"" + exe +
                                  "\"\nX-GNOME-Autostart-enabled=true\n");
}

std::string system_language() {
  // Como gettext: LC_ALL, después LC_MESSAGES, después LANG ("es_AR.UTF-8" -> "es"). "C" y "POSIX" no dicen nada.
  for (const char* v : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
    const char* s = std::getenv(v);
    if (!s || !*s) continue;
    std::string l(s);
    if (l == "C" || l == "POSIX" || l.rfind("C.", 0) == 0) return "";
    return l.substr(0, l.find_first_of("_.@"));
  }
  return "";
}

bool is_local_disk(const std::string&) { return true; }
