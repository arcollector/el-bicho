// bicho(.exe): la ventana. Fase 2: chat con datos de muestra, texto seleccionable y campos editables.
// Fase 3: escáner en segundo plano, índice y ajustes guardados en bicho.ini.
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <map>
#include <cstring>
#include <set>
#include <string>

#include "core/config.h"
#include "core/i18n.h"
#include "core/version.h"
#include "core/strutil.h"
#include "os/fs.h"
#include "gui/overlay.h"
#include "gui/popup.h"
#include "gui/window.h"
#include "scan/db.h"
#include "scan/scanner.h"
#include "scan/cover.h"
#include "scan/library.h"
#include "scan/remote.h"
#include "scan/subsonic.h"
#include "scan/search.h"
#include "scan/lyrics.h"
#include "scan/tags.h"
#include "play/dj.h"
#include "play/monitor.h"
#include "llm/brain.h"
#include "llm/chats.h"
#include "llm/client.h"
#include "llm/tagger.h"
#include "net/https.h"
#include "net/license.h"
#include "gui/image.h"
#include "os/thread.h"
#include "llm/voice.h"
#include "os/mic.h"
#include "ui/palette.h"
#include "ui/markup.h"
#include "ui/ui.h"

#include <atomic>
#include <memory>

namespace {


// ¿Existe el programa? Con ruta, se mira el archivo; sin ruta ("audacious"), se busca en el PATH.
bool program_exists(const std::string& p) {
  if (p.empty()) return false;
  if (p.find('/') != std::string::npos || p.find('\\') != std::string::npos) return file_info(p).exists;
  const char* path = std::getenv("PATH");
  if (!path) return false;
#ifdef _WIN32
  const char sep = ';';
  const char* exts[] = {"", ".exe"};
#else
  const char sep = ':';
  const char* exts[] = {""};
#endif
  for (const std::string& dir : split(path, sep))
    for (const char* e : exts)
      if (!dir.empty() && file_info(join_path(dir, p + e)).exists) return true;
  return false;
}

constexpr int kSavedMs = 2500;     // how long "saved" shows next to a settings section
constexpr int kBlinkMs = 530;      // parpadeo del caret (el de Windows)
constexpr int kDoubleClickMs = 500;
constexpr int kAutoscrollMs = 30;  // mientras se arrastra una selección fuera de la vista
constexpr int kSpinMs = 40;        // el título que va pasando y el CD del widget: 25 cuadros por segundo
constexpr float kSpinRadPerMs = 6.2831853f / 3500;  // una vuelta cada 3,5 s (a 6 s parecía quieto; a 1,8, un ventilador)

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// --- Backup al abrir ----------------------------------------------------------------------------
// Antes de tocar nada se revisan bicho.db (PRAGMA quick_check) y bicho.ini. Sanos: una copia en
// backups/AAAAMMDD-HHMMSS (quedan las últimas kBackups). Roto alguno (¿se cortó la luz?) y con un backup
// sano: una ventana que tapa todo pregunta si se restaura; sin contestar no se sigue.
constexpr int kBackups = 10;

std::string backup_stamp() {
  std::time_t now = std::time(nullptr);
  char name[32] = {};
  if (std::tm* tm = std::localtime(&now)) std::strftime(name, sizeof name, "%Y%m%d-%H%M%S", tm);
  return name;
}

// bicho.ini roto: vacío, con bytes nulos o sin ninguna sección. Sin archivo está bien (primer arranque).
bool ini_ok(const std::string& path) {
  if (!file_info(path).exists) return true;
  std::string s;
  if (!read_file(path, s) || s.empty()) return false;
  if (s.find('\0') != std::string::npos) return false;
  return s.find('[') != std::string::npos;
}

bool copy_over(const std::string& from, const std::string& to) {
  std::string data;
  return read_file(from, data) && write_file_atomic(to, data);
}

// Las carpetas de backups/, de la más nueva a la más vieja.
std::vector<std::string> backup_folders(const std::string& root) {
  std::vector<DirEntry> all;
  std::vector<std::string> names;
  if (!list_dir(root, all)) return names;
  for (const DirEntry& e : all)
    if (e.is_dir && e.name.size() == 15 && e.name[8] == '-') names.push_back(e.name);
  std::sort(names.rbegin(), names.rend());
  return names;
}

void backup_data(const std::string& dir) {
  std::string root = join_path(dir, "backups"), to = join_path(root, backup_stamp());
  bool any = false;
  for (const char* f : {"bicho.db", "bicho.ini"}) {
    std::string from = join_path(dir, f);
    if (!file_info(from).exists) continue;
    if (!any && !make_dirs(to)) return;
    any = true;
    copy_over(from, join_path(to, f));
  }
  if (!any) return;
  std::vector<std::string> names = backup_folders(root);
  for (size_t i = kBackups; i < names.size(); ++i) remove_tree(join_path(root, names[i]));
}

// La ventana que pregunta: solo la pantalla de restaurar (y los botones de la ventana).
struct RestoreWin : WindowHandler {
  enum Choice { Quit, Yes, No } choice = Quit;
  Ui ui;
  Canvas canvas;
  UiState state;
  AppData data;
  void on_event(const WinEvent& e) override {
    if (e.type == WinEvent::MouseMove || e.type == WinEvent::MouseLeave) {
      int z = e.type == WinEvent::MouseMove ? ui.hit(e.x, e.y) : Z_NONE;
      if (z != state.hover) {
        state.hover = z;
        window_set_cursor(z == Z_RESTORE_YES || z == Z_RESTORE_NO ? CURSOR_HAND : CURSOR_ARROW);
        window_invalidate();
      }
    } else if (e.type == WinEvent::MouseDown) {
      int z = ui.hit(e.x, e.y);
      if (z == Z_WIN_MIN) window_minimize();
      else if (z == Z_WIN_MAX) window_toggle_maximize();
      else if (z == Z_WIN_CLOSE || z == Z_RESTORE_YES || z == Z_RESTORE_NO) {
        choice = z == Z_RESTORE_YES ? Yes : z == Z_RESTORE_NO ? No : Quit;
        window_close();
      }
    } else if (e.type == WinEvent::Resize) {
      window_invalidate();
    }
  }
  WindowHit on_hit(int x, int y) override {
    if (y >= kTitleH) return HIT_CLIENT;
    int z = ui.hit(x, y);
    return z == Z_WIN_MAX ? HIT_MAXIMIZE : z == Z_NONE ? HIT_TITLE : HIT_CLIENT;
  }
  const Canvas& on_paint(int w, int h) override {
    data.title_h = window_own_title() ? kTitleH : 0;
    data.maximized = window_maximized();
    if (canvas.width() != w || canvas.height() != h) canvas.resize(w, h);
    ui.draw(canvas, state, data);
    return canvas;
  }
};

// false: cerró la ventana sin contestar (el bicho no arranca).
bool check_data(const std::string& dir, const WindowSpec& base) {
  std::string db = join_path(dir, "bicho.db"), ini = join_path(dir, "bicho.ini");
  bool db_bad = !db_check(db), ini_bad = !ini_ok(ini);  // db_check sano: también pasa el -wal a bicho.db
  if (!db_bad && !ini_bad) {
    backup_data(dir);
    return true;
  }
  // El backup más nuevo con lo roto sano (los backups se hacen solo con todo sano, pero por las dudas).
  std::string root = join_path(dir, "backups"), from;
  for (const std::string& n : backup_folders(root)) {
    std::string f = join_path(root, n);
    if (db_bad && (!file_info(join_path(f, "bicho.db")).exists || !db_check(join_path(f, "bicho.db")))) continue;
    if (ini_bad && (!file_info(join_path(f, "bicho.ini")).exists || !ini_ok(join_path(f, "bicho.ini")))) continue;
    from = n;
    break;
  }
  if (from.empty()) return true;  // no hay nada que ofrecer: sigue como está
  Config cfg;
  cfg.load(ini);
  i18n_init(exe_dir(), cfg.lang);
  RestoreWin w;
  if (!w.ui.init()) return true;
  w.state.screen = Screen::Restore;
  w.data.restore_files = db_bad && ini_bad ? "bicho.db / bicho.ini" : db_bad ? "bicho.db" : "bicho.ini";
  w.data.restore_date = from.substr(0, 4) + "-" + from.substr(4, 2) + "-" + from.substr(6, 2) + " " + from.substr(9, 2) +
                        ":" + from.substr(11, 2);
  WindowSpec spec = base;
  spec.minimized = false;
  window_run(&w, spec);
  if (w.choice == RestoreWin::Quit) return false;
  if (w.choice == RestoreWin::No) return true;  // sigue con lo roto (y sin backup: no pisa los buenos)
  // Lo roto queda al lado, terminado en .broken-fecha; el -wal y el -shm eran de esa base.
  const std::string tag = ".broken-" + backup_stamp();
  auto put_back = [&](const std::string& name) {
    std::string cur = join_path(dir, name);
    if (file_info(cur).exists) rename_file(cur, cur + tag);
    copy_over(join_path(join_path(root, from), name), cur);
  };
  if (db_bad) {
    for (const char* s : {"-wal", "-shm", "-journal"})
      if (file_info(db + s).exists) rename_file(db + s, db + tag + s);
    put_back("bicho.db");
  }
  if (ini_bad) put_back("bicho.ini");
  return true;
}

class App : public WindowHandler {
 public:
  // El hilo del cerebro lee el índice: hay que cortarlo antes de que se destruya.
  ~App() {
    unduck();
    if (dl_) dl_->cancel = true;
    for (auto& j : jobs_) j->cancel = true;
    for (auto& j : jobs_) j->thread.join();
    if (check_) check_->thread.join();
    if (nd_check_) nd_check_->thread.join();
  }

  // demo: los chats de muestra del mock en memoria, sin tocar la base (render y pruebas).
  bool init(bool demo) {
    if (!ui_.init()) return false;
    demo_ = demo;
    if (!demo_) data_.version = std::string("BiCHO ") + kBichoVersion;  // el demo no: las capturas no cambian
    std::string dir = data_dir();
    cfg_.load(join_path(dir, "bicho.ini"));
    i18n_init(exe_dir(), cfg_.lang);
    if (!cfg_.ca_file.empty()) https_set_ca_file(cfg_.ca_file);
    https_set_keep_alive(cfg_.keep_alive);
    if (!demo_ && cfg_.old_format()) cfg_.save();  // el bicho.ini viejo queda con las claves nuevas
    data_.language = language_index();
    db_path_ = join_path(dir, "bicho.db");
    if (demo_) {
#ifdef BICHO_DEMO
      demo_fill(data_, ui_);
#endif
      for (ChatData& c : data_.chats) c.uid = ++uid_seq_;
    } else {
      ui_fields_init(data_, ui_);
      remove_tree(join_path(dir, "fotos"));  // de cuando se guardaban las fotos
      chats_.open(db_path_);
      load_chat_list();
    }
    data_.mic_ok = demo_ || mic_present();  // antes de enganchar el botón del mouse (load_config_into_ui)
    mic_checked_ = now_ms();
    load_config_into_ui();
    if (!demo_) trial_start();  // con los campos ya armados y antes de arrancar lo de fondo
    show_index_stats();
    validate_settings();
    if (!demo_) start_llm_check();
    if (!cfg_.navidrome_url.empty()) remote_set_key(cfg_.navidrome_url, cfg_.navidrome_key);
    load_library();
    load_sent();
    // El servidor pudo haber cambiado mientras el bicho estaba cerrado: se baja si escaneó algo nuevo.
    if (!demo_ && !locked_) start_background();
    navidrome_status();  // lo que quedó sin etiquetar (se cortó, o bandas nuevas)
    // BICHO_BANDA=nombre: arranca con el panel de esa banda abierto (para las pruebas).
    if (const char* band = std::getenv("BICHO_BANDA")) open_band(band);
    // BICHO_DISCO=id: lo mismo con el panel de un disco.
    if (const char* album = std::getenv("BICHO_DISCO")) open_album(std::atoll(album));
    data_.now = NowView();  // hasta que el reproductor diga qué suena
    monitor_.set_player(cfg_.player, cfg_.player_path[cfg_.player]);
    monitor_.start([] { window_wake(); });
    window_set_timer(timer_ms());
    return true;
  }

  void open_scan() { click(Z_SCAN); }

  // Lo que el bicho hace solo al arrancar (bajar el catálogo de Navidrome, etiquetar): bloqueado, espera al serial.
  void start_background() {
    start_nd_check();
    start_remote_sync(true);  // el servidor pudo haber cambiado mientras el bicho estaba cerrado
    maybe_tag();              // lo que quedó sin etiquetar (se cortó, o bandas nuevas)
  }

  // --- El serial y la prueba ---------------------------------------------------

  // Las fechas de la prueba (el primer arranque y la más nueva que vio) quedan en bicho.ini, en bicho.db y
  // en el registro (ochib: "a" y "b"): vale el primer arranque más viejo y la fecha más nueva (borrar uno no la reinicia, y
  // atrasar el reloj no regala días).
  void trial_start() {
    int64_t now = (int64_t)std::time(nullptr);
    int64_t since = cfg_.trial_since, seen = std::max(cfg_.trial_seen, now);
    auto take = [&](const std::string& s, const std::string& n) {
      int64_t a = std::atoll(s.c_str()), b = std::atoll(n.c_str());
      if (a > 0 && (since <= 0 || a < since)) since = a;
      seen = std::max(seen, b);
    };
    Db db;
    bool db_ok = db.open(db_path_);
    if (db_ok) take(db.meta("rk0"), db.meta("rk1"));
    take(app_value("a"), app_value("b"));
    if (since <= 0) since = now;
    trial_seen_ = seen;
    save_trial(since, seen, db_ok ? &db : nullptr);
    refresh_serial(true);
  }

  void save_trial(int64_t since, int64_t seen, Db* db) {
    std::string s = std::to_string(since), n = std::to_string(seen);
    if (db) {
      if (db->meta("rk0") != s) db->set_meta("rk0", s);
      if (db->meta("rk1") != n) db->set_meta("rk1", n);
    }
    if (app_value("a") != s) set_app_value("a", s);
    if (app_value("b") != n) set_app_value("b", n);
    if (cfg_.trial_since != since || cfg_.trial_seen != seen) {
      cfg_.trial_since = since;
      cfg_.trial_seen = seen;
      cfg_.save();
    }
  }

  // Con el bicho abierto, la fecha más nueva se anota cada hora.
  void trial_tick() {
    int64_t now = (int64_t)std::time(nullptr);
    if (now < trial_seen_ + 3600) return;
    trial_seen_ = now;
    Db db;
    save_trial(cfg_.trial_since, now, db.open(db_path_) ? &db : nullptr);
  }

  // El estado del serial en ajustes y, si la prueba terminó sin serial, la pantalla del serial y nada más.
  // `starting`: la ventana todavía no existe (el widget y el botón del mouse se arreglan al abrirla).
  void refresh_serial(bool starting = false) {
#ifdef BICHO_FF_UNTIL
    // Friends & family: no hay serial ni prueba; anda hasta la fecha (atrasar el reloj tampoco sirve).
    data_.ff_until = date_ymd(BICHO_FF_UNTIL);
    bool ok = std::max((int64_t)std::time(nullptr), trial_seen_) < BICHO_FF_UNTIL;
    int left = ok ? 1 : 0;
    data_.serial_status = t("ff.until", {{"date", data_.ff_until}});
#else
    uint32_t n = 0;
    bool ok = serial_check(cfg_.serial, &n) == SerialCheck::Ok;
    int left = trial_days_left(cfg_.trial_since, trial_seen_, (int64_t)std::time(nullptr));
    data_.serial_status = ok ? t("serial.registered", {{"n", std::to_string(n)}})
                          : left > 0 ? t("serial.trial", (int64_t)left)
                                     : t("serial.trial_over");
#endif
    data_.serial_ok = ok;
    data_.buy = kBuyUrl[0] != 0;
    if (state_.focus != Z_FIELD_SERIAL) data_.serial.set_text(cfg_.serial);
    bool was = locked_;
    locked_ = !demo_ && !ok && left == 0;
    serial_checked_ = now_ms();
    if (starting) {
      if (locked_) {
        state_.screen = Screen::License;
        state_.focus = Z_FIELD_SERIAL;
        apply_hot_button();
      }
      return;
    }
    if (locked_ && !was) {
      state_.screen = Screen::License;
      data_.band.open = data_.album.open = false;
      data_.models.open = false;
      apply_widget();
      apply_hot_button();
      set_focus(Z_FIELD_SERIAL);
    } else if (!locked_ && was) {
      state_.screen = Screen::Chat;
      apply_widget();
      apply_hot_button();
      start_background();
      set_focus(Z_PROMPT);
    }
    window_invalidate();
  }

  // "2027-01-17", en hora local.
  static std::string date_ymd(int64_t t) {
    std::time_t tt = (std::time_t)t;
    std::tm* tm = std::localtime(&tt);
    char buf[16];
    if (!tm || !std::strftime(buf, sizeof buf, "%Y-%m-%d", tm)) return "?";
    return buf;
  }

  // "activar" (o Enter, o salir del campo): el serial del campo, si es bueno, queda en bicho.ini.
  void activate_serial() {
    std::string v = trim(data_.serial.text());
    if (v == cfg_.serial && data_.serial_ok) return;
    SerialCheck c = serial_check(v);
    if (c == SerialCheck::Ok || (v.empty() && !cfg_.serial.empty())) {
      cfg_.serial = v;  // vacío: lo borró a mano
      ++saves_;
      cfg_.save();
      data_.settings_err[SS_SERIAL].clear();
    } else {
      data_.settings_err[SS_SERIAL] = t(c == SerialCheck::Empty       ? "serial.empty"
                                        : c == SerialCheck::Malformed ? "serial.malformed"
                                        : c == SerialCheck::Blocked   ? "serial.blocked"
                                                                      : "serial.bad");
    }
    refresh_serial();
  }

  // "arrancar minimizado" de ajustes (el demo abre siempre a la vista).
  bool start_minimized() const { return !demo_ && cfg_.start_minimized; }

  // Dónde abrir la ventana: donde quedó al cerrar la última vez.
  WindowPlace place() const {
    WindowPlace p;
    p.x = cfg_.win_x;
    p.y = cfg_.win_y;
    p.w = cfg_.win_w;
    p.h = cfg_.win_h;
    p.maximized = cfg_.win_max;
    return p;
  }
  void save_place(const WindowPlace& p) {
    if (demo_ || p.w <= 0 || p.h <= 0) return;
    cfg_.win_x = p.x;
    cfg_.win_y = p.y;
    cfg_.win_w = p.w;
    cfg_.win_h = p.h;
    cfg_.win_max = p.maximized;
    cfg_.save();
  }

  void on_event(const WinEvent& e) override {
    double perf_t0 = perf_ ? now_ms() : 0;
    on_event_inner(e);
    // El widget muestra lo mismo que la barra (y el micrófono, y el bicho pensando).
    if (e.type != WinEvent::MouseMove && e.type != WinEvent::MouseLeave) popup_invalidate();
    if (perf_) std::fprintf(perf_, "event %d %.2f ms\n", (int)e.type, now_ms() - perf_t0), std::fflush(perf_);
  }

  void on_event_inner(const WinEvent& e) {
    switch (e.type) {
      case WinEvent::MouseMove: mouse_move(e); break;
      case WinEvent::MouseLeave:
        if (!drag_) set_hover(Z_NONE);
        break;
      case WinEvent::MouseDown: mouse_down(e); break;
      case WinEvent::MouseUp: mouse_up(e); break;
      case WinEvent::Wheel: wheel(e); break;
      case WinEvent::KeyDown: key(e); break;
      case WinEvent::Char: input_char(e.cp); break;
      case WinEvent::Paste: paste(e.text); break;
      case WinEvent::Timer: timer(); break;
      case WinEvent::FocusLost:
        if (drag_ == Z_SEEK) data_.now.seek = -1;  // sin soltar: queda donde estaba
        end_drag();
        window_invalidate();
        break;
      case WinEvent::Resize: window_invalidate(); break;
      case WinEvent::HotButtonDown:
        if (!locked_) hot_button(true);
        break;
      case WinEvent::HotButtonUp:
        if (!locked_) hot_button(false);
        break;
      case WinEvent::ThumbButton:
        if (!locked_ && e.button >= 1 && e.button <= 5 && e.button != (int)PlayerCmd::Stop + 1) monitor_.command((PlayerCmd)(e.button - 1));
        break;
      case WinEvent::Wake:
        scan_progress();
        tag_progress();  // después: el escaneo borra el texto de la barra al terminar
        now_playing();
        for (size_t i = 0; i < jobs_.size();)
          if (jobs_[i]->done) finish_brain(i);
          else ++i;
        if (check_ && check_->done) finish_llm_check();
        if (nd_check_ && nd_check_->done) finish_nd_check();
        if (wiki_ && wiki_->done) finish_wiki();
        if (lyr_job_ && lyr_job_->done) finish_lyrics();
        if (stt_ && stt_->done) finish_stt();
        if (dl_ && dl_->done) finish_download();
        break;
    }
  }

  // La barra de título propia (Windows 10 y 11): la franja de arriba arrastra la ventana, también sobre el borde
  // de la columna, donde no haya nada para tocar. Con un menú abierto, el clic es para cerrarlo.
  WindowHit on_hit(int x, int y) override {
    if (y >= kTitleH || data_.models.open || data_.chat_menu >= 0) return HIT_CLIENT;
    int z = ui_.hit(x, y);
    return z == Z_WIN_MAX ? HIT_MAXIMIZE : z == Z_NONE ? HIT_TITLE : HIT_CLIENT;
  }

  const Canvas& on_paint(int w, int h) override {
    data_.title_h = window_own_title() ? kTitleH : 0;
    data_.maximized = window_maximized();
    if (canvas_.width() != w || canvas_.height() != h) canvas_.resize(w, h);
    if (!native_dark_) {  // la barra de título del sistema, oscura como el bicho
      native_dark_ = true;
      window_set_dark(true);
      const Theme& th = theme_bicho();
      window_set_title_colors(th.sidebar, th.text, th.sidebar);  // Windows 11: la barra del color del bicho
      set_thumb_buttons();
      apply_widget();
    }
    // Si solo avanzó el título que va pasando, se redibuja solo eso (la ventana entera costaba un núcleo a 25
    // cuadros por segundo).
    const Rect mq = ui_.marquee_rect();
    int px, py, pw, ph;
    window_paint_rect(&px, &py, &pw, &ph);
    if (drawn_full_ && pw > 0 && ph > 0 && px >= mq.x && px + pw <= mq.right() && py >= mq.y && py + ph <= mq.bottom() &&
        canvas_.width() == drawn_w_ && canvas_.height() == drawn_h_) {
      ui_.draw_marquee(canvas_, state_, data_);
      return canvas_;
    }
    // Only a piece asked for (the dancing bicho, the mic button, another window that moved away): the whole UI
    // is drawn clipped to it, and the rest of the canvas keeps the previous frame. Anything that changes the
    // state asks for the whole window, so the piece is always all that changed.
    if (drawn_full_ && pw > 0 && ph > 0 && (pw < w || ph < h) && canvas_.width() == drawn_w_ &&
        canvas_.height() == drawn_h_) {
      double perf_t0 = perf_ ? now_ms() : 0;
      canvas_.push_clip(Rect{px, py, pw, ph});
      fill_list_names();
      update_hint();
      ui_.draw(canvas_, state_, data_);
      canvas_.pop_clip();
      if (perf_) std::fprintf(perf_, "paint part %dx%d %.2f ms\n", pw, ph, now_ms() - perf_t0), std::fflush(perf_);
      return canvas_;
    }
    double perf_t0 = perf_ ? now_ms() : 0;
    fill_list_names();
    update_hint();
    ui_.draw(canvas_, state_, data_);
    drawn_full_ = true;
    if (perf_) std::fprintf(perf_, "paint full %dx%d %.2f ms\n", w, h, now_ms() - perf_t0), std::fflush(perf_);
    drawn_w_ = w;
    drawn_h_ = h;
    dump_zones();
    return canvas_;
  }


  // A frame of the animation (thinking, recording, transcribing): only what moves, if the last frame said
  // where it is; otherwise (another screen, nothing visible moves) the whole window, as before.
  void invalidate_anim() {
    const Rect& r = ui_.anim_rect();
    if (drawn_full_ && r.w > 0 && r.h > 0) window_invalidate_rect(r.x, r.y, r.w, r.h);
    else window_invalidate();
  }

  // --- El widget del escritorio -----------------------------------------------

  // La ventanita aparte: lo que le pasa va a la App.
  struct WidgetWin : WindowHandler {
    App* app;
    explicit WidgetWin(App* a) : app(a) {}
    void on_event(const WinEvent& e) override { app->widget_event(e); }
    const Canvas& on_paint(int w, int h) override { return app->widget_paint(w, h); }
  };

  // Abre, cierra o cambia de capa el widget según ajustes.
  void apply_widget() {
    if (demo_) return;
    const std::string& s = locked_ ? std::string("off") : cfg_.widget_show;
    data_.widget = s == "desktop" ? 1 : s == "top" ? 2 : 0;
    data_.widget_vertical = cfg_.widget_vertical ? 1 : 0;
    // Parado o acostado cambia el tamaño: se cierra y se abre de nuevo.
    if (popup_is_open() && widget_open_vertical_ != cfg_.widget_vertical) popup_close();
    if (!data_.widget) {
      popup_close();
      return;
    }
    PopupLayer layer = data_.widget == 2 ? PopupLayer::Top : PopupLayer::Desktop;
    if (popup_is_open()) {
      popup_set_layer(layer);
      return;
    }
    PopupSpec sp;
    sp.w = cfg_.widget_vertical ? Ui::kWidgetVW : Ui::kWidgetW;
    sp.h = cfg_.widget_vertical ? Ui::kWidgetVH : Ui::kWidgetH;
    widget_open_vertical_ = cfg_.widget_vertical;
    sp.has_pos = cfg_.widget_pos;
    sp.x = cfg_.widget_x;
    sp.y = cfg_.widget_y;
    sp.layer = layer;
    sp.app_id = "bicho-widget";
    if (!popup_open(&widget_win_, sp)) data_.settings_err[SS_WIDGET] = t("settings.widget_failed");
  }

