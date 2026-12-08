// bicho(.exe): la ventana. Fase 2: chat con datos de muestra, texto seleccionable y campos editables.
#include <chrono>
#include <cstdlib>
#include <string>

#include "os/window.h"
#include "ui/ui.h"

namespace {

constexpr int kBlinkMs = 530;      // parpadeo del caret (el de Windows)
constexpr int kDoubleClickMs = 500;
constexpr int kAutoscrollMs = 30;  // mientras se arrastra una selección fuera de la vista

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

class App : public WindowHandler {
 public:
  bool init() {
    if (!ui_.init()) return false;
    demo_fill(data_, ui_);
    window_set_timer(kBlinkMs);
    return true;
  }

  void on_event(const WinEvent& e) override {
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
        end_drag();
        window_invalidate();
        break;
      case WinEvent::Resize: window_invalidate(); break;
    }
  }

  const Canvas& on_paint(int w, int h) override {
    if (canvas_.width() != w || canvas_.height() != h) canvas_.resize(w, h);
    state_.maximized = window_is_maximized();
    ui_.draw(canvas_, state_, data_);
    return canvas_;
  }

  HitKind on_hittest(int x, int y) override { return ui_.hit(x, y) == Z_CAPTION ? HIT_CAPTION : HIT_CLIENT; }

 private:
  // --- Ayudas -----------------------------------------------------------------

  Conversation* convo() {
    if (state_.screen != Screen::Chat) return nullptr;
    if (state_.active_chat < 0 || state_.active_chat >= (int)data_.chats.size()) return nullptr;
    return &data_.chats[state_.active_chat].convo;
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
    state_.focus = z;
    if (z != Z_CONVO)
      if (Conversation* c = convo()) c->anchor = c->caret;  // un solo lugar con selección a la vez
    wake_caret();
  }

  // El caret se ve fijo mientras se escribe y vuelve a parpadear después.
  void wake_caret() {
    state_.caret_on = true;
    window_set_timer(drag_ ? kAutoscrollMs : kBlinkMs);
    blink_at_ = now_ms() + kBlinkMs;
    window_invalidate();
  }

  void end_drag() {
    if (!drag_) return;
    drag_ = 0;
    window_set_timer(kBlinkMs);
  }

