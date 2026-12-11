#include "ui/ui.h"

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
  bool ok = dm_12.load(ttf("DMSans-12-400.ttf")) && dm_12_medium.load(ttf("DMSans-12-500.ttf")) &&
            dm_12_bold.load(ttf("DMSans-12-700.ttf")) &&
            dm_14.load(ttf("DMSans-14-400.ttf")) && dm_14_bold.load(ttf("DMSans-14-700.ttf")) &&
            dm_16.load(ttf("DMSans-16-400.ttf")) && dm_16_bold.load(ttf("DMSans-16-700.ttf")) &&
            dm_18_bold.load(ttf("DMSans-18-700.ttf")) && mono.load(ttf("SpaceMono-Regular.ttf")) &&
            mono_bold.load(ttf("SpaceMono-Bold.ttf")) && icons.load(ttf("icons.ttf")) &&
            icons_600.load(ttf("icons-600.ttf")) && icons_700.load(ttf("icons-700.ttf"));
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
  mono_sm_bold = {&mono_bold, 11, 16};  // los títulos de los proveedores en ajustes
  mono_md = {&mono, 13, 18};
  icon_14 = {&icons, 14, 14};
  icon_12 = {&icons, 12, 12};
  icon_15 = {&icons, 15, 15};
  icon_15_semibold = {&icons_600, 15, 15};
  icon_14_bold = {&icons_700, 14, 14};

  cover42 = image_placeholder_cover(42);
  return true;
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