  const Canvas& widget_paint(int w, int h) {
    if (widget_cv_.width() != w || widget_cv_.height() != h) widget_cv_.resize(w, h);
    ui_.draw_widget(widget_cv_, widget_hover_, data_);
    return widget_cv_;
  }

  void widget_event(const WinEvent& e) {
    switch (e.type) {
      case WinEvent::MouseMove: {
        if (widget_drag_) break;
        if (widget_vol_drag_) {
          widget_volume_at(e.x, e.y);
          break;
        }
        int z = ui_.widget_hit(e.x, e.y);
        popup_set_cursor(z ? CURSOR_HAND : CURSOR_ARROW);
        if (z != widget_hover_) {
          widget_hover_ = z;
          popup_invalidate();
        }
        break;
      }
      case WinEvent::MouseLeave:
        if (widget_hover_) {
          widget_hover_ = Z_NONE;
          popup_invalidate();
        }
        break;
      case WinEvent::MouseDown: {
        int z = ui_.widget_hit(e.x, e.y);
        widget_pressed_ = z;
        if (z == Z_VOLUME && data_.now.volume >= 0) {
          widget_vol_drag_ = true;
          widget_volume_at(e.x, e.y);
        } else if (z == Z_NONE) {
          // De cualquier lado que no sea un botón, se arrastra.
          widget_drag_ = true;
          popup_begin_drag();
        } else if (z == Z_MIC && cfg_.voice_hold) {
          // Como el del chat: mantener apretado para hablar; al soltar, se manda.
          widget_pressed_ = Z_NONE;
          if (!mic_.recording() && data_.mic == AppData::MicState::Off) {
            start_recording();
            widget_mic_held_ = mic_.recording();
            if (!widget_mic_held_) window_raise();  // sin modelo de voz: ajustes, en la ventana grande
          }
        }
        break;
      }
      case WinEvent::MouseUp: {
        if (widget_vol_drag_) {
          widget_vol_drag_ = false;
          widget_pressed_ = Z_NONE;
          break;
        }
        if (widget_drag_) {
          widget_drag_ = false;
          int x, y;
          if (popup_pos(&x, &y)) {
            cfg_.widget_x = x;
            cfg_.widget_y = y;
            cfg_.widget_pos = true;
            cfg_.save();
          }
          break;
        }
        if (widget_mic_held_) {
          widget_mic_held_ = false;
          if (mic_.recording()) stop_recording(true);
          break;
        }
        int z = ui_.widget_hit(e.x, e.y);
        if (z && z == widget_pressed_) widget_click(z);
        widget_pressed_ = Z_NONE;
        break;
      }
      case WinEvent::Wheel:
        // La rueda, en cualquier lado del widget: el volumen.
        if (data_.now.volume >= 0) set_volume(data_.now.volume + (e.wheel > 0 ? 5 : -5));
        break;
      default: break;
    }
    window_invalidate();
    popup_invalidate();
  }

  void widget_volume_at(int x, int y) {
    const Zone* z = ui_.widget_zone(Z_VOLUME);
    if (!z) return;
    const int knob = 6;
    if (z->r.h > z->r.w) {  // parado: abajo = más fuerte (la acostada, girada)
      set_volume((int)std::lround((y - (z->r.y + knob)) * 100.0 / std::max(1, z->r.h - 2 * knob)));
      return;
    }
    set_volume((int)std::lround((x - (z->r.x + knob)) * 100.0 / std::max(1, z->r.w - 2 * knob)));
  }

  // Lo que contestó el bicho, unos segundos en el widget, si no puso música (si la puso, cambia el tema).
  void widget_note(const DjAnswer& a, bool own_plays) {
    data_.thinking = false;
    if (!popup_is_open() || own_plays || (!a.play.empty() && !a.show_only)) return;
    RichText plain;
    markup_append(plain, a.text, MarkupStyles{ui_.body_sm, ui_.body_sm_bold, ui_.mono_sm});
    std::string s = plain.text;
    for (char& ch : s)
      if (ch == '\n') ch = ' ';
    data_.widget_note = s;
    note_until_ = now_ms() + 8000;
  }

  void widget_click(int z) {
    if (z == Z_WIDGET_OPEN) {
      window_raise();
    } else if (z == Z_MIC) {
      // Un clic graba, otro corta y lo manda (en el widget no hay campo para revisarlo).
      if (mic_.recording()) {
        hot_recording_ = false;
        stop_recording(true);
      } else if (data_.mic == AppData::MicState::Off) {
        start_recording();
        if (!mic_.recording()) window_raise();
      }
    } else {
      click(z);  // play, pausa, anterior, siguiente, las ✕
    }
  }

 private:
  // --- Ayudas -----------------------------------------------------------------

  // Solo para las pruebas (tools/test_x11.sh): con BICHO_ZONAS=archivo, cada cuadro deja ahí sus zonas
  // clickeables ("id x y w h" por línea), para hacer clic en lo que no tiene lugar fijo (el pie de una
  // respuesta depende del largo de la conversación).
  void dump_zones() {
    static const char* path = std::getenv("BICHO_ZONAS");
    if (!path || !*path) return;
    std::string out;
    for (const Zone& z : ui_.zones())
      out += std::to_string(z.id) + " " + std::to_string(z.r.x) + " " + std::to_string(z.r.y) + " " +
             std::to_string(z.r.w) + " " + std::to_string(z.r.h) + "\n";
    write_file_atomic(path, out);
  }

  Conversation* convo() {
    if (state_.screen != Screen::Chat) return nullptr;
    if (state_.active_chat < 0 || state_.active_chat >= (int)data_.chats.size()) return nullptr;
    return &data_.chats[state_.active_chat].convo;
  }

  // El chat activo, aunque se esté en escanear o ajustes (la columna está siempre).
  ChatData* side_chat() {
    if (state_.active_chat < 0 || state_.active_chat >= (int)data_.chats.size()) return nullptr;
    return &data_.chats[state_.active_chat];
  }

  // Muestra en la columna la lista `msg` de ese chat (-1: la última), con el tema que suena a la vista.
  void show_list(ChatData& chat, int msg) {
    chat.list_msg = msg;
    data_.list_scroll = 0;
    data_.list_reveal = true;
    window_invalidate();
  }

  // Una lista nueva en el chat activo: la columna pasa a "sonando" (si no se está tocando un chat).
  void show_new_list(ChatData& chat) {
    if (&chat != side_chat()) {
      chat.list_msg = -1;
      return;
    }
    show_list(chat, -1);
    if (data_.renaming < 0 && data_.confirm_delete < 0 && data_.chat_menu < 0) data_.side_tab = 0;
  }

  // El título y la banda de cada tema de la lista de la columna, del índice (lo guardado es solo "Artista - Tema").
  void fill_list_names() {
    ChatData* chat = side_chat();
    int k = chat ? chat->shown_list() : -1;
    if (k < 0) return;
    Message& m = chat->convo.msgs[k];
    if (m.names_gen == lib_gen_) return;
    m.names_gen = lib_gen_;
    for (MsgTrack& mt : m.play) {
      int i = lib_.find_path(mt.path);
      if (i < 0) continue;  // ya no está en el índice: queda "Artista - Tema"
      const LibTrack& tr = lib_.tracks[i];
      mt.name = tr.title.empty() ? path_name(tr.rel_path) : tr.title;
      mt.artist = track_artist(lib_, i);
    }
  }

  // Adelantar: mientras se arrastra se ve dónde queda; al soltar va al reproductor.
  void seek_at(int x) {
    const Zone* z = ui_.zone(Z_SEEK);
    NowView& v = data_.now;
    if (!z || now_len_s_ <= 0) return;
    v.seek = std::clamp((x - z->r.x) / (float)std::max(1, z->r.w), 0.0f, 1.0f);
    seek_target_ = std::min(now_len_s_ - 1, (int)(v.seek * now_len_s_));
    v.seek_time = format_time(seek_target_);
    seek_file_ = v.file;
    window_invalidate();
  }

  void seek_drop() {
    NowView& v = data_.now;
    if (v.seek < 0) return;
    if (!v.seekable || v.file != seek_file_) {  // cambió el tema mientras se arrastraba
      v.seek = -1;
      return;
    }
    seek_hold_until_ = now_ms() + 2000;  // hasta que el reproductor diga el segundo nuevo
    monitor_.seek(seek_target_);
  }

  TextEdit* focused_field() { return data_.field(state_.focus); }

  // Coordenadas relativas a una zona del último cuadro.
  bool local(int zone, int x, int y, float& lx, float& ly) {
    const Zone* z = ui_.zone(zone);
    if (!z) return false;
    lx = (float)(x - z->r.x);
    ly = (float)(y - z->r.y);
    return true;
  }

  void set_hover(int z) {
    if (z == state_.hover) return;
    state_.hover = z;
    window_invalidate();
  }

  void set_focus(int z) {
    if (state_.focus == z) return;
    int old = state_.focus;
    state_.focus = z;
    // Settings fields are saved on leaving them (Enter leaves too); a key is unmasked on entering.
    if (old != Z_PROMPT && is_field_zone(old)) commit_and_show(old);
    if (int ni = net_of_key_zone(z); ni >= 0) net_key_field(ni).set_text(net_key(ni));
    if (z == Z_FIELD_NDKEY) data_.navidrome_key.set_text(cfg_.navidrome_key);
    update_suggestion();
    if (z != Z_CONVO)
      if (Conversation* c = convo()) c->anchor = c->caret;  // un solo lugar con selección a la vez
    wake_caret();
  }

  // El caret se ve fijo mientras se escribe y vuelve a parpadear después.
  void wake_caret() {
    state_.caret_on = true;
    window_set_timer(timer_ms());
    blink_at_ = now_ms() + kBlinkMs;
    window_invalidate();
  }

  void end_drag() {
    if (!drag_) return;
    drag_ = 0;
    window_set_timer(timer_ms());
  }

  // Un solo timer para todo: rápido mientras se arrastra o gira el CD, si no al ritmo del caret.
  int timer_ms() const {
    if (drag_) return kAutoscrollMs;
    if (mic_.recording()) return kSpinMs;  // el nivel del micrófono
    if (data_.mic == AppData::MicState::Transcribing) return kSpinMs;  // los tres puntitos
    if (!jobs_.empty()) return 1000 / Ui::kDanceFps;  // el bicho bailando mientras piensa
    if (dl_) return 250;  // el avance de la descarga de un modelo de voz
    if (data_.now.playing) return kSpinMs;
    return kBlinkMs;
  }

  // --- Mouse ------------------------------------------------------------------

  // Todo lo que se clickea lleva la manito, salvo los fondos (paneles, menús, listas: están para que los
  // clics y la rueda no pasen a lo de abajo) y los campos de texto.
  static bool is_button(int z) {
    switch (z) {
      case Z_NONE: case Z_CONVO: case Z_MODEL_MENU: case Z_CHAT_MENU: case Z_SETTINGS_VIEW: case Z_BAND_PANEL:
      case Z_ALBUM_PANEL: case Z_CHAT_LIST: case Z_LIST_VIEW:
      case Z_WIN_MIN: case Z_WIN_MAX: case Z_WIN_CLOSE:
        return false;
      default:
        return !is_field_zone(z);
    }
  }

  void update_cursor(int z, int x, int y) {
    MouseCursor cur = CURSOR_ARROW;
    int hl_msg = -1, hl_link = -1;
    if (is_field_zone(z)) {
      cur = CURSOR_IBEAM;
    } else if (z == Z_CONVO) {
      float lx, ly;
      Conversation* c = convo();
      if (c && local(Z_CONVO, x, y, lx, ly)) {
        if (!c->link_at(lx, ly, &hl_msg, &hl_link).empty()) cur = CURSOR_HAND;
        else if (c->text_at(lx, ly)) cur = CURSOR_IBEAM;
      }
    } else if (is_button(z)) {
      cur = CURSOR_HAND;
    }
    if (Conversation* c = convo()) {
      if (c->hover_msg != hl_msg || c->hover_link != hl_link) {
        c->hover_msg = hl_msg;
        c->hover_link = hl_link;
        window_invalidate();
      }
    }
    window_set_cursor(cur);
  }

  void mouse_move(const WinEvent& e) {
    mx_ = e.x;
    my_ = e.y;
    if (drag_) {
      drag_to(e.x, e.y);
      return;
    }
    int z = ui_.hit(e.x, e.y);
    set_hover(z);
    update_cursor(z, e.x, e.y);
  }

  void drag_to(int x, int y) {
    float lx, ly;
    if (drag_ == Z_VOLUME) {
      volume_at(x);
      return;
    }
    if (drag_ == Z_SEEK) {
      seek_at(x);
      return;
    }
    if (drag_ == Z_CONVO) {
      Conversation* c = convo();
      if (c && local(Z_CONVO, x, y, lx, ly)) c->mouse_drag(lx, ly);
    } else if (TextEdit* f = data_.field(drag_)) {
      if (local(drag_, x, y, lx, ly)) f->mouse_drag(lx, ly);
    }
    window_invalidate();
  }

  int count_click(int z, int x, int y) {
    double t = now_ms();
    bool same = t - last_click_t_ < kDoubleClickMs && std::abs(x - last_click_x_) <= 4 &&
                std::abs(y - last_click_y_) <= 4 && z == last_click_z_;
    clicks_ = same ? clicks_ % 3 + 1 : 1;
    last_click_t_ = t;
    last_click_x_ = x;
    last_click_y_ = y;
    last_click_z_ = z;
    return clicks_;
  }

  static bool in_menu(int z) { return z == Z_MODEL_MENU || (z >= Z_MODEL_OPT && z < Z_TRACK_MODES); }

  // The keyboard is on a settings button (got there with Tab).
  bool key_on_button() const {
    return state_.screen == Screen::Settings && state_.focus != Z_NONE && !is_field_zone(state_.focus) &&
           state_.focus != Z_CONVO;
  }

  void mouse_down(const WinEvent& e) {
    if (key_on_button()) set_focus(Z_NONE);  // the mouse takes over: the ring goes
    int z = ui_.hit(e.x, e.y);
    // Con el menú de modelos abierto, un clic afuera solo lo cierra.
    if (data_.models.open && !in_menu(z) && z != Z_MODEL_PICK && z != Z_TAG_MODEL && z != Z_SETTINGS) {
      close_model_menu();
      pressed_ = Z_NONE;
      return;
    }
    // Lo mismo con el menú ⋮ de un chat (el ⋮ de otro chat lo pasa a ese).
    if (data_.chat_menu >= 0 && z != Z_CHAT_MENU && !(z >= Z_CHAT_ACT && z < Z_MSG_ACT)) {
      data_.chat_menu = -1;
      pressed_ = Z_NONE;
      window_invalidate();
      return;
    }
    // Renombrando un chat: un clic en cualquier otro lado lo guarda (como Enter).
    if (state_.focus == Z_FIELD_CHAT && z != Z_FIELD_CHAT) set_focus(state_.screen == Screen::Chat ? Z_PROMPT : Z_NONE);
    // El micrófono del chat, en modo "mantener": graba mientras está apretado (como el botón del mouse).
    if (z == Z_MIC && cfg_.voice_hold) {
      pressed_ = Z_NONE;
      hot_button(true);
      mic_held_ = hot_recording_;
      return;
    }
    int clicks = count_click(z, e.x, e.y);
    bool shift = e.mods & KMOD_SHIFT;
    pressed_ = z;
    pressed_link_.clear();
    float lx, ly;
    if (z == Z_VOLUME && data_.now.volume >= 0) {
      drag_ = Z_VOLUME;
      volume_at(e.x);
    } else if (z == Z_SEEK) {
      drag_ = Z_SEEK;
      seek_at(e.x);
    } else if (z == Z_FIELD_ROOTS && clicks == 1 && !shift && pick_folder()) {
      // Eligió una carpeta en el cuadro del sistema (si lo cerró, el clic sigue como en cualquier campo).
    } else if (is_field_zone(z)) {
      set_focus(z);
      if (local(z, e.x, e.y, lx, ly)) data_.field(z)->mouse_down(lx, ly, clicks, shift);
      drag_ = z;
      wake_caret();
    } else if (z == Z_CONVO) {
      Conversation* c = convo();
      if (c && local(Z_CONVO, e.x, e.y, lx, ly)) {
        pressed_link_ = c->link_at(lx, ly);
        if (pressed_link_.empty() || clicks > 1) {
          set_focus(Z_CONVO);
          c->mouse_down(lx, ly, clicks, shift);
          drag_ = Z_CONVO;
          wake_caret();
        }
      }
    }
    window_invalidate();
  }

  void mouse_up(const WinEvent& e) {
    bool seeking = drag_ == Z_SEEK;
    end_drag();
    if (seeking) seek_drop();
    if (mic_held_) {
      mic_held_ = false;
      hot_button(false);
    }
    int z = ui_.hit(e.x, e.y);
    if (z == Z_CONVO && !pressed_link_.empty()) {
      float lx, ly;
      Conversation* c = convo();
      if (c && local(Z_CONVO, e.x, e.y, lx, ly) && c->link_at(lx, ly) == pressed_link_) open_link(pressed_link_);
    } else if (z != Z_NONE && z == pressed_) {
      click(z);
    }
    pressed_ = Z_NONE;
    pressed_link_.clear();
    update_cursor(ui_.hit(e.x, e.y), e.x, e.y);
  }

  void wheel(const WinEvent& e) {
    int wz = ui_.hit(e.x, e.y);
    if ((wz == Z_VOLUME || wz == Z_VOL_ICON) && data_.now.volume >= 0) {
      set_volume(data_.now.volume + (e.wheel > 0 ? 5 : -5));
      return;
    }
    if (wz == Z_LIST_VIEW || wz >= Z_TRACK_PLAY) {  // los temas de la lista de la columna
      data_.list_scroll -= e.wheel * 48;
      window_invalidate();
      return;
    }
    if (wz >= Z_CHAT_LIST && wz < Z_MSG_ACT) {  // la columna de chats
      data_.chats_scroll -= e.wheel * 48;
      window_invalidate();
      return;
    }
    if ((data_.band.open || data_.album.open) && wz >= Z_BAND_PANEL && wz < Z_CHAT_LIST) {
      (data_.band.open ? data_.band.scroll : data_.album.scroll) -= e.wheel * 48;
      window_invalidate();
      return;
    }
    if (data_.models.open && in_menu(ui_.hit(e.x, e.y))) {
      data_.models.scroll -= e.wheel * 28;
      window_invalidate();
      return;
    }
    if (state_.screen == Screen::Settings) {
      data_.settings_scroll -= e.wheel * 48;
      window_invalidate();
      return;
    }
    Conversation* c = convo();
    if (!c) return;
    c->scroll_by(e.wheel);
    if (drag_ == Z_CONVO) drag_to(e.x, e.y);
    update_cursor(ui_.hit(e.x, e.y), e.x, e.y);
    window_invalidate();
  }

  void timer() {
    // La prueba puede terminar con el bicho abierto: se mira cada minuto.
    if (!demo_ && !locked_ && (!data_.serial_ok || !data_.ff_until.empty()) && now_ms() - serial_checked_ > 60000) {
      trial_tick();
      refresh_serial();
    }
    // El CD gira según el tiempo que pasó (no por tick): si el sistema atrasa el timer, no se frena.
    double t_ms = now_ms();
    // Cada 5 s, si apareció o se fue el micrófono: sus botones y el del mouse van y vienen solos.
    if (!demo_ && t_ms - mic_checked_ > 5000) {
      mic_checked_ = t_ms;
      bool ok = mic_present() || mic_.recording();  // grabando, no se le saca el botón de abajo
      if (ok != data_.mic_ok) {
        data_.mic_ok = ok;
        apply_hot_button();
        refresh_voice();
        window_invalidate();
        popup_invalidate();
      }
    }
    if (cfg_.lyrics_show && lyr_playing_ && !lyr_.empty()) lyrics_tick();
    if (data_.lyrics_preview && state_.screen != Screen::Settings) {  // se fue de ajustes: la muestra se va
      data_.lyrics_preview = false;
      lyrics_tick(true);
    }
    if (data_.now.playing) {
      double dt = std::min(t_ms - spin_at_, 500.0);
      data_.now.angle = (float)std::fmod(data_.now.angle + dt * kSpinRadPerMs, 6.2831853);
      // El carrusel avanza un cuadro fijo por tick (no el tiempo real): 1 px justo cada vez. Con el tiempo real
      // eran 1,2 px y al redondear saltaba de a 1 o 2: se veía a los tirones.
      data_.now.marquee_ms += kSpinMs;
      const Rect mq = ui_.marquee_rect();
      if (mq.w > 0) window_invalidate_rect(mq.x, mq.y, mq.w, mq.h);
    }
    // Pensando: el bicho baila (cada mensaje "busy" lleva su tiempo).
    if (!jobs_.empty()) {
      double dt = std::min(t_ms - spin_at_, 500.0);
      for (ChatData& ch : data_.chats)
        for (Message& m : ch.convo.msgs)
          if (m.kind == Message::Bicho && m.busy) m.busy_ms += dt;
      invalidate_anim();
    }
    // El widget: cuánto hace que piensa o graba, y la respuesta que se va a los segundos.
    data_.thinking = !jobs_.empty();
    if (data_.thinking) data_.think_ms += std::min(t_ms - spin_at_, 500.0);
    else data_.think_ms = 0;
    if (!data_.widget_note.empty() && t_ms >= note_until_) data_.widget_note.clear();
    spin_at_ = t_ms;
    if (mic_.recording()) {
      data_.mic_level = mic_.level();
      data_.mic_rec_ms = t_ms - rec_since_;
      invalidate_anim();
    }
    if (data_.mic == AppData::MicState::Transcribing) {
      data_.mic_ms = t_ms - stt_since_;
      if (stt_)
        for (ChatData& ch : data_.chats)
          if (ch.uid == stt_->chat_uid && !ch.convo.msgs.empty() && ch.convo.msgs.back().busy) ch.convo.msgs.back().busy_ms = data_.mic_ms;
      invalidate_anim();
    }
    if (dl_ && !dl_->done) {
      refresh_voice();
      window_invalidate();
    }
    if (drag_) {
      // Arrastrando una selección por encima o por debajo de la conversación: scroll solo.
      const Zone* z = ui_.zone(Z_CONVO);
      Conversation* c = convo();
      if (drag_ == Z_CONVO && z && c) {
        float over = 0;
        if (my_ < z->r.y) over = (float)(z->r.y - my_);
        else if (my_ >= z->r.bottom()) over = -(float)(my_ - z->r.bottom() + 1);
        if (over != 0) {
          c->scroll_by(over / 48.0f * 0.5f);  // más rápido cuanto más lejos
          drag_to(mx_, my_);
        }
      }
      return;
    }
    // "hace un instante" → "hace un minuto" → ...: redibuja cuando la última respuesta cumple otro minuto.
    if (Conversation* c = convo()) {
      int64_t t = c->newest_time();
      if (t) {
        int64_t tick = ((int64_t)std::time(nullptr) - t) / 60;
        if (tick != ago_tick_) {
          ago_tick_ = tick;
          window_invalidate();
        }
      }
    }
    if (data_.settings_saved >= 0 && t_ms >= saved_until_) {
      data_.settings_saved = -1;
      window_invalidate();
    }
    if (t_ms < blink_at_) return;
    // El timer puede ir más rápido que el parpadeo (CD girando): el caret cambia cada kBlinkMs.
    state_.caret_on = !state_.caret_on;
    blink_at_ = t_ms + kBlinkMs;
    if (focused_field()) {
      // Only the field (its zone, plus the caret's overhang): the caret is all that blinks.
      const Zone* z = ui_.zone(state_.focus);
      if (drawn_full_ && z) window_invalidate_rect(z->r.x - 2, z->r.y - 2, z->r.w + 4, z->r.h + 4);
      else window_invalidate();
    }
  }

  // El volumen: se ve enseguida y va al reproductor por el monitor (que manda solo el último). Un rato
  // no se toma el que informa el reproductor, que puede venir atrasado.
  void set_volume(int pct) {
    pct = std::clamp(pct, 0, 100);
    ducked_from_ = -1;  // la movió el usuario mientras grababa: queda la suya
    data_.now.volume = pct;
    vol_hold_until_ = now_ms() + 1500;
    monitor_.set_volume(pct);
    window_invalidate();
  }

  void volume_at(int x) {
    const Zone* z = ui_.zone(Z_VOLUME);
    if (!z) return;
    const int knob = 6;  // la zona tiene media perilla de cada lado
    set_volume((int)std::lround((x - (z->r.x + knob)) * 100.0 / std::max(1, z->r.w - 2 * knob)));
  }

