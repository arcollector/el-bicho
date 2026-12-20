#pragma once
// Le pregunta al reproductor qué suena, una vez por segundo, en un hilo aparte (audtool tarda
// unos ms y Winamp puede estar colgado: la ventana no espera a ninguno de los dos).
#include <atomic>
#include <functional>
#include <memory>
#include <string>

#include "os/thread.h"
#include "play/player.h"

class PlayerMonitor {
 public:
  ~PlayerMonitor();
  // `on_change` se llama desde el hilo del monitor cuando cambia algo.
  void start(std::function<void()> on_change);
  void stop();
  // Cambiar de reproductor (desde ajustes).
  void set_player(int kind, const std::string& exe);
  NowPlaying now();
  // Para ver el cambio enseguida después de un play/pausa, sin esperar el segundo.
  void poke() { poke_ = true; }

  // Las acciones van directo al reproductor (desde el hilo de la ventana).
  // `start` > 0: después, que suene el tema `start` (`start_file`). El reproductor carga la lista a su
  // ritmo y arranca del primero: el monitor salta hasta que suene ese (hasta 10 s).
  bool open(const std::string& playlist, bool enqueue, std::string* err, int start = 0,
            const std::string& start_file = "");
  bool command(PlayerCmd c);
  bool remove(const std::string& file);  // de la lista del reproductor
  bool relist(const std::string& playlist, const std::vector<std::string>& files, const std::vector<bool>& out);
  // El volumen va desde el hilo del monitor: al arrastrar llegan muchos y solo se manda el último.
  void set_volume(int pct) {
    want_volume_ = pct;
    poke_ = true;
  }
  // Ya, desde este hilo (al cerrar el bicho no se espera al monitor).
  bool set_volume_now(int pct);
  // Cuando `file` empiece a sonar, saltar a ese segundo (volver a un momento guardado). Se espera
  // hasta 10 s a que el reproductor lo arranque.
  void seek_when_playing(const std::string& file, int sec);
  // Ya, en el tema que suena (arrastrar la barra de avance).
  void seek(int sec) {
    want_seek_ = sec;
    poke_ = true;
  }
  std::string player_name();

 private:
  void run();
  Thread thread_;
  Mutex mu_;
  std::shared_ptr<Player> player_;
  NowPlaying now_;
  std::function<void()> on_change_;
  std::atomic<bool> quit_{false}, poke_{false};
  std::atomic<int> want_volume_{-1}, want_seek_{-1};
  std::string seek_file_;  // con mu_
  int seek_sec_ = -1, seek_tries_ = 0;
  std::string jump_file_;  // con mu_
  int jump_index_ = -1, jump_tries_ = 0, jump_ok_ = 0;
};
