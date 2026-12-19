// Audacious: se le pasa la lista por la línea de comandos y se le pregunta con audtool.
#include <algorithm>
#include <cstdlib>

#include "core/i18n.h"
#include "core/strutil.h"
#include "os/fs.h"
#include "os/process.h"
#include "play/player.h"
#include "scan/library.h"

namespace {

class Audacious : public Player {
 public:
  explicit Audacious(const std::string& exe) : exe_(exe) {
    // audtool viene con Audacious: al lado del ejecutable si la ruta es completa, si no en el PATH.
    std::string dir = path_parent(exe);
    audtool_ = dir.empty() ? "audtool" : join_path(dir, "audtool");
  }
  const char* name() const override { return "Audacious"; }

  bool open(const std::string& playlist, bool enqueue, std::string* err) override {
    std::vector<std::string> args;
    if (enqueue) args.push_back("-e");  // encolar; sin -e reemplaza la lista y reproduce
    args.push_back(playlist);
    std::string e;
    if (!spawn_process(exe_, args, &e)) {
      if (err) *err = t("player.not_found", {{"path", exe_}, {"error", e}});
      return false;
    }
    return true;
  }

  bool jump(int index) override {
    std::string out;
    if (!run_capture(audtool_, {"playlist-length"}, out, 2000) || std::atoi(trim(out).c_str()) <= index) return false;
    // audtool cuenta desde 1.
    return run_capture(audtool_, {"playlist-jump", std::to_string(index + 1)}, out, 2000) &&
           run_capture(audtool_, {"playback-play"}, out, 2000);
  }

  bool remove(const std::string& file) override {
    std::string out;
    if (file.empty() || !run_capture(audtool_, {"playlist-length", "playlist-position", "playback-status"}, out, 2000)) return false;
    std::vector<std::string> l = split(out, '\n');
    if (l.size() < 3) return false;
    const int n = std::atoi(l[0].c_str()), cur = std::atoi(l[1].c_str());  // audtool cuenta desde 1
    const std::string state = trim(l[2]), key = path_key(file);
    // Los archivos de la lista, de a 200 por llamada: un renglón por tema.
    std::vector<int> found;
    for (int from = 1; from <= n; from += 200) {
      std::vector<std::string> args;
      for (int i = from; i <= n && i < from + 200; ++i) {
        args.push_back("playlist-song-filename");
        args.push_back(std::to_string(i));
      }
      if (!run_capture(audtool_, args, out, 4000)) return false;
      std::vector<std::string> files = split(out, '\n');
      for (size_t i = 0; i < files.size() && i < args.size() / 2; ++i)
        if (path_key(trim(files[i])) == key) found.push_back(from + (int)i);
    }
    if (found.empty()) return false;
    const int at = std::find(found.begin(), found.end(), cur) != found.end() ? cur : found[0];
    if (!run_capture(audtool_, {"playlist-delete", std::to_string(at)}, out, 2000)) return false;
    if (at == cur && state == "playing" && at < n) jump(at - 1);
    return true;
  }

  bool command(PlayerCmd c) override {
    std::string out;
    // playback-pause va y viene: pausar algo ya pausado lo haría seguir.
    if (c == PlayerCmd::Pause) {
      if (!run_capture(audtool_, {"playback-status"}, out, 2000)) return false;
      if (trim(out) != "playing") return true;
    }
    const char* cmd = "playback-play";
    switch (c) {
      case PlayerCmd::Play: cmd = "playback-play"; break;
      case PlayerCmd::Pause: cmd = "playback-pause"; break;
      case PlayerCmd::Stop: cmd = "playback-stop"; break;
      case PlayerCmd::Next: cmd = "playlist-advance"; break;
      case PlayerCmd::Prev: cmd = "playlist-reverse"; break;
    }
    return run_capture(audtool_, {cmd}, out, 2000);
  }

  NowPlaying status() override {
    NowPlaying np;
    std::string out;
    // Varios comandos en una sola llamada: una línea de respuesta por comando.
    if (!run_capture(audtool_,
                     {"playback-status", "current-song-filename", "current-song-output-length-seconds",
                      "current-song-length-seconds", "current-song", "get-volume", "current-song-bitrate-kbps"},
                     out, 2000))
      return np;
    std::vector<std::string> l = split(out, '\n');
    if (l.size() < 5) return np;
    np.running = true;
    std::string st = trim(l[0]);
    np.state = st == "playing" ? NowPlaying::Playing : st == "paused" ? NowPlaying::Paused : NowPlaying::Stopped;
    np.file = trim(l[1]);
    np.pos_s = np.state == NowPlaying::Stopped ? -1 : std::atoi(l[2].c_str());
    np.len_s = std::atoi(l[3].c_str());
    if (np.len_s <= 0) np.len_s = -1;
    np.title = trim(l[4]);
    if (l.size() >= 6 && !trim(l[5]).empty()) np.volume = std::min(100, std::max(0, std::atoi(l[5].c_str())));
    if (l.size() >= 7) np.kbps = std::max(0, std::atoi(l[6].c_str()));
    return np;
  }

  bool set_volume(int pct) override {
    std::string out;
    return run_capture(audtool_, {"set-volume", std::to_string(pct < 0 ? 0 : pct > 100 ? 100 : pct)}, out, 2000);
  }

  bool seek(int sec) override {
    std::string out;
    return sec >= 0 && run_capture(audtool_, {"playback-seek", std::to_string(sec)}, out, 2000);
  }

 private:
  std::string exe_, audtool_;
};

#ifndef _WIN32
// En Linux no hay Winamp: se avisa al querer usarlo.
class NoWinamp : public Player {
 public:
  const char* name() const override { return "Winamp"; }
  bool open(const std::string&, bool, std::string* err) override {
    if (err) *err = t("player.winamp_linux");
    return false;
  }
  bool command(PlayerCmd) override { return false; }
  NowPlaying status() override { return NowPlaying(); }
};
#endif

}  // namespace

#ifdef _WIN32
Player* make_winamp(const std::string& exe);
#endif

Player* make_player(int kind, const std::string& exe) {
  if (kind == 0) {
#ifdef _WIN32
    return make_winamp(exe);
#else
    return new NoWinamp();
#endif
  }
  return new Audacious(exe);
}