  void click(int z) {
    if (z != Z_TAG_AGAIN && z != Z_TAG_AGAIN_YES) data_.scan.retag_confirm = false;  // un clic afuera la cierra
    if (z == Z_SERIAL_GO) {
      activate_serial();
      return;
    }
    if (z == Z_BUY) {
      if (kBuyUrl[0]) open_url(kBuyUrl);
      return;
    }
    if (locked_ && !(z >= Z_WIN_MIN && z <= Z_WIN_CLOSE)) return;
    // El menú ⋮ de un chat se cierra con cualquier clic que no sea en él (el ⋮ mismo lo abre y lo cierra).
    if (data_.chat_menu >= 0 && z != Z_CHAT_MENU && !(z >= Z_CHAT_ACT && z < Z_MSG_ACT)) data_.chat_menu = -1;
    if (z == Z_BRAIN_CANCEL) {
      if (BrainJob* j = active_job()) j->cancel = true;
      window_invalidate();
      return;
    }
    if (z == Z_STT_CANCEL) {
      cancel_stt();
      window_invalidate();
      return;
    }
    if (z == Z_MIC) {
      mic_click();
      window_invalidate();
      return;
    }
    if (z >= Z_VOICE && z < Z_BAND_PANEL) {
      voice_click(z);
      window_invalidate();
      return;
    }
    if (z == Z_CHAT_MENU) return;
    if (z == Z_WIN_MIN || z == Z_WIN_MAX || z == Z_WIN_CLOSE) {
      set_hover(Z_NONE);  // al minimizar o cambiar de tamaño el mouse ya no está ahí, y nadie avisa
      if (z == Z_WIN_MIN) window_minimize();
      else if (z == Z_WIN_MAX) window_toggle_maximize();
      else window_close();
      return;
    }
    if (z == Z_SEND) {
      if (data_.mic == AppData::MicState::Transcribing) {  // la ✕
        cancel_stt();
        window_invalidate();
        return;
      }
      send_prompt();
      window_invalidate();
      return;
    }
    // "¿borrar? sí / no": cualquier otro clic lo deja como estaba.
    if (data_.confirm_delete >= 0 && !(z >= Z_CHAT_ACT && z < Z_MSG_ACT)) data_.confirm_delete = -1;
    if (z >= Z_CHAT_ACT && z < Z_MSG_ACT) {
      chat_action((z - Z_CHAT_ACT) / CHAT_ACTIONS, (z - Z_CHAT_ACT) % CHAT_ACTIONS);
      window_invalidate();
      return;
    }
    if (z >= Z_BAND_PANEL && z < Z_CHAT_LIST) {
      band_click(z);
      window_invalidate();
      return;
    }
    if (z == Z_VOL_ICON && data_.now.volume >= 0) {
      // Silenciar, y la vuelta al volumen de antes.
      if (data_.now.volume > 0) {
        unmute_volume_ = data_.now.volume;
        set_volume(0);
      } else {
        set_volume(unmute_volume_ > 0 ? unmute_volume_ : 50);
      }
      return;
    }
    if (z == Z_MODEL_PICK) {
      if (data_.mic == AppData::MicState::Transcribing) return;  // bloqueado mientras pasa a texto
      if (data_.models.open) close_model_menu();
      else open_model_menu(false);
      return;
    }
    if (z == Z_TAG_MODEL) {
      if (data_.models.open) close_model_menu();
      else open_model_menu(true);
      return;
    }
    if (z >= Z_MODEL_OPT && z < Z_TRACK_MODES) {
      pick_model(z - Z_MODEL_OPT);
      return;
    }
    data_.models.open = false;
    if (z == Z_LYRICS_PREVIEW) {
      data_.lyrics_preview = !data_.lyrics_preview;
      data_.settings_err[SS_LYRICS].clear();
      lyr_broken_ = false;
      lyrics_tick(true);
    } else     if (z == Z_OLLAMA_CHECK) {
      start_llm_check(kCheckOllama);
    } else if (z == Z_ND_CHECK) {
      remote_error_.clear();
      start_nd_check();
    } else if (z == Z_ND_OFF) {
      // Se pregunta en la línea del título de la sección, como al sacar una carpeta.
      pending_remove_.clear();
      nd_off_ = true;
      data_.roots_confirm = t("settings.nd_disconnect_ask");
    } else if (z == Z_SCAN_GO) {
      start_scan();
    } else if (z == Z_ND_SCAN) {
      remote_error_.clear();
      start_remote_sync(false);
    } else if (z == Z_TAG_AGAIN || z == Z_TAG_AGAIN_NO) {
      data_.scan.retag_confirm = z == Z_TAG_AGAIN;  // abre o cierra "¿borrar los N tags...?"
      window_invalidate();
    } else if (z == Z_TAG_AGAIN_YES) {
      // Re-etiquetar todo: lo que decidió el LLM (géneros, países, notas y nombres juntados) se borra y
      // queda esperando "etiquetar" (con el modelo que se elija). Lo corregido a mano queda.
      data_.scan.retag_confirm = false;
      if (!tagger_.busy() && !scanner_.busy()) {
        Db db;
        if (db.open(db_path_) && db.reset_llm_tags()) {
          db.close();
          tag_tried_ = true;  // no arranca solo: espera el botón
          tag_error_.clear();
          load_library();
        }
      }
      band_view();
      window_invalidate();
    } else if (z == Z_TAG_GO) {
      // Etiquetar ya, aunque la última pasada haya fallado.
      tag_tried_ = false;
      tag_error_.clear();
      maybe_tag();
      band_view();
      window_invalidate();
    } else if (int ni = net_of_del_zone(z); ni >= 0) {
      remove_model(ni, z - kNetDelZone[ni]);
    } else if (z == Z_SCAN || z == Z_SCAN_STATUS) {
      state_.screen = Screen::Scan;
      set_focus(Z_NONE);
    } else if (z == Z_SETTINGS) {
      state_.screen = Screen::Settings;
      set_focus(Z_NONE);
    } else if (z == Z_TAB_NOW || z == Z_TAB_CHATS) {
      data_.side_tab = z == Z_TAB_CHATS ? 1 : 0;
      data_.list_reveal = true;
    } else if (z == Z_LIST_PREV || z == Z_LIST_NEXT) {
      if (ChatData* chat = side_chat()) {
        int k = chat->other_list(chat->shown_list(), z == Z_LIST_PREV ? -1 : 1);
        if (k >= 0) show_list(*chat, k);
      }
    } else if (z == Z_NEW_CHAT) {
      // Va debajo de los fijados. Si ahí ya hay uno nuevo sin usar, se abre ese.
      int at = 0;
      while (at < (int)data_.chats.size() && data_.chats[at].pinned) ++at;
      if (at >= (int)data_.chats.size() || data_.chats[at].id != 0 || !data_.chats[at].convo.msgs.empty()) {
        ChatData chat;
        chat.title = t("chats.untitled");
        chat.uid = ++uid_seq_;
        data_.chats.insert(data_.chats.begin() + at, std::move(chat));
      }
      data_.chats_reveal = at;
      open_chat(at);
    } else if (z >= Z_CHAT_ROW && z < Z_CHAT_ACT) {
      open_chat(z - Z_CHAT_ROW);
    } else if (z >= Z_PLAY && z <= Z_NEXT) {
      PlayerCmd cmd = z == Z_PLAY ? PlayerCmd::Play : z == Z_PAUSE ? PlayerCmd::Pause : z == Z_PREV ? PlayerCmd::Prev : PlayerCmd::Next;
      monitor_.command(cmd);
    } else if (z >= Z_HINT_BAND && z <= Z_HINT_BAND_LAST) {
      // "en tu colección: Slayer": su panel, sin tocar lo que se está escribiendo.
      size_t i = (size_t)(z - Z_HINT_BAND);
      if (i < data_.hint_bands.size()) open_band(data_.hint_bands[i].name);
    } else if (z >= Z_TRACK_PLAY) {
      // Un tema de la lista de la columna: va la lista entera y suena desde ese tema (los de antes
      // quedan arriba en el reproductor, para volver).
      int msg = (z - Z_TRACK_PLAY) / 10000, i = (z - Z_TRACK_PLAY) % 10000;
      ChatData* chat = side_chat();
      if (chat && msg < (int)chat->convo.msgs.size() && i < (int)chat->convo.msgs[msg].play.size()) {
        std::string err;
        if (!play_tracks(chat->convo.msgs[msg].play, false, &err, i)) list_failed(*chat, msg, err);
      }
    } else if (z >= Z_LIST_SHOW) {
      // "5 temas · 18:24" en una respuesta: esa lista, a la columna.
      if (ChatData* chat = side_chat()) {
        show_list(*chat, z - Z_LIST_SHOW);
        data_.side_tab = 0;
      }
    } else if (z >= Z_MSG_ACT) {
      msg_action((z - Z_MSG_ACT) / FOOT_ACTIONS, (z - Z_MSG_ACT) % FOOT_ACTIONS);
    } else if (z >= Z_TRACK_MODES) {
      // "reemplazar lista / encolar" debajo de la lista: se la manda al reproductor.
      int msg = (z - Z_TRACK_MODES) / 2, opt = (z - Z_TRACK_MODES) % 2;
      ChatData* chat = side_chat();
      Conversation* c = chat ? &chat->convo : nullptr;
      if (c && msg < (int)c->msgs.size()) {
        c->msgs[msg].mode = opt;
        if (c->msgs[msg].db_id && !demo_) chats_.set_mode(c->msgs[msg].db_id, opt);
        std::string err;
        if (!c->msgs[msg].play.empty() && !play_tracks(c->msgs[msg].play, opt == 1, &err)) list_failed(*chat, msg, err);
      }
    } else if (z >= Z_MODES) {
      int group = (z - Z_MODES) / 10, opt = (z - Z_MODES) % 10;
      switch (group) {
        case MG_SCAN: set_scan_mode(opt); break;
        case MG_LANG:
          if (opt >= 0 && opt < (int)i18n_languages().size()) set_language(i18n_languages()[opt].code);
          break;
        case MG_MIC_BUTTON:
          cfg_.voice_button = opt == 1 ? "back" : opt == 2 ? "forward" : opt == 3 ? "middle" : "none";
          cfg_.save();
          apply_hot_button();
          refresh_voice();
          break;
        case MG_MIC_HOLD:
          cfg_.voice_hold = opt == 1;
          cfg_.save();
          refresh_voice();
          break;
        case MG_MIC_SEND:
          cfg_.voice_send = opt == 1;
          cfg_.save();
          refresh_voice();
          break;
        case MG_VOICE_ENGINE:
          cfg_.voice_engine = opt == 1 ? "google" : "local";
          cfg_.save();
          voice_err_.clear();
          refresh_voice();
          break;
        case MG_VOICE_LANG:
          cfg_.voice_lang = opt > 0 && opt <= (int)i18n_languages().size() ? i18n_languages()[opt - 1].code : "";
          cfg_.save();
          refresh_voice();
          break;
        case MG_WIDGET:
          cfg_.widget_show = opt == 1 ? "desktop" : opt == 2 ? "top" : "off";
          cfg_.save();
          data_.settings_err[SS_WIDGET].clear();
          apply_widget();
          break;
        case MG_WIDGET_ORIENT:
          cfg_.widget_vertical = opt == 1;
          cfg_.save();
          apply_widget();
          break;
        case MG_AUTOSTART:
          if (demo_) data_.autostart = opt;
          else if (set_autostart(opt == 1)) data_.autostart = autostart_enabled() ? 1 : 0;
          else data_.settings_err[SS_AUTOSTART] = t("settings.autostart_failed");
          break;
        case MG_KEEP_ALIVE:
          cfg_.keep_alive = opt == 1;
          if (!demo_) cfg_.save();
          https_set_keep_alive(cfg_.keep_alive);
          data_.keep_alive = opt;
          break;
        case MG_WAVE:
          cfg_.wave = opt == 1;
          if (!demo_) cfg_.save();
          data_.wave = opt;
          break;
        case MG_LYRICS:
          cfg_.lyrics_show = opt == 1;
          if (!demo_) cfg_.save();
          data_.settings_err[SS_LYRICS].clear();
          apply_lyrics();
          break;
        case MG_LYRICS_POS:
          cfg_.lyrics_pos = opt == 0 ? "left" : opt == 1 ? "top" : opt == 2 ? "right" : "bottom";
          if (!demo_) cfg_.save();
          apply_lyrics();
          break;
        case MG_START_MIN:
          cfg_.start_minimized = opt == 1;
          if (!demo_) cfg_.save();
          data_.start_minimized = opt;
          break;
      }
    }
    window_invalidate();
  }

  // Fijar, renombrar o borrar un chat de la columna.
  void chat_action(int i, int a) {
    if (i < 0 || i >= (int)data_.chats.size()) return;
    int active_uid = state_.active_chat >= 0 && state_.active_chat < (int)data_.chats.size()
                         ? data_.chats[state_.active_chat].uid : 0;
    auto reselect = [&] {
      for (int k = 0; k < (int)data_.chats.size(); ++k)
        if (data_.chats[k].uid == active_uid) state_.active_chat = k;
    };
    if (a == CHAT_MENU) {
      data_.chat_menu = data_.chat_menu == i ? -1 : i;
      return;
    }
    data_.chat_menu = -1;
    if (a != CHAT_RENAME && state_.focus == Z_FIELD_CHAT) set_focus(Z_NONE);
    switch (a) {
      case CHAT_PIN: {
        // Fijado: arriba de todo. Suelto: debajo de los fijados.
        ChatData c = std::move(data_.chats[i]);
        data_.chats.erase(data_.chats.begin() + i);
        c.pinned = !c.pinned;
        if (c.id && !demo_) chats_.set_pinned(c.id, c.pinned);
        size_t at = 0;
        if (!c.pinned)
          while (at < data_.chats.size() && data_.chats[at].pinned) ++at;
        data_.chats.insert(data_.chats.begin() + at, std::move(c));
        reselect();
        break;
      }
      case CHAT_RENAME:
        data_.renaming = i;
        data_.chat_title.set_text(data_.chats[i].title);
        data_.chat_title.select_all();
        state_.focus = Z_NONE;  // para que set_focus no guarde nada del campo anterior con este
        set_focus(Z_FIELD_CHAT);
        break;
      case CHAT_DELETE:
        data_.confirm_delete = i;
        break;
      case CHAT_DELETE_NO:
        data_.confirm_delete = -1;
        break;
      case CHAT_DELETE_YES: {
        data_.confirm_delete = -1;
        ChatData& c = data_.chats[i];
        if (BrainJob* j = job_of(c.uid)) j->cancel = true;  // la respuesta que venía ya no tiene dónde ir
        if (c.uid == edit_chat_uid_) cancel_edit();
        if (c.id && !demo_) chats_.remove(c.id);
        bool was_active = c.uid == active_uid;
        data_.chats.erase(data_.chats.begin() + i);
        if (data_.chats.empty()) {
          ChatData n;
          n.title = t("chats.untitled");
          n.uid = ++uid_seq_;
          data_.chats.push_back(std::move(n));
        }
        if (was_active) {
          state_.active_chat = std::min(i, (int)data_.chats.size() - 1);
          ensure_loaded(state_.active_chat);
        } else {
          reselect();
        }
        break;
      }
    }
  }

  // Termina de renombrar: con Enter o al salir del campo se guarda; con Esc no.
  void finish_rename(bool save) {
    int i = data_.renaming;
    data_.renaming = -1;
    if (!save || i < 0 || i >= (int)data_.chats.size()) return;
    std::string t = trim(data_.chat_title.text());
    if (t.empty() || t == data_.chats[i].title) return;
    data_.chats[i].title = t;
    if (data_.chats[i].id && !demo_) chats_.rename(data_.chats[i].id, t);
  }

  // No se pudo mandar una lista al reproductor: se dice en el chat. La columna sigue en esa lista.
  void list_failed(ChatData& chat, int msg, const std::string& err) {
    Message b;
    b.kind = Message::Bicho;
    b.src = player_error(err);
    chat.list_msg = msg;
    chat.convo.add(b);
    chat.convo.scroll_to_bottom();
    state_.screen = Screen::Chat;
  }

  void open_chat(int i) {
    if (i != state_.active_chat) {
      cancel_edit();
      data_.list_scroll = 0;
      data_.list_reveal = true;
    }
    state_.screen = Screen::Chat;
    state_.active_chat = i;
    ensure_loaded(i);
    set_focus(Z_PROMPT);
  }

  void open_link(const std::string& url) {
    if (url.rfind("bicho:", 0) == 0) {
      std::string what = url.substr(6);
      // Los mensajes viejos guardados tienen los links en castellano (artista, disco...): valen los dos.
      auto tail = [&](std::initializer_list<const char*> pres, std::string* rest) {
        for (const char* p : pres) if (what.rfind(p, 0) == 0) { *rest = what.substr(std::strlen(p)); return true; }
        return false;
      };
      std::string rest;
      if (what == "settings" || what == "ajustes") {
        click(Z_SETTINGS);
      } else if (what == "scan" || what == "escanear") {
        click(Z_SCAN);
      } else if (tail({"open/", "abrir/"}, &rest)) {
        open_url(rest);  // carpeta: la abre el explorador de archivos
      } else if (tail({"artist/", "artista/"}, &rest)) {
        open_band(url_unescape(rest));
      } else if (tail({"album/", "disco/"}, &rest)) {
        open_album(std::atoll(rest.c_str()));
      } else if (tail({"moment/", "momento/"}, &rest)) {
        play_moment(std::atoll(rest.c_str()));
      } else if (what.rfind("web/", 0) == 0) {
        // Buscar en YouTube lo que no está en la colección.
        size_t sl = what.find('/', 4);
        if (sl != std::string::npos) {
          std::string u = web_search_url(what.substr(4, sl - 4), url_unescape(what.substr(sl + 1)));
          if (!u.empty()) open_url(u);
        }
      }
      return;
    }
    open_url(url);
  }

  // Un momento guardado (el link de la hora): su tema, desde ese segundo.
  void play_moment(int64_t id) {
    Db db;
    std::string path;
    int pos = 0;
    if (!db.open(db_path_) || !db.moment(id, &path, &pos)) return;
    int tr = lib_.find_path(path);
    if (tr < 0) return;
    DjAnswer a;
    dj_fill(lib_, {tr}, a);
    std::string err;
    if (!a.play.empty() && play_tracks(a.play, false, &err) && pos > 0)
      monitor_.seek_when_playing(lib_.playable(a.play[0].path), pos);
  }

  // Windows 7+: anterior, play, pausa y siguiente en la miniatura (los de la barra de arriba) de la barra de tareas, como Winamp.
  // El id de cada botón es su PlayerCmd + 1.
  void set_thumb_buttons() {
    struct B { PlayerCmd cmd; uint32_t cp; const char* tip; };
    const B bs[4] = {{PlayerCmd::Prev, 0xE045, "bar.prev"}, {PlayerCmd::Play, 0xE037, "bar.play"},
                     {PlayerCmd::Pause, 0xE034, "bar.pause"}, {PlayerCmd::Next, 0xE044, "bar.next"}};
    int n = window_thumb_icon_size();
    std::vector<ThumbButton> out;
    for (const B& b : bs) {
      ThumbButton tb;
      tb.id = (int)b.cmd + 1;
      tb.tip = t(b.tip);
      // El ícono en blanco, centrado (la barra de tareas los muestra así).
      tb.icon.w = tb.icon.h = n;
      tb.icon.rgba.assign((size_t)n * n * 4, 0);
      const Glyph& g = ui_.icons_600.glyph(b.cp, (float)n, 0);
      int ox = (n - g.w + 1) / 2, oy = (n - g.h + 1) / 2;
      for (int y = 0; y < g.h; ++y)
        for (int x = 0; x < g.w; ++x) {
          int px = ox + x, py = oy + y;
          if (px < 0 || py < 0 || px >= n || py >= n) continue;
          uint8_t* d = &tb.icon.rgba[((size_t)py * n + px) * 4];
          d[0] = d[1] = d[2] = 255;
          d[3] = g.bmp[(size_t)y * g.w + x];
        }
      out.push_back(std::move(tb));
    }
    window_set_thumb_buttons(out);
  }

  // --- Teclado ----------------------------------------------------------------

  void key(const WinEvent& e) {
    bool ctrl = e.mods & KMOD_CTRL;
    wake_caret();
    // Sin serial, solo se escribe el serial (ningún atajo).
    if (locked_) {
      if (state_.focus != Z_FIELD_SERIAL) set_focus(Z_FIELD_SERIAL);
      key_to_field(e);
      return;
    }
    // Pasando a texto: Esc cancela, y el campo no se toca (está bloqueado).
    if (data_.mic == AppData::MicState::Transcribing && state_.screen == Screen::Chat &&
        (state_.focus == Z_PROMPT || state_.focus == Z_NONE || e.key == KEY_ESC)) {
      if (e.key == KEY_ESC) cancel_stt();
      window_invalidate();
      return;
    }

    // Menú de modelos abierto: flechas, Enter y Esc son de él; cualquier otra tecla lo cierra.
    if (data_.models.open) {
      if (e.key == KEY_UP || e.key == KEY_DOWN) {
        move_model_hot(e.key == KEY_UP ? -1 : 1);
        return;
      }
      if (e.key == KEY_ENTER) {
        pick_model(data_.models.hot);
        return;
      }
      close_model_menu();
      if (e.key == KEY_ESC) return;
    }

    // Esc cierra el menú ⋮ de un chat.
    if (e.key == KEY_ESC && data_.chat_menu >= 0) {
      data_.chat_menu = -1;
      window_invalidate();
      return;
    }
    // Esc cierra el panel de la banda.
    if (e.key == KEY_ESC && (data_.band.open || data_.album.open)) {
      data_.band.open = false;
      data_.album.open = false;
      window_invalidate();
      return;
    }
    // "¿borrar? sí / no" en un chat: Enter borra, Esc no.
    if (data_.confirm_delete >= 0 && (e.key == KEY_ENTER || e.key == KEY_ESC)) {
      chat_action(data_.confirm_delete, e.key == KEY_ENTER ? CHAT_DELETE_YES : CHAT_DELETE_NO);
      window_invalidate();
      return;
    }
    // "¿sacar D:\Flac_Under del índice? Enter / Esc"
    if (!data_.roots_confirm.empty() && (e.key == KEY_ENTER || e.key == KEY_ESC)) {
      confirm_remove_roots(e.key == KEY_ENTER);
      return;
    }
    // Esc editando un pedido: se deja como estaba.
    if (e.key == KEY_ESC && edit_from_ >= 0 && state_.screen == Screen::Chat) {
      cancel_edit();
      return;
    }
    // Esc con el bicho pensando lo corta (si el prompt está vacío; si no, Esc borra lo escrito).
    if (e.key == KEY_ESC && active_job() && state_.screen == Screen::Chat &&
        (state_.focus != Z_PROMPT || data_.prompt.text().empty())) {
      active_job()->cancel = true;
      return;
    }
    // Esc corta el escaneo (el mock no tiene botón de cancelar).
    if (e.key == KEY_ESC && state_.screen == Screen::Scan && scanner_.busy()) {
      scanner_.cancel();
      return;
    }
    if (e.key == KEY_ENTER && state_.screen == Screen::Scan && state_.focus == Z_NONE) {
      start_scan();
      return;
    }

    if (state_.focus == Z_CONVO) {
      Conversation* c = convo();
      if (!c) return;
      if (ctrl && (e.key == KEY_C || e.key == KEY_X)) {
        if (c->has_selection()) clipboard_set(c->selected_text());
      } else if (ctrl && e.key == KEY_A) {
        c->select_all();
      } else if (e.key == KEY_PGUP || e.key == KEY_PGDN) {
        c->scroll_by((e.key == KEY_PGUP ? 1 : -1) * c->view_height() * 0.9f / 48.0f);
      } else if (ctrl && (e.key == KEY_HOME || e.key == KEY_END)) {
        if (e.key == KEY_HOME) c->scroll = 0;
        else c->scroll_to_bottom();
      } else if (e.key == KEY_ESC) {
        c->anchor = c->caret;
      } else if (!ctrl || e.key == KEY_V) {
        // Escribir algo mientras se lee la conversación va al prompt.
        set_focus(Z_PROMPT);
        key_to_field(e);
        return;
      }
      window_invalidate();
      return;
    }
    if (e.key == KEY_TAB && state_.screen == Screen::Settings && !focused_field()) {
      tab_settings((e.mods & KMOD_SHIFT) != 0);
      return;
    }
    if (key_on_button()) {
      if (e.key == KEY_SPACE || e.key == KEY_ENTER) click(state_.focus);
      else if (e.key == KEY_ESC) set_focus(Z_NONE);
      window_invalidate();
      return;
    }
    if (focused_field()) key_to_field(e);
  }

  // Tab / Shift+Tab in settings: the next / previous text field or button, in the order they are on screen,
  // scrolled into view; a field comes with its text selected. Leaving a field saves it, as a click would.
  // Space or Enter on a button is a click.
  void tab_settings(bool back) {
    const size_t from = data_.settings_stops[0], to = data_.settings_stops[1];
    int next = ui_.zones_.next_stop(state_.focus, back, from, to);
    if (!next) return;
    bool first = next == ui_.zones_.next_stop(0, false, from, to);
    const Zone* fz = ui_.zones_.stop(next);
    Rect r = fz ? fz->r : Rect{};  // copied: set_focus can redraw, and that refills the zones
    set_focus(next);
    if (TextEdit* f = focused_field()) f->select_all();
    if (first) data_.settings_scroll = 0;  // the first field: the top of settings, its title too
    else if (const Zone* v = ui_.zone(Z_SETTINGS_VIEW); v && fz) data_.settings_scroll += scroll_to_show(r, v->r, 24);
    window_invalidate();
  }

  void key_to_field(const WinEvent& e) {
    TextEdit* f = focused_field();
    if (!f) return;
    // Tab en el pedido, con "en tu colección: Backstreet Boys" abajo: completa la banda en el campo.
    if (e.key == KEY_TAB && state_.focus == Z_PROMPT) {
      if (complete_hint(*f)) window_invalidate();
      return;
    }
    // Tab in settings goes to the next field (unless a model suggestion is showing: Tab takes it).
    if (e.key == KEY_TAB && state_.screen == Screen::Settings && suggestion_.empty()) {
      tab_settings((e.mods & KMOD_SHIFT) != 0);
      return;
    }
    // Tab, o → al final, aceptan el modelo sugerido.
    if (!suggestion_.empty() && (e.key == KEY_TAB || (e.key == KEY_RIGHT && !f->has_selection() &&
                                                      f->caret_at_end()))) {
      f->set_text(suggestion_);
      update_suggestion();
      window_invalidate();
      return;
    }
    EditAction a = f->key(e.key, e.mods);
    switch (a) {
      case EditAction::Copy:
        clipboard_set(f->selected_text());
        break;
      case EditAction::Cut:
        clipboard_set(f->selected_text());
        f->key(KEY_DELETE, 0);
        break;
      case EditAction::PasteRequest:
        paste_target_ = state_.focus;
        clipboard_request();
        break;
      case EditAction::Submit:
        if (state_.focus == Z_PROMPT) {
          send_prompt();
        } else if (state_.focus == Z_FIELD_FOLDER) {
          commit_field(Z_FIELD_FOLDER);
          start_scan();
        } else if (net_of_add_zone(state_.focus) >= 0) {
          add_model(net_of_add_zone(state_.focus));  // el campo queda con el foco, para agregar otro
        } else if (state_.focus == Z_FIELD_CHAT) {
          set_focus(Z_PROMPT);  // al salir del campo se guarda el nombre
        } else if (state_.focus == Z_FIELD_SERIAL && locked_) {
          activate_serial();  // malo: el campo sigue con el foco, para corregirlo
        } else {
          set_focus(Z_NONE);
        }
        break;
      case EditAction::Cancel:
        if (state_.focus == Z_PROMPT) {
          f->set_text("");
          hist_pos_ = -1;
        } else if (state_.focus == Z_FIELD_CHAT) {
          finish_rename(false);
          set_focus(Z_PROMPT);
        } else {
          set_focus(Z_NONE);
        }
        break;
      case EditAction::HistoryPrev:
      case EditAction::HistoryNext:
        if (state_.focus == Z_PROMPT) history(a == EditAction::HistoryPrev ? -1 : 1);
        break;
      default:
        break;
    }
    update_suggestion();
    window_invalidate();
  }

