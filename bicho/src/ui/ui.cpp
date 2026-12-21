#include "ui/ui.h"

#include <algorithm>
#include <cmath>

#include "assets/assets.h"
#include "gui/image.h"

namespace {
// Las fuentes van embebidas en el programa.
const unsigned char* ttf(const char* name) {
  const Asset* a = asset_find(name);
  return a ? a->data : nullptr;
}
}  // namespace

bool Ui::init() {
  bool ok = sans.load(ttf("Nunito-400.ttf")) && sans_600.load(ttf("Nunito-600.ttf")) &&
            sans_800.load(ttf("Nunito-800.ttf")) && mono.load(ttf("IBMPlexMono-Regular.ttf")) &&
            mono_medium.load(ttf("IBMPlexMono-Medium.ttf")) && icons.load(ttf("icons.ttf")) &&
            icons_600.load(ttf("icons-600.ttf")) && icons_700.load(ttf("icons-700.ttf"));
  if (!ok) return false;

  // Si a IBM Plex Mono le falta un carácter, se busca en Nunito, y al revés.
  mono.set_fallback(&sans);
  mono_medium.set_fallback(&sans_600);
  for (Font* f : {&sans, &sans_600, &sans_800}) f->set_fallback(&mono);

  // Tokens del mock (tamaño / interlineado).
  title_lg = {&sans_800, 18, 24};
  body_lg = {&sans, 16, 24};
  body_lg_bold = {&sans_800, 16, 24};
  body_md = {&sans, 15, 22};
  body_md_bold = {&sans_800, 15, 22};
  body_md_medium = {&sans_600, 15, 22};
  body_sm = {&sans, 13, 18};
  body_sm_medium = {&sans_600, 13, 18};
  body_sm_bold = {&sans_800, 13, 18};
  mono_sm = {&mono, 12, 16};
  mono_sm_bold = {&mono_medium, 12, 16};  // lo resaltado en mono (font-medium del mock)
  mono_md = {&mono, 13, 18};
  label_md = {&sans_600, 12, 16};
  icon_14 = {&icons, 14, 14};
  icon_12 = {&icons, 12, 12};
  icon_15 = {&icons, 15, 15};
  icon_15_semibold = {&icons_600, 15, 15};
  icon_14_bold = {&icons_700, 14, 14};

  cover42 = image_placeholder_cover(42);
  if (const Asset* a = asset_find("no-cover.jpg")) {
    Image nc = image_decode(a->data, a->size);
    // En el CD (42 px, con el agujero en el medio) se ve solo el centro, agrandado: si no, no se distingue.
    Image mid;
    int side = nc.w * 42 / 100, x0 = nc.w / 2 - side / 2, y0 = nc.h / 2 - side / 2;
    if (side > 0 && x0 >= 0 && y0 >= 0 && x0 + side <= nc.w && y0 + side <= nc.h) {
      mid.w = mid.h = side;
      mid.rgba.resize((size_t)side * side * 4);
      for (int y = 0; y < side; ++y)
        std::copy_n(&nc.rgba[((size_t)(y0 + y) * nc.w + x0) * 4], (size_t)side * 4, &mid.rgba[(size_t)y * side * 4]);
    }
    no_cover42 = image_scale(mid.empty() ? nc : mid, 42, 42);
    no_cover64 = image_scale(nc, 64, 64);
    no_cover96 = image_scale(nc, 96, 96);
  }
  if (no_cover42.empty()) no_cover42 = cover42;
  if (const Asset* a = asset_find("bicho-64.png")) avatar = image_scale(image_decode(a->data, a->size), 32, 32);
  // Una tira de cuadros de 48 en filas de 12 (prep_assets.py baila); los vacíos del final no van.
  if (const Asset* a = asset_find("bicho-baila.png")) {
    Image sheet = image_decode(a->data, a->size);
    constexpr int C = 48;
    for (int cy = 0; cy + C <= sheet.h; cy += C)
      for (int cx = 0; cx + C <= sheet.w; cx += C) {
        Image cell;
        cell.w = cell.h = C;
        cell.rgba.resize(C * C * 4);
        bool any = false;
        for (int y = 0; y < C; ++y)
          for (int x = 0; x < C * 4; ++x) {
            uint8_t v = sheet.rgba[((size_t)(cy + y) * sheet.w + cx) * 4 + x];
            cell.rgba[(size_t)y * C * 4 + x] = v;
            if (x % 4 == 3 && v) any = true;
          }
        if (any) dance.push_back(image_scale(cell, 32, 32));
      }
  }
  return true;
}

