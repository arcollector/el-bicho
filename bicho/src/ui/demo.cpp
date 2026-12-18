// Datos de muestra para la fase 2 (y para render-mock). Después esto sale de la base y del LLM.
#include <string>

#include "core/i18n.h"
#include "ui/ui.h"

namespace {

Message user(const std::string& t) {
  Message m;
  m.kind = Message::User;
  m.src = t;
  return m;
}

Message bicho(const std::string& t) {
  Message m;
  m.kind = Message::Bicho;
  m.src = t;
  return m;
}

Message tracks(std::vector<std::string> t, int mode = 0) {
  Message m;
  m.kind = Message::Tracks;
  m.tracks = std::move(t);
  m.mode = mode;
  return m;
}

void field(TextEdit& f, const TextStyle& st, const std::string& text, bool prompt = false) {
  f.style = st;
  f.wrap = prompt;
  f.multiline = prompt;
  f.max_lines = 6;
  f.set_text(text);
}

}  // namespace

static void demo_fields(AppData& d, const Ui& ui);

void demo_fill(AppData& d, const Ui& ui) {
  demo_fields(d, ui);
  d.chats.clear();
  d.chats.resize(4);

  // 0: el chat del mock, igual que el HTML.
  d.chats[0].title = "as i lay dying / paredes";
  Conversation& c0 = d.chats[0].convo;
  c0.add(user("Quiero metalcore para romper las paredes, dame los mejores temas de As I Lay Dying."));
  c0.add(bicho("Arm\xC3\xA9 5 cl\xC3\xA1sicos sin intros lentas. No ten\xC3\xA9s The Powerless Rise, "
               "as\xC3\xAD que Parallels qued\xC3\xB3 afuera. Ya los ten\xC3\xA9s en la lista de la izquierda."));
  Message t0 = tracks({"01 94 Hours \xE2\x80\x94 As I Lay Dying 03:11", "02 Confined \xE2\x80\x94 As I Lay Dying 03:12",
                       "03 Through Struggle \xE2\x80\x94 As I Lay Dying 03:58",
                       "04 Nothing Left \xE2\x80\x94 As I Lay Dying 03:43",
                       "05 The Sound of Truth \xE2\x80\x94 As I Lay Dying 04:20"});
  // En el mock la hora es fija (en el programa es "hace 3 minutos"): va entera en meta, sin time.
  t0.play = {{"D:\\Flac_Under\\As I Lay Dying\\01 94 Hours.flac", "As I Lay Dying - 94 Hours", 191},
             {"D:\\Flac_Under\\As I Lay Dying\\02 Confined.flac", "As I Lay Dying - Confined", 192},
             {"D:\\Flac_Under\\As I Lay Dying\\03 Through Struggle.flac", "As I Lay Dying - Through Struggle", 238},
             {"D:\\Flac_Under\\As I Lay Dying\\04 Nothing Left.flac", "As I Lay Dying - Nothing Left", 223},
             {"D:\\Flac_Under\\As I Lay Dying\\05 The Sound of Truth.flac", "As I Lay Dying - The Sound of Truth", 260}};
  const char* names[] = {"94 Hours", "Confined", "Through Struggle", "Nothing Left", "The Sound of Truth"};
  for (size_t i = 0; i < t0.play.size(); ++i) t0.play[i].name = names[i], t0.play[i].artist = "As I Lay Dying";
  t0.meta = "ollama \xC2\xB7 qwen3 4B \xC2\xB7 23:41";
  t0.tokens = 824;
  t0.tokens_in = 15240;
  t0.gen_ms = 17250;
  t0.total_ms = 19400;
  c0.add(t0);
  c0.add(user("Che, alto tema el que est\xC3\xA1 sonando, \xC2\xBF" "de d\xC3\xB3nde son estos forros?"));
  Message b0 = bicho("Icon of Evil: death metal de Wroc\xC5\x82" "aw, Polonia (2011, antes se llamaban Evil). Sacado de tu "
                     "carpeta y del .nfo de Locust Worship. Ten\xC3\xA9s dos discos m\xC3\xA1s de ellos y Vader / "
                     "Decapitated.");
  b0.meta = "nvidia \xC2\xB7 qwen2.5 32B \xC2\xB7 23:44";
  b0.tokens = 212;
  b0.tokens_in = 9870;
  b0.gen_ms = 1630;
  b0.total_ms = 2300;
  c0.add(b0);

  // 1: formato mezclado, links y colores en medio de la frase.
  d.chats[1].title = "d\xC3\xAD" "a de lluvia / katatonia";
  Conversation& c1 = d.chats[1].convo;
  c1.add(user("Algo para un d\xC3\xAD" "a de lluvia, tipo Katatonia pero que no sea Katatonia."));
  c1.add(bicho("Tengo **3 discos** que andan: **Anathema** \xE2\x80\x94 `Alternative 4` (1998), "
               "**Novembers Doom** y {acento|October Tide}. El .nfo de Alternative 4 dice que es la edici\xC3\xB3n "
               "remasterizada; si quer\xC3\xA9s ver la ficha: https://www.metal-archives.com/bands/Anathema/39 "
               "o abr\xC3\xAD [la carpeta](bicho:open/D:\\Flac_Under\\Anathema)."));
  c1.add(tracks({"01 Shroud of Frost \xE2\x80\x94 Anathema 05:31", "02 Lost Control \xE2\x80\x94 Anathema 05:50",
                 "03 Rain Without End \xE2\x80\x94 October Tide 05:12"},
                1));
  c1.add(user("\xC2\xBFY October Tide de d\xC3\xB3nde sale?"));
  c1.add(bicho("Es el proyecto paralelo de **Fred Norrman** y Jonas Renkse (s\xC3\xAD, el de Katatonia: "
               "{error|perd\xC3\xB3n}).\nNo encontr\xC3\xA9 el .nfo de {gris|Rain Without End}, as\xC3\xAD que el "
               "a\xC3\xB1o lo saqu\xC3\xA9 del nombre de la carpeta: `October_Tide-Rain_Without_End-1997-FLAC`."));

  // 2: respuesta con un error de conexión.
  d.chats[2].title = "icon of evil \xE2\x80\x94 origen";
  Conversation& c2 = d.chats[2].convo;
  c2.add(user("\xC2\xBF" "De d\xC3\xB3nde son Icon of Evil?"));
  c2.add(bicho("{error|No pude hablar con el cerebro}: el servidor en `http://192.168.1.40:11434` no contest\xC3\xB3 "
               "en 30 segundos. Fijate en [ajustes](bicho:settings) que la direcci\xC3\xB3n est\xC3\xA9 bien."));

  // 3: 300 mensajes, para medir que la selección y el scroll anden rápido en XP.
  d.chats[3].title = "grind sueco 2006";
  Conversation& c3 = d.chats[3].convo;
  const char* bands[] = {"Nasum", "Rotten Sound", "Gadget", "Coldworker", "Insect Warfare", "Phobia"};
  for (int i = 0; i < 150; ++i) {
    const char* b = bands[i % 6];
    c3.add(user(std::to_string(i + 1) + ". \xC2\xBFQu\xC3\xA9 ten\xC3\xA9s de " + b + " del 2006?"));
    c3.add(bicho("De **" + std::string(b) + "** encontr\xC3\xA9 " + std::to_string(i % 4 + 1) +
                 " discos en `D:\\Flac_Under\\Grind`. El m\xC3\xA1s cercano a 2006 es el que tiene el .nfo con "
                 "fecha de ripeo m\xC3\xA1s vieja; los otros son reediciones. "
                 "Mensaje n\xC3\xBAmero " + std::to_string(2 * i + 2) + " de 300."));
  }
}