  void input_char(uint32_t cp) {
    if (data_.mic == AppData::MicState::Transcribing && state_.screen == Screen::Chat &&
        (state_.focus == Z_PROMPT || state_.focus == Z_NONE))
      return;  // el campo está bloqueado mientras pasa a texto
    if (data_.models.open) close_model_menu();
    if (locked_ && state_.focus != Z_FIELD_SERIAL) set_focus(Z_FIELD_SERIAL);
    if (state_.focus == Z_CONVO || (state_.focus == Z_NONE && state_.screen == Screen::Chat)) set_focus(Z_PROMPT);
    TextEdit* f = focused_field();
    if (!f) return;
    f->input_char(cp);
    update_suggestion();
    wake_caret();
  }

  void paste(const std::string& text) {
    TextEdit* f = data_.field(paste_target_);
    paste_target_ = Z_NONE;
    if (!f || text.empty()) return;
    f->paste(text);
    update_suggestion();
    wake_caret();
  }

  // Flecha arriba / abajo en el prompt: pedidos anteriores, como en una consola.
  void history(int dir) {
    if (history_.empty()) return;
    if (hist_pos_ < 0) {
      if (dir > 0) return;
      draft_ = data_.prompt.text();
      hist_pos_ = (int)history_.size();
    }
    int p = hist_pos_ + dir;
    if (p < 0) return;
    if (p >= (int)history_.size()) {
      hist_pos_ = -1;
      data_.prompt.set_text(draft_);
      return;
    }
    hist_pos_ = p;
    data_.prompt.set_text(history_[p]);
  }

  // Los íconos del pie de la respuesta k: copiarla, editar su pedido (vuelve al prompt; al mandarlo se
  // rehace desde ahí) o borrar el pedido con su respuesta.
  void msg_action(int k, int action) {
    Conversation* c = convo();
    if (!c || k < 0 || k >= (int)c->msgs.size()) return;
    if (action == FOOT_COPY) {
      clipboard_set(c->msgs[k].kind == Message::User ? c->msgs[k].src : c->answer_text(k));
      return;
    }
    if (active_job()) return;  // pensando: no se toca la conversación hasta que conteste
    ChatData& chat = data_.chats[state_.active_chat];
    if (action == FOOT_RESEND) {
      // Volver a mandar el mismo pedido: como editarlo sin cambiar nada (se borra desde ahí y se rehace).
      // Lo que estaba escrito en el campo queda.
      if (c->msgs[k].kind != Message::User) return;
      std::string typed = data_.prompt.text();
      edit_chat_uid_ = chat.uid;
      edit_from_ = k;
      data_.prompt.set_text(c->msgs[k].src);
      send_prompt();
      data_.prompt.set_text(typed);
      window_invalidate();
      return;
    }
    int req = c->request_of(k);
    if (action == FOOT_EDIT) {
      if (req < 0) return;
      edit_chat_uid_ = chat.uid;
      edit_from_ = req;
      data_.prompt.set_text(c->msgs[req].src);
      data_.prompt_note = t("prompt.editing");
      set_focus(Z_PROMPT);
      return;
    }
    // Borrar: el pedido y todas las partes de su respuesta.
    int from = req >= 0 ? req : k, to = c->answer_end(k);
    remove_messages(chat, from, to);
    cancel_edit();
  }

  // Saca los mensajes [from, to] del chat y de la base.
  void remove_messages(ChatData& chat, int from, int to) {
    Conversation& c = chat.convo;
    to = std::min(to, (int)c.msgs.size() - 1);
    if (from < 0 || from > to) return;
    std::vector<int64_t> ids;
    for (int i = from; i <= to; ++i) ids.push_back(c.msgs[i].db_id);
    if (!demo_) chats_.remove_messages(ids);
    for (int i = to; i >= from; --i) c.remove(i);
    show_list(chat, -1);  // los índices se corrieron
  }

  void cancel_edit() {
    if (edit_from_ < 0) return;
    edit_from_ = -1;
    edit_chat_uid_ = 0;
    data_.prompt_note.clear();
    data_.prompt.set_text("");
    window_invalidate();
  }

  void send_prompt() {
    std::string t = data_.prompt.text();
    while (!t.empty() && (t.back() == ' ' || t.back() == '\n')) t.pop_back();
    if (t.empty()) return;
    // Este chat pensando: el pedido queda escrito hasta que termine (o Esc). Los otros chats, libres.
    if (active_job()) return;
    Conversation* c = convo();
    if (!c) return;
    ChatData& chat = data_.chats[state_.active_chat];
    // Editando un pedido: se rehace desde ahí (se borra ese pedido y todo lo que vino después).
    if (edit_from_ >= 0) {
      if (edit_chat_uid_ == chat.uid) remove_messages(chat, edit_from_, (int)c->msgs.size() - 1);
      edit_from_ = -1;
      edit_chat_uid_ = 0;
      data_.prompt_note.clear();
    }
    if (c->msgs.empty()) {
      chat.title = chat_title_from(t);
      if (chat.id && !demo_) chats_.rename(chat.id, chat.title);
    }

    // Lo anterior del chat, para que entienda "¿y algo más tranqui?".
    BrainRequest req;
    req.text = t;
    req.now_playing = now_desc_;
    req.now_track = now_track_;
    req.db_path = db_path_;
    if (in_sent(data_.now.file)) {
      for (const std::string& p : data_.sent)
        if (int tr = lib_.find_path(p); tr >= 0) req.queue.push_back(tr);
      const int own = chat.own_list();
      req.queue_is_playlist = own >= 0 && chat.playing_list(data_.sent) == own;
    }
    if (int own = chat.own_list(); own >= 0)
      for (const MsgTrack& m : c->msgs[own].play)
        if (int tr = lib_.find_path(m.path); tr >= 0) req.playlist.push_back(tr);
    {
      NowPlaying np = monitor_.now();
      if (np.state != NowPlaying::Stopped && !np.file.empty()) {
        // Un tema de Navidrome se guarda sin la clave: "subsonic:<url>#<id>".
        int tr = lib_.find_path(np.file);
        std::string k = remote_key_of_url(np.file);
        req.now_file = tr >= 0 ? lib_.track_key(tr) : !k.empty() ? k : np.file;
        req.now_pos_s = np.pos_s;
      }
      if (np.running && np.volume >= 0) req.now_volume = np.volume;
    }
    if (data_.band.open) req.looking_at = "the band " + data_.band.name;
    else if (data_.album.open)
      req.looking_at = "the album " + data_.album.title + " (album:" + std::to_string(data_.album.id) + ") by " + data_.album.artist;
    // Cada respuesta va con sus pasos: las herramientas que usó y lo que devolvieron.
    std::vector<LlmMsg> hist;
    for (const Message& m : c->msgs)
      if (m.kind == Message::User) hist.push_back({"user", m.src});
      else if (m.kind == Message::Bicho && !m.busy) {
        // Solo lo que escribió el LLM: los avisos, errores y respuestas sin LLM los escribimos nosotros
        // (en el idioma del usuario) y no van.
        std::vector<LlmMsg> steps = brain_steps_parse(m.steps);
        bool said = !steps.empty() && steps.back().role == "assistant" && steps.back().calls.empty();
        for (const LlmMsg& st : steps)
          if (!st.content.empty() || !st.calls.empty() || st.role == "tool") hist.push_back(st);
        if (!said && from_llm_before_steps(m)) hist.push_back({"assistant", without_player_line(m.src)});
      }
    // Los últimos 3 pedidos con lo que se contestó.
    size_t from = hist.size();
    for (int users = 0; from > 0 && users < 3;) users += hist[--from].role == "user";
    hist.erase(hist.begin(), hist.begin() + from);
    req.history = hist;

    Message u;
    u.kind = Message::User;
    u.src = t;
    save_message(chat, u);
    c->add(u);
    Message think;
    think.kind = Message::Bicho;
    think.busy = true;  // el bicho bailando, los puntitos y la ✕
    c->add(think);
    c->scroll_to_bottom();
    history_.push_back(t);
    hist_pos_ = -1;
    data_.prompt.set_text("");

    // El cerebro en otro hilo: el LLM tarda segundos y la ventana tiene que seguir viva.
    tagger_.hold(true);  // el chat primero: el etiquetado espera
    jobs_.emplace_back(new BrainJob);
    BrainJob* j = jobs_.back().get();
    j->chat_uid = chat.uid;
    j->text = t;
    j->llm = current_llm();
    j->started_ms = now_ms();
    const Library* lib = &lib_;
    const Searcher* se = &searcher_;
    j->thread.start([j, lib, se, req] {
      j->result = brain_answer(j->llm, *lib, *se, req, &j->cancel);
      j->done = true;
      window_wake();
    });
    window_set_timer(timer_ms());  // the dance runs at kDanceFps, not at the caret's pace
  }

  // Llegó la respuesta del cerebro: se reemplaza el "pensando…" y suena la lista.
  void finish_brain(size_t idx) {
    jobs_[idx]->thread.join();
    std::unique_ptr<BrainJob> j = std::move(jobs_[idx]);
    jobs_.erase(jobs_.begin() + idx);
    window_set_timer(timer_ms());  // no more dancing: back to a slower tick, if nothing else needs it
    BrainResult& r = j->result;
    // BICHO_LOG=archivo: el paso a paso del cerebro (como bicho-cli pedir -v), para las pruebas.
    if (const char* log = std::getenv("BICHO_LOG")) {
      if (FILE* f = std::fopen(log, "ab")) {
        std::fprintf(f, "### %s\n%s\n", j->text.c_str(), r.log.c_str());
        std::fclose(f);
      }
    }
    // Debajo de la respuesta: con qué modelo se contestó (el LLM pudo haber elegido uno de Ollama).
    std::string meta = r.used_llm ? model_label(j->llm, ollama_size(j->llm.model))
                                                         : t("foot.direct_search");
    ChatData* chat = nullptr;
    for (ChatData& ch : data_.chats)
      if (ch.uid == j->chat_uid) chat = &ch;
    if (chat) {
      Conversation& c = chat->convo;
      for (int i = (int)c.msgs.size() - 1; i >= 0; --i)
        if (c.msgs[i].kind == Message::Bicho && c.msgs[i].busy) {
          c.remove(i);
          break;
        }
      if (r.cancelled) {
        Message b;
        b.kind = Message::Bicho;
        b.src = t("answer.cancelled");
        c.add(b);  // no se guarda
      } else {
        // El LLM falló: de entrada (se contestó con la búsqueda directa) o a mitad de camino.
        if (!r.llm_error.empty()) {
          Message e;
          e.kind = Message::Bicho;
          if (r.llm_cut)
            e.src = t("answer.llm_cut", {{"error", md_escape(r.llm_error)}});
          else
            e.src = t("answer.llm_down", {{"error", md_escape(r.llm_error)}});
          save_message(*chat, e);
          c.add(e);
        }
        if (r.has_control) monitor_.command(r.control);
        if (r.volume >= 0) set_volume(r.volume);
        if (!remove_from_player(*chat, r)) r.answer.text += " " + t("answer.not_removed", {{"player", monitor_.player_name()}});
        deliver(*chat, r.answer, meta, r.tokens_out, r.gen_ms, brain_steps_json(r.steps), now_ms() - j->started_ms, false,
                r.tokens_in, r.own_changed ? &r.own : nullptr, r.own_play);
        widget_note(r.answer, r.own_play);
      }
      c.scroll_to_bottom();
    }
    tagger_.hold(!jobs_.empty());
    // La colección cambió: se recarga cuando ningún chat la esté leyendo (si no, al terminar el último).
    if (r.library_changed) reload_pending_ = true;
    if (reload_pending_ && jobs_.empty()) {
      load_library();
      // Una corrección: el panel abierto muestra lo nuevo (en el mismo lugar).
      if (data_.band.open) {
        float sc = data_.band.scroll;
        Image photo = data_.band.photo_src;
        open_band(data_.band.name);
        if (data_.band.photo_src.empty()) data_.band.photo_src = photo;
        data_.band.scroll = sc;
      }
    }
    window_invalidate();
  }

  // Las respuestas guardadas antes de que los pasos terminaran con lo que dijo el LLM: era del LLM si
  // tiene modelo (meta) y no es del panel ni de la búsqueda directa.
  bool from_llm_before_steps(const Message& m) {
    if (m.meta.empty() || m.meta == "panel") return false;
    std::string cur = i18n_lang();
    bool direct = false;
    for (const Language& l : i18n_languages()) {
      i18n_set(l.code);
      direct = direct || m.meta == ::t("foot.direct_search");
    }
    i18n_set(cur);
    return !direct;
  }

  // "Ya suena en Winamp." la agrega el bicho: al LLM no se le manda en el historial (si no, la copia).
  static bool ends_with(const std::string& s, const std::string& end) {
    return s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
  }

  // En todos los idiomas que hay (los mensajes viejos pueden estar en otro), sacada de las traducciones.
  std::string without_player_line(std::string s) {
    std::string cur = i18n_lang(), player = monitor_.player_name();
    std::vector<std::string> lines;
    for (const Language& l : i18n_languages()) {
      i18n_set(l.code);
      for (const char* k : {"answer.playing_in", "answer.queued_in"}) lines.push_back(" " + ::t(k, {{"player", player}}));
    }
    i18n_set(cur);
    for (bool cut = true; cut;) {
      cut = false;
      for (const std::string& line : lines)
        if (ends_with(s, line)) {
          s.erase(s.size() - line.size());
          cut = true;
        }
    }
    return s;
  }

  // La respuesta y su lista en el chat (guardadas), y a sonar. La última parte lleva el modelo y la hora.
  // `own`: la lista que arma el usuario, si cambió; va antes de la otra, en su propia pastilla.
  // `tokens` / `gen_ms`: lo que generó el LLM (para "48 tok/s · 824 tokens"); `tokens_in`, lo que leyó.
  void deliver(ChatData& chat, const DjAnswer& a, const std::string& meta, int tokens = 0, double gen_ms = 0,
               const std::string& steps = "", double total_ms = 0, bool enqueue = false, int tokens_in = 0,
               const DjAnswer* own = nullptr, bool own_play = false) {
    int64_t now = (int64_t)std::time(nullptr);
    Message b;
    b.kind = Message::Bicho;
    b.src = a.text;
    if (!a.play.empty() && !a.show_only) {
      std::string err;
      if (play_tracks(a.play, enqueue, &err)) {
        if (!enqueue && a.start_s > 0) monitor_.seek_when_playing(lib_.playable(a.play[0].path), a.start_s);
      }
      else b.src += " " + player_error(err);
    }
    if (own) {
      std::string err;
      std::vector<MsgTrack> more = own_play ? own->play : added_to_playing(chat, own->play);
      if (!more.empty() && !play_tracks(more, !own_play, &err)) b.src += " " + player_error(err);
    }
    b.time = now;
    if (steps != "[]") b.steps = steps;
    if (a.lines.empty() && !own) {
      b.meta = meta;
      b.tokens = tokens;
      b.tokens_in = tokens_in;
      b.gen_ms = gen_ms;
      b.total_ms = total_ms;
    }
    save_message(chat, b);
    chat.convo.add(b);
    if (own) {
      Message om;
      om.kind = Message::Tracks;
      om.own = true;
      om.tracks = own->lines;
      om.play = own->play;
      om.time = now;
      if (a.lines.empty()) {
        om.meta = meta;
        om.tokens = tokens;
        om.tokens_in = tokens_in;
        om.gen_ms = gen_ms;
        om.total_ms = total_ms;
      }
      save_message(chat, om);
      chat.convo.add(om);
      show_new_list(chat);
    }
    if (!a.lines.empty()) {
      Message tm;
      tm.kind = Message::Tracks;
      tm.tracks = a.lines;
      tm.play = a.play;
      tm.mode = enqueue ? 1 : 0;
      tm.time = now;
      tm.meta = meta;
      tm.tokens = tokens;
      tm.tokens_in = tokens_in;
      tm.gen_ms = gen_ms;
      tm.total_ms = total_ms;
      save_message(chat, tm);
      chat.convo.add(tm);
      show_new_list(chat);
    }
  }

  // "en tu colección:" abajo del campo: las bandas con alguna palabra que empieza con la última que se
  // escribió (de 2 letras o más), las de más discos primero, hasta 3. Se recalcula si cambió el texto o el índice.
  void update_hint() {
    std::string text = data_.prompt.text();
    if (text == hint_text_ && lib_gen_ == hint_gen_) return;
    hint_text_ = text;
    if (lib_gen_ != hint_gen_) {
      hint_gen_ = lib_gen_;
      // Discos por banda: los suyos y los compilados donde tiene algún tema (cada disco, una vez).
      band_albums_.assign(lib_.bands.size(), 0);
      band_words_.assign(lib_.bands.size(), {});
      for (const LibAlbum& a : lib_.albums) {
        std::set<int> bands;
        if (a.band >= 0) bands.insert(a.band);
        for (int t : a.tracks)
          if (lib_.tracks[t].band >= 0) bands.insert(lib_.tracks[t].band);
        for (int b : bands)
          if (b < (int)band_albums_.size()) ++band_albums_[b];
      }
      for (size_t b = 0; b < lib_.bands.size(); ++b) band_words_[b] = split(norm_name(lib_.bands[b].name), ' ');
    }
    data_.hint_bands.clear();
    std::string last;
    size_t end = text.find_last_not_of(" \t\r\n");
    if (end != std::string::npos) {
      size_t start = text.find_last_of(" \t\r\n", end);
      start = start == std::string::npos ? 0 : start + 1;
      last = norm_name(text.substr(start, end + 1 - start));
    }
    size_t letters = 0;  // letras, no bytes: una "ñ" sola no alcanza
    for (unsigned char c : last) letters += (c & 0xC0) != 0x80;
    data_.hint_on = letters >= 2;
    if (!data_.hint_on) return;
    std::vector<int> found;
    for (size_t b = 0; b < band_words_.size(); ++b)
      for (const std::string& w : band_words_[b])
        if (w.compare(0, last.size(), last) == 0) {
          found.push_back((int)b);
          break;
        }
    std::sort(found.begin(), found.end(), [&](int a, int b) {
      return band_albums_[a] != band_albums_[b] ? band_albums_[a] > band_albums_[b] : lib_.bands[a].name < lib_.bands[b].name;
    });
    for (size_t i = 0; i < found.size() && i < 1; ++i)  // una sola: la de más discos
      data_.hint_bands.push_back({lib_.bands[found[i]].name, band_albums_[found[i]]});
    data_.hint_on = !data_.hint_bands.empty();  // sin ninguna, no se muestra nada
  }

  // Cambia lo que se viene escribiendo de la banda del hint por su nombre entero: "poneme back" →
  // "poneme Backstreet Boys", y "poneme backstreet bo" también (las palabras de antes que ya son de la
  // banda entran en el cambio). false si no hay hint.
  bool complete_hint(TextEdit& f) {
    if (!data_.hint_on || data_.hint_bands.empty()) return false;
    const std::string& name = data_.hint_bands[0].name;
    const std::string& text = f.text();
    std::vector<std::string> words = split(norm_name(name), ' ');
    // Las palabras escritas, con dónde empieza cada una.
    std::vector<std::pair<size_t, std::string>> typed;
    for (size_t i = 0; i < text.size();) {
      size_t a = text.find_first_not_of(" \t\r\n", i);
      if (a == std::string::npos) break;
      size_t b = text.find_first_of(" \t\r\n", a);
      if (b == std::string::npos) b = text.size();
      typed.push_back({a, norm_name(text.substr(a, b - a))});
      i = b;
    }
    if (typed.empty()) return false;
    const std::string& last = typed.back().second;
    size_t start = std::string::npos;
    for (size_t j = 0; j < words.size() && start == std::string::npos; ++j) {
      if (words[j].compare(0, last.size(), last) != 0) continue;
      size_t k = typed.size() - 1, m = 0;  // hacia atrás, mientras coincidan con las palabras anteriores
      while (m < j && k > 0 && typed[k - 1].second == words[j - m - 1]) --k, ++m;
      start = typed[k].first;
    }
    if (start == std::string::npos) return false;
    f.set_text(text.substr(0, start) + name);
    update_hint();
    return true;
  }

  bool in_sent(const std::string& path) const {
    return !path.empty() && std::find(data_.sent.begin(), data_.sent.end(), path) != data_.sent.end();
  }

  void save_sent() {
    if (!demo_) chats_.set_sent(data_.sent);
  }

  // Al abrir: qué lista quedó en el reproductor, y la columna en esa. Antes no se guardaba: sale de la .m3u8.
  void load_sent() {
    if (demo_) return;
    if (!chats_.sent(data_.sent)) {
      std::string text;
      read_file(join_path(path_parent(db_path_), "bicho.m3u8"), text);
      for (const std::string& raw : split(text, '\n')) {
        std::string line = trim(raw);
        if (line.empty() || line[0] == '#') continue;
        int tr = lib_.find_path(line);
        data_.sent.push_back(tr >= 0 ? lib_.track_key(tr) : line);
      }
    }
    if (ChatData* chat = side_chat()) show_list(*chat, chat->playing_list(data_.sent));
  }

  // La lista que suena sin esos temas, mandada entera (Player::relist). false: hay que sacarlos de a uno.
  bool relist_without(const std::vector<std::string>& gone) {
    auto has = [](const std::vector<std::string>& v, const std::string& p) { return std::find(v.begin(), v.end(), p) != v.end(); };
    for (const std::string& p : gone)
      if (!has(data_.sent, p)) return false;
    std::vector<std::string> files;
    std::vector<bool> out;
    std::vector<PlaylistItem> left;
    for (const std::string& key : data_.sent) {
      std::string p = lib_.playable(key);
      if (p.empty()) continue;  // no se mandó
      files.push_back(p);
      out.push_back(has(gone, key));
      if (out.back()) continue;
      PlaylistItem it{p, path_name(key), 0};
      if (int tr = lib_.find_path(key); tr >= 0) {
        DjAnswer a;
        dj_fill(lib_, {tr}, a);
        it.title = a.play[0].title;
        it.duration_s = a.play[0].duration_s;
      }
      left.push_back(it);
    }
    // Aparte de bicho.m3u8: si no se puede, la lista que suena es la de antes.
    std::string m3u = join_path(path_parent(db_path_), "bicho-left.m3u8");
    return write_playlist(m3u, left) && monitor_.relist(m3u, files, out);
  }

  // Saca temas de la lista del reproductor sin tocar el resto: los que pidió sacar de ahí y, si lo que suena
  // es la lista del usuario, los que sacó de ella. La lista guardada en el chat queda igual que la del
  // reproductor. false: pidió sacar algo y el reproductor no pudo.
  bool remove_from_player(ChatData& chat, const BrainResult& r) {
    std::vector<std::string> out;
    for (int tr : r.removed) out.push_back(lib_.track_key(tr));
    const int own = chat.own_list();
    const bool own_playing = own >= 0 && in_sent(data_.now.file) && chat.playing_list(data_.sent) == own;
    if (own_playing && r.own_changed && !r.own_play && !r.own.play.empty()) {
      // Solo si lo que queda sigue en el mismo orden (si la rehizo, la que suena no se toca).
      std::vector<std::string> gone, left;
      for (const MsgTrack& m : chat.convo.msgs[own].play) {
        bool stays = std::any_of(r.own.play.begin(), r.own.play.end(), [&](const MsgTrack& x) { return x.path == m.path; });
        (stays ? left : gone).push_back(m.path);
      }
      bool same = !left.empty() && left.size() <= r.own.play.size();
      for (size_t i = 0; same && i < left.size(); ++i) same = left[i] == r.own.play[i].path;
      for (const std::string& p : gone)
        if (same && std::find(out.begin(), out.end(), p) == out.end()) out.push_back(p);
    }
    if (out.empty()) return true;
    // El que suena, al final: así salta una sola vez, a uno que se queda.
    NowPlaying np = monitor_.now();
    const std::string now = data_.now.file;
    std::stable_partition(out.begin(), out.end(), [&](const std::string& p) { return p != now; });
    std::vector<std::string> done;
    if (relist_without(out)) done = out;
    else for (const std::string& p : out)
      if (monitor_.remove(p == now ? np.file : lib_.playable(p))) done.push_back(p);
    auto gone = [&](const std::string& p) { return std::find(done.begin(), done.end(), p) != done.end(); };
    // La del usuario en este chat no se toca acá: llega su versión nueva.
    std::vector<std::pair<ChatData*, int>> lists;
    for (ChatData& c : data_.chats)
      if (int k = c.playing_list(data_.sent); k >= 0 && !(&c == &chat && k == own && r.own_changed)) lists.push_back({&c, k});
    data_.sent.erase(std::remove_if(data_.sent.begin(), data_.sent.end(), gone), data_.sent.end());
    save_sent();
    for (auto& [c, k] : lists) {
      Message& m = c->convo.msgs[k];
      m.play.erase(std::remove_if(m.play.begin(), m.play.end(), [&](const MsgTrack& x) { return gone(x.path); }), m.play.end());
      std::vector<int> tracks;
      for (const MsgTrack& x : m.play)
        if (int tr = lib_.find_path(x.path); tr >= 0) tracks.push_back(tr);
      if (tracks.size() == m.play.size()) {  // los renglones van numerados
        DjAnswer lines;
        dj_fill(lib_, tracks, lines);
        m.tracks = lines.lines;
      }
      if (!demo_) chats_.set_tracks(m);
    }
    // La columna, en la lista de la que se sacó.
    if (int k = chat.playing_list(data_.sent); k >= 0 && !r.own_changed && &chat == side_chat()) chat.list_msg = k;
    data_.list_reveal = true;
    return done.size() == out.size();
  }