int ChatData::own_list() const {
  for (int i = (int)convo.msgs.size() - 1; i >= 0; --i)
    if (convo.msgs[i].kind == Message::Tracks && convo.msgs[i].own) return i;
  return -1;
}

int ChatData::other_list(int from, int dir) const {
  // De la lista del usuario, solo la última versión, y si no quedó vacía.
  const int own = own_list();
  for (int i = from + dir; i >= 0 && i < (int)convo.msgs.size(); i += dir) {
    const Message& m = convo.msgs[i];
    if (m.kind == Message::Tracks && (!m.own || (i == own && !m.play.empty()))) return i;
  }
  return -1;
}

int ChatData::shown_list() const {
  if (list_msg >= 0 && list_msg < (int)convo.msgs.size() && convo.msgs[list_msg].kind == Message::Tracks) return list_msg;
  return other_list((int)convo.msgs.size(), -1);
}

int ChatData::playing_list(const std::vector<std::string>& sent) const {
  int best = -1;
  for (int i = (int)convo.msgs.size() - 1; i >= 0; --i) {
    const Message& m = convo.msgs[i];
    if (m.kind != Message::Tracks || m.play.empty() || m.play.size() > sent.size()) continue;
    if (best >= 0 && m.play.size() <= convo.msgs[best].play.size()) continue;
    bool same = true;
    for (size_t k = 0; same && k < m.play.size(); ++k) same = m.play[k].path == sent[k];
    if (same) best = i;
  }
  return best;
}

TextEdit* AppData::field(int zone) {
  switch (zone) {
    case Z_PROMPT: return &prompt;
    case Z_FIELD_FOLDER: return &folder;
    case Z_FIELD_PLAYER: return &player_path;
    case Z_FIELD_OLLAMA: return &ollama_url;
    case Z_FIELD_ROOTS: return &roots;
    case Z_FIELD_NVKEY: return &nvidia_key;
    case Z_FIELD_NVADD: return &nvidia_add;
    case Z_FIELD_DSKEY: return &deepseek_key;
    case Z_FIELD_DSADD: return &deepseek_add;
    case Z_FIELD_GOKEY: return &google_key;
    case Z_FIELD_GOADD: return &google_add;
    case Z_FIELD_OAKEY: return &openai_key;
    case Z_FIELD_OAADD: return &openai_add;
    case Z_FIELD_ORKEY: return &openrouter_key;
    case Z_FIELD_ORADD: return &openrouter_add;
    case Z_FIELD_NDURL: return &navidrome_url;
    case Z_FIELD_NDKEY: return &navidrome_key;
    case Z_FIELD_SERIAL: return &serial;
    case Z_FIELD_LY_SIZE: return &lyrics_size_f;
    case Z_FIELD_LY_W: return &lyrics_w_f;
    case Z_FIELD_LY_H: return &lyrics_h_f;
    case Z_FIELD_CHAT: return &chat_title;
  }
  return nullptr;
}

int ModelPicker::count() const {
  int n = 0;
  for (const ModelGroup& g : groups) n += (int)g.items.size();
  return n;
}

const ModelItem* ModelPicker::item(int flat) const {
  for (const ModelGroup& g : groups) {
    if (flat < (int)g.items.size()) return flat >= 0 ? &g.items[flat] : nullptr;
    flat -= (int)g.items.size();
  }
  return nullptr;
}

Rect lyrics_rect(const Rect& wa, int pos, int w, int h) {
  const int m = 24;
  w = std::max(1, std::min(w, wa.w - 2 * m));
  h = std::max(1, std::min(h, wa.h - 2 * m));
  Rect r{wa.x + (wa.w - w) / 2, wa.y + (wa.h - h) / 2, w, h};
  if (pos == 0) r.x = wa.x + m;
  else if (pos == 1) r.y = wa.y + m;
  else if (pos == 2) r.x = wa.right() - w - m;
  else r.y = wa.bottom() - h - m;
  return r;
}
