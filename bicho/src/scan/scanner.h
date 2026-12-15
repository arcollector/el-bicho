#pragma once
// El escaneo en segundo plano: dos pasadas (contar carpetas con audio, después leerlas) en un hilo
// aparte. La ventana pide una copia del estado con snapshot() cuando le avisan que cambió.
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "os/thread.h"
#include "scan/model.h"
#include "scan/walk.h"

// Una carpeta a escanear y la raíz bajo la que se guarda.
struct ScanTarget {
  std::string root;   // raíz registrada (C:\Musica)
  std::string path;   // lo que se recorre: la raíz o una carpeta adentro
};

// Qué raíces quedan al escanear `paths`: si una carpeta ya está adentro de una raíz, usa esa;
// si no, pasa a ser raíz nueva; si una raíz vieja queda adentro de una nueva, se absorbe.
// Un servidor (Navidrome) cuyo catálogo se baja después de las carpetas. `if_changed`: solo si el
// servidor escaneó desde la última vez.
struct RemoteSource {
  std::string url, key;
  bool if_changed = false;
};

struct RootPlan {
  std::vector<ScanTarget> targets;
  std::vector<RemoteSource> remotes;
  std::vector<std::string> roots;                               // la lista nueva completa
  std::vector<std::pair<std::string, std::string>> absorbed;    // raíz vieja → raíz nueva que la contiene
};
RootPlan plan_roots(const std::vector<std::string>& paths, const std::vector<std::string>& roots);

struct ScanLogLine {
  bool ok = true;
  std::string text;
};

struct ScanStatus {
  enum Phase { Idle, Counting, Reading, Done, Cancelled, Failed } phase = Idle;
  int folders_total = 0;    // discos encontrados en la primera pasada
  int folders_done = 0;
  int tracks = 0, nfos = 0, errors = 0;
  int read = 0, skipped = 0, removed = 0;   // leídos de nuevo, sin cambios, borrados del índice
  std::string current;          // archivo o carpeta que se está leyendo
  std::string current_album;    // "Nasum — Shift (2004)" mientras se lee
  std::vector<ScanLogLine> log; // las últimas líneas
  int log_total = 0;            // líneas agregadas desde el principio (para no repetirlas)
  std::string error;            // si phase == Failed
  std::string remote_error;     // un servidor que no contestó o no aceptó la clave
  double seconds = 0;
  bool busy() const { return phase == Counting || phase == Reading; }
  int percent() const;
};

// Arma un disco a partir de su carpeta: nombre, .nfo y tags. `errors` junta los archivos que no se pudieron leer.
AlbumInfo read_album(const AlbumDir& dir, const std::string& root, std::vector<WalkError>* errors);
// "As I Lay Dying — Shadows Are Security (2005) · flac · .nfo"
std::string album_line(const AlbumInfo& a);

class Scanner {
 public:
  ~Scanner();
  // Arranca en otro hilo. `on_change` se llama desde ese hilo (como mucho cada ~50 ms).
  bool start(const std::string& db_path, const RootPlan& plan, std::function<void()> on_change);
  void cancel();
  void wait();
  ScanStatus snapshot();
  bool busy();

 private:
  void run();
  void changed(bool force = false);
  void log(bool ok, const std::string& text);

  Thread thread_;
  Mutex mu_;
  ScanStatus st_;
  std::atomic<bool> cancel_{false};
  std::string db_path_;
  RootPlan plan_;
  std::function<void()> on_change_;
  double last_notify_ = 0;
};

// "listo: 3.412 carpetas · 52.118 temas · 1.130 .nfo · 14 errores"
std::string scan_summary(const ScanStatus& s);