  // Si lo que suena es la lista del usuario y le sumó temas al final, esos temas (van a la cola, sin cortar).
  std::vector<MsgTrack> added_to_playing(const ChatData& chat, const std::vector<MsgTrack>& now_list) {
    const std::vector<std::string>& before = data_.sent;
    if (chat.own_list() < 0 || before.empty() || now_list.size() <= before.size()) return {};
    for (size_t i = 0; i < before.size(); ++i)
      if (now_list[i].path != before[i]) return {};
    NowPlaying np = monitor_.now();
    if (!np.running || np.state == NowPlaying::Stopped) return {};
    int tr = lib_.find_path(np.file);
    if (tr < 0 || !in_sent(lib_.track_key(tr))) return {};
    return std::vector<MsgTrack>(now_list.begin() + (std::ptrdiff_t)before.size(), now_list.end());
  }

  // Clic en [Artista](bicho:artist/...): suena todo lo de ese artista, sin LLM.
  void play_artist(const std::string& name) {
    Conversation* c = convo();
    if (!c || active_job()) return;
    ChatData& chat = data_.chats[state_.active_chat];
    Message u;
    u.kind = Message::User;
    u.src = name;
    save_message(chat, u);
    c->add(u);
    deliver(chat, dj_answer(lib_, searcher_.search(name), name, ""), t("foot.direct_search"));
    c->scroll_to_bottom();
    window_invalidate();
  }

  // --- Panel de la banda ---------------------------------------------------------

  // La banda en la biblioteca (-1 si no está).
  int band_index(const std::string& name) const {
    std::string n = norm_name(name);
    for (size_t i = 0; i < lib_.bands.size(); ++i)
      if (norm_name(lib_.bands[i].name) == n) return (int)i;
    for (size_t i = 0; i < lib_.bands.size(); ++i)  // otro nombre del mismo artista
      for (const std::string& a : lib_.bands[i].aliases)
        if (norm_name(a) == n) return (int)i;
    return -1;
  }

  // Todos sus temas: sus discos, en orden, y después los sueltos en compilados.
  std::vector<int> band_tracks(int bi) const {
    std::vector<int> out;
    if (bi < 0) return out;
    for (const LibAlbum& al : lib_.albums)
      if (al.band == bi) out.insert(out.end(), al.tracks.begin(), al.tracks.end());
    for (size_t t = 0; t < lib_.tracks.size(); ++t)
      if (lib_.tracks[t].band == bi && lib_.albums[lib_.tracks[t].album].band != bi) out.push_back((int)t);
    return out;
  }

  // Clic en el link de una banda: se abre su panel con lo que hay en la base; Wikipedia se busca aparte
  // (una vez: después queda guardada).
  void open_band(std::string name) {  // por valor: puede venir de data_.band.name, que se vacía acá
    BandPanel& b = data_.band;
    b = BandPanel();
    b.open = true;
    data_.album.open = false;
    b.name = name;
    Db::BandInfo info;
    bool have = false;
    if (!demo_) {
      Db db;
      if (db.open(db_path_)) have = db.band_info(name, &info);
    }
    if (have) {
      b.name = info.name;
      b.locked = info.locked;
      b.genres = info.genres;
      b.country = info.country;
      b.notes = info.notes;
    }
    int bi = band_index(b.name);
    if (bi >= 0 && !have) {
      b.genres = lib_.bands[bi].genres;
      b.country = lib_.bands[bi].country;
      b.notes = lib_.bands[bi].notes;
    }
    std::vector<std::string> owned;
    if (bi >= 0) {
      for (const LibAlbum& al : lib_.albums)
        if (al.band == bi) {
          BandPanel::Album a;
          a.id = al.id;
          a.year = al.year;
          a.title = al.album.empty() ? al.rel_path : al.album;
          a.tracks = (int)al.tracks.size();
          b.albums.push_back(a);
          owned.push_back(al.norm_album);
        }
      std::stable_sort(b.albums.begin(), b.albums.end(),
                       [](const BandPanel::Album& x, const BandPanel::Album& y) { return x.year < y.year; });
      for (size_t t = 0; t < lib_.tracks.size(); ++t)
        if (lib_.tracks[t].band == bi && lib_.albums[lib_.tracks[t].album].band != bi) ++b.loose_tracks;
    }
    // De Discogs, los que no están: ni el mismo título ni uno que contenga al otro ("Meteora" y
    // "Meteora 20th Anniversary Edition").
    std::vector<std::string> seen;
    for (const auto& dg : info.discogs) {
      std::string n = norm_name(dg.second);
      if (n.empty() || std::find(seen.begin(), seen.end(), n) != seen.end()) continue;
      seen.push_back(n);
      bool have_it = false;
      for (const std::string& o : owned)
        if (!o.empty() && (o == n || (n.size() >= 4 && o.find(n) != std::string::npos) ||
                           (o.size() >= 4 && n.find(o) != std::string::npos)))
          have_it = true;
      if (!have_it) b.missing.push_back(dg);
    }
    // Wikipedia: el texto guardado, o se busca (lo buscado antes de que se anotara la URL de la foto se
    // busca de nuevo). La foto no se guarda: se pide cada vez.
    if (have && info.wiki_at && info.has_img) {
      if (!info.wiki_img.empty()) {
        wiki_id_ = info.id;
        photo_url_ = info.wiki_img;
        start_wiki();
      }
      if (info.wiki == "-" || info.wiki.empty()) {
        b.wiki = BandPanel::WikiMissing;
      } else {
        size_t nl = info.wiki.find('\n');
        b.wiki = BandPanel::WikiOk;
        b.wiki_title = info.wiki.substr(0, nl);
        b.wiki_text = nl == std::string::npos ? "" : info.wiki.substr(nl + 1);
      }
    } else if (have) {
      b.wiki = BandPanel::WikiLoading;
      wiki_id_ = info.id;
      start_wiki();
    } else {
      b.wiki = BandPanel::WikiMissing;
    }
    window_invalidate();
  }

  void start_wiki() {
    if (wiki_) return;  // hay una búsqueda en camino: al terminar se ve si hace falta otra
    wiki_.reset(new WikiJob);
    WikiJob* w = wiki_.get();
    if (!photo_url_.empty() && !data_.album.open) {
      // Solo la foto: el texto ya está.
      w->id = wiki_id_;
      w->band = data_.band.name;
      w->photo_only = true;
      w->ok = true;
      w->image_url = photo_url_;
    }
    photo_url_.clear();
    std::string fallback;
    if (data_.album.open) {
      // Un disco: "Meteora Linkin Park album", y el artículo tiene que nombrar a la banda.
      const AlbumPanel& a = data_.album;
      w->id = a.id;
      w->album = true;
      w->band = a.title;
      w->must = a.artist;
      w->query = a.title + " " + a.artist + " album";
      fallback = a.title + " album";
    } else {
      const BandPanel& b = data_.band;
      w->id = wiki_id_;
      w->band = b.name;
      // El nombre solo puede ser cualquier cosa ("Fatal", "Damage"): va con su primer género.
      std::vector<std::string> g = split(b.genres, ';');
      std::string first = g.empty() ? "" : trim(g[0]);
      w->query = b.name + " " + (first.empty() ? std::string("band") : first);
      fallback = b.name;
    }
    w->thread.start([w, fallback] {
      std::string* img = w->album ? nullptr : &w->image_url;
      if (!w->photo_only) w->ok = wiki_best(w->query, w->band, "en", &w->title, &w->text, &w->err, w->must, img);
      // Así no apareció: más corto.
      if (!w->photo_only && w->ok && w->title.empty())
        w->ok = wiki_best(fallback, w->band, "en", &w->title, &w->text, &w->err, w->must, img);
      // La foto de la banda.
      if (w->ok && !w->image_url.empty()) {
        HttpOptions o;
        o.max_body = 4u << 20;
        o.timeout_ms = 20000;
        HttpsResult r = http_request("GET", w->image_url, {}, "", o);
        if (r.ok && r.status == 200) w->image = r.body;
      }
      w->done = true;
      window_wake();
    });
  }

  void finish_wiki() {
    wiki_->thread.join();
    std::unique_ptr<WikiJob> w = std::move(wiki_);
    if (w->ok && !demo_ && w->id && !w->photo_only) {
      Db db;
      std::string v = w->title.empty() ? "-" : w->title + "\n" + w->text;
      if (db.open(db_path_)) {
        if (w->album) db.set_album_wiki(w->id, v);
        else db.set_band_wiki(w->id, v, w->image.empty() ? "" : w->image_url);
      }
    }
    AlbumPanel& al = data_.album;
    if (w->album && al.open && al.id == w->id) {
      if (!w->ok) {
        al.wiki = BandPanel::WikiError;
        al.wiki_error = short_error(w->err);
      } else if (w->title.empty()) {
        al.wiki = BandPanel::WikiMissing;
      } else {
        al.wiki = BandPanel::WikiOk;
        al.wiki_title = w->title;
        al.wiki_text = w->text;
      }
      window_invalidate();
      return;
    }
    if (al.open && al.wiki == BandPanel::WikiLoading) {
      start_wiki();  // se abrió otro panel mientras se buscaba
      window_invalidate();
      return;
    }
    BandPanel& b = data_.band;
    if (!w->album && b.open && b.name == w->band) {
      if (!w->image.empty()) b.photo_src = image_decode((const unsigned char*)w->image.data(), w->image.size());
      if (w->photo_only) {
        window_invalidate();
        return;
      }
      if (!w->ok) {
        b.wiki = BandPanel::WikiError;
        b.wiki_error = short_error(w->err);
      } else if (w->title.empty()) {
        b.wiki = BandPanel::WikiMissing;
      } else {
        b.wiki = BandPanel::WikiOk;
        b.wiki_title = w->title;
        b.wiki_text = w->text;
      }
    } else if (b.open && (b.wiki == BandPanel::WikiLoading || !photo_url_.empty())) {
      start_wiki();  // se abrió otra banda mientras se buscaba la anterior
    }
    window_invalidate();
  }

  // Clic en el link de un disco (o en el panel de su banda).
  void open_album(int64_t id) {
    int ai = lib_.album_index(id);
    if (ai < 0) return;
    const LibAlbum& al = lib_.albums[ai];
    AlbumPanel& a = data_.album;
    a = AlbumPanel();
    a.open = true;
    a.id = id;
    data_.band.open = false;
    a.title = al.album.empty() ? path_name(al.rel_path) : al.album;
    a.artist = al.artist;
    Db::AlbumExtra info;
    bool have = false;
    if (!demo_) {
      Db db;
      if (db.open(db_path_)) have = db.album_extra(id, &info);
    }
    // "2003 · Metal · Warner · FLAC · 12 temas · 48 min"
    int secs = 0;
    for (int t : al.tracks) secs += lib_.tracks[t].duration_s;
    std::vector<std::string> f;
    if (al.year) f.push_back(std::to_string(al.year));
    if (!al.genre.empty()) f.push_back(al.genre);
    if (!info.label.empty()) f.push_back(info.label);
    if (!info.format.empty()) f.push_back(info.format);
    f.push_back(t("common.tracks", (int64_t)al.tracks.size()));
    if (secs > 0) f.push_back(std::to_string((secs + 30) / 60) + " min");
    for (const std::string& s : f) a.facts += (a.facts.empty() ? "" : " \xC2\xB7 ") + s;
    // Los temas.
    bool discs = false;
    for (int t : al.tracks) discs = discs || lib_.tracks[t].disc > 1;
    std::string band_norm = norm_name(al.artist);
    for (int t : al.tracks) {
      const LibTrack& tr = lib_.tracks[t];
      AlbumPanel::Track row;
      char n[16];
      if (discs) std::snprintf(n, sizeof n, "%d-%02d", tr.disc ? tr.disc : 1, tr.tracknum);
      else std::snprintf(n, sizeof n, "%02d", tr.tracknum);
      row.num = tr.tracknum ? n : "";
      row.title = tr.title.empty() ? path_name(tr.rel_path) : tr.title;
      if (!tr.artist.empty() && norm_name(tr.artist) != band_norm) row.artist = tr.artist;
      row.time = tr.duration_s > 0 ? format_time(tr.duration_s) : "";
      a.tracks.push_back(row);
    }
    // Discogs: el lanzamiento con el mismo título (o uno que contiene al otro).
    std::string want = norm_name(a.title);
    const Db::AlbumExtra::Release* best = nullptr;
    for (const auto& r : info.discogs) {
      std::string n = norm_name(r.title);
      bool same = n == want;
      bool near = !same && n.size() >= 4 && want.size() >= 4 &&
                  (want.find(n) != std::string::npos || n.find(want) != std::string::npos);
      if (!same && !near) continue;
      if (!best || (same && norm_name(best->title) != want)) best = &r;
    }
    if (best) {
      std::string g = best->genres, s = best->styles;
      a.discogs = best->title + (best->year ? " (" + std::to_string(best->year) + ")" : "");
      if (!g.empty()) a.discogs += ": " + g;
      if (!s.empty()) a.discogs += (g.empty() ? ": " : " \xC2\xB7 ") + s;
    }
    // La tapa.
    a.cover = album_cover(lib_, ai, 96);
    a.remote = lib_.is_remote(ai);
    // Wikipedia: lo guardado, o se busca.
    if (have && info.wiki_at) {
      if (info.wiki == "-" || info.wiki.empty()) {
        a.wiki = BandPanel::WikiMissing;
      } else {
        size_t nl = info.wiki.find('\n');
        a.wiki = BandPanel::WikiOk;
        a.wiki_title = info.wiki.substr(0, nl);
        a.wiki_text = nl == std::string::npos ? "" : info.wiki.substr(nl + 1);
      }
    } else if (have) {
      a.wiki = BandPanel::WikiLoading;
      start_wiki();
    } else {
      a.wiki = BandPanel::WikiMissing;
    }
    window_invalidate();
  }

  void album_click(int z) {
    AlbumPanel& a = data_.album;
    int ai = lib_.album_index(a.id);
    if (z == Z_ALBUM_CLOSE) {
      a.open = false;
    } else if (ai < 0) {
      return;
    } else if (z == Z_ALBUM_PLAY || z == Z_ALBUM_QUEUE) {
      play_from_panel(lib_.albums[ai].tracks, a.artist + " \xE2\x80\x94 " + a.title,
                      t("panel.album_by", {{"album", "[" + md_escape(a.title) + "](bicho:album/" + std::to_string(a.id) + ")"}, {"artist", md_escape(a.artist)}}),
                      z == Z_ALBUM_QUEUE);
    } else if (z == Z_ALBUM_FOLDER) {
      if (!lib_.is_remote(ai)) open_url(lib_.album_dir(ai));
    } else if (z == Z_ALBUM_BAND) {
      open_band(a.artist);
    } else if (z == Z_ALBUM_WIKI) {
      open_url(wiki_page_url(a.wiki_title));
    } else if (z >= Z_ALBUM_TRACK) {
      // Desde ese tema hasta el final del disco.
      size_t i = (size_t)(z - Z_ALBUM_TRACK);
      const std::vector<int>& all = lib_.albums[ai].tracks;
      if (i < all.size()) {
        std::vector<int> from(all.begin() + i, all.end());
        play_from_panel(from, a.artist + " \xE2\x80\x94 " + a.title,
                        t("panel.album_from", {{"album", "[" + md_escape(a.title) + "](bicho:album/" + std::to_string(a.id) + ")"},
                                                  {"track", md_escape(a.tracks[i].title)}}));
      }
    }
  }

  static std::string wiki_page_url(const std::string& title) {
    static const char* hex = "0123456789ABCDEF";
    std::string t;
    for (unsigned char c : title) {
      if (c == ' ') t += '_';
      else if (std::isalnum(c) || c == '_' || c == '-' || c == '.' || c == '(' || c == ')') t += (char)c;
      else t += std::string("%") + hex[c >> 4] + hex[c & 15];
    }
    return "https://en.wikipedia.org/wiki/" + t;
  }

  void band_click(int z) {
    if (z >= Z_ALBUM_PANEL) {
      album_click(z);
      return;
    }
    BandPanel& b = data_.band;
    if (z == Z_BAND_CLOSE) {
      b.open = false;
    } else if (z == Z_BAND_PLAY) {
      std::vector<int> tracks = band_tracks(band_index(b.name));
      if (!tracks.empty())
        play_from_panel(tracks, b.name, t("panel.band_all", (int64_t)tracks.size(), {{"band", md_escape(b.name)}}));
    } else if (z == Z_BAND_WIKI) {
      open_url(wiki_page_url(b.wiki_title));
    } else if (z >= Z_BAND_ALBUM && z < Z_BAND_ALBUM_PLAY) {
      size_t i = (size_t)(z - Z_BAND_ALBUM);
      if (i < b.albums.size()) open_album(b.albums[i].id);
    } else if (z >= Z_BAND_ALBUM_PLAY) {
      size_t i = (size_t)(z - Z_BAND_ALBUM_PLAY);
      if (i < b.albums.size()) {
        int ai = lib_.album_index(b.albums[i].id);
        if (ai >= 0)
          play_from_panel(lib_.albums[ai].tracks, b.name + " \xE2\x80\x94 " + b.albums[i].title,
                          t("panel.band_album", {{"album", md_escape(b.albums[i].title)}, {"band", md_escape(b.name)}}));
      }
    }
  }

  // Suena lo elegido en el panel y queda en el chat, como si se hubiera pedido.
  void play_from_panel(const std::vector<int>& tracks, const std::string& asked, const std::string& text,
                       bool enqueue = false) {
    if (active_job()) return;
    state_.screen = Screen::Chat;
    Conversation* c = convo();
    if (!c) return;
    ChatData& chat = data_.chats[state_.active_chat];
    Message u;
    u.kind = Message::User;
    u.src = asked;
    save_message(chat, u);
    c->add(u);
    DjAnswer a;
    a.text = text;
    dj_fill(lib_, tracks, a);
    deliver(chat, a, "panel", 0, 0, "", 0, enqueue);
    c->scroll_to_bottom();
  }

  // --- Chats guardados ----------------------------------------------------------

  void save_message(ChatData& chat, Message& m) {
    if (demo_ || !chats_.is_open()) return;
    if (!chat.id) chat.id = chats_.create(chat.title);
    chats_.add(chat.id, m);
  }

  void load_chat_list() {
    data_.chats.clear();
    // Se abre el último que se usó, aunque haya fijados arriba.
    int last = 0;
    int64_t last_at = -1;
    for (const ChatRow& r : chats_.list()) {
      if (r.updated_at > last_at) last_at = r.updated_at, last = (int)data_.chats.size();
      ChatData c;
      c.id = r.id;
      c.title = r.title;
      c.pinned = r.pinned;
      c.uid = ++uid_seq_;
      c.loaded = false;
      data_.chats.push_back(std::move(c));
    }
    if (data_.chats.empty()) {
      ChatData c;
      c.title = t("chats.untitled");
      c.uid = ++uid_seq_;
      data_.chats.push_back(std::move(c));
    }
    state_.active_chat = last;
    ensure_loaded(last);
  }

  void ensure_loaded(int i) {
    if (i < 0 || i >= (int)data_.chats.size()) return;
    ChatData& c = data_.chats[i];
    if (c.loaded) return;
    c.loaded = true;
    for (Message& m : chats_.load(c.id)) c.convo.add(std::move(m));
    c.convo.scroll_to_bottom();
  }

  // --- "No responde" del LLM en ajustes -----------------------------------------

  // Prueba en otro hilo solo lo que se pide: Ollama (y qué modelos tiene) y/o la clave de algún
  // proveedor de internet (y su lista de modelos, para autocompletar). Lo que no se pide queda como estaba.
  void start_llm_check(unsigned what = kCheckAll) {
    if (check_) {
      check_pending_ |= what;  // cambió algo mientras se probaba: se prueba eso al terminar
      return;
    }
    if (what & kCheckOllama) {
      data_.ollama = cfg_.ollama_url.empty() ? Probe::None : Probe::Checking;
      if (cfg_.ollama_url.empty()) ollama_models_.clear();
    }
    for (int i = 0; i < kNet; ++i)
      if (what & check_net(i)) net_err_[i].clear();
    validate_llm();  // el formato se ve enseguida; lo que conteste, al terminar
    refresh_models();
    bool any = (what & kCheckOllama) && !cfg_.ollama_url.empty();
    for (int i = 0; i < kNet; ++i) any = any || ((what & check_net(i)) && !net_key(i).empty());
    if (!any) return;
    check_.reset(new LlmCheck);
    LlmCheck* k = check_.get();
    k->what = what;
    if (what & kCheckOllama) k->url = cfg_.ollama_url;
    for (int i = 0; i < kNet; ++i)
      if (what & check_net(i)) k->keys[i] = net_key(i);
    k->thread.start([k] {
      if (!k->url.empty())
        k->ollama_ok = llm_models(llm_make(LlmKind::Ollama, k->url, ""), k->names, &k->ollama_err, 8000, &k->sizes);
      for (int i = 0; i < kNet; ++i)
        if (!k->keys[i].empty()) k->ok[i] = llm_models(llm_make(kNetKind[i], k->keys[i], ""), k->ids[i], &k->err[i]);
      k->done = true;
      window_wake();
    });
  }

  void finish_llm_check() {
    check_->thread.join();
    std::unique_ptr<LlmCheck> k = std::move(check_);
    if (!k->url.empty()) {
      data_.ollama = k->ollama_ok ? Probe::Ok : Probe::Error;
      ollama_models_.clear();
      for (size_t i = 0; i < k->names.size(); ++i)
        if (ollama_is_chat_model(k->names[i])) ollama_models_.push_back({k->names[i], i < k->sizes.size() ? k->sizes[i] : ""});
      ollama_auto_ = ollama_pick_model(k->names);
    }
    // La lista de cada proveedor probado, para autocompletar; y si se acaba de poner la clave de DeepSeek o
    // Google y no tiene modelos, se llena sola (los de Google ya vienen filtrados: solo los de charlar).
    for (int i = 0; i < kNet; ++i) {
      if (!(k->what & check_net(i))) continue;
      if (!k->keys[i].empty() && k->ok[i]) remote_[i] = k->ids[i];
      if (k->keys[i] == net_key(i)) {  // si la clave cambió mientras se probaba, se prueba de nuevo
        if (fill_[i] && k->ok[i] && kNetFill[i]) fill_models(i);
        fill_[i] = false;
      }
      net_err_[i] = k->ok[i] ? std::string() : std::string(kNetName[i]) + ": " + short_error(k->err[i]);
    }
    validate_llm();  // los errores de formato mandan
    refresh_models();
    maybe_tag();  // con Ollama automático recién ahora se sabe qué modelo usar
    if (check_pending_) {
      unsigned again = check_pending_;
      check_pending_ = 0;
      start_llm_check(again);
    }
    window_invalidate();
  }

  // --- Selector de modelo ---------------------------------------------------------

  // El modelo con que se contesta: el elegido, o el automático (Ollama primero).
  LlmConfig current_llm() {
    LlmConfig c = llm_config(cfg_);
    if (c.kind == LlmKind::Ollama && c.model.empty()) c.model = ollama_auto_;
    return c;
  }
  // El de etiquetar las bandas: el suyo ([tagging] model), o el del chat si no se eligió.
  LlmConfig tag_llm() {
    if (cfg_.tag_choice.empty() && cfg_.llm_choice != "none") return current_llm();
    Config c = cfg_;
    c.llm_choice = cfg_.tag_choice;  // el chat en búsqueda directa: para etiquetar, el automático
    LlmConfig l = llm_config(c);
    if (l.kind == LlmKind::Ollama && l.model.empty()) l.model = ollama_auto_;
    return l;
  }
  std::string pill_label(const LlmConfig& c) {
    if (c.kind == LlmKind::None) return "";
    if (c.model.empty()) return c.kind == LlmKind::Ollama ? "ollama" : "";
    std::string name, size;
    model_display(c.model, c.kind == LlmKind::Ollama ? ollama_size(c.model) : "", name, size);
    return name + (size.empty() ? "" : " " + size);
  }

  std::string ollama_size(const std::string& model) const {
    for (const auto& m : ollama_models_)
      if (m.first == model) return m.second;
    return "";
  }

