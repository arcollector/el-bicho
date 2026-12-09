#include "ui/ui.h"

#include <cmath>

#include "assets/assets.h"
#include "ui/image.h"

bool Ui::init() {
  bool ok = dm_12.load(asset_find("DMSans-12-400.ttf")) && dm_12_medium.load(asset_find("DMSans-12-500.ttf")) &&
            dm_12_bold.load(asset_find("DMSans-12-700.ttf")) &&
            dm_14.load(asset_find("DMSans-14-400.ttf")) && dm_14_bold.load(asset_find("DMSans-14-700.ttf")) &&
            dm_16.load(asset_find("DMSans-16-400.ttf")) && dm_16_bold.load(asset_find("DMSans-16-700.ttf")) &&
            dm_18_bold.load(asset_find("DMSans-18-700.ttf")) && mono.load(asset_find("SpaceMono-Regular.ttf")) &&
            mono_bold.load(asset_find("SpaceMono-Bold.ttf")) && icons.load(asset_find("icons.ttf")) &&
            icons_600.load(asset_find("icons-600.ttf")) && icons_700.load(asset_find("icons-700.ttf"));
  if (!ok) return false;

  // Si a Space Mono le falta un carácter, se busca en DM Sans, y al revés.
  mono.set_fallback(&dm_14);
  mono_bold.set_fallback(&dm_14_bold);
  for (Font* f : {&dm_12, &dm_12_medium, &dm_12_bold, &dm_14, &dm_14_bold, &dm_16, &dm_16_bold, &dm_18_bold})
    f->set_fallback(&mono);

  // Tokens del mock (tamaño / interlineado).
  title_lg = {&dm_18_bold, 18, 24};
  body_lg = {&dm_16, 16, 24};
  body_lg_bold = {&dm_16_bold, 16, 24};
  body_md = {&dm_14, 14, 21};
  body_md_bold = {&dm_14_bold, 14, 21};
  body_sm = {&dm_12, 12, 18};
  body_sm_medium = {&dm_12_medium, 12, 18};
  body_sm_bold = {&dm_12_bold, 12, 18};
  mono_sm = {&mono, 11, 16};
  mono_md = {&mono, 13, 18};
  icon_14 = {&icons, 14, 14};
  icon_12 = {&icons, 12, 12};
  icon_15 = {&icons, 15, 15};
  icon_15_semibold = {&icons_600, 15, 15};
  icon_14_bold = {&icons_700, 14, 14};

  cover42 = image_placeholder_cover(42);
  return true;
}

int Ui::hit(int x, int y) const {
  // La última zona agregada está "arriba".
  for (auto it = zones_.rbegin(); it != zones_.rend(); ++it)
    if (it->r.contains(x, y)) return it->id;
  return Z_NONE;
}

const Zone* Ui::zone(int id) const {
  for (auto it = zones_.rbegin(); it != zones_.rend(); ++it)
    if (it->id == id) return &*it;
  return nullptr;
}

float Ui::draw_modes(Canvas& cv, const Theme& th, float x, float baseline, const std::vector<std::string>& items,
                     int active, bool align_right, int hover, int zone_base) {
  const TextStyle& s = mono_sm;
  constexpr float MD = 16;
  float slash = text_width(s, "/");
  std::vector<float> w;
  float total = 0;
  for (size_t i = 0; i < items.size(); ++i) {
    w.push_back(text_width(s, items[i]));
    total += w.back() + (i + 1 < items.size() ? MD + slash + MD : 0);
  }
  float cx = align_right ? x - total : x;
  Ink line{th.line, 1.0f, th.text_lut};
  for (size_t i = 0; i < items.size(); ++i) {
    bool on = (int)i == active;
    bool hot = hover == zone_base + (int)i;
    Color c = on ? th.accent : hot ? th.text : th.text2;
    draw_text(cv, s, cx, baseline, items[i], Ink{c, 1.0f, th.text_lut});
    // underline underline-offset-4: 4 px debajo de la línea base, 1 px de grosor.
    if (on) cv.fill_rect(Rect{(int)std::round(cx), (int)baseline + 4, (int)std::round(w[i]), 1}, th.accent);
    // Zona del alto de la línea (16) más un poco, para que sea fácil de clickear.
    add_zone(Rect{(int)std::floor(cx) - 2, (int)baseline - 13, (int)std::ceil(w[i]) + 4, 20}, zone_base + (int)i);
    cx += w[i];
    if (i + 1 < items.size()) {
      cx += MD;
      draw_text(cv, s, cx, baseline, "/", line);
      cx += slash + MD;
    }
  }
  return total;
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
