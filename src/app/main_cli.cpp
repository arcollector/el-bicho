// bicho-cli(.exe): herramientas de consola para desarrollar.
//   bicho-cli --version
//   bicho-cli render-mock chat[0-3]|escanear|ajustes claro|oscuro salida.png [ancho alto]
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "net/https.h"
#include "stb/stb_image_write.h"
#include "ui/markup.h"
#include "ui/ui.h"

#define BICHO_VERSION "0.2.0-fase2"

namespace {

int usage() {
  std::fprintf(stderr,
               "uso:\n"
               "  bicho-cli --version\n"
               "  bicho-cli render-mock chat[0-3]|escanear|ajustes claro|oscuro salida.png [ancho alto]\n"
               "  bicho-cli ping-llm [--ca cacert.pem] [https://... ...]\n"
               "  bicho-cli selftest      (motor de texto, editor, selección)\n"
               "  bicho-cli bench         (chat de 300 mensajes)\n");
  return 2;
}

// Prueba de conexión HTTPS a las APIs de LLM (fase 1, bloqueante en XP).
// Sin clave: alcanza con que el servidor conteste (401 = llegamos y el TLS anduvo).
int ping_llm(int argc, char** argv) {
  std::vector<std::string> urls;
  for (int i = 2; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--ca") && i + 1 < argc) https_set_ca_file(argv[++i]);
    else urls.push_back(argv[i]);
  }
  if (urls.empty())
    urls = {"https://api.openai.com/v1/models", "https://openrouter.ai/api/v1/models",
            "https://api.anthropic.com/v1/models"};
  int fails = 0;
  for (const std::string& u : urls) {
    HttpsResult r = https_request("GET", u, {}, "", 200);
    if (r.ok) {
      std::printf("ok    %-40s HTTP %d  %s  %s\n", u.c_str(), r.status, r.tls_version.c_str(), r.cipher.c_str());
    } else {
      std::printf("FALLA %-40s %s\n", u.c_str(), r.error.c_str());
      ++fails;
    }
  }
  return fails ? 1 : 0;
}

bool write_png(const Canvas& cv, const char* out) {
  int w = cv.width(), h = cv.height();
  std::vector<unsigned char> rgb((size_t)w * h * 3);
  const uint32_t* px = cv.pixels();
  for (size_t i = 0; i < (size_t)w * h; ++i) {
    rgb[i * 3 + 0] = (px[i] >> 16) & 0xFF;
    rgb[i * 3 + 1] = (px[i] >> 8) & 0xFF;
    rgb[i * 3 + 2] = px[i] & 0xFF;
  }
  return stbi_write_png(out, w, h, 3, rgb.data(), w * 3) != 0;
}

double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// --- Autotests del motor de texto ----------------------------------------------------

int g_fails = 0;
void expect(bool ok, const char* what, const std::string& got = {}) {
  if (ok) return;
  ++g_fails;
  std::printf("FALLA %s%s%s\n", what, got.empty() ? "" : " -> ", got.c_str());
}

int selftest() {
  Ui ui;
  if (!ui.init()) return 1;

  // Markup.
  RichText rt;
  MarkupStyles ms{ui.body_md, ui.body_md_bold, ui.mono_md, InkRole::Text2};
  markup_append(rt, "hola **negrita** `mono` [link](bicho:x) {acento|verde} https://a.com/b. fin **sin cerrar", ms);
  expect(rt.text == "hola negrita mono link verde https://a.com/b. fin **sin cerrar", "markup texto", rt.text);
  expect(rt.links.size() == 2 && rt.links[0] == "bicho:x" && rt.links[1] == "https://a.com/b", "markup links");
  expect(rt.run_at(5).style.font == &ui.dm_14_bold, "markup negrita");
  expect(rt.run_at(13).style.font == &ui.mono, "markup mono");
  expect(rt.run_at(18).link == 0 && rt.run_at(18).role == InkRole::Accent, "markup link");
  expect(rt.run_at(23).role == InkRole::Accent && rt.run_at(23).link < 0, "markup color");
  RichText rt2;
  markup_append(rt2, "[x](javascript:alert) a\\*b", ms);
  expect(rt2.text == "[x](javascript:alert) a*b" && rt2.links.empty(), "markup rechaza esquemas raros", rt2.text);

  // Layout: corte por palabras, '\n', palabra larga partida, hit-test.
  RichText p;
  p.append("uno dos tres\ncuatro", ui.body_md);
  RichLayout L = layout_rich(p, ui.body_md, 1000);
  expect(L.lines.size() == 2 && L.lines[1].first == 13, "layout salto de línea");
  float w_uno_dos = text_width(ui.body_md, "uno dos");
  L = layout_rich(p, ui.body_md, w_uno_dos + 2);
  expect(L.lines.size() == 3 && L.lines[1].first == 8, "layout corte por ancho", std::to_string(L.lines.size()));
  expect(L.hit(0, 0) == 0 && L.hit(1000, 0) == 7, "hit fin de línea cortada", std::to_string(L.hit(1000, 0)));
  expect(L.hit(1000, 1000) == p.chars, "hit final");
  RichText lw;
  lw.append("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", ui.body_md);
  L = layout_rich(lw, ui.body_md, 50);
  expect(L.lines.size() > 3, "layout parte palabra larga");
  RichText e;
  L = layout_rich(e, ui.body_md, 100);
  expect(L.lines.size() == 1 && L.height == 21, "layout vacío");

  // Editor.
  TextEdit t;
  t.style = ui.body_lg;
  t.set_width(300);
  for (const char* s = "hola mundo"; *s; ++s) t.input_char((unsigned char)*s);
  expect(t.text() == "hola mundo", "edit tipeo", t.text());
  t.input_char(0xE1);  // á
  t.input_char(0xF1);  // ñ
  expect(t.text() == "hola mundo\xC3\xA1\xC3\xB1", "edit acentos", t.text());
  t.key(KEY_BACKSPACE, 0);
  expect(t.text() == "hola mundo\xC3\xA1", "edit borrar UTF-8", t.text());
  t.key(KEY_LEFT, KMOD_CTRL);
  expect(t.caret() == 5, "edit ctrl+izquierda", std::to_string(t.caret()));
  t.key(KEY_RIGHT, KMOD_CTRL | KMOD_SHIFT);
  expect(t.selected_text() == "mundo\xC3\xA1", "edit seleccionar palabra", t.selected_text());
  t.paste("che\r\nboludo");
  expect(t.text() == "hola che\nboludo", "edit pegar", t.text());
  t.key(KEY_Z, KMOD_CTRL);
  expect(t.text() == "hola mundo\xC3\xA1", "edit deshacer pegar", t.text());
  t.key(KEY_Z, KMOD_CTRL);
  expect(t.text() == "hola mundo\xC3\xA1\xC3\xB1", "edit deshacer borrar", t.text());
  t.key(KEY_Z, KMOD_CTRL);
  expect(t.text() == "hola ", "edit deshacer de a palabra", t.text());
  t.key(KEY_Y, KMOD_CTRL);
  expect(t.text() == "hola mundo\xC3\xA1\xC3\xB1", "edit rehacer", t.text());
  t.key(KEY_ENTER, KMOD_SHIFT);
  t.input_char('x');
  expect(t.line_count() == 2 && t.caret_line() == 1, "edit shift+enter");
  expect(t.key(KEY_ENTER, 0) == EditAction::Submit, "edit enter manda");
  t.key(KEY_UP, 0);
  expect(t.caret_line() == 0, "edit flecha arriba");
  expect(t.key(KEY_UP, 0) == EditAction::HistoryPrev, "edit historial");
  t.mouse_down(5, 5, 2, false);
  expect(t.selected_text() == "hola", "edit doble clic", t.selected_text());
  t.input_char('c');
  t.input_char('h');
  t.input_char('e');
  t.key(KEY_Z, KMOD_CTRL);
  expect(t.text().rfind("hola mundo", 0) == 0 && t.selected_text() == "hola", "edit deshacer sobre selección",
         t.text());

  TextEdit one;
  one.style = ui.mono_sm;
  one.wrap = one.multiline = false;
  one.set_width(50);
  one.set_text("C:\\una\\ruta\\muy\\larga\\que\\no\\entra.exe");
  one.paste("\nx");
  expect(one.text() == "C:\\una\\ruta\\muy\\larga\\que\\no\\entra.exe x", "campo de una línea", one.text());
  expect(one.line_count() == 1, "campo sin corte");

  // Conversación: selección entre mensajes y copia.
  AppData d;
  demo_fill(d, ui);
  Conversation& c = d.chats[0].convo;
  c.layout(ui, 544);
  c.set_view_height(2000);
  c.mouse_down(0, 0, 1, false);
  c.mouse_drag(2000, c.msgs[1].y + 5);
  std::string sel = c.selected_text();
  expect(sel.rfind("Quiero metalcore", 0) == 0 && sel.find("\n\nArm\xC3\xA9 5") != std::string::npos,
         "convo selección entre mensajes", sel);
  c.mouse_down(5, c.msgs[2].y + 5, 3, false);
  expect(c.selected_text() == "01 94 Hours \xE2\x80\x94 As I Lay Dying 03:11\n", "convo triple clic", c.selected_text());
  Conversation& c1 = d.chats[1].convo;
  c1.layout(ui, 544);
  c1.set_view_height(2000);
  bool found = false;
  for (float y = c1.msgs[1].y; y < c1.msgs[1].y + c1.msgs[1].h && !found; y += 3)
    for (float x = 0; x < 544 && !found; x += 3)
      if (c1.link_at(x, y) == "bicho:abrir/D:\\Flac_Under\\Anathema") found = true;
  expect(found, "convo link clickeable");

  std::printf(g_fails ? "%d fallas\n" : "ok\n", g_fails);
  return g_fails ? 1 : 0;
}

// Rendimiento con el chat de 300 mensajes: layout, dibujo con scroll y selección arrastrando.
int bench() {
  Ui ui;
  if (!ui.init()) return 1;
  AppData d;
  demo_fill(d, ui);
  UiState st;
  st.active_chat = 3;
  st.focus = Z_NONE;
  Canvas cv;
  cv.resize(1000, 700);

  Conversation& c = d.chats[3].convo;
  double t0 = now_ms();
  ui.draw(cv, st, d);
  double t_first = now_ms() - t0;

  t0 = now_ms();
  for (int i = 0; i < 20; ++i) {
    c.layout(ui, 400.0f + (i % 2) * 100);  // forzar recalcular todo
  }
  double t_layout = (now_ms() - t0) / 20;

  t0 = now_ms();
  int frames = 60;
  for (int i = 0; i < frames; ++i) {
    c.scroll_by(-1);
    ui.draw(cv, st, d);
  }
  double t_scroll = (now_ms() - t0) / frames;

  c.scroll = 0;
  c.mouse_down(0, 0, 1, false);
  t0 = now_ms();
  for (int i = 0; i < frames; ++i) {
    c.mouse_drag(300, 10.0f * i);
    c.scroll_by(-1);
    ui.draw(cv, st, d);
  }
  double t_sel = (now_ms() - t0) / frames;
  t0 = now_ms();
  c.select_all();
  std::string all = c.selected_text();
  double t_copy = now_ms() - t0;

  std::printf("300 mensajes, %.0f px de alto\n", c.content_height());
  std::printf("  primer cuadro (layout + dibujo): %6.2f ms\n", t_first);
  std::printf("  layout de todo:                  %6.2f ms\n", t_layout);
  std::printf("  cuadro con scroll:               %6.2f ms\n", t_scroll);
  std::printf("  cuadro arrastrando selección:    %6.2f ms\n", t_sel);
  std::printf("  copiar todo (%zu bytes):       %6.2f ms\n", all.size(), t_copy);
  return 0;
}

int render_mock(int argc, char** argv) {
  if (argc < 5) return usage();
  UiState st;
  st.focus = Z_NONE;  // sin caret, como el mock
  std::string screen = argv[2], theme = argv[3];
  if (screen.rfind("chat", 0) == 0) {
    st.screen = Screen::Chat;
    st.active_chat = screen.size() > 4 ? std::atoi(screen.c_str() + 4) : 0;
  } else if (screen == "escanear") st.screen = Screen::Scan;
  else if (screen == "ajustes") st.screen = Screen::Settings;
  else return usage();
  if (theme == "claro") st.dark = false;
  else if (theme == "oscuro") st.dark = true;
  else return usage();
  int w = argc >= 7 ? std::atoi(argv[5]) : 1000;
  int h = argc >= 7 ? std::atoi(argv[6]) : 700;
  const char* out = argv[4];

  Ui ui;
  if (!ui.init()) {
    std::fprintf(stderr, "no pude cargar las fuentes embebidas\n");
    return 1;
  }
  AppData data;
  demo_fill(data, ui);
  Canvas cv;
  cv.resize(w, h);
  ui.draw(cv, st, data);
  if (st.screen == Screen::Chat && st.active_chat == 3) {
    // El chat largo arranca abajo de todo; el layout se hace en el primer cuadro.
    ui.draw(cv, st, data);
  }

  if (!write_png(cv, out)) {
    std::fprintf(stderr, "no pude escribir %s\n", out);
    return 1;
  }
  std::printf("%s (%dx%d)\n", out, w, h);
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return usage();
  if (!std::strcmp(argv[1], "--version")) {
    std::printf("bicho %s\n", BICHO_VERSION);
    return 0;
  }
  if (!std::strcmp(argv[1], "render-mock")) return render_mock(argc, argv);
  if (!std::strcmp(argv[1], "ping-llm")) return ping_llm(argc, argv);
  if (!std::strcmp(argv[1], "selftest")) return selftest();
  if (!std::strcmp(argv[1], "bench")) return bench();
  return usage();
}
