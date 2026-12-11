#include "gui/textedit.h"

#include <algorithm>
#include <cmath>

namespace {

enum Kind { K_OTHER = 0, K_TYPE = 1, K_DELETE = 2 };
constexpr size_t kMaxUndo = 200;

std::string encode(uint32_t cp) {
  std::string s;
  if (cp < 0x80) {
    s += (char)cp;
  } else if (cp < 0x800) {
    s += (char)(0xC0 | (cp >> 6));
    s += (char)(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    s += (char)(0xE0 | (cp >> 12));
    s += (char)(0x80 | ((cp >> 6) & 0x3F));
    s += (char)(0x80 | (cp & 0x3F));
  } else {
    s += (char)(0xF0 | (cp >> 18));
    s += (char)(0x80 | ((cp >> 12) & 0x3F));
    s += (char)(0x80 | ((cp >> 6) & 0x3F));
    s += (char)(0x80 | (cp & 0x3F));
  }
  return s;
}

}  // namespace

void TextEdit::set_text(const std::string& utf8) {
  text_ = utf8;
  undo_.clear();
  redo_.clear();
  last_kind_ = K_OTHER;
  relayout();
  caret_ = anchor_ = lay_.chars();
  scroll_x_ = scroll_y_ = 0;
  ensure_visible();
}

void TextEdit::set_width(float w) {
  if (w == width_) return;
  width_ = std::max(10.0f, w);
  relayout();
  ensure_visible();
}

void TextEdit::relayout() {
  rich_.clear();
  rich_.append(text_, style, role);
  lay_ = layout_rich(rich_, style, wrap ? width_ : 1e9f);
  caret_ = std::min(caret_, lay_.chars());
  anchor_ = std::min(anchor_, lay_.chars());
}

float TextEdit::height() const {
  int n = std::clamp((int)lay_.lines.size(), 1, wrap ? max_lines : 1);
  return n * style.line_height;
}

int TextEdit::caret_line() const {
  float cx;
  int line;
  lay_.caret(caret_, cx, line);
  return line;
}

void TextEdit::ensure_visible() {
  float cx;
  int line;
  lay_.caret(caret_, cx, line);
  if (wrap) {
    float top = lay_.lines[line].top, bot = top + lay_.lines[line].height;
    float h = height();
    if (top < scroll_y_) scroll_y_ = top;
    if (bot > scroll_y_ + h) scroll_y_ = bot - h;
    scroll_y_ = std::clamp(scroll_y_, 0.0f, std::max(0.0f, lay_.height - h));
    scroll_x_ = 0;
  } else {
    float margin = 2;
    if (cx - scroll_x_ < 0) scroll_x_ = cx;
    if (cx - scroll_x_ > width_ - margin) scroll_x_ = cx - width_ + margin;
    scroll_x_ = std::clamp(scroll_x_, 0.0f, std::max(0.0f, lay_.width + margin - width_));
    scroll_y_ = 0;
  }
}

void TextEdit::draw(Canvas& cv, float x, float y, const Theme& th, bool focused, bool caret_on) const {
  float h = height();
  cv.push_clip(Rect{(int)std::floor(x), (int)std::floor(y), (int)std::ceil(width_ + 2), (int)std::ceil(h)});
  if (text_.empty() && !placeholder.empty()) {
    RichText ph;
    ph.append(placeholder, style, InkRole::Text2);
    RichLayout pl = layout_rich(ph, style, wrap ? width_ : 1e9f);
    RichDraw d;
    d.theme = &th;
    draw_rich(cv, ph, pl, x, y, d);
  }
  RichDraw d;
  d.theme = &th;
  if (focused) {
    d.sel_a = std::min(caret_, anchor_);
    d.sel_b = std::max(caret_, anchor_);
  }
  float ox = x - scroll_x_, oy = y - scroll_y_;
  draw_rich(cv, rich_, lay_, ox, oy, d);
  if (focused && !ghost.empty() && !text_.empty()) {
    RichText gt;
    gt.append(ghost, style, InkRole::Text2);
    RichLayout gl = layout_rich(gt, style, 1e9f);
    RichDraw gd;
    gd.theme = &th;
    float ex;  // donde termina el texto (con sus espacios)
    int line;
    lay_.caret(lay_.chars(), ex, line);
    draw_rich(cv, gt, gl, ox + ex, oy + lay_.lines[line].top, gd);
  }
  if (focused && caret_on) {
    float cx;
    int line;
    lay_.caret(caret_, cx, line);
    const RichLayout::Line& ln = lay_.lines[line];
    // Caret de 1 px, del alto de la letra (no de toda la línea), como en los navegadores.
    float asc = style.font->ascent(style.size), desc = style.font->descent(style.size);
    int top = (int)std::round(oy + ln.baseline - asc), bot = (int)std::round(oy + ln.baseline + desc);
    cv.fill_rect(Rect{(int)std::round(ox + cx), top, 1, bot - top}, th.text);
  }
  cv.pop_clip();
}

// --- Edición ---------------------------------------------------------------------

void TextEdit::push_undo(int kind) {
  // Escribir letras seguidas, o borrar seguido, es un solo paso de deshacer.
  bool merge = kind != K_OTHER && kind == last_kind_ && !undo_.empty();
  last_kind_ = kind;
  redo_.clear();
  if (merge) return;
  undo_.push_back({text_, caret_, anchor_});
  if (undo_.size() > kMaxUndo) undo_.erase(undo_.begin());
}

void TextEdit::replace(int a, int b, const std::string& s, int kind) {
  if (a > b) std::swap(a, b);
  push_undo(kind);
  size_t ba = lay_.byte[a], bb = lay_.byte[b];
  text_.replace(ba, bb - ba, s);
  int inserted = 0;
  for (unsigned char c : s)
    if ((c & 0xC0) != 0x80) ++inserted;
  relayout();
  caret_ = anchor_ = a + inserted;
  pref_x_ = -1;
  ensure_visible();
}

void TextEdit::move_to(int pos, bool extend) {
  caret_ = std::clamp(pos, 0, lay_.chars());
  if (!extend) anchor_ = caret_;
  last_kind_ = K_OTHER;
  ensure_visible();
}

int TextEdit::line_move(int dir) {
  float cx;
  int line;
  lay_.caret(caret_, cx, line);
  if (pref_x_ < 0) pref_x_ = cx;
  int target = line + dir;
  if (target < 0) return 0;
  if (target >= (int)lay_.lines.size()) return lay_.chars();
  const RichLayout::Line& ln = lay_.lines[target];
  return lay_.hit(pref_x_, ln.top + ln.height / 2);
}

void TextEdit::select_all() {
  anchor_ = 0;
  caret_ = lay_.chars();
  ensure_visible();
}

std::string TextEdit::selected_text() const { return lay_.slice(text_, caret_, anchor_); }

EditAction TextEdit::key(int key, int mods) {
  bool shift = mods & KMOD_SHIFT, ctrl = mods & KMOD_CTRL;
  int n = lay_.chars();
  int lo = std::min(caret_, anchor_), hi = std::max(caret_, anchor_);
  bool sel = lo != hi;

  if (key != KEY_UP && key != KEY_DOWN) pref_x_ = -1;

  switch (key) {
    case KEY_LEFT:
      if (sel && !shift) move_to(lo, false);
      else move_to(ctrl ? prev_word(lay_, caret_) : caret_ - 1, shift);
      return EditAction::Moved;
    case KEY_RIGHT:
      if (sel && !shift) move_to(hi, false);
      else move_to(ctrl ? next_word(lay_, caret_) : caret_ + 1, shift);
      return EditAction::Moved;
    case KEY_HOME: {
      if (ctrl) { move_to(0, shift); return EditAction::Moved; }
      float cx;
      int line;
      lay_.caret(caret_, cx, line);
      move_to(lay_.lines[line].first, shift);
      return EditAction::Moved;
    }
    case KEY_END: {
      if (ctrl) { move_to(n, shift); return EditAction::Moved; }
      float cx;
      int line;
      lay_.caret(caret_, cx, line);
      const RichLayout::Line& ln = lay_.lines[line];
      int e = ln.last;
      if (line + 1 < (int)lay_.lines.size()) e = std::max(ln.first, e - 1);  // antes del '\n' o del corte
      move_to(e, shift);
      return EditAction::Moved;
    }
    case KEY_UP:
      if (caret_line() == 0) {
        if (!shift && !sel) return EditAction::HistoryPrev;
        move_to(0, shift);
        return EditAction::Moved;
      }
      move_to(line_move(-1), shift);  // move_to no toca pref_x_: la x se mantiene línea a línea
      return EditAction::Moved;
    case KEY_DOWN:
      if (caret_line() + 1 >= (int)lay_.lines.size()) {
        if (!shift && !sel) return EditAction::HistoryNext;
        move_to(n, shift);
        return EditAction::Moved;
      }
      move_to(line_move(1), shift);
      return EditAction::Moved;
    case KEY_BACKSPACE:
      if (sel) replace(lo, hi, "", K_OTHER);
      else if (caret_ > 0) replace(ctrl ? prev_word(lay_, caret_) : caret_ - 1, caret_, "", K_DELETE);
      else return EditAction::None;
      return EditAction::Changed;
    case KEY_DELETE:
      if (sel) replace(lo, hi, "", K_OTHER);
      else if (caret_ < n) replace(caret_, ctrl ? next_word(lay_, caret_) : caret_ + 1, "", K_DELETE);
      else return EditAction::None;
      return EditAction::Changed;
    case KEY_ENTER:
      if (multiline && shift) {
        replace(lo, hi, "\n", K_OTHER);
        return EditAction::Changed;
      }
      return EditAction::Submit;
    case KEY_ESC:
      return EditAction::Cancel;
    case KEY_A:
      if (!ctrl) return EditAction::None;
      select_all();
      return EditAction::Moved;
    case KEY_C:
      return ctrl && sel ? EditAction::Copy : EditAction::None;
    case KEY_X:
      if (!ctrl || !sel) return EditAction::None;
      return EditAction::Cut;  // el que llama copia y después llama a key(KEY_DELETE)
    case KEY_V:
      return ctrl ? EditAction::PasteRequest : EditAction::None;
    case KEY_Z:
      if (!ctrl) return EditAction::None;
      if (shift) return this->key(KEY_Y, KMOD_CTRL);
      if (undo_.empty()) return EditAction::None;
      redo_.push_back({text_, caret_, anchor_});
      text_ = undo_.back().text;
      caret_ = undo_.back().caret;
      anchor_ = undo_.back().anchor;
      undo_.pop_back();
      last_kind_ = K_OTHER;
      relayout();
      ensure_visible();
      return EditAction::Changed;
    case KEY_Y:
      if (!ctrl || redo_.empty()) return EditAction::None;
      undo_.push_back({text_, caret_, anchor_});
      text_ = redo_.back().text;
      caret_ = redo_.back().caret;
      anchor_ = redo_.back().anchor;
      redo_.pop_back();
      last_kind_ = K_OTHER;
      relayout();
      ensure_visible();
      return EditAction::Changed;
  }
  return EditAction::None;
}

EditAction TextEdit::input_char(uint32_t cp) {
  if (cp < 0x20 && cp != '\t') return EditAction::None;
  if (cp == '\t') cp = ' ';
  int lo = std::min(caret_, anchor_), hi = std::max(caret_, anchor_);
  if (lo != hi) {
    // Escribir sobre una selección: el deshacer vuelve al texto con la selección,
    // y lo que se siga escribiendo va en el mismo paso.
    push_undo(K_OTHER);
    last_kind_ = K_TYPE;
  }
  // Un espacio cierra el grupo de deshacer: se deshace de a palabras.
  int kind = cp == ' ' ? K_OTHER : K_TYPE;
  replace(lo, hi, encode(cp), kind);
  if (cp == ' ') last_kind_ = K_OTHER;
  return EditAction::Changed;
}

EditAction TextEdit::paste(const std::string& utf8) {
  std::string s;
  s.reserve(utf8.size());
  for (char c : utf8) {
    if (c == '\r') continue;
    if (c == '\n' && !multiline) c = ' ';
    if (c == '\t') c = ' ';
    if ((unsigned char)c < 0x20 && c != '\n') continue;
    s += c;
  }
  if (s.empty()) return EditAction::None;
  int lo = std::min(caret_, anchor_), hi = std::max(caret_, anchor_);
  replace(lo, hi, s, K_OTHER);
  last_kind_ = K_OTHER;
  return EditAction::Changed;
}

void TextEdit::mouse_down(float lx, float ly, int clicks, bool shift) {
  int p = lay_.hit(lx + scroll_x_, ly + scroll_y_);
  pref_x_ = -1;
  last_kind_ = K_OTHER;
  drag_mode_ = clicks >= 3 ? 3 : clicks;
  if (clicks == 2) {
    word_range(lay_, p, drag_a_, drag_b_);
    anchor_ = drag_a_;
    caret_ = drag_b_;
  } else if (clicks >= 3) {
    para_range(lay_, p, drag_a_, drag_b_);
    anchor_ = drag_a_;
    caret_ = drag_b_;
  } else {
    caret_ = p;
    if (!shift) anchor_ = p;
  }
  ensure_visible();
}

void TextEdit::mouse_drag(float lx, float ly) {
  int p = lay_.hit(lx + scroll_x_, ly + scroll_y_);
  if (drag_mode_ >= 2) {
    int a, b;
    if (drag_mode_ == 2) word_range(lay_, p, a, b);
    else para_range(lay_, p, a, b);
    if (p < drag_a_) {
      anchor_ = drag_b_;
      caret_ = a;
    } else {
      anchor_ = drag_a_;
      caret_ = std::max(b, drag_b_);
    }
  } else {
    caret_ = p;
  }
  ensure_visible();
}
