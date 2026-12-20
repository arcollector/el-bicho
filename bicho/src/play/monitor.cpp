#include "play/monitor.h"

#include "scan/library.h"  // path_key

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

bool PlayerMonitor::open(const std::string& playlist, bool enqueue, std::string* err, int start,
                         const std::string& start_file) {
  std::shared_ptr<Player> p;
  {
    Lock l(mu_);
    p = player_;
    jump_index_ = -1;
  }
  bool ok = p && p->open(playlist, enqueue, err);
  if (ok && !enqueue && start > 0) {
    Lock l(mu_);
    jump_file_ = start_file;
    jump_index_ = start;
    jump_tries_ = jump_ok_ = 0;
  }
  poke_ = true;
  return ok;
}

bool PlayerMonitor::set_volume_now(int pct) {
  std::shared_ptr<Player> p;
  {
    Lock l(mu_);
    p = player_;
  }
  bool ok = p && p->set_volume(pct);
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

bool PlayerMonitor::remove(const std::string& file) {
  std::shared_ptr<Player> p;
  {
    Lock l(mu_);
    p = player_;
    jump_index_ = -1;  // los puestos se corren
  }
  bool ok = p && p->remove(file);
  poke_ = true;
  return ok;
}

bool PlayerMonitor::relist(const std::string& playlist, const std::vector<std::string>& files, const std::vector<bool>& out) {
  std::shared_ptr<Player> p;
  {
    Lock l(mu_);
    p = player_;
    jump_index_ = -1;  // los puestos se corren
  }
  bool ok = p && p->relist(playlist, files, out);
  poke_ = true;
  return ok;
}

void PlayerMonitor::seek_when_playing(const std::string& file, int sec) {
  {
    Lock l(mu_);
    seek_file_ = file;
    seek_sec_ = sec;
    seek_tries_ = 0;
  }
  poke_ = true;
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
    int to = want_seek_.exchange(-1);
    if (p && to >= 0) p->seek(to);
    NowPlaying np = p ? p->status() : NowPlaying();
    // Un momento guardado: cuando su tema ya suena, al segundo pedido.
    std::string sf;
    int ss = -1;
    {
      Lock l(mu_);
      if (seek_sec_ >= 0 && ++seek_tries_ > 40) seek_sec_ = -1;
      sf = seek_file_;
      ss = seek_sec_;
    }
    if (p && ss >= 0 && np.state == NowPlaying::Playing && path_key(np.file) == path_key(sf) && p->seek(ss)) {
      {
        Lock l(mu_);
        if (seek_sec_ == ss && seek_file_ == sf) seek_sec_ = -1;
      }
      np = p->status();
    }
    // La lista recién mandada: hasta que suene el tema pedido (y siga sonando un rato: Winamp, al
    // terminar de cargar, a veces vuelve al primero).
    int ji = -1;
    std::string jf;
    {
      Lock l(mu_);
      if (jump_index_ >= 0 && ++jump_tries_ > 40) jump_index_ = -1;
      ji = jump_index_;
      jf = jump_file_;
    }
    if (p && ji >= 0) {
      if (np.running && path_key(np.file) == path_key(jf)) {
        Lock l(mu_);
        if (++jump_ok_ >= 4) jump_index_ = -1;
      } else if (np.running) {
        {
          Lock l(mu_);
          jump_ok_ = 0;
        }
        if (p->jump(ji)) np = p->status();
      }
    }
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
    // Esperando para saltar a un momento: más seguido, que no se escuche el principio.
    int waits = ss >= 0 || ji >= 0 ? 5 : 20;
    for (int i = 0; i < waits && !quit_ && !poke_; ++i) sleep_ms(50);
    if (poke_) {
      poke_ = false;
      if (want_volume_ < 0) sleep_ms(150);  // que el reproductor alcance a cambiar (el volumen, enseguida)
    }
  }
}
