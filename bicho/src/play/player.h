#pragma once
// El reproductor externo: Winamp (XP) o Audacious (Linux). El bicho no reproduce audio:
// arma una lista .m3u8, se la pasa al reproductor y le pregunta qué está sonando.
#include <string>
#include <vector>

struct PlaylistItem {
  std::string path;      // ruta absoluta
  std::string title;     // "Artista - Tema" (para #EXTINF)
  int duration_s = 0;
};

// Escribe la lista .m3u8 en UTF-8, sin BOM (Winamp 5 la toma como UTF-8 por la extensión; con BOM
// leería la primera línea como un archivo). En Windows con CRLF.
bool write_playlist(const std::string& path, const std::vector<PlaylistItem>& items);

enum class PlayerCmd { Play, Pause, Stop, Next, Prev };

struct NowPlaying {
  bool running = false;          // el reproductor está abierto
  enum State { Stopped, Playing, Paused } state = Stopped;
  std::string file;              // archivo actual (ruta absoluta)
  std::string title;             // lo que muestra el reproductor ("Artista - Tema")
  int pos_s = -1, len_s = -1;
  int pos_ms = -1;               // la posición con los milisegundos (Winamp); -1 = solo pos_s
  int volume = -1;               // 0..100; -1 = no se sabe
  int kbps = 0;                  // los del tema que suena; 0 = no se sabe
  bool operator==(const NowPlaying& o) const {
    return running == o.running && state == o.state && file == o.file && title == o.title && pos_s == o.pos_s && pos_ms == o.pos_ms &&
           len_s == o.len_s && volume == o.volume && kbps == o.kbps;
  }
  bool operator!=(const NowPlaying& o) const { return !(*this == o); }
};

class Player {
 public:
  virtual ~Player() = default;
  virtual const char* name() const = 0;   // "Winamp", "Audacious"
  // Reemplaza la lista y la reproduce, o la agrega al final (encolar).
  virtual bool open(const std::string& playlist, bool enqueue, std::string* err) = 0;
  virtual bool command(PlayerCmd c) = 0;
  virtual NowPlaying status() = 0;
  virtual bool set_volume(int pct) { (void)pct; return false; }  // 0..100
  // Hace sonar el tema `index` de la lista (0 = el primero). false: no está o no se pudo.
  virtual bool jump(int index) { (void)index; return false; }
  // Saca ese archivo de la lista (el que suena, si está repetido); no borra nada del disco. Si era el que
  // suena, sigue con el próximo. false: no está o no se pudo.
  virtual bool remove(const std::string& file) { (void)file; return false; }
  // Saca varios de una: cambia la lista entera por `playlist` (los que quedan) sin cortar lo que suena.
  // `files`: lo que tiene que haber ahora en la lista, en orden; `out`: cuáles salen. Si sale el que suena,
  // sigue con el próximo que quedó. false: la lista no es esa (la tocaron en el reproductor) o no se pudo.
  virtual bool relist(const std::string& playlist, const std::vector<std::string>& files, const std::vector<bool>& out) {
    (void)playlist, (void)files, (void)out;
    return false;
  }
  // Salta a ese segundo del tema que suena (false: no suena nada o no se pudo).
  virtual bool seek(int sec) { (void)sec; return false; }
  // The player was just started and the list has not reached it yet (status() hands it over when it can).
  // A program that exits right after open() calls status() until this is false.
  virtual bool starting() { return false; }
};

// `kind`: PLAYER_WINAMP o PLAYER_AUDACIOUS (core/config.h). `exe`: la ruta de ajustes.
Player* make_player(int kind, const std::string& exe);