  // Arma los grupos del menú (OLLAMA con lo que tiene el servidor, NVIDIA con la lista de ajustes)
  // y el texto del botón.
  void refresh_models() {
    ModelPicker& mp = data_.models;
    mp.groups.clear();
    std::string name, size;
    if (!cfg_.ollama_url.empty()) {
      ModelGroup g{"ollama", {}};
      if (data_.ollama == Probe::Ok) {
        for (const auto& m : ollama_models_) {
          model_display(m.first, m.second, name, size);
          g.items.push_back({"ollama:" + m.first, name, size});
        }
        if (g.items.empty()) g.items.push_back({"", t("models.ollama_empty"), ""});
      } else {
        g.items.push_back({"", t(data_.ollama == Probe::Error ? "settings.no_answer" : "settings.checking"), ""});
      }
      mp.groups.push_back(g);
    }
    for (int i = 0; i < kNet; ++i) {
      if (net_key(i).empty()) continue;
      ModelGroup g{kNetName[i], {}};
      for (const std::string& m : net_models(i)) {
        model_display(m, "", name, size);
        g.items.push_back({std::string(kNetName[i]) + ":" + m, name, size});
      }
      if (g.items.empty()) g.items.push_back({"", t("models.add_in_settings"), ""});
      mp.groups.push_back(g);
    }
    // Sin LLM: la búsqueda directa en la colección (solo para el chat; etiquetar necesita un LLM).
    if (!mp.for_tag) mp.groups.push_back(ModelGroup{t("models.direct_group"), {{"none", t("foot.direct_search"), ""}}});
    LlmConfig c = current_llm();
    mp.choice.clear();
    mp.label.clear();
    mp.warn.clear();
    if (cfg_.llm_choice == "none") {
      mp.choice = "none";
      mp.label = t("foot.direct_search");
    } else if (c.kind != LlmKind::None && !c.model.empty()) {
      mp.choice = std::string(llm_kind_id(c.kind)) + ":" + c.model;
      model_display(c.model, c.kind == LlmKind::Ollama ? ollama_size(c.model) : "", name, size);
      mp.label = name + (size.empty() ? "" : " " + size);
      float b = model_billions(size);
      if (b > 0 && b < kSmallModelB)
        mp.warn = t("models.small", {{"size", size}});
    } else if (c.kind == LlmKind::Ollama) {
      mp.label = "ollama";  // todavía no se sabe qué modelo tiene
    }
    LlmConfig tc = tag_llm();
    mp.tag_choice = tc.kind != LlmKind::None && !tc.model.empty() ? std::string(llm_kind_id(tc.kind)) + ":" + tc.model : "";
    data_.scan.tag_label = pill_label(tc);
    window_invalidate();
  }

  // `tag`: el de etiquetar las bandas (desde la pantalla de escanear); si no, el del chat.
  void open_model_menu(bool tag) {
    ModelPicker& mp = data_.models;
    if (data_.ollama == Probe::Error) start_llm_check(kCheckOllama);  // quizás ya lo prendieron
    mp.open = true;
    mp.for_tag = tag;
    refresh_models();  // la búsqueda directa va solo en el del chat
    mp.scroll = 0;
    mp.hot = -1;
    for (int i = 0; i < mp.count(); ++i)
      if (mp.item(i)->choice == (tag ? mp.tag_choice : mp.choice)) mp.hot = i;
    if (mp.hot < 0) move_model_hot(1);
    mp.follow = true;
    window_invalidate();
  }

  void close_model_menu() {
    data_.models.open = false;
    window_invalidate();
  }

  // Flechas: la opción elegible anterior o siguiente (los renglones informativos se saltean).
  void move_model_hot(int dir) {
    ModelPicker& mp = data_.models;
    int n = mp.count();
    for (int i = mp.hot + dir; i >= 0 && i < n; i += dir)
      if (!mp.item(i)->choice.empty()) {
        mp.hot = i;
        break;
      }
    mp.follow = true;
    window_invalidate();
  }

  void pick_model(int flat) {
    const ModelItem* it = data_.models.item(flat);
    if (!it || it->choice.empty()) return;
    (data_.models.for_tag ? cfg_.tag_choice : cfg_.llm_choice) = it->choice;
    save_config();
    close_model_menu();
    refresh_models();
  }

  // --- Proveedores de internet (NVIDIA, DeepSeek, Google, OpenAI, OpenRouter) -----
  // Todos iguales: una clave y una lista de modelos en ajustes; i es su lugar en kNetKind.

  std::string& net_key(int i) {
    switch (i) {
      case 0: return cfg_.nvidia_key;
      case 1: return cfg_.deepseek_key;
      case 2: return cfg_.google_key;
      case 3: return cfg_.openai_key;
      default: return cfg_.openrouter_key;
    }
  }
  std::vector<std::string>& net_models(int i) {
    switch (i) {
      case 0: return cfg_.nvidia_models;
      case 1: return cfg_.deepseek_models;
      case 2: return cfg_.google_models;
      case 3: return cfg_.openai_models;
      default: return cfg_.openrouter_models;
    }
  }
  TextEdit& net_key_field(int i) {
    switch (i) {
      case 0: return data_.nvidia_key;
      case 1: return data_.deepseek_key;
      case 2: return data_.google_key;
      case 3: return data_.openai_key;
      default: return data_.openrouter_key;
    }
  }
  TextEdit& net_add_field(int i) {
    switch (i) {
      case 0: return data_.nvidia_add;
      case 1: return data_.deepseek_add;
      case 2: return data_.google_add;
      case 3: return data_.openai_add;
      default: return data_.openrouter_add;
    }
  }
  // El proveedor de una zona de ajustes (su clave, su "+" o la × de un modelo), o -1.
  static int net_of_key_zone(int z) {
    for (int i = 0; i < kNet; ++i)
      if (z == kNetKeyZone[i]) return i;
    return -1;
  }
  static int net_of_add_zone(int z) {
    for (int i = 0; i < kNet; ++i)
      if (z == kNetAddZone[i]) return i;
    return -1;
  }
  static int net_of_del_zone(int z) {
    for (int i = 0; i < kNet; ++i)
      if (z >= kNetDelZone[i] && z < (i + 1 < kNet ? kNetDelZone[i + 1] : Z_MODEL_OPT)) return i;
    return -1;
  }
  // Lo que se ve en ajustes sale de cfg_.
  void show_models() {
    data_.nvidia_models = cfg_.nvidia_models;
    data_.deepseek_models = cfg_.deepseek_models;
    data_.google_models = cfg_.google_models;
    data_.openai_models = cfg_.openai_models;
    data_.openrouter_models = cfg_.openrouter_models;
  }

  // Una clave nueva de un proveedor sin modelos: se cargan los que tiene (hasta 20, las × que hay).
  void fill_models(int i) {
    std::vector<std::string>& list = net_models(i);
    if (!list.empty() || remote_[i].empty()) return;
    list.assign(remote_[i].begin(), remote_[i].begin() + std::min<size_t>(remote_[i].size(), Z_GO_DEL - Z_DS_DEL));
    show_models();
    save_config();
  }

  // El campo "+": sugiere, en gris, un modelo que el proveedor tiene y que no está en la lista. Primero
  // los que empiezan con lo escrito ("gemini-3" → "gemini-3.5-flash"); si no, los que lo contienen
  // ("3.8" → "  → gemini-3.8-flash").
  void update_suggestion() {
    suggestion_.clear();
    for (int i = 0; i < kNet; ++i) net_add_field(i).ghost.clear();
    int i = net_of_add_zone(state_.focus);
    if (i < 0) return;
    TextEdit& f = net_add_field(i);
    std::string typed = lower_ascii(trim(f.text()));
    if (typed.empty()) return;
    const std::vector<std::string>& have = net_models(i);
    // Si lo escrito ya es un modelo que existe, no se sugiere otro ("gpt-6-luna" no es "gpt-6-luna-pro").
    for (const std::string& id : remote_[i])
      if (lower_ascii(id) == typed) return;
    std::string inside;
    for (const std::string& id : remote_[i]) {
      if (std::find(have.begin(), have.end(), id) != have.end()) continue;
      std::string l = lower_ascii(id);
      if (starts_with(l, typed)) {  // el más corto: el más parecido a lo escrito
        if (suggestion_.empty() || id.size() < suggestion_.size()) suggestion_ = id;
        continue;
      }
      if (inside.empty() && l.find(typed) != std::string::npos) inside = id;
    }
    if (!suggestion_.empty()) {
      bool clean_end = f.text() == trim(f.text());  // con espacios al final, la flecha
      f.ghost = clean_end ? suggestion_.substr(typed.size()) : "  \xE2\x86\x92 " + suggestion_;
    } else if (!inside.empty()) {
      suggestion_ = inside;
      f.ghost = "  \xE2\x86\x92 " + inside;
    }
  }

  void add_model(int i) {
    TextEdit& f = net_add_field(i);
    std::string m = suggestion_.empty() ? trim(f.text()) : suggestion_;  // Enter acepta la sugerencia
    if (m.empty()) return;
    std::vector<std::string>& list = net_models(i);
    if (std::find(list.begin(), list.end(), m) == list.end()) list.push_back(m);
    f.set_text("");
    update_suggestion();
    show_models();
    save_config();
    refresh_models();
  }

  void remove_model(int i, int k) {
    std::vector<std::string>& list = net_models(i);
    if (k < 0 || k >= (int)list.size()) return;
    if (cfg_.llm_choice == std::string(kNetName[i]) + ":" + list[k]) cfg_.llm_choice.clear();  // vuelve a automático
    list.erase(list.begin() + k);
    show_models();
    save_config();
    refresh_models();
  }

  // El aviso de ajustes es corto: "no responde" o "no acepta la clave". Los errores largos del cliente
  // (llm.bad_key, llm.no_answer) traen adentro esas mismas frases cortas, en el idioma elegido.
  static std::string short_error(const std::string& e) {
    std::string key = t("settings.bad_key"), mute = t("settings.no_answer");
    if (e.find(key) != std::string::npos) return key;
    if (e.find(mute) != std::string::npos) return mute;
    return e.size() > 40 ? e.substr(0, 40) + "\xE2\x80\xA6" : e;
  }

  // --- Configuración ------------------------------------------------------------

  // El idioma de la ventana: lo que se arma una vez (avisos, el escaneo, el selector) se vuelve a armar.
  int language_index() const {
    const std::vector<Language>& ls = i18n_languages();
    for (size_t i = 0; i < ls.size(); ++i)
      if (ls[i].code == i18n_lang()) return (int)i;
    return 0;
  }

  void set_language(const std::string& code) {
    i18n_set(code);
    set_thumb_buttons();  // los textos de los botones de la barra de tareas
    refresh_voice();
    data_.language = language_index();
    ui_placeholders(data_);
    data_.roots.placeholder = t("settings.roots_hint");
    data_.settings_err[SS_ROOTS].clear();
    navidrome_status();
    if (!demo_) {
      cfg_.lang = code;
      save_config();
      validate_settings();  // los avisos, en el idioma nuevo
      if (scanner_.busy()) scan_progress();
      else show_index_stats();
    }
    refresh_models();
  }

  void load_config_into_ui() {
    data_.scan_mode = cfg_.scan_mode;
#ifdef _WIN32
    cfg_.player = PLAYER_WINAMP;  // el reproductor va con el sistema: Winamp en Windows, Audacious en Linux
#else
    cfg_.player = PLAYER_AUDACIOUS;
#endif
    data_.player = cfg_.player;
    data_.folder.placeholder = home_dir();
    cfg_.scan_mode = data_.scan_mode = 1;  // "todo el hdd" ya no está: siempre la carpeta
    data_.folder.set_text(cfg_.folder);
    data_.player_path.set_text(cfg_.player_path[cfg_.player]);
    data_.ollama_url.set_text(cfg_.ollama_url);
    show_key();
    show_models();
    data_.roots.set_text(join_roots(cfg_.roots));
    data_.roots.placeholder = t("settings.roots_hint");
    data_.navidrome_url.set_text(cfg_.navidrome_url);
    data_.autostart = !demo_ && autostart_enabled() ? 1 : 0;
    data_.keep_alive = cfg_.keep_alive ? 1 : 0;
    data_.start_minimized = cfg_.start_minimized ? 1 : 0;
    data_.wave = cfg_.wave ? 1 : 0;
    refresh_models();
    apply_lyrics();
    refresh_voice();
    apply_hot_button();
  }

  // Las claves van tapadas; se destapan mientras se editan.
  void show_key() {
    for (int i = 0; i < kNet; ++i)
      net_key_field(i).set_text(state_.focus == kNetKeyZone[i] ? net_key(i) : mask_key(net_key(i)));
    data_.navidrome_key.set_text(state_.focus == Z_FIELD_NDKEY ? cfg_.navidrome_key : mask_key(cfg_.navidrome_key));
  }

  // Solo guarda: cada campo valida lo suyo (Enter en uno no tiene que revisar todos los demás).
  void save_config() {
    ++saves_;
    cfg_.save();
    scan_sources();
    monitor_.set_player(cfg_.player, cfg_.player_path[cfg_.player]);
  }

  // The settings section a text field belongs to (-1: not a settings field, or one with its own Enter, like
  // "+ model").
  static int settings_section(int zone) {
    switch (zone) {
      case Z_FIELD_PLAYER: return SS_PLAYER;
      case Z_FIELD_OLLAMA:
      case Z_FIELD_NVKEY:
      case Z_FIELD_DSKEY:
      case Z_FIELD_GOKEY:
      case Z_FIELD_OAKEY:
      case Z_FIELD_ORKEY: return SS_LLM;
      case Z_FIELD_ROOTS:
      case Z_FIELD_NDURL:
      case Z_FIELD_NDKEY: return SS_ROOTS;
      case Z_FIELD_SERIAL: return SS_SERIAL;
      case Z_FIELD_LY_SIZE:
      case Z_FIELD_LY_W:
      case Z_FIELD_LY_H: return SS_LYRICS;
      default: return -1;
    }
  }

  // "saved" next to the section's title for a moment (unless it has an error: that one shows).
  void show_saved(int sect) {
    if (sect < 0 || !data_.settings_err[sect].empty()) return;
    data_.settings_saved = sect;
    saved_until_ = now_ms() + kSavedMs;
    window_invalidate();
  }

  // Leaving a field, or Enter: it is saved, and the section shows that it was.
  void commit_and_show(int zone) {
    int before = saves_;
    commit_field(zone);
    if (saves_ != before) show_saved(settings_section(zone));
    window_invalidate();
  }

  void commit_field(int zone) {
    // La clave de un proveedor de internet: si cambió se guarda y se prueba (y, si es nueva y no tiene
    // modelos, la prueba llena la lista).
    int ni = net_of_key_zone(zone);
    if (ni >= 0) {
      std::string v = trim(net_key_field(ni).text());
      bool changed = v != net_key(ni);
      if (changed) fill_[ni] = !v.empty();
      net_key(ni) = v;
      show_key();
      if (changed) {
        save_config();
        start_llm_check(check_net(ni));  // solo este proveedor
        refresh_voice();  // con o sin la de google, "google" se puede elegir o va grisado
      }
      return;
    }
    switch (zone) {
      case Z_FIELD_CHAT:
        finish_rename(true);
        return;
      case Z_FIELD_SERIAL:
        // Leaving it untouched (Tab through it) checks nothing; "activate" and Enter do.
        if (trim(data_.serial.text()) != cfg_.serial) activate_serial();
        return;
      case Z_FIELD_NDURL:
      case Z_FIELD_NDKEY: {
        std::string url = trim(data_.navidrome_url.text());
        while (!url.empty() && url.back() == '/') url.pop_back();
        // "192.168.0.10" o "localhost": sin http:// se agrega, y sin puerto, el de Navidrome (4533).
        if (!url.empty() && url.find("://") == std::string::npos) {
          size_t slash = url.find('/');
          std::string host = url.substr(0, slash);
          bool port = host.find(':') != std::string::npos && host.front() != '[';
          if (!port && host.front() == '[') port = host.find("]:") != std::string::npos;
          if (!port) url.insert(host.size(), ":4533");
          url = "http://" + url;
        }
        std::string key = zone == Z_FIELD_NDKEY ? trim(data_.navidrome_key.text()) : cfg_.navidrome_key;
        data_.navidrome_url.set_text(url);
        bool changed = url != cfg_.navidrome_url || key != cfg_.navidrome_key;
        if (!changed) {
          show_key();
          return;
        }
        // Otro servidor (o ninguno): los discos del anterior salen del índice.
        if (url != cfg_.navidrome_url && !cfg_.navidrome_url.empty() && !scanner_.busy()) {
          Db db;
          if (db.open(db_path_)) db.remove_root(remote_root(cfg_.navidrome_url));
          load_library();
        }
        cfg_.navidrome_url = url;
        cfg_.navidrome_key = key;
        show_key();
        save_config();
        remote_set_key(url, key);
        nd_ok_ = false;
        remote_error_.clear();
        start_nd_check();
        start_remote_sync(false);
        navidrome_status();
        return;
      }
      case Z_FIELD_FOLDER:
        if (cfg_.scan_mode == 1) cfg_.folder = trim(data_.folder.text());
        break;
      case Z_FIELD_LY_SIZE:
      case Z_FIELD_LY_W:
      case Z_FIELD_LY_H:
        commit_lyrics_number(zone);
        return;
      case Z_FIELD_PLAYER: {
        std::string v = trim(data_.player_path.text());
        data_.player_path.set_text(v);
        if (v != cfg_.player_path[cfg_.player]) {
          cfg_.player_path[cfg_.player] = v;
          save_config();
        }
        validate_player();
        return;
      }
      case Z_FIELD_OLLAMA: {
        std::string v = trim(data_.ollama_url.text());
        bool changed = v != cfg_.ollama_url;
        cfg_.ollama_url = v;
        data_.ollama_url.set_text(v);
        if (changed) {
          save_config();
          start_llm_check(kCheckOllama);  // solo Ollama
        }
        return;
      }
      case Z_FIELD_ROOTS: {
        std::vector<std::string> now = parse_roots(data_.roots.text());
        pending_remove_.clear();
        for (const std::string& r : cfg_.roots) {
          bool kept = false;
          for (const std::string& n : now) kept = kept || path_equal(n, r);
          if (!kept) pending_remove_.push_back(r);
        }
        // Solo discos de la compu: un CD, una unidad de red o un pendrive no siempre están.
        for (const std::string& n : now)
          if (!is_local_disk(n)) {
            data_.settings_err[SS_ROOTS] = t("settings.not_local", {{"path", n}});
            pending_remove_.clear();
            data_.roots.set_text(join_roots(cfg_.roots));
            return;
          }
        data_.settings_err[SS_ROOTS].clear();
        pending_roots_ = now;
        if (!pending_remove_.empty()) {
          // Sacar una raíz borra sus discos del índice: se pregunta en la misma línea.
          std::string what = pending_remove_[0];
          if (pending_remove_.size() > 1) what += t("settings.and_more", (int64_t)pending_remove_.size() - 1);
          data_.roots_confirm = t("settings.remove_root", {{"what", what}});
          return;  // se guarda al confirmar
        }
        {
          bool added = false;
          for (const std::string& n : now) {
            bool was = false;
            for (const std::string& r : cfg_.roots) was = was || path_equal(n, r);
            added = added || !was;
          }
          bool same = now.size() == cfg_.roots.size();
          for (size_t i = 0; same && i < now.size(); ++i) same = now[i] == cfg_.roots[i];
          cfg_.roots = now;
          data_.roots.set_text(join_roots(cfg_.roots));
          if (!same) save_config();
          validate_roots();
          if (added) start_scan();  // la carpeta nueva se lee enseguida
          return;
        }
      }
      default:
        return;
    }
    save_config();
  }

  void confirm_remove_roots(bool yes) {
    data_.roots_confirm.clear();
    if (yes && scanner_.busy()) {
      data_.settings_err[SS_ROOTS] = t("settings.wait_scan");
      yes = false;
    }
    if (nd_off_) {
      nd_off_ = false;
      if (yes) disconnect_navidrome();
      window_invalidate();
      return;
    }
    if (yes) {
      Db db;
      if (db.open(db_path_)) {
        db.begin();
        for (const std::string& r : pending_remove_) db.remove_root(r);
        db.commit();
      }
      cfg_.roots = pending_roots_;
      save_config();
      validate_roots();
      show_saved(SS_ROOTS);
      load_library();
      show_index_stats();
      start_scan();  // de cero con la carpeta nueva
    }
    pending_remove_.clear();
    data_.roots.set_text(join_roots(cfg_.roots));
    window_invalidate();
  }

  void set_scan_mode(int opt) {
    if (opt == cfg_.scan_mode) {  // volver a hacer clic en el modo activo arranca el escaneo
      start_scan();
      return;
    }
    if (cfg_.scan_mode == 1) cfg_.folder = trim(data_.folder.text());
    cfg_.scan_mode = data_.scan_mode = opt;
    data_.folder.set_text(opt == 0 ? join_roots(all_disk_roots()) : cfg_.folder);
    save_config();
  }

  // Avisos cortos al lado del título de cada sección de ajustes: todos al arrancar; después, cada campo
  // valida solo su sección.
  void validate_settings() {
    validate_player();
    validate_llm();
    validate_roots();
  }

  void validate_player() {
    std::string& p = data_.settings_err[SS_PLAYER];
    const std::string& pp = cfg_.player_path[cfg_.player];
    if (pp.empty()) p = t("settings.no_path");
    else if (!program_exists(pp)) p = t("common.not_found", {{"path", path_name(pp)}});
    else p.clear();
  }

  void validate_llm() {
    std::string& l = data_.settings_err[SS_LLM];
    l.clear();
    if (!cfg_.ollama_url.empty() && !starts_with(cfg_.ollama_url, "http://") && !starts_with(cfg_.ollama_url, "https://"))
      l = t("settings.bad_url");
    for (int i = 0; i < kNet && l.empty(); ++i)
      if (!net_key(i).empty() && !key_shape_ok(i, net_key(i)))
        l = t("settings.key_shape", {{"provider", kNetName[i]}, {"prefix", kNetKeyHint[i]}});
    // Lo que dijo la última prueba de los de internet (Ollama tiene su "conectado"); una clave borrada no avisa.
    for (int i = 0; i < kNet && l.empty(); ++i)
      if (!net_key(i).empty()) l = net_err_[i];
  }

  void validate_roots() {
    std::string& r = data_.settings_err[SS_ROOTS];
    r.clear();
    for (const std::string& root : cfg_.roots)
      if (!file_info(root).is_dir) {
        r = t("common.not_found", {{"path", root}});
        break;
      }
  }

  // --- Escaneo ------------------------------------------------------------------

  // Sin escaneo en curso: lo que hay en el índice.
  void show_index_stats() {
    ScanView& v = data_.scan;
    std::string tag_label = v.tag_label;  // la pastilla del modelo no es del escaneo
    v = ScanView();
    v.tag_label = tag_label;
    IndexStats s;
    if (file_info(db_path_).exists) {
      Db db;
      if (db.open(db_path_)) s = db.stats();
    }
    scan_sources();
    band_view();
    if (s.albums > 0)
      v.counters = t("scan.index_stats", {{"albums", num(s.albums)}, {"tracks", num(s.tracks)}, {"nfos", num(s.nfos)}});
    else
      v.counters = t(cfg_.roots.empty() ? "scan.pick_in_settings" : "scan.empty");
  }

  // El cuadro del sistema para elegir la carpeta de la música (clic en "raíz:" de ajustes). Una sola:
  // reemplaza a la de antes (pregunta, porque lo de la otra sale del índice). false si lo cerró sin
  // elegir, o si no hay (Linux): el campo se escribe a mano (ahí siguen andando varias con ";").
  bool pick_folder() {
    std::string out;
    pressed_ = Z_NONE;
    if (!window_pick_folder(t("scan.pick_title"), cfg_.roots.empty() ? home_dir() : cfg_.roots[0], &out)) return false;
    if (state_.focus == Z_FIELD_ROOTS) set_focus(Z_NONE);
    data_.roots.set_text(out);
    commit_and_show(Z_FIELD_ROOTS);
    window_invalidate();
    return true;
  }

  void start_scan() {
    if (scanner_.busy()) return;
    // Las carpetas se eligen en ajustes; acá se escanean.
    std::vector<std::string> paths = cfg_.roots;
    ScanView& v = data_.scan;
    auto fail = [&](const std::string& msg) {
      show_index_stats();
      v.counters = msg;
      v.counters_error = true;
      window_invalidate();
    };
    if (paths.empty()) return fail(t("scan.pick_in_settings"));
    for (const std::string& p : paths)
      if (!file_info(p).is_dir) return fail(t("common.not_found", {{"path", p}}));
    RootPlan plan = plan_roots(paths, cfg_.roots);
    cfg_.roots = plan.roots;
    data_.roots.set_text(join_roots(cfg_.roots));
    save_config();
    if (!scanner_.start(db_path_, plan, [] { window_wake(); })) return fail(t("scan.start_failed"));
    // Las bandas nuevas se etiquetan al terminar (cuando se sabe qué discos tiene cada una). Si había
    // una pasada corriendo se corta: vuelve a arrancar al final del escaneo.
    tag_tried_ = false;
    if (tag_busy_) tagger_.cancel();
    band_view();
    scan_progress();
  }

  // Lo de las dos fuentes en la pantalla de escanear: si hay discos de cada una y la URL de navidrome.
  void scan_sources() {
    ScanView& v = data_.scan;
    v.folder_path = join_roots(cfg_.roots);
    v.nd_url = cfg_.navidrome_url;
    std::string root = cfg_.navidrome_url.empty() ? std::string() : remote_root(cfg_.navidrome_url);
    bool local = false, remote = false;
    for (const LibAlbum& a : lib_.albums) {
      if (!root.empty() && a.root == root) remote = true;
      else if (!is_remote_root(a.root)) local = true;
      if (local && remote) break;
    }
    v.indexed = local;
    v.nd_indexed = remote;
  }

  bool remote_ready() const { return !cfg_.navidrome_url.empty() && !cfg_.navidrome_key.empty(); }

  // Solo el catálogo de Navidrome, sin las carpetas (al arrancar con `if_changed`, o al cambiar la URL o
  // la clave). Si hay un escaneo corriendo no se hace: al terminar se vuelve a probar con el siguiente.
  void start_remote_sync(bool if_changed) {
    if (!remote_ready() || scanner_.busy()) return;
    RootPlan plan;
    plan.roots = cfg_.roots;
    plan.remotes.push_back({cfg_.navidrome_url, cfg_.navidrome_key, if_changed});
    if (!scanner_.start(db_path_, plan, [] { window_wake(); })) return;
    remote_syncing_ = true;
    tag_tried_ = false;
    if (tag_busy_) tagger_.cancel();
    scan_progress();
  }

