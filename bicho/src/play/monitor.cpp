#include "play/monitor.h"

PlayerMonitor::~PlayerMonitor() { stop(); }

void PlayerMonitor::start(std::function<void()> on_change) {
  on_change_ = std::move(on_change);
  quit_ = false;
  thread_.start([this] { run(); });
}

void PlayerMonitor::stop() {
  quit_ = true;
  thread_.join();
}

void PlayerMonitor::set_player(int kind, const std::string& exe) {
  std::shared_ptr<Player> p(make_player(kind, exe));
  Lock l(mu_);
  player_ = p;
  poke_ = true;
}

NowPlaying PlayerMonitor::now() {
  Lock l(mu_);
  return now_;
}

bool PlayerMonitor::open(const std::string& playlist, bool enqueue, std::string* err) {
  std::shared_ptr<Player> p;
  {
    Lock l(mu_);
    p = player_;
  }
  bool ok = p && p->open(playlist, enqueue, err);
  poke_ = true;
  return ok;
}

bool PlayerMonitor::command(PlayerCmd c) {
  std::shared_ptr<Player> p;
  {
    Lock l(mu_);
    p = player_;
  }
  bool ok = p && p->command(c);
  poke_ = true;
  return ok;
}

std::string PlayerMonitor::player_name() {
  Lock l(mu_);
  return player_ ? player_->name() : "";
}

void PlayerMonitor::run() {
  while (!quit_) {
    std::shared_ptr<Player> p;
    {
      Lock l(mu_);
      p = player_;
    }
    int vol = want_volume_.exchange(-1);
    if (p && vol >= 0) p->set_volume(vol);
    NowPlaying np = p ? p->status() : NowPlaying();
    bool changed = false;
    {
      Lock l(mu_);
      if (np != now_) {
        now_ = np;
        changed = true;
      }
    }
    if (changed && on_change_) on_change_();
    // Un segundo, de a pedacitos para salir rápido o reaccionar a un poke.
    for (int i = 0; i < 20 && !quit_ && !poke_; ++i) sleep_ms(50);
    if (poke_) {
      poke_ = false;
      if (want_volume_ < 0) sleep_ms(150);  // que el reproductor alcance a cambiar (el volumen, enseguida)
    }
  }
}