  // --- Mouse ------------------------------------------------------------------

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
    } else if (z >= Z_MODES || z == Z_NEW_CHAT) {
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

  void mouse_down(const WinEvent& e) {
    int z = ui_.hit(e.x, e.y);
    int clicks = count_click(z, e.x, e.y);
    bool shift = e.mods & KMOD_SHIFT;
    pressed_ = z;
    pressed_link_.clear();
    float lx, ly;
    if (is_field_zone(z)) {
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
    end_drag();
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
    Conversation* c = convo();
    if (!c) return;
    c->scroll_by(e.wheel);
    if (drag_ == Z_CONVO) drag_to(e.x, e.y);
    update_cursor(ui_.hit(e.x, e.y), e.x, e.y);
    window_invalidate();
  }

  void timer() {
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
    if (now_ms() < blink_at_) return;
    state_.caret_on = !state_.caret_on;
    if (focused_field()) window_invalidate();
  }

  void click(int z) {
    if (z == Z_MINIMIZE) {
      window_minimize();
    } else if (z == Z_MAXIMIZE) {
      window_toggle_maximize();
    } else if (z == Z_CLOSE) {
      window_close();
    } else if (z == Z_SCAN) {
      state_.screen = Screen::Scan;
      set_focus(Z_FIELD_FOLDER);
    } else if (z == Z_SETTINGS) {
      state_.screen = Screen::Settings;
      set_focus(Z_NONE);
    } else if (z == Z_NEW_CHAT) {
      ChatData chat;
      chat.title = "chat nuevo";
      data_.chats.insert(data_.chats.begin(), std::move(chat));
      open_chat(0);
    } else if (z >= Z_CHAT_0 && z < Z_SCAN) {
      open_chat(z - Z_CHAT_0);
    } else if (z >= Z_TRACK_MODES) {
      int msg = (z - Z_TRACK_MODES) / 2, opt = (z - Z_TRACK_MODES) % 2;
      if (Conversation* c = convo())
        if (msg < (int)c->msgs.size()) c->msgs[msg].mode = opt;
    } else if (z >= Z_MODES) {
      int group = (z - Z_MODES) / 10, opt = (z - Z_MODES) % 10;
      switch (group) {
        case MG_SCAN: data_.scan_mode = opt; break;
        case MG_PLAYER: data_.player = opt; break;
        case MG_LLM: data_.llm = opt; break;
        case MG_THEME: state_.dark = opt == 1; break;
      }
    }
    window_invalidate();
  }

  void open_chat(int i) {
    state_.screen = Screen::Chat;
    state_.active_chat = i;
    set_focus(Z_PROMPT);
  }

  void open_link(const std::string& url) {
    if (url.rfind("bicho:", 0) == 0) {
      std::string what = url.substr(6);
      if (what == "ajustes") {
        click(Z_SETTINGS);
      } else if (what.rfind("abrir/", 0) == 0) {
        open_url(what.substr(6));  // carpeta: la abre el explorador de archivos
      }
      return;
    }
    open_url(url);
  }

  // --- Teclado ----------------------------------------------------------------

  void key(const WinEvent& e) {
    bool ctrl = e.mods & KMOD_CTRL;
    if (e.key == KEY_F12) {
      state_.dark = !state_.dark;
      window_invalidate();
      return;
    }
    wake_caret();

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
    if (focused_field()) key_to_field(e);
  }

  void key_to_field(const WinEvent& e) {
    TextEdit* f = focused_field();
    if (!f) return;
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
        if (state_.focus == Z_PROMPT) send_prompt();
        else set_focus(Z_NONE);
        break;
      case EditAction::Cancel:
        if (state_.focus == Z_PROMPT) {
          f->set_text("");
          hist_pos_ = -1;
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
    window_invalidate();
  }

  void input_char(uint32_t cp) {
    if (state_.focus == Z_CONVO || (state_.focus == Z_NONE && state_.screen == Screen::Chat)) set_focus(Z_PROMPT);
    TextEdit* f = focused_field();
    if (!f) return;
    f->input_char(cp);
    wake_caret();
  }

  void paste(const std::string& text) {
    TextEdit* f = data_.field(paste_target_);
    paste_target_ = Z_NONE;
    if (!f || text.empty()) return;
    f->paste(text);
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

  void send_prompt() {
    std::string t = data_.prompt.text();
    while (!t.empty() && (t.back() == ' ' || t.back() == '\n')) t.pop_back();
    if (t.empty()) return;
    Conversation* c = convo();
    if (!c) return;
    ChatData& chat = data_.chats[state_.active_chat];
    if (c->msgs.empty()) chat.title = t.size() > 40 ? t.substr(0, 40) : t;
    Message u;
    u.kind = Message::User;
    u.src = t;
    c->add(u);
    Message b;
    b.kind = Message::Bicho;
    b.src = "{gris|Todav\xC3\xAD" "a no tengo cerebro: eso llega en la fase 4. Por ahora solo anoto lo que "
            "ped\xC3\xADs.}";
    c->add(b);
    c->scroll_to_bottom();
    history_.push_back(t);
    hist_pos_ = -1;
    data_.prompt.set_text("");
  }

  Ui ui_;
  Canvas canvas_;
  UiState state_;
  AppData data_;
  int pressed_ = Z_NONE;
  std::string pressed_link_;
  int drag_ = 0;  // zona que se está arrastrando (campo o conversación)
  int mx_ = 0, my_ = 0;
  int paste_target_ = Z_NONE;
  double blink_at_ = 0;
  double last_click_t_ = 0;
  int last_click_x_ = 0, last_click_y_ = 0, last_click_z_ = 0, clicks_ = 0;
  std::vector<std::string> history_;
  int hist_pos_ = -1;
  std::string draft_;
};

int run() {
  App app;
  if (!app.init()) return 3;
  return window_run(&app, 1000, 700, "El Bicho Musical");
}

}  // namespace

#ifdef _WIN32
#include <windows.h>
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) { return run(); }
#else
int main() { return run(); }
#endif