  // "✓ conectado ⟳" de navidrome: solo si contesta y acepta la clave (no baja nada).
  // "desconectar" navidrome: sus discos salen del índice y se borran la url y la clave.
  void disconnect_navidrome() {
    Db db;
    if (db.open(db_path_) && !cfg_.navidrome_url.empty()) {
      db.remove_root(remote_root(cfg_.navidrome_url));
      db.set_meta("subsonic_scan:" + cfg_.navidrome_url, "");  // si se vuelve a conectar, se baja todo
    }
    remote_set_key(cfg_.navidrome_url, "");
    cfg_.navidrome_url.clear();
    cfg_.navidrome_key.clear();
    data_.navidrome_url.set_text("");
    data_.navidrome_key.set_text("");
    save_config();
    nd_ok_ = false;
    nd_err_.clear();
    remote_error_.clear();
    load_library();
    show_index_stats();
    navidrome_status();
  }

  void navidrome_status() {
    scan_sources();
    data_.navidrome = Probe::None;
    data_.navidrome_status.clear();
    if (cfg_.navidrome_url.empty() && cfg_.navidrome_key.empty()) return;
    data_.navidrome = Probe::Error;
    if (cfg_.navidrome_url.empty()) {
      data_.navidrome_status = t("settings.nd_need_url");
    } else if (cfg_.navidrome_key.empty()) {
      data_.navidrome_status = t("settings.nd_need_key");
    } else if (nd_check_) {
      data_.navidrome = Probe::Checking;
      data_.navidrome_status = t("settings.checking");
    } else if (!nd_err_.empty()) {
      data_.navidrome_status = short_error(nd_err_);
    } else if (!remote_error_.empty()) {
      data_.navidrome_status = short_error(remote_error_);  // contestó, pero falló al bajar el catálogo
    } else if (nd_ok_) {
      data_.navidrome = Probe::Ok;
      data_.navidrome_status = t("settings.connected");
    } else {
      data_.navidrome = Probe::None;
    }
  }

  // Prueba navidrome en otro hilo (ping con la clave).
  struct NdCheck {
    Thread thread;
    std::atomic<bool> done{false};
    std::string url, key, err;
    bool ok = false;
  };
  void start_nd_check() {
    if (cfg_.navidrome_url.empty() || cfg_.navidrome_key.empty()) return navidrome_status();
    if (nd_check_) {
      nd_check_again_ = true;
      return;
    }
    nd_check_.reset(new NdCheck);
    NdCheck* k = nd_check_.get();
    k->url = cfg_.navidrome_url;
    k->key = cfg_.navidrome_key;
    k->thread.start([k] {
      Subsonic sub;
      k->ok = sub.connect(k->url, k->key, &k->err);
      k->done = true;
      window_wake();
    });
    navidrome_status();
  }
  void finish_nd_check() {
    nd_check_->thread.join();
    std::unique_ptr<NdCheck> k = std::move(nd_check_);
    nd_ok_ = k->ok;
    nd_err_ = k->ok ? "" : k->err;
    if (nd_check_again_) {
      nd_check_again_ = false;
      start_nd_check();
    }
    navidrome_status();
    window_invalidate();
  }



  // Llega un aviso del hilo del escáner: se copia su estado a la pantalla.
  void scan_progress() {
    ScanStatus s = scanner_.snapshot();
    if (s.phase == ScanStatus::Idle) return;
    // Terminó (o se cortó): lo leído ya se puede buscar, y las bandas nuevas se etiquetan.
    if (scan_busy_ && !s.busy()) {
      remote_error_ = s.remote_error;
      remote_syncing_ = false;
      load_library();
      navidrome_status();
      scan_sources();
      tag_tried_ = false;
      scan_busy_ = false;
      maybe_tag();
    }
    scan_busy_ = s.busy();
    ScanView& v = data_.scan;
    v.counters_error = false;
    v.scanning = s.busy() && !remote_syncing_;
    v.nd_scanning = s.busy() && remote_syncing_;
    v.title = t(s.busy() ? "scan.files_busy" : "scan.files");
    v.log.clear();
    for (const ScanLogLine& l : s.log)
      v.log.push_back({l.ok ? ScanLine::Ok : ScanLine::Err, (l.ok ? "ok " : "err ") + l.text});
    switch (s.phase) {
      case ScanStatus::Counting:
        v.progress = 0;
        v.counters = t("scan.counting", {{"n", num(s.folders_total)}});
        v.percent.clear();
        v.current = s.current;
        v.bar = t("scan.scanning");
        break;
      case ScanStatus::Reading:
        v.progress = s.folders_total ? (float)s.folders_done / s.folders_total : 0;
        v.counters = t("scan.reading", {{"done", num(s.folders_done)}, {"total", num(s.folders_total)}, {"tracks", num(s.tracks)}, {"nfos", num(s.nfos)}});
        v.percent = std::to_string(s.percent()) + "%";
        v.current = s.current;
        if (!s.current_album.empty()) v.log.push_back({ScanLine::Busy, "... " + s.current_album});
        v.bar = t("scan.scanning") + " " + v.percent;
        break;
      case ScanStatus::Done:
      case ScanStatus::Cancelled:
        v.progress = s.phase == ScanStatus::Done ? 1.0f : (s.folders_total ? (float)s.folders_done / s.folders_total : 0);
        v.counters = scan_summary(s);
        v.percent = s.phase == ScanStatus::Done ? "100%" : "";
        v.current = s.phase == ScanStatus::Done ? "" : t("scan.enter_resume");
        v.bar.clear();
        break;
      case ScanStatus::Failed:
        v.progress = 0;
        v.counters = s.error;
        v.counters_error = true;
        v.percent.clear();
        v.current.clear();
        v.bar.clear();
        break;
      default:
        break;
    }
    // Recortar el registro a lo que entra (el último, el que se está leyendo, siempre queda).
    while (v.log.size() > 8) v.log.erase(v.log.begin());
    window_invalidate();
  }

  // --- Etiquetado de bandas (fase 7) -------------------------------------------------

  // Arranca de fondo si hay bandas sin etiquetar. Una vez por sesión o por escaneo: si falla (sin LLM,
  // sin internet), no se insiste solo: el botón "etiquetar", el próximo escaneo o al abrir.
  void maybe_tag() {
    if (demo_ || tag_tried_ || tagger_.busy() || scanner_.busy() || lib_.empty()) return;
    LlmConfig c = tag_llm();
    if (c.kind == LlmKind::Ollama && c.model.empty()) return;  // todavía no se sabe qué modelo: al terminar la prueba
    Db db;
    int total = 0, tagged = 0;
    if (!db.open(db_path_)) return;
    db.tag_counts(total, tagged);
    bool same = tagged >= total && same_pending(db);  // todas etiquetadas, pero hay nombres para juntar
    db.close();
    if (tagged >= total && !same) return;
    tag_tried_ = true;
    TagOptions o;
    o.llm = c;
    if (tagger_.start(db_path_, o, [] { window_wake(); })) tag_busy_ = true;
  }

  void tag_progress() {
    if (!tag_busy_) return;
    TagStatus s = tagger_.snapshot();
    // El avance va solo en la pantalla de escanear, no en la barra de reproducción.
    if (!s.busy()) {
      tag_busy_ = false;
      tagger_.wait();
      tag_error_ = s.phase == TagStatus::Failed ? s.error : "";
      // Sin LLM: no se insiste hasta el próximo escaneo (o la próxima vez que se abra).
      if (s.phase == TagStatus::Failed) tag_tried_ = true;
      load_library();  // los géneros y países nuevos
      maybe_tag();     // si se cortó por un escaneo, maybe_tag espera a que termine
    }
    band_view();
    window_invalidate();
  }

  // La sección "info de las bandas" de la pantalla de escanear.
  // "12 min", "1 h 05 min", "1 min" (lo que falta del etiquetado).
  static std::string eta_text(double ms) {
    int min = std::max(1, (int)std::ceil(ms / 60000));
    if (min < 60) return std::to_string(min) + " min";
    char buf[32];
    std::snprintf(buf, sizeof buf, "%d h %02d min", min / 60, min % 60);
    return buf;
  }

  void band_view() {
    if (demo_) return;
    ScanView& v = data_.scan;
    v.band_error = false;
    v.band_busy = false;
    v.band_pending = false;
    if (tag_busy_) {
      TagStatus s = tagger_.snapshot();
      if (s.busy()) {
        v.band_title = t("scan.bands_busy");
        if (s.reading) {
          v.band_progress = s.read_percent / 100.0f;
          v.band_percent = std::to_string(s.read_percent) + "%";
        } else {
          v.band_progress = s.total ? (float)s.done / s.total : 0;
          v.band_percent = std::to_string(s.percent()) + "%";
        }
        v.band_counters = t("scan.bands_progress", {{"done", num(s.done)}, {"total", num(s.total)}}) + " \xC2\xB7 " +
                          t(s.no_dump ? "scan.bands_llm_only" : "scan.bands_discogs_llm");
        if (s.eta_ms > 0) v.band_counters += " \xC2\xB7 " + t("scan.bands_eta", {{"time", eta_text(s.eta_ms)}});
        v.band_current = !s.current.empty() ? "... " + s.current : "";
        v.band_busy = true;
        // Lo que va gastando la pasada, en vivo (sumado aunque el bicho se haya cerrado en el medio).
        v.tag_model.clear();
        if (s.llm_calls > 0) {
          v.tag_model = s.label;
          v.tag_time = s.run_start;
          v.tag_ms = s.ms;
          v.tag_gen_ms = s.gen_ms;
          v.tag_in = s.tokens_in;
          v.tag_out = s.tokens_out;
        }
        return;
      }
    }
    // Sin nada corriendo: lo que hay en el índice y, si falló la última pasada, por qué.
    int total = 0, tagged = 0;
    std::string last;
    if (file_info(db_path_).exists) {
      Db db;
      if (db.open(db_path_)) {
        db.tag_counts(total, tagged);
        // La pasada a medias (se cerró el bicho, o falló) o, si no hay, la última que terminó.
        last = db.meta("tag_run");
        if (last.empty()) last = db.meta("tag_last");
      }
    }
    // La última pasada con el LLM: "nvidia · deepseek-flash", cuándo, cuánto tardó y los tokens.
    std::vector<std::string> f = split(last, '\t');
    v.tag_model.clear();
    if (f.size() >= 6) {
      v.tag_model = f[0];
      v.tag_time = std::atoll(f[1].c_str());
      v.tag_ms = std::atof(f[2].c_str());
      v.tag_gen_ms = std::atof(f[3].c_str());
      v.tag_in = std::atoi(f[4].c_str());
      v.tag_out = std::atoi(f[5].c_str());
    }
    v.band_title = t("scan.bands");
    v.band_progress = total ? (float)tagged / total : 0;
    v.band_percent = total ? std::to_string(tagged * 100 / total) + "%" : "";
    v.band_counters = total ? t("scan.bands_tagged", {{"done", num(tagged)}, {"total", num(total)}}) + " \xC2\xB7 " +
                                  t("scan.bands_discogs_llm")
                            : t("scan.bands_none");
    v.band_current = tag_error_;
    v.band_error = !tag_error_.empty();
    v.band_pending = tagged < total;
    v.retag_tags = tagged;
    data_.untagged_bands = total - tagged;
    if (scanner_.busy() && tagged < total) {
      v.band_current = t("scan.bands_after");
      v.band_error = false;
    }
  }

  // --- Reproductor ---------------------------------------------------------------

  void load_library() {
    // El cerebro lee el índice desde su hilo: se recarga cuando termine.
    if (!jobs_.empty()) {
      reload_pending_ = true;
      return;
    }
    reload_pending_ = false;
    lib_.clear();
    if (file_info(db_path_).exists) {
      Db db;
      if (db.open(db_path_)) lib_.load(db);
    }
    searcher_.build(lib_);
    scan_sources();
    covers_.clear();
    ++lib_gen_;
    shown_file_.clear();
  }

  // Escribe la lista y se la pasa al reproductor (reemplazar o encolar).
  // `start`: el tema de `tracks` desde el que suena (los que no se pueden tocar no cuentan).
  bool play_tracks(const std::vector<MsgTrack>& tracks, bool enqueue, std::string* err, int start = 0) {
    std::vector<PlaylistItem> items;
    int from = 0;
    for (size_t k = 0; k < tracks.size(); ++k) {
      const MsgTrack& m = tracks[k];
      std::string p = lib_.playable(m.path);
      if ((int)k == start) from = (int)items.size();
      if (!p.empty()) items.push_back({p, m.title, m.duration_s});
    }
    std::string m3u = join_path(path_parent(db_path_), "bicho.m3u8");
    if (!write_playlist(m3u, items)) {
      if (err) *err = t("common.write_failed", {{"path", m3u}});
      return false;
    }
    if (from >= (int)items.size()) from = 0;
    if (!monitor_.open(m3u, enqueue, err, from, from > 0 ? items[from].path : "")) return false;
    if (!enqueue) data_.sent.clear();
    for (const MsgTrack& m : tracks) data_.sent.push_back(m.path);
    save_sent();
    return true;
  }

  // --- Voz a texto -------------------------------------------------------------

  std::string data_folder() const { return path_parent(db_path_); }  // no "data_dir": taparía la de os/fs.h

  // La sección de ajustes: cada modelo con su peso, si está, si se usa, y lo que va de la descarga.
  void refresh_voice() {
    data_.voice_lang = 0;
    for (size_t i = 0; i < i18n_languages().size(); ++i)
      if (i18n_languages()[i].code == cfg_.voice_lang) data_.voice_lang = (int)i + 1;
    data_.mic_button = cfg_.voice_button == "back" ? 1 : cfg_.voice_button == "forward" ? 2 : cfg_.voice_button == "middle" ? 3 : 0;
    data_.mic_send = cfg_.voice_send ? 1 : 0;
    // Sin api key de google no se puede elegir google; si estaba elegido, vuelve a whisper.
    // Sin whisper (Windows de 32 bits) va siempre por Google: ni la elección ni los modelos.
    data_.voice_local_ok = voice_local_possible();
    data_.voice_google_ok = !cfg_.google_key.empty();
    if (data_.voice_local_ok && !data_.voice_google_ok && cfg_.voice_engine == "google") {
      cfg_.voice_engine = "local";
      cfg_.save();
    }
    data_.voice_engine = voice_google() ? 1 : 0;
    data_.mic_hold = cfg_.voice_hold ? 1 : 0;
    data_.voice.clear();
    const std::vector<VoiceModel>& ms = voice_models();
    for (size_t i = 0; i < ms.size() && data_.voice_local_ok; ++i) {
      const VoiceModel& m = ms[i];
      AppData::VoiceRow r;
      r.name = m.id;
      r.size = m.mb < 1000 ? num(m.mb) + " MB" : num1(m.mb / 1000.0) + " GB";
      r.desc = t((std::string("voice.desc.") + m.id).c_str());
      r.recommended = m.recommended;
      r.ready = !demo_ && voice_model_ready(data_folder(), m);
      r.selected = r.ready && cfg_.voice_model == m.id;
      if (dl_ && dl_->model == (int)i) {
        r.downloading = true;
        int64_t total = dl_->total, got = dl_->got;
        r.status = total > 0 ? std::to_string(got * 100 / total) + "%" : "…";
      }
      data_.voice.push_back(r);
    }
    std::string why;
    if (!data_.mic_ok) data_.settings_err[SS_VOICE] = t("mic.none");
    else if (data_.voice_local_ok && voice_helper(&why).empty()) data_.settings_err[SS_VOICE] = why;
    else data_.settings_err[SS_VOICE] = voice_err_;
  }

  // La voz va por Google: elegido en ajustes, o porque whisper no puede correr acá (Windows de 32 bits).
  bool voice_google() const { return cfg_.voice_engine == "google" || !voice_local_possible(); }

  void voice_click(int z) {
    int i = (z - Z_VOICE) / VOICE_ACTIONS, a = (z - Z_VOICE) % VOICE_ACTIONS;
    const std::vector<VoiceModel>& ms = voice_models();
    if (i < 0 || i >= (int)ms.size() || demo_) return;
    const VoiceModel& m = ms[i];
    voice_err_.clear();
    switch (a) {
      case VOICE_GET: start_download(i); break;
      case VOICE_CANCEL:
        if (dl_ && dl_->model == i) dl_->cancel = true;
        break;
      case VOICE_USE:
        cfg_.voice_model = m.id;
        cfg_.save();
        break;
      case VOICE_DEL:
        if (dl_ && dl_->model == i) break;
        remove_file(voice_model_path(data_folder(), m));
        if (cfg_.voice_model == m.id) {
          cfg_.voice_model.clear();
          cfg_.save();
        }
        break;
    }
    refresh_voice();
  }

  // De a una descarga por vez (son cientos de MB).
  void start_download(int i) {
    if (dl_) return;
    dl_.reset(new VoiceDownload);
    VoiceDownload* d = dl_.get();
    d->model = i;
    std::string dir = data_folder();
    d->thread.start([d, dir] {
      d->ok = voice_download(dir, voice_models()[d->model], &d->got, &d->total, &d->cancel, &d->err);
      d->done = true;
      window_wake();
    });
    window_set_timer(timer_ms());
  }

  void finish_download() {
    dl_->thread.join();
    std::unique_ptr<VoiceDownload> d = std::move(dl_);
    if (d->ok) {
      // El primero que se baja queda en uso.
      if (!voice_model(cfg_.voice_model) || !voice_model_ready(data_folder(), *voice_model(cfg_.voice_model))) {
        cfg_.voice_model = voice_models()[d->model].id;
        cfg_.save();
      }
    } else if (!d->cancel) {
      voice_err_ = short_error(d->err);
    }
    refresh_voice();
    window_set_timer(timer_ms());
    window_invalidate();
  }

  // Un aviso del bicho en el chat (sin guardarlo): no hay micrófono, no se entendió nada...
  void say(const std::string& s) {
    Conversation* c = convo();
    if (!c) return;
    Message b;
    b.kind = Message::Bicho;
    b.src = md_escape(s);
    c->add(b);
    c->scroll_to_bottom();
  }

  // El botón del mouse para hablar: mientras está apretado graba (aunque el bicho no esté adelante); al
  // soltarlo, a texto y, si así se eligió, se manda solo.
  void apply_hot_button() {
    if (demo_) return;
    // Sin serial o sin micrófono no se engancha el mouse (el botón sigue andando en los demás programas).
    const std::string& b = locked_ || !data_.mic_ok ? std::string("none") : cfg_.voice_button;
    window_set_hot_button(b == "back" ? 8 : b == "forward" ? 9 : b == "middle" ? 2 : 0);
  }

  void hot_button(bool down) {
    if (down) {
      if (!mic_.recording() && data_.mic == AppData::MicState::Off) {
        mic_click();
        hot_recording_ = mic_.recording();
      }
    } else if (hot_recording_ && mic_.recording()) {
      hot_recording_ = false;
      stop_recording(cfg_.voice_send);
    }
    window_invalidate();
  }

  // El micrófono a la izquierda del campo: un clic graba, otro corta y lo pasa a texto en el campo.
  void mic_click() {
    if (data_.mic == AppData::MicState::Transcribing) return;
    if (mic_.recording()) {
      hot_recording_ = false;
      stop_recording(false);
      return;
    }
    start_recording();
  }

  // Corta la grabación y la pasa a texto en otro hilo. `send`: al terminar, se manda sola.
  void stop_recording(bool send) {
    {
      std::vector<int16_t> pcm = mic_.stop();
      unduck();
      data_.mic_level = 0;
      window_set_timer(timer_ms());
      if (pcm.size() < 16000) {  // menos de un segundo (16 kHz): fue sin querer, no se manda
        data_.mic = AppData::MicState::Off;
        return;
      }
      data_.mic = AppData::MicState::Transcribing;
      stt_since_ = now_ms();
      data_.mic_ms = 0;
      stt_.reset(new SttJob);
      SttJob* j = stt_.get();
      j->pcm.swap(pcm);
      j->google = voice_google();
      if (j->google) {
        j->key = cfg_.google_key;
        j->model = voice_google_model(cfg_.google_models);
        // Las bandas de la colección, para que escriba bien los nombres (las primeras ~6000 letras).
        for (const LibBand& b : lib_.bands) {
          if (b.name.empty()) continue;
          if (j->names.size() + b.name.size() > 6000) break;
          j->names += (j->names.empty() ? "" : "; ") + b.name;
        }
      } else {
        j->model = voice_model_path(data_folder(), *voice_model(cfg_.voice_model));
      }
      j->lang = cfg_.voice_lang;
      j->send = send;
      // Como el "pensando…": tu globo en gris mientras pasa a texto (no se guarda).
      if (state_.active_chat >= 0 && state_.active_chat < (int)data_.chats.size()) {
        ChatData& ch = data_.chats[state_.active_chat];
        Message m;
        m.kind = Message::User;
        m.busy = true;
        ch.convo.add(m);
        ch.convo.scroll_to_bottom();
        j->chat_uid = ch.uid;
        data_.stt_bubble = true;
      }
      j->thread.start([j] {
        j->ok = j->google ? voice_transcribe_google(j->key, j->model, j->pcm, j->lang, j->names, &j->text, &j->err, &j->cancel)
                          : voice_transcribe(j->model, j->pcm, j->lang, &j->text, &j->err, &j->cancel);
        j->done = true;
        window_wake();
      });
    }
  }

  // Mientras se graba, la música baja a un quinto (si no, el micrófono escucha a la banda) y después vuelve.
  void duck() {
    if (ducked_from_ >= 0 || data_.now.volume <= 0 || !data_.now.playing) return;
    ducked_from_ = data_.now.volume;
    monitor_.set_volume_now(ducked_from_ / 5);
  }

  void unduck() {
    if (ducked_from_ < 0) return;
    monitor_.set_volume_now(ducked_from_);
    ducked_from_ = -1;
  }

  void start_recording() {
    if (!data_.mic_ok) return;  // sin micrófono no hay botón; por las dudas
    // Sin modelo (o sin bicho-whisper): a ajustes, a la sección de voz.
    const VoiceModel* m = voice_model(cfg_.voice_model);
    std::string why;
    bool google = voice_google();
    if (google && cfg_.google_key.empty()) why = t("voice.need_google_key");
    if (demo_ || (google ? cfg_.google_key.empty() : !m || !voice_model_ready(data_folder(), *m) || voice_helper(&why).empty())) {
      voice_err_ = why.empty() ? t("voice.pick_model") : why;
      click(Z_SETTINGS);
      data_.settings_scroll = 1e9f;  // abajo de todo (se acomoda al dibujar)
      refresh_voice();
      return;
    }
    std::string err;
    if (!mic_.start(&err)) {
      say(err);
      return;
    }
    rec_since_ = now_ms();
    data_.mic_rec_ms = 0;
    data_.mic = AppData::MicState::Recording;
    duck();
    window_set_timer(timer_ms());
  }

  // La ✕ o Esc: se corta bicho-whisper (finish_stt llega enseguida y no pega nada).
  void cancel_stt() {
    if (stt_) stt_->cancel = true;
  }

  // Lo que se dijo va al campo del chat, donde está el cursor, para revisarlo antes de mandar.
  void finish_stt() {
    stt_->thread.join();
    std::unique_ptr<SttJob> j = std::move(stt_);
    data_.stt_bubble = false;
    data_.mic = AppData::MicState::Off;
    // El globo "transcribiendo…" se va: lo dicho vuelve al campo o sale como un pedido.
    for (ChatData& ch : data_.chats) {
      if (ch.uid != j->chat_uid) continue;
      Conversation& c = ch.convo;
      for (int i = (int)c.msgs.size() - 1; i >= 0; --i)
        if (c.msgs[i].kind == Message::User && c.msgs[i].busy) {
          c.remove(i);
          break;
        }
    }
    if (j->cancel) return;
    if (!j->ok) {
      say(j->err);
    } else if (j->text.empty() || j->text == "[BLANK_AUDIO]") {
      say(t("voice.nothing"));
    } else {
      const std::string& cur = data_.prompt.text();
      bool space = !cur.empty() && cur.back() != ' ' && cur.back() != '\n' && data_.prompt.caret_at_end();
      data_.prompt.paste((space ? " " : "") + j->text);
      state_.screen = Screen::Chat;
      set_focus(Z_PROMPT);
      if (j->send) send_prompt();
    }
    window_invalidate();
  }

  std::string player_error(const std::string& err) {
    std::string e;
    for (char ch : err) {  // el error puede traer una ruta con '\' o '}', que el markup interpreta
      if (ch == '\\' || ch == '{' || ch == '}' || ch == '[' || ch == ']' || ch == '*' || ch == '`') e += '\\';
      e += ch;
    }
    return t("answer.player_error", {{"player", monitor_.player_name()}, {"error", e}});
  }