// Campos con los valores del mock. Se llama aparte porque necesita los estilos de Ui.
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
  ui_placeholders(d);
}

// Los textos de ejemplo de los campos que dependen del idioma (se vuelven a poner al cambiarlo).
void ui_placeholders(AppData& d) {
  d.prompt.placeholder = t("prompt.placeholder");
  for (TextEdit* f : {&d.nvidia_add, &d.deepseek_add, &d.google_add, &d.openai_add, &d.openrouter_add})
    f->placeholder = t("settings.add_model");
}

static void demo_fields(AppData& d, const Ui& ui) {
  ui_fields_init(d, ui);
  d.folder.set_text("C:\\Musica");
  d.player_path.set_text("C:\\Program Files\\Winamp\\winamp.exe");
  d.ollama_url.set_text("http://192.168.1.40:11434");
  d.ollama = Probe::Ok;
  std::string dots;
  for (int i = 0; i < 24; ++i) dots += "\xE2\x80\xA2";
  d.nvidia_key.set_text("nvapi-" + dots);
  d.nvidia_models = {"qwen/qwen2.5-32b-instruct", "meta/llama-3.3-70b-instruct"};
  d.roots.set_text("C:\\Musica; D:\\Flac_Under");
  d.navidrome_url.set_text("http://192.168.1.50:4533");
  d.navidrome_key.set_text(dots);
  d.navidrome_status = "conectado";
  d.navidrome = Probe::Ok;

  // El selector de modelo del mock.
  ModelPicker& mp = d.models;
  mp.groups = {{"ollama", {{"ollama:qwen3:4b", "qwen3", "4B"}, {"ollama:gemma3:9b", "gemma3", "9B"},
                           {"ollama:llama3.1:8b", "llama3.1", "8B"}}},
               {"nvidia", {{"nvidia:qwen/qwen2.5-32b-instruct", "qwen2.5", "32B"},
                           {"nvidia:meta/llama-3.3-70b-instruct", "llama3.3", "70B"}}},
               {t("models.direct_group"), {{"none", t("foot.direct_search"), ""}}}};
  mp.choice = "ollama:qwen3:4b";
  mp.label = "qwen3 4B";

  // Lo que suena en el mock.
  d.now.title = "Icon of Evil — Locust Worship";
  d.now.track = "Locust Worship";
  d.now.artist = "Icon of Evil";
  d.now.format = "FLAC \xC2\xB7 942 kbps";
  d.now.progress = 0.48f;
  d.now.seekable = true;
  d.now.time = "02:14";
  d.now.length = "04:38";
  d.now.cover = ui.cover42;
  d.now.playing = true;
  d.now.file = "D:\\Flac_Under\\As I Lay Dying\\01 94 Hours.flac";  // se resalta en la lista del chat
  d.now.volume = 70;

  // El escaneo terminado, como en el mock: las dos fuentes sin cambios y las bandas etiquetadas.
  ScanView& s = d.scan;
  s.indexed = true;  // "✓ escaneado" al lado del folder y de navidrome
  s.folder_path = "C:\\Musica";
  s.nd_url = "http://localhost:4533";
  s.nd_indexed = true;
  s.title = "archivos";
  s.progress = 1.0f;
  s.counters = "3.412 carpetas \xC2\xB7 28.410 temas \xC2\xB7 612 .nfo \xC2\xB7 0 errores";
  s.percent = "100%";
  s.log = {{ScanLine::Ok, "ok C:\\Musica \xE2\x80\x94 sin cambios"},
           {ScanLine::Ok, "ok http://localhost:4533 \xE2\x80\x94 sin cambios desde la \xC3\xBAltima vez"}};
  s.band_title = "info de las bandas";
  s.band_progress = 1.0f;
  s.band_counters = "1.949 / 1.949 bandas etiquetadas \xC2\xB7 discogs y el llm";
  s.tag_label = "qwen3 4B";
}
