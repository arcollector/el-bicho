// Audacious: se le pasa la lista por la línea de comandos y se le pregunta con audtool.
#include <cstdlib>

#include "core/i18n.h"
#include "core/strutil.h"
#include "os/fs.h"
#include "os/process.h"
#include "os/thread.h"
#include "play/player.h"

namespace {

class Audacious : public Player {
 public:
  explicit Audacious(const std::string& exe) : exe_(exe) {
    // audtool viene con Audacious: al lado del ejecutable si la ruta es completa, si no en el PATH.
    std::string dir = path_parent(exe);
    audtool_ = dir.empty() ? "audtool" : join_path(dir, "audtool");
  }
  const char* name() const override { return "Audacious"; }

  bool open(const std::string& playlist, bool enqueue, std::string* err, int start) override {
    std::vector<std::string> args;
    if (enqueue) args.push_back("-e");  // encolar; sin -e reemplaza la lista y reproduce
    args.push_back(playlist);
    std::string e;
    if (!spawn_process(exe_, args, &e)) {
      if (err) *err = t("player.not_found", {{"path", exe_}, {"error", e}});
      return false;
    }
    // Arranca del primero: cuando ya tiene la lista, se salta al pedido (hasta 3 s; audtool cuenta desde 1).
    if (!enqueue && start > 0)
      for (int i = 0; i < 30; ++i) {
        sleep_ms(100);
        std::string out;
        if (run_capture(audtool_, {"playlist-length"}, out, 1000) && std::atoi(trim(out).c_str()) > start) {
          run_capture(audtool_, {"playlist-jump", std::to_string(start + 1)}, out, 1000);
          run_capture(audtool_, {"playback-play"}, out, 1000);
          break;
        }
      }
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
                      "current-song-length-seconds", "current-song", "get-volume"},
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
    if (l.size() >= 6 && !trim(l[5]).empty()) np.volume = std::atoi(l[5].c_str());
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
  bool open(const std::string&, bool, std::string* err, int) override {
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