  // El monitor avisó que cambió algo: se arma "Artista — Tema" (los tags), el tiempo y la tapa.
  void now_playing() {
    NowPlaying np = monitor_.now();
    data_.player_name = monitor_.player_name();
    NowView& v = data_.now;
    NowView old = v;
    v.title.clear();
    v.track.clear();
    v.artist.clear();
    v.format.clear();
    v.seekable = false;
    now_len_s_ = 0;
    v.time.clear();
    v.length.clear();
    v.progress = -1;
    v.file.clear();
    now_desc_.clear();
    now_track_ = -1;
    if (np.running && (!np.file.empty() || !np.title.empty())) {
      int t = np.file.empty() ? -1 : lib_.find_path(np.file);
      if (t >= 0) {
        // Lo que dicen los tags del archivo: artista y título del tema.
        const LibTrack& tr = lib_.tracks[t];
        std::string artist = track_artist(lib_, t);
        v.track = tr.title.empty() ? path_name(tr.rel_path) : tr.title;
        v.artist = artist;
        v.title = (artist.empty() ? std::string("?") : artist) + " \xE2\x80\x94 " + v.track;
        // Para el LLM ("¿de dónde son estos?"): "Icon of Evil — Locust Worship (2011): Locust".
        now_desc_ = now_playing_desc(lib_, t);
        now_track_ = t;
        if (np.file != shown_file_) {
          auto it = covers_.find(lib_.tracks[t].album);
          if (it == covers_.end())
            it = covers_.emplace(lib_.tracks[t].album, album_cover(lib_, lib_.tracks[t].album, 64)).first;
          v.cover64 = it->second;
          v.cover = v.cover64.empty() ? Image() : image_scale(v.cover64, 42, 42);
        }
      } else {
        // No está en el índice: lo que diga el reproductor, sin tapa.
        v.title = !np.title.empty() ? np.title : path_name(np.file);
        v.cover = v.cover64 = Image();
        now_desc_ = v.title + " (not in the collection)";
      }
      shown_file_ = np.file;
      if (np.pos_s >= 0) v.time = format_time(np.pos_s);
      // Por la red Winamp no sabe cuánto dura: lo dice el índice.
      int len = np.len_s > 0 ? np.len_s : t >= 0 ? lib_.tracks[t].duration_s : 0;
      v.length = len > 0 ? format_time(len) : "";
      // Por la red llega siempre en MP3 (Navidrome lo pasa) y Winamp no puede adelantarlo.
      bool net = t >= 0 ? lib_.is_remote(lib_.tracks[t].album) : np.file.find("://") != std::string::npos;
      const std::string name = path_name(t >= 0 ? lib_.tracks[t].rel_path : np.file);
      size_t dot = name.rfind('.');
      if (t >= 0 && net) v.format = "MP3";
      else if (!net && dot != std::string::npos && name.size() - dot <= 5) v.format = name.substr(dot + 1);
      for (char& ch : v.format)
        if (ch >= 'a' && ch <= 'z') ch -= 32;
      if (np.kbps > 0) v.format += (v.format.empty() ? "" : " \xC2\xB7 ") + std::to_string(np.kbps) + " kbps";
      now_len_s_ = len;
      v.seekable = len > 0 && !net && np.state != NowPlaying::Stopped;
      v.progress = len > 0 && np.pos_s >= 0 ? std::min(1.0f, (float)np.pos_s / len) : -1;
      v.file = t >= 0 ? lib_.track_key(t) : np.file;  // como en las listas del chat (un tema de un servidor, sin la clave)
    } else {
      v.cover = v.cover64 = Image();
      shown_file_.clear();
    }
    // Recién adelantado: la barra queda donde se soltó hasta que el reproductor llega.
    if (v.seek >= 0 && drag_ != Z_SEEK &&
        (now_ms() > seek_hold_until_ || v.file != seek_file_ || std::abs(np.pos_s - seek_target_) <= 2))
      v.seek = -1;
    if (v.file != old.file) data_.list_reveal = true;
    if (v.seek != old.seek || v.format != old.format || v.file != old.file || v.length != old.length) window_invalidate();
    if (drag_ != Z_VOLUME && !widget_vol_drag_ && now_ms() >= vol_hold_until_) v.volume = np.running ? np.volume : -1;
    if (v.volume != old.volume) window_invalidate();
    if (v.title != old.title) v.marquee_ms = 0;  // otro tema: el carrusel arranca de nuevo
    if (v.title != old.title || v.time != old.time || v.cover64.rgba != old.cover64.rgba) window_invalidate();
    // El CD gira mientras suena y se queda quieto (donde quedó) en pausa o parado.
    bool playing = np.running && np.state == NowPlaying::Playing;
    if (playing != v.playing) {
      v.playing = playing;
      spin_at_ = now_ms();
      window_set_timer(timer_ms());
      window_invalidate();
    }
    lyrics_follow(np);
  }

  // --- La letra del escritorio -------------------------------------------------------------------------

  // Cada vez que el reproductor dice algo: otro tema (otra letra) y dónde va.
  void lyrics_follow(const NowPlaying& np) {
    bool stopped = !np.running || np.state == NowPlaying::Stopped;
    std::string key = stopped ? std::string() : data_.now.file;
    lyr_pos_ms_ = np.pos_ms >= 0 ? np.pos_ms : np.pos_s >= 0 ? np.pos_s * 1000 : -1;
    lyr_at_ = now_ms();
    lyr_playing_ = np.running && np.state == NowPlaying::Playing;
    lyr_len_ms_ = now_len_s_ * 1000;
    if (key != lyr_key_) {
      lyr_key_ = key;
      lyr_file_ = np.file;
      lyr_ = Lyrics();
      lyr_loaded_ = false;
      data_.lyric_lines.clear();
      data_.lyric_now = -1;
      data_.lyrics_status.clear();
      lyr_shown_ = -2;
      if (cfg_.lyrics_show) lyrics_load();
      window_invalidate();
    }
    lyrics_tick();
  }

  // La letra del tema: la guardada en bicho.db o, si nunca se buscó, se busca en otro hilo.
  void lyrics_load() {
    lyr_loaded_ = true;
    if (lyr_key_.empty()) return;
    std::string text, source;
    int64_t at = 0;
    bool known = false;
    if (!demo_) {
      Db db;
      if (db.open(db_path_)) known = db.lyrics(lyr_key_, &text, &source, &at);
    }
    // "No tiene" se vuelve a buscar al mes: a LRCLIB le van sumando letras.
    if (known && (!text.empty() || (int64_t)std::time(nullptr) - at < 30 * 86400)) {
      lyrics_set(text, source);
      return;
    }
    if (lyr_failed_.count(lyr_key_)) return;  // sin conexión hace un rato: no se insiste en cada vuelta
    data_.lyrics_status = t("settings.lyrics_searching");
    window_invalidate();
    if (lyr_job_) {  // hay una en camino (la del tema de antes): al terminar se busca esta
      lyr_wanted_ = true;
      return;
    }
    std::unique_ptr<LyricsJob> j(new LyricsJob);
    j->key = lyr_key_;
    if (lyr_file_.find("://") == std::string::npos) j->path = lyr_file_;
    if (now_track_ >= 0) {
      const LibTrack& tr = lib_.tracks[now_track_];
      j->artist = track_artist(lib_, now_track_);
      j->title = tr.title;
      if (tr.album >= 0) j->album = lib_.albums[tr.album].album;
      j->duration_s = tr.duration_s;
    }
    if (j->duration_s <= 0) j->duration_s = now_len_s_;
    LyricsJob* w = j.get();
    lyr_job_ = std::move(j);
    w->thread.start([w] {
      if (!w->path.empty()) w->text = lyrics_from_file(w->path, &w->source);
      if (w->text.empty() && !w->path.empty() && w->artist.empty()) {
        FileTags ft = read_tags(w->path);  // no está en el índice: lo que digan sus tags
        w->artist = ft.artist;
        w->title = ft.title;
        w->album = ft.album;
        if (w->duration_s <= 0) w->duration_s = ft.duration_s;
      }
      if (w->text.empty()) {
        w->source = "lrclib";
        w->ok = lyrics_from_lrclib(w->artist, w->title, w->album, w->duration_s, &w->text, &w->err);
      }
      w->done = true;
      window_wake();
    });
  }

  void finish_lyrics() {
    lyr_job_->thread.join();
    std::unique_ptr<LyricsJob> j = std::move(lyr_job_);
    if (!j->ok) {
      lyr_failed_.insert(j->key);
    } else if (!demo_) {
      Db db;
      if (db.open(db_path_)) db.set_lyrics(j->key, j->text, j->text.empty() ? "" : j->source);
    }
    if (j->key == lyr_key_) {
      if (j->ok) lyrics_set(j->text, j->source);
      else data_.lyrics_status = t("settings.lyrics_offline", {{"error", short_error(j->err)}});
      window_invalidate();
    } else if (lyr_wanted_) {
      lyr_wanted_ = false;
      if (cfg_.lyrics_show && !lyr_key_.empty()) lyrics_load();
    }
  }

  void lyrics_set(const std::string& text, const std::string& source) {
    lyr_ = lyrics_parse(text);
    data_.lyric_lines.clear();
    for (const LyricLine& l : lyr_.lines) data_.lyric_lines.push_back(l.text);
    if (lyr_.empty()) {
      data_.lyrics_status = t("settings.lyrics_none");
    } else {
      std::string src = source == "lrc" || source == "tags" ? source : "lrclib";
      data_.lyrics_status = t(("settings.lyrics_src_" + src).c_str()) + " \xC2\xB7 " +
                            t(lyr_.synced ? "settings.lyrics_synced" : "settings.lyrics_unsynced");
    }
    lyr_shown_ = -2;
    lyrics_tick();
    window_invalidate();
  }

  // La línea que se canta ahora (entre dos avisos del reproductor se cuenta con el reloj) y, si cambió, el
  // overlay de nuevo. `force`: también si es la misma (cambió el tamaño o la posición).
  void lyrics_tick(bool force = false) {
    int ms = lyr_pos_ms_ < 0 ? 0 : lyr_pos_ms_ + (lyr_playing_ ? (int)(now_ms() - lyr_at_) : 0);
    int i = lyrics_line_at(lyr_, ms, lyr_len_ms_);
    if (i != data_.lyric_now) {
      data_.lyric_now = i;
      if (state_.screen == Screen::Settings) window_invalidate();
    }
    // Desde ajustes ("ver en el escritorio"): aunque esté apagada o no suene nada (sin letra, la de muestra).
    bool show = !lyr_broken_ && !locked_ && (data_.lyrics_preview || (cfg_.lyrics_show && !lyr_.empty() && !lyr_key_.empty()));
    if (!show) {
      if (overlay_visible()) overlay_hide();
      lyr_shown_ = -2;
      return;
    }
    if (i == lyr_shown_ && !force && overlay_visible()) return;
    lyr_shown_ = i;
    Rect r = lyrics_rect(data_.screen, data_.lyrics_pos, data_.lyrics_w, data_.lyrics_h);
    for (Canvas* c : {&lyr_black_, &lyr_white_}) {
      if (c->width() != r.w || c->height() != r.h) c->resize(r.w, r.h);
      c->clear(c == &lyr_black_ ? 0x000000 : 0xFFFFFF);
      ui_.draw_lyrics(*c, Rect{0, 0, r.w, r.h}, data_, 1.0f);
    }
    if (!overlay_show(image_from_black_white(lyr_black_, lyr_white_), r.x, r.y)) {
      lyr_broken_ = true;  // en Linux todavía no: se avisa en ajustes y no se prueba en cada vuelta
      data_.settings_err[SS_LYRICS] = t("settings.lyrics_failed");
      window_invalidate();
    }
  }

  // Lo de ajustes, a la vista (y el overlay, con lo nuevo).
  void apply_lyrics() {
#ifndef _WIN32
    cfg_.lyrics_show = false;  // en Linux no hay overlay: ni se muestra ni se busca la letra
#endif
    data_.lyrics = cfg_.lyrics_show ? 1 : 0;
    const std::string& p = cfg_.lyrics_pos;
    data_.lyrics_pos = p == "left" ? 0 : p == "top" ? 1 : p == "right" ? 2 : 3;
    data_.lyrics_size = std::max(1, cfg_.lyrics_size);
    data_.lyrics_w = std::max(1, cfg_.lyrics_w);
    data_.lyrics_h = std::max(1, cfg_.lyrics_h);
    if (state_.focus != Z_FIELD_LY_SIZE) data_.lyrics_size_f.set_text(std::to_string(data_.lyrics_size));
    if (state_.focus != Z_FIELD_LY_W) data_.lyrics_w_f.set_text(std::to_string(data_.lyrics_w));
    if (state_.focus != Z_FIELD_LY_H) data_.lyrics_h_f.set_text(std::to_string(data_.lyrics_h));
    data_.screen = screen_work_area();
    lyr_broken_ = false;
    if (cfg_.lyrics_show && !lyr_key_.empty() && !lyr_loaded_) lyrics_load();
    lyrics_tick(true);
    window_invalidate();
  }

  // El tamaño de la letra, el ancho o el alto: un número entre lo que tiene sentido.
  void commit_lyrics_number(int zone) {
    int& v = zone == Z_FIELD_LY_SIZE ? cfg_.lyrics_size : zone == Z_FIELD_LY_W ? cfg_.lyrics_w : cfg_.lyrics_h;
    std::string s = trim(data_.field(zone)->text());
    char* end = nullptr;
    long n = std::strtol(s.c_str(), &end, 10);
    // Lo que escriba, sin topes. Si no es un número, queda el que estaba.
    if (s.empty() || *end || n < 1 || n > 2000000000) {
      data_.field(zone)->set_text(std::to_string(v));
      window_invalidate();
      return;
    }
    data_.settings_err[SS_LYRICS].clear();
    bool changed = v != (int)n;
    v = (int)n;
    if (changed) ++saves_;
    if (!demo_) cfg_.save();
    apply_lyrics();
  }

  // El cerebro trabajando en otro hilo (uno a la vez).
  struct BrainJob {
    Thread thread;
    std::atomic<bool> cancel{false};
    std::atomic<bool> done{false};
    LlmConfig llm;
    BrainResult result;
    int chat_uid = 0;  // a qué chat va la respuesta (aunque el usuario cambie de chat)
    std::string text;  // el pedido (para BICHO_LOG)
    double started_ms = 0;  // cuándo se apretó Enter (para "15 s en responder")
  };
  // Los proveedores de internet, en el orden de ajustes. Solo DeepSeek y Google llenan su lista solos
  // al poner la clave: Google dice cuáles son para charlar y DeepSeek tiene pocos; NVIDIA, OpenAI y OpenRouter
  // tienen cientos mezclados con los de voz, imagen y embeddings (esos solo autocompletan).
  static constexpr int kNet = 5;
  static constexpr LlmKind kNetKind[kNet] = {LlmKind::Nvidia, LlmKind::DeepSeek, LlmKind::Google, LlmKind::OpenAI,
                                             LlmKind::OpenRouter};
  static constexpr const char* kNetName[kNet] = {"nvidia", "deepseek", "google", "openai", "openrouter"};
  static constexpr int kNetKeyZone[kNet] = {Z_FIELD_NVKEY, Z_FIELD_DSKEY, Z_FIELD_GOKEY, Z_FIELD_OAKEY, Z_FIELD_ORKEY};
  static constexpr int kNetAddZone[kNet] = {Z_FIELD_NVADD, Z_FIELD_DSADD, Z_FIELD_GOADD, Z_FIELD_OAADD, Z_FIELD_ORADD};
  static constexpr int kNetDelZone[kNet] = {Z_NV_DEL, Z_DS_DEL, Z_GO_DEL, Z_OA_DEL, Z_OR_DEL};
  static constexpr bool kNetFill[kNet] = {false, true, true, false, false};
  static constexpr const char* kNetKeyHint[kNet] = {"nvapi-", "sk-", "AQ. / AIza", "sk-", "sk-or-"};
  // Qué prueba start_llm_check: bit i, el proveedor de internet i; kCheckOllama, Ollama.
  static constexpr unsigned kCheckOllama = 1u << kNet, kCheckAll = (1u << (kNet + 1)) - 1;
  static constexpr unsigned check_net(int i) { return 1u << i; }
  static bool key_shape_ok(int i, const std::string& k) {
    if (i == 2) return starts_with(k, "AQ.") || starts_with(k, "AIza");
    return starts_with(k, i == 0 ? "nvapi-" : i == 4 ? "sk-or-" : "sk-");
  }

  // La prueba de conexión de los proveedores (ajustes y selector de modelo).
  struct LlmCheck {
    Thread thread;
    std::atomic<bool> done{false};
    unsigned what = 0;                         // qué se pidió probar (bits de start_llm_check)
    std::string url, keys[kNet];               // lo que se prueba
    bool ollama_ok = false, ok[kNet] = {true, true, true, true, true};
    std::string ollama_err, err[kNet];
    std::vector<std::string> names, sizes;     // modelos de Ollama y su tamaño
    std::vector<std::string> ids[kNet];        // los de cada proveedor de internet
  };
  std::vector<std::unique_ptr<BrainJob>> jobs_;  // uno por chat que está pensando
  BrainJob* job_of(int chat_uid) {
    for (auto& j : jobs_)
      if (j->chat_uid == chat_uid) return j.get();
    return nullptr;
  }
  BrainJob* active_job() {
    if (state_.active_chat < 0 || state_.active_chat >= (int)data_.chats.size()) return nullptr;
    return job_of(data_.chats[state_.active_chat].uid);
  }
  std::unique_ptr<LlmCheck> check_;
  // Wikipedia para el panel de la banda.
  struct WikiJob {
    Thread thread;
    std::atomic<bool> done{false};
    int64_t id = 0;           // en artists, o en albums si `album`
    bool album = false;
    std::string band, query;  // band: el nombre que tiene que tener el artículo (la banda, o el disco)
    std::string must;         // un disco: el artículo tiene que nombrar a su banda
    std::string image_url;    // la foto del artículo (bandas)
    std::string image;        // sus bytes, ya bajados
    bool photo_only = false;  // el texto ya estaba guardado: solo se baja la foto
    bool ok = false;
    std::string title, text, err;
  };
  std::unique_ptr<WikiJob> wiki_;
  // La letra del tema que suena, para el overlay del escritorio.
  struct LyricsJob {
    std::atomic<bool> done{false};
    std::string key, path, artist, title, album;
    int duration_s = 0;
    std::string text, source, err;
    bool ok = true;  // false: no hubo conexión con LRCLIB
    Thread thread;   // al final: se destruye (espera al hilo) antes que lo que el hilo escribe
  };
  std::unique_ptr<LyricsJob> lyr_job_;
  Lyrics lyr_;
  std::string lyr_key_, lyr_file_;   // el tema de lyr_ (vacío: no suena nada) y su archivo
  bool lyr_loaded_ = false;          // ya se buscó la de lyr_key_
  bool lyr_wanted_ = false;          // hay que buscar la de lyr_key_ cuando termine la que está en camino
  std::set<std::string> lyr_failed_; // sin conexión en esta sesión
  int lyr_pos_ms_ = -1, lyr_len_ms_ = 0;
  double lyr_at_ = 0;                // cuándo dijo el reproductor lyr_pos_ms_
  bool lyr_playing_ = false;
  int lyr_shown_ = -2;               // la línea que muestra el overlay (-2: hay que dibujarlo)
  bool lyr_broken_ = false;          // no se pudo abrir el overlay (Linux)
  Canvas lyr_black_, lyr_white_;
  // Voz a texto: el micrófono, la transcripción (bicho-whisper) y la descarga de un modelo.
  Mic mic_;
  struct SttJob {
    Thread thread;
    std::atomic<bool> done{false};
    std::vector<int16_t> pcm;
    std::string model, lang, text, err;
    bool google = false;      // con Gemini (si no, bicho-whisper)
    std::string key, names;   // la clave de Google y las bandas de la colección
    bool ok = false;
    std::atomic<bool> cancel{false};  // la ✕ o Esc: se mata bicho-whisper y no se pega nada
    int chat_uid = 0;  // el chat con el globo "transcribiendo…" (0: ninguno)
    bool send = false;  // con el botón del mouse y "mandar solo"
  };
  std::unique_ptr<SttJob> stt_;
  bool hot_recording_ = false;  // la grabación la empezó el botón del mouse (se corta al soltarlo)
  bool mic_held_ = false;       // ídem, pero con el micrófono del chat apretado (modo "mantener")
  double stt_since_ = 0;        // cuándo empezó a pasar a texto
  bool drawn_full_ = false;     // ya hubo un cuadro entero (para redibujar solo la barra)
  // BICHO_PERF=archivo: cuánto tarda cada evento y cada cuadro entero (para buscar lo que traba).
  std::FILE* perf_ = std::getenv("BICHO_PERF") ? std::fopen(std::getenv("BICHO_PERF"), "a") : nullptr;
  int drawn_w_ = 0, drawn_h_ = 0;
  int ducked_from_ = -1;        // el volumen de antes de grabar (-1: no se bajó)
  struct VoiceDownload {
    Thread thread;
    std::atomic<bool> done{false}, cancel{false};
    std::atomic<int64_t> got{0}, total{0};
    int model = 0;
    bool ok = false;
    std::string err;
  };
  std::unique_ptr<VoiceDownload> dl_;
  std::string voice_err_;  // el último problema con un modelo (al lado del título de la sección)
  int64_t wiki_id_ = 0;  // la banda del panel, en la base
  std::string photo_url_;  // la próxima búsqueda es solo esta foto (el texto ya estaba)
  unsigned check_pending_ = 0;  // lo que cambió mientras se probaba: se prueba al terminar
  std::string net_err_[kNet];   // lo que dijo la última prueba de cada proveedor de internet
  std::vector<std::string> remote_[kNet];  // los modelos que tiene cada proveedor de internet
  bool fill_[kNet] = {};                   // clave nueva: llenar su lista si está vacía
  std::string suggestion_;                 // el modelo que se sugiere en el campo "+"
  std::vector<std::pair<std::string, std::string>> ollama_models_;  // nombre, tamaño ("4.0B")
  std::string ollama_auto_;    // el de Ollama que se usa en automático
  int64_t ago_tick_ = 0;       // minutos de la última respuesta, para redibujar su hora
  std::string now_desc_;       // lo que suena, para el LLM
  int now_track_ = -1;         // y su índice en la biblioteca (para leer el .nfo)
  bool reload_pending_ = false;
  ChatStore chats_;
  bool demo_ = false;
  bool locked_ = false;          // la prueba terminó y no hay serial: solo la pantalla del serial
  int64_t trial_seen_ = 0;       // la fecha más nueva que vio el bicho (segundos desde 1970)
  double serial_checked_ = 0;    // la última vez que se miró si terminó la prueba (con el bicho abierto)
  double mic_checked_ = 0;       // la última vez que se miró si hay micrófono (por si enchufan o sacan uno)
  int uid_seq_ = 0;
  int edit_from_ = -1;      // editando: índice del pedido en la conversación (-1 = no)
  int edit_chat_uid_ = 0;   // en qué chat

  Library lib_;
  Searcher searcher_;
  PlayerMonitor monitor_;
  std::map<int, Image> covers_;  // tapas ya leídas, por disco
  int lib_gen_ = 1;              // cuántas veces se cargó el índice
  // Para "en tu colección:" abajo del campo: lo último calculado y, por banda, sus discos y palabras.
  std::string hint_text_;
  int hint_gen_ = 0;
  std::vector<int> band_albums_;
  std::vector<std::vector<std::string>> band_words_;
  int now_len_s_ = 0, seek_target_ = 0;  // adelantar: cuánto dura el tema y a qué segundo va
  double seek_hold_until_ = 0;
  std::string seek_file_;
  std::string shown_file_;
  bool scan_busy_ = false;
  bool remote_syncing_ = false;   // bajando el catálogo de Navidrome (con o sin las carpetas)
  std::string remote_error_;      // lo que dijo el servidor la última vez, si falló
  std::unique_ptr<NdCheck> nd_check_;
  bool nd_check_again_ = false;
  bool nd_off_ = false;           // la pregunta de arriba es por "desconectar" navidrome
  bool nd_ok_ = false;            // la última prueba: contestó y aceptó la clave
  std::string nd_err_;

  Config cfg_;
  std::string db_path_;
  Scanner scanner_;
  Tagger tagger_;
  bool tag_busy_ = false;
  bool tag_tried_ = false;  // ya se intentó en esta sesión (o desde el último escaneo): no insistir si falló
  std::string tag_error_;    // por qué falló la última pasada (se muestra en escanear)
  std::vector<std::string> pending_remove_, pending_roots_;

  Ui ui_;
  Canvas canvas_;
  UiState state_;
  AppData data_;
  bool native_dark_ = false;
  WidgetWin widget_win_{this};
  Canvas widget_cv_;
  int widget_hover_ = Z_NONE, widget_pressed_ = Z_NONE;
  bool widget_drag_ = false, widget_mic_held_ = false, widget_vol_drag_ = false;
  bool widget_open_vertical_ = false;
  double rec_since_ = 0;    // cuándo empezó a grabar
  double note_until_ = 0;   // hasta cuándo se ve la respuesta en el widget
  int pressed_ = Z_NONE;
  std::string pressed_link_;
  int drag_ = 0;  // zona que se está arrastrando (campo, conversación o volumen)
  double vol_hold_until_ = 0;  // hasta cuándo manda el volumen que puso el usuario
  int unmute_volume_ = 0;      // el volumen de antes de silenciar
  int mx_ = 0, my_ = 0;
  int paste_target_ = Z_NONE;
  double blink_at_ = 0;
  int saves_ = 0;           // bicho.ini writes from settings: a field that changed something shows "saved"
  double saved_until_ = 0;  // until when "saved" shows
  double spin_at_ = 0;          // último tick del giro del CD
  double last_click_t_ = 0;
  int last_click_x_ = 0, last_click_y_ = 0, last_click_z_ = 0, clicks_ = 0;
  std::vector<std::string> history_;
  int hist_pos_ = -1;
  std::string draft_;
};

// bicho --escanear: arranca en la pantalla de escanear (lo usan las pruebas automáticas).
// bicho-demo --demo: los chats del mock en memoria (no lee ni guarda chats en la base). El bicho que se
// entrega no lo tiene.
int run(int argc, char** argv) {
  App app;
  std::vector<std::string> args = utf8_args(argc, argv);
  bool demo = false;
#ifdef BICHO_DEMO
  for (const std::string& a : args) demo = demo || a == "--demo";
#endif
  // El mock no entra en menos de 760x484.
  WindowSpec spec;
  spec.w = 1000;
  spec.h = 700;
  spec.min_w = 760;
  spec.min_h = 484;
#ifdef BICHO_FF_UNTIL
  spec.title = "BiCHO (friends & family)";
#else
  spec.title = "BiCHO";
#endif
  spec.app_id = "bicho";
  spec.own_title = true;
  // Antes de que nada toque el índice: ¿está sano? (si no, pregunta si se restaura el backup).
  if (!demo && !check_data(data_dir(), spec)) return 0;
  if (!app.init(demo)) return 3;
  for (const std::string& a : args)
    if (a == "--escanear") app.open_scan();
  spec.place = app.place();
  spec.minimized = app.start_minimized();
  std::string err;
  int rc = window_run(&app, spec, &err);
  app.save_place(window_place());
  if (!err.empty()) std::fprintf(stderr, "bicho: %s\n", err.c_str());
  return rc;
}

}  // namespace

#ifdef _WIN32
#include <windows.h>
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) { return run(__argc, __argv); }
#else
int main(int argc, char** argv) { return run(argc, argv); }
#endif
