// Los campos de texto de la ventana: estilos y textos de ejemplo (sin contenido).
#include <string>

#include "core/i18n.h"
#include "ui/ui.h"

namespace {

void field(TextEdit& f, const TextStyle& st, const std::string& text, bool prompt = false) {
  f.style = st;
  f.wrap = prompt;
  f.multiline = prompt;
  f.max_lines = 6;
  f.set_text(text);
}

}  // namespace

// Estilos de los campos. Se llama aparte porque necesita los estilos de Ui.
void ui_fields_init(AppData& d, const Ui& ui) {
  field(d.prompt, ui.body_md, "", true);
  field(d.folder, ui.mono_md, "");
  field(d.player_path, ui.mono_sm, "");
  field(d.ollama_url, ui.mono_sm, "");
  d.ollama_url.placeholder = "http://localhost:11434";
  field(d.roots, ui.mono_sm, "");
  field(d.nvidia_key, ui.mono_sm, "");
  d.nvidia_key.placeholder = "nvapi-...";
  field(d.nvidia_add, ui.mono_sm, "");
  field(d.deepseek_key, ui.mono_sm, "");
  d.deepseek_key.placeholder = "sk-...";
  field(d.deepseek_add, ui.mono_sm, "");
  field(d.google_key, ui.mono_sm, "");
  d.google_key.placeholder = "AQ....";
  d.voice_google_ok = false;  // sin api key de google: "google" grisado en voz a texto
  field(d.google_add, ui.mono_sm, "");
  field(d.openai_key, ui.mono_sm, "");
  d.openai_key.placeholder = "sk-...";
  field(d.openai_add, ui.mono_sm, "");
  field(d.openrouter_key, ui.mono_sm, "");
  d.openrouter_key.placeholder = "sk-or-...";
  field(d.openrouter_add, ui.mono_sm, "");
  field(d.navidrome_url, ui.mono_sm, "");
  d.navidrome_url.placeholder = "http://localhost:4533";
  field(d.navidrome_key, ui.mono_sm, "");
  field(d.chat_title, ui.body_sm, "");
  field(d.serial, ui.mono_sm, "");
  d.serial.placeholder = "BICHO-XXXXX-XXXXX-...";
  field(d.lyrics_size_f, ui.mono_sm, "32");
  field(d.lyrics_w_f, ui.mono_sm, "900");
  field(d.lyrics_h_f, ui.mono_sm, "160");
  ui_placeholders(d);
}

// Los textos de ejemplo de los campos que dependen del idioma (se vuelven a poner al cambiarlo).
void ui_placeholders(AppData& d) {
  d.prompt.placeholder = t("prompt.placeholder");
  for (TextEdit* f : {&d.nvidia_add, &d.deepseek_add, &d.google_add, &d.openai_add, &d.openrouter_add})
    f->placeholder = t("settings.add_model");
}

