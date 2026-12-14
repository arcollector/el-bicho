#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

#include "core/i18n.h"
#include "os/process.h"

extern char** environ;

namespace {

std::vector<char*> argv_of(const std::string& exe, const std::vector<std::string>& args) {
  std::vector<char*> v;
  v.push_back(const_cast<char*>(exe.c_str()));
  for (const std::string& a : args) v.push_back(const_cast<char*>(a.c_str()));
  v.push_back(nullptr);
  return v;
}

double now_ms() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

// Los reproductores que lanzamos siguen solos; cuando salen se cosechan acá (sin tocar SIGCHLD,
// que con varios hilos y run_capture daría carreras).
std::vector<pid_t> g_children;

void reap_children() {
  for (size_t i = 0; i < g_children.size();) {
    if (waitpid(g_children[i], nullptr, WNOHANG) != 0) g_children.erase(g_children.begin() + i);
    else ++i;
  }
}

}  // namespace

bool spawn_process(const std::string& exe, const std::vector<std::string>& args, std::string* err) {
  reap_children();
  std::vector<char*> argv = argv_of(exe, args);
  posix_spawn_file_actions_t fa;
  posix_spawn_file_actions_init(&fa);
  posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
  pid_t pid;
  int rc = posix_spawnp(&pid, exe.c_str(), &fa, nullptr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&fa);
  if (rc != 0) {
    if (err) *err = rc == ENOENT ? t("os.not_found") : std::string(std::strerror(rc));
    return false;
  }
  g_children.push_back(pid);
  return true;
}

bool run_capture(const std::string& exe, const std::vector<std::string>& args, std::string& out, int timeout_ms,
                 const std::atomic<bool>* cancel) {
  out.clear();
  int p[2];
  // O_CLOEXEC: que otro programa lanzado a la vez no se quede con la punta de escritura.
  if (pipe2(p, O_CLOEXEC) != 0) return false;
  std::vector<char*> argv = argv_of(exe, args);
  posix_spawn_file_actions_t fa;
  posix_spawn_file_actions_init(&fa);
  posix_spawn_file_actions_adddup2(&fa, p[1], 1);
  posix_spawn_file_actions_adddup2(&fa, p[1], 2);
  posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
  pid_t pid;
  int rc = posix_spawnp(&pid, exe.c_str(), &fa, nullptr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&fa);
  close(p[1]);
  if (rc != 0) {
    close(p[0]);
    return false;
  }
  double end = now_ms() + timeout_ms;
  char buf[4096];
  for (;;) {
    int left = (int)(end - now_ms());
    if (left <= 0 || (cancel && *cancel)) {
      kill(pid, SIGKILL);
      break;
    }
    pollfd pf{p[0], POLLIN, 0};
    if (poll(&pf, 1, left < 100 ? left : 100) <= 0) continue;  // de a 100 ms, para ver `cancel`
    ssize_t n = read(p[0], buf, sizeof buf);
    if (n <= 0) break;
    out.append(buf, (size_t)n);
  }
  close(p[0]);
  int status = 0;
  waitpid(pid, &status, 0);
  return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
