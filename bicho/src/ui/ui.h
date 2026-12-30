#pragma once
#include <string>
#include <vector>

#include "gui/canvas.h"
#include "ui/conversation.h"
#include "gui/font.h"
#include "gui/text.h"
#include "gui/textedit.h"
#include "gui/theme.h"
#include "gui/widgets.h"
#include "ui/palette.h"

enum class Screen { Chat, Scan, Settings, License, Restore };  // License: la prueba terminó y no hay serial; Restore: algo se rompió y hay un backup

// Zonas clickeables del último cuadro dibujado.
enum ZoneId {
  Z_NONE = 0,
  Z_NEW_CHAT,
  Z_SCAN = 100,
  Z_SETTINGS,
  Z_PLAY,
  Z_PAUSE,
  Z_PREV,          // ⏮ en la tarjeta de lo que suena
  Z_NEXT,          // ⏭
  Z_VOL_ICON,      // el parlante: silenciar / volver
  Z_VOLUME,        // la barra de volumen (clic o arrastrar)
  Z_LINK,          // texto clickeable genérico
  Z_SCAN_STATUS,   // en un chat vacío, "etiquetarlas en escanear →"
  Z_OLLAMA_CHECK,  // "✓ conectado ⟳" en ajustes: probar de nuevo
  Z_ND_CHECK,      // lo mismo para navidrome (vuelve a bajar el catálogo)
  Z_MODEL_PICK,    // "qwen3 4B ⌄" al lado del prompt
  Z_MODEL_MENU,    // el menú desplegado (fondo: los clics no pasan a lo de abajo)
  Z_SETTINGS_VIEW, // el contenido de ajustes (rueda)
  Z_SCAN_GO,       // "✓ escaneado ⟳" a la derecha del folder: escanear (de nuevo)
  Z_TAG_GO,        // el botón "etiquetar" en la sección de las bandas: las que faltan, ya
  Z_TAG_MODEL,     // la pastilla del modelo para etiquetar (abre el mismo menú que el del chat)
  Z_TAG_AGAIN,     // "⚠ re-etiquetar todo" (abajo, aparte): abre la pregunta
  Z_TAG_AGAIN_NO,  // "cancelar"
  Z_TAG_AGAIN_YES, // "sí, re-etiquetar": borra lo que decidió el LLM
  Z_ND_SCAN,       // "✓ escaneado ⟳" a la derecha de navidrome: bajar el catálogo
  Z_ND_OFF,        // la × de navidrome en ajustes: se desconecta y se van sus discos
  Z_SEND,          // el botón amarillo de mandar, al lado del campo del chat
  Z_CHAT_MENU,     // el menú ⋮ de un chat (fondo: los clics no pasan a lo de abajo)
  Z_MIC,           // el micrófono, al lado de mandar: grabar / cortar
  Z_STT_CANCEL,    // la ✕ del globo mientras pasa a texto
  Z_BRAIN_CANCEL,  // la ✕ al lado del bicho bailando: corta la respuesta
  Z_HINT_BAND,     // Z_HINT_BAND + i: la banda i de "en tu colección:", abajo del campo del chat (su panel)
  Z_HINT_BAND_LAST = Z_HINT_BAND + 2,
  Z_WIDGET_OPEN,   // en el widget del escritorio: el bicho, abre la ventana grande
  Z_TAB_NOW,       // la columna: la pestaña "sonando"
  Z_TAB_CHATS,     // y la de los chats
  Z_LIST_PREV,     // ‹ › en la lista de la columna: las otras que armó el bicho en este chat
  Z_LIST_NEXT,
  Z_LIST_VIEW,     // los temas de esa lista (fondo: la rueda los mueve)
  Z_SEEK,          // la barra de avance del tema (clic o arrastrar)
  Z_WIN_MIN,       // los botones de la ventana, cuando la barra de título es nuestra (Windows 10 y 11)
  Z_WIN_MAX,
  Z_WIN_CLOSE,
  Z_SERIAL_GO,     // "activar": el serial pegado (en ajustes y en la pantalla del serial)
  Z_BUY,           // "comprar en itch.io"
  Z_RESTORE_YES,   // al abrir, con bicho.db o bicho.ini roto: "restaurar" el backup
  Z_RESTORE_NO,    // "no, seguir así"
  Z_LYRICS_PREVIEW, // ajustes: la letra de muestra en el escritorio (y otra vez: se saca)
  Z_CONVO = 300,   // la conversación (selección, links, rueda)
  Z_PROMPT,        // campos editables: Z_PROMPT .. Z_FIELD_LAST
  Z_FIELD_FOLDER,
  Z_FIELD_PLAYER,
  Z_FIELD_OLLAMA,
  Z_FIELD_ROOTS,
  Z_FIELD_NVKEY,
  Z_FIELD_NVADD,   // "+ escribir nombre del modelo y enter..."
  Z_FIELD_DSKEY,
  Z_FIELD_DSADD,   // lo mismo para DeepSeek
  Z_FIELD_GOKEY,
  Z_FIELD_GOADD,   // y para Google
  Z_FIELD_OAKEY,
  Z_FIELD_OAADD,   // y para OpenAI
  Z_FIELD_ORKEY,
  Z_FIELD_ORADD,   // y para OpenRouter
  Z_FIELD_NDURL,   // navidrome: la URL del servidor
  Z_FIELD_NDKEY,   // y su clave de API
  Z_FIELD_SERIAL,  // el serial (ajustes y la pantalla del serial)
  Z_FIELD_LY_SIZE, // la letra del escritorio: el tamaño de la letra
  Z_FIELD_LY_W,    // el ancho de la caja
  Z_FIELD_LY_H,    // y el alto
  Z_FIELD_CHAT,    // el nombre de un chat, mientras se lo renombra en la columna
  Z_FIELD_LAST = Z_FIELD_CHAT,
  Z_MODES = 400,         // Z_MODES + 10 * grupo + opción  (hasta 20 grupos)
  Z_NV_DEL = 600,        // Z_NV_DEL + i: la × del modelo i de NVIDIA
  Z_DS_DEL = 660,        // Z_DS_DEL + i: la × del modelo i de DeepSeek
  Z_GO_DEL = 680,        // Z_GO_DEL + i: la × del modelo i de Google
  Z_OA_DEL = 700,        // Z_OA_DEL + i: la × del modelo i de OpenAI
  Z_OR_DEL = 720,        // Z_OR_DEL + i: la × del modelo i de OpenRouter
  Z_MODEL_OPT = 740,     // Z_MODEL_OPT + i: opción i del menú de modelos (índice plano)
  Z_VOICE = 690000,      // Z_VOICE + VOICE_ACTIONS * i + acción: el modelo i de voz a texto (ajustes)
  Z_TRACK_MODES = 1000,  // Z_TRACK_MODES + 2 * mensaje + opción (reemplazar / encolar)
  Z_BAND_PANEL = 700000,  // el panel de una banda (fondo: los clics no pasan a lo de abajo; rueda)
  Z_BAND_CLOSE,
  Z_BAND_PLAY,           // "poner todo"
  Z_BAND_WIKI,           // "leer en wikipedia"
  Z_BAND_ALBUM = 700100, // Z_BAND_ALBUM + i: disco i de la banda (clic = su panel)
  Z_BAND_ALBUM_PLAY = 720000,  // Z_BAND_ALBUM_PLAY + i: el ▶ de ese disco (suena)
  Z_ALBUM_PANEL = 750000,      // el panel de un disco
  Z_ALBUM_CLOSE,
  Z_ALBUM_PLAY,                // "poner disco"
  Z_ALBUM_QUEUE,               // "encolar"
  Z_ALBUM_FOLDER,              // "abrir carpeta"
  Z_ALBUM_WIKI,                // "leer en wikipedia"
  Z_ALBUM_BAND,                // el artista: su panel
  Z_ALBUM_TRACK = 750100,      // Z_ALBUM_TRACK + i: suena el disco desde el tema i
  Z_CHAT_LIST = 850000,  // la lista de chats de la columna (fondo: la rueda la mueve)
  Z_CHAT_ROW,            // Z_CHAT_ROW + i: chat i de la columna
  Z_CHAT_ACT = 900000,   // Z_CHAT_ACT + CHAT_ACTIONS * chat + acción (fijar / renombrar / borrar / sí, borrar)
  Z_MSG_ACT = 1000000,   // Z_MSG_ACT + FOOT_ACTIONS * mensaje + acción (copiar / editar / borrar)
  Z_LIST_SHOW = 400000000,   // Z_LIST_SHOW + mensaje: "5 temas · 18:24" en la respuesta: esa lista, a la columna
  Z_TRACK_PLAY = 500000000,  // Z_TRACK_PLAY + 10000 * mensaje + tema: ese tema en la lista de la columna
};

// Lo que se puede hacer con un modelo de voz a texto (Z_VOICE).
enum VoiceAction { VOICE_GET, VOICE_USE, VOICE_DEL, VOICE_CANCEL, VOICE_ACTIONS };

enum ModeGroup { MG_SCAN, MG_PLAYER, MG_SOURCE, MG_AUTOSTART, MG_LANG, MG_VOICE_LANG, MG_MIC_BUTTON, MG_MIC_SEND, MG_MIC_HOLD, MG_WIDGET, MG_WIDGET_ORIENT, MG_VOICE_ENGINE, MG_KEEP_ALIVE, MG_START_MIN, MG_WAVE, MG_LYRICS, MG_LYRICS_POS };

// Lo que se puede hacer con un chat de la columna (Z_CHAT_ACT).
enum ChatAction { CHAT_PIN, CHAT_RENAME, CHAT_DELETE, CHAT_DELETE_NO, CHAT_DELETE_YES, CHAT_MENU, CHAT_ACTIONS };

inline bool is_field_zone(int z) { return z >= Z_PROMPT && z <= Z_FIELD_LAST; }

// Lo que muestra la pantalla de escanear (lo arma la ventana a partir del escáner).
struct ScanLine {
  enum Kind { Ok, Err, Busy } kind = Ok;
  std::string text;
};
struct ScanView {
  bool scanning = false;        // a la derecha del folder: "escaneando…", o "✓ escaneado ⟳" / "escanear ⟳"
  std::string folder_path;      // la carpeta de la música (se elige en ajustes); vacío = ninguna todavía
  std::string nd_url;           // navidrome (se cambia en ajustes); vacío = no configurado
  bool nd_scanning = false, nd_indexed = false;
  std::string tag_label;        // la pastilla del modelo para etiquetar: "qwen3 4B"
  bool indexed = false;         // hay algo en el índice
  // Sección 1: los archivos.
  std::string title;  // "escaneando archivos"; vacío = t("scan.files")
  float progress = 0;           // 0..1
  std::string counters;         // "1.842 / 3.412 carpetas · 28.410 temas · 612 .nfo"
  bool counters_error = false;  // el texto de arriba es un error (color Error)
  std::string percent;          // "54%"
  std::string current;          // archivo que se está leyendo
  std::vector<ScanLine> log;
  std::string bar;              // "escaneando… 54%" en la columna, en lugar de "escanear"; vacío si no escanea
  // Sección 2: la info de las bandas (Discogs y el LLM, al terminar el escaneo). Vacía = no se muestra.
  std::string band_title;       // "buscando info de las bandas"
  float band_progress = 0;
  std::string band_percent, band_counters, band_current;  // "54%", "1.204 / 2.230 bandas · wikidata", "... Nasum"
  bool band_error = false;      // band_counters es un error
  // A la derecha del título, sin nada corriendo: "etiquetar ⟳" si falta alguna, "✓ etiquetado" si no.
  bool band_busy = false, band_pending = false;
  bool retag_confirm = false;    // abierta la pregunta "¿borrar los N tags y empezar de cero?"
  int retag_tags = 0;            // las bandas etiquetadas (lo que se borraría); 0 = no se ofrece
  // La última pasada con el LLM (debajo de "etiquetar"); tag_model vacío = ninguna todavía.
  std::string tag_model;
  int64_t tag_time = 0;
  double tag_ms = 0, tag_gen_ms = 0;
  int tag_in = 0, tag_out = 0;
};

// Lo que suena, para la tarjeta de la columna y el widget.
struct NowView {
  std::string title;   // "Artista — Tema", como dicen los tags; vacío = nada sonando
  std::string track, artist;  // lo mismo, separado
  std::string format;  // "FLAC · 942 kbps" (lo que se sepa)
  std::string time;    // "02:14"
  std::string length;  // "03:38": lo que dura el tema (vacío = no se sabe)
  float progress = -1; // 0..1 del tema; -1 = no se sabe
  bool seekable = false;  // se puede adelantar (un tema por la red, no)
  float seek = -1;        // arrastrando la barra de avance (o recién soltada): dónde quedó, 0..1
  std::string seek_time;  // y qué minuto es
  std::string file;    // el archivo que suena (se resalta en las listas del chat)
  Image cover;         // 42x42 (el CD del widget), o vacía si el disco no tiene tapa
  Image cover64;       // la misma, en la tarjeta de la columna
  bool playing = false;  // el CD del widget gira solo mientras suena
  float angle = 0;       // giro del CD, en radianes
  int volume = -1;       // 0..100 del reproductor; -1 = no se sabe (la barra queda apagada)
  double marquee_ms = 0;  // cuánto hace que suena este título: si no entra, se desplaza como un carrusel
};

enum SettingsSection { SS_PLAYER, SS_LLM, SS_ROOTS, SS_AUTOSTART, SS_LANG, SS_VOICE, SS_WIDGET, SS_SERIAL, SS_LYRICS, SS_COUNT };

// El selector de modelo al lado del prompt: grupos (OLLAMA, NVIDIA, DEEPSEEK) como un <optgroup>.
struct ModelItem {
  std::string choice;      // "ollama:qwen3-4b:latest"; vacío = renglón informativo (no se elige)
  std::string name, size;  // "qwen3", "4B"
};
struct ModelGroup {
  std::string title;       // "ollama"
  std::vector<ModelItem> items;
};
struct ModelPicker {
  std::vector<ModelGroup> groups;
  std::string choice;      // el elegido
  std::string label;       // lo que dice el botón: "qwen3 4B"
  std::string warn;        // sobre el prompt si el modelo es chico: "modelo chico: …"
  std::string tag_choice;  // el elegido para etiquetar las bandas
  bool open = false;
  bool for_tag = false;    // abierto desde la pantalla de escanear: se elige el de etiquetar
  int hot = -1;            // opción resaltada (índice plano entre todas las opciones)
  float scroll = 0;        // si el menú no entra arriba del prompt
  bool follow = false;     // en el próximo cuadro, scroll hasta que se vea la opción resaltada
  int count() const;
  const ModelItem* item(int flat) const;
};

// Estado de la prueba de conexión con Ollama, para "✓ conectado ⟳".
enum class Probe { None, Checking, Ok, Error };

struct ChatData {
  int64_t id = 0;        // fila en chats (0 = todavía no se guardó)
  int uid = 0;           // identificador mientras la ventana está abierta
  bool loaded = true;    // los mensajes se leen de la base al abrirlo
  bool pinned = false;   // fijado arriba de la lista
  std::string title;
  Conversation convo;
  int list_msg = -1;     // la lista que muestra la columna (índice en convo.msgs); -1 = la última
  // La que se muestra ahora (-1: este chat no tiene ninguna), y la anterior (dir -1) o siguiente (1) a `from`.
  int shown_list() const;
  int other_list(int from, int dir) const;
  // La lista que tiene el reproductor (`sent`: lo último que se le mandó; lo encolado va al final); -1: ninguna de este chat.
  int playing_list(const std::vector<std::string>& sent) const;
  int own_list() const;  // la lista que arma el usuario: la última versión (-1: no armó ninguna)
};

// El panel de una banda, desde la derecha (clic en el link de una banda).
struct BandPanel {
  bool open = false;
  std::string name, genres, country, notes;  // genres: "grindcore; death metal"
  bool locked = false;  // corregida por el usuario (el etiquetado no la toca)
  Image photo_src;  // la foto de Wikipedia, entera
  Image photo;      // achicada al ancho del panel (se rehace si cambia)
  enum Wiki { WikiNone, WikiLoading, WikiOk, WikiMissing, WikiError } wiki = WikiNone;
  std::string wiki_title, wiki_text, wiki_error;
  struct Album {
    int64_t id = 0;
    int year = 0;
    std::string title;
    int tracks = 0;
  };
  std::vector<Album> albums;                        // sus discos en la colección
  int loose_tracks = 0;                             // temas suyos en compilados
  std::vector<std::pair<int, std::string>> missing; // (año, título): en Discogs y no en la colección
  float scroll = 0, content_h = 0, view_h = 0;
};

// El panel de un disco, desde la derecha (clic en el link de un disco o en el panel de su banda).
struct AlbumPanel {
  bool open = false;
  int64_t id = 0;
  std::string title, artist, facts;  // facts: "2003 · Metal · Warner · FLAC · 12 temas · 48 min"
  std::string discogs;               // "Rock · Nu Metal, Alternative Rock" del lanzamiento en Discogs
  bool remote = false;               // de un servidor (Navidrome): sin "abrir carpeta"
  Image cover;
  BandPanel::Wiki wiki = BandPanel::WikiNone;
  std::string wiki_title, wiki_text, wiki_error;
  struct Track {
    std::string num, title, artist, time;  // artist: solo si no es el del disco (compilados)
  };
  std::vector<Track> tracks;
  float scroll = 0, content_h = 0, view_h = 0;
};

// Lo que el usuario ve y edita: chats, campos y opciones. En la fase 2 se llena con datos de
// muestra (demo.cpp); más adelante sale de la base de datos y del LLM.
constexpr int kTitleH = 32;  // la franja de arriba del chat con los botones de la ventana

struct AppData {
  int title_h = 0;          // kTitleH si la barra de título es nuestra; 0 si la pone el sistema
  bool maximized = false;   // el botón del medio: maximizar o restaurar
  std::vector<ChatData> chats;
  TextEdit prompt, folder, player_path, ollama_url, roots, chat_title;
  TextEdit nvidia_key, nvidia_add, deepseek_key, deepseek_add, google_key, google_add, openai_key, openai_add,
      openrouter_key, openrouter_add, navidrome_url, navidrome_key, serial;
  int renaming = -1;        // el chat que se está renombrando en la columna (-1: ninguno)
  int confirm_delete = -1;  // el chat que pide "¿borrar? sí / no"
  int chat_menu = -1;       // el chat con el menú ⋮ abierto (fijar / renombrar / borrar)
  std::string prompt_note;  // arriba a la derecha del prompt: "editando el pedido · esc cancela"
  // Abajo del campo del chat, mientras se escribe: las bandas de la colección que empiezan con la última
  // palabra ("en tu colección: Slayer (7 discos)"). hint_on: se muestra (solo si hay alguna).
  struct HintBand {
    std::string name;
    int albums = 0;
  };
  std::vector<HintBand> hint_bands;
  bool hint_on = false;
  int scan_mode = 1, player = 0, source = 0;
  int autostart = 0;  // 1: arranca al prender la compu
  int keep_alive = 0;  // 1: reusar la conexión al LLM entre pedidos
  int start_minimized = 0;  // 1: la ventana abre minimizada
  int wave = 1;             // el avance del tema: 0 = barra lisa, 1 = barritas
  int language = 0;   // índice en i18n_languages()
  std::vector<std::string> nvidia_models;  // la lista de ajustes, con su ×
  std::vector<std::string> deepseek_models;
  std::vector<std::string> google_models;
  std::vector<std::string> openai_models;
  std::vector<std::string> openrouter_models;
  // El serial: "prueba: quedan 9 días" o "✓ registrado · n.º 12" (a la derecha, en ajustes); buy: hay dónde comprar.
  std::string serial_status;
  bool serial_ok = false, buy = false;
  // La versión "friends & family" (para regalar antes de vender): sin serial, vence sola en una fecha.
  // ff_until: "2027-01-17"; vacío en la versión normal. Con eso va la marca de agua en todas las pantallas.
  std::string ff_until;
  // Screen::Restore: lo roto ("bicho.db", "bicho.db y bicho.ini") y de cuándo es el backup.
  std::string restore_files, restore_date;
  std::string navidrome_status;            // a la derecha de "navidrome": "conectado · 1238 discos" o el error
  Probe navidrome = Probe::None;           // Checking: bajando el catálogo; Ok: contestó la última vez
  Probe ollama = Probe::None;
  ModelPicker models;
  BandPanel band;
  AlbumPanel album;  // abierto uno de los dos paneles a la vez
  float settings_scroll = 0;               // ajustes no entra en 800x600
  float settings_h = 0;                    // el largo de ajustes, medido al dibujar (para el scroll)
  int side_tab = 0;                        // la columna: 0 = sonando, 1 = chats
  std::vector<std::string> sent;           // lo último que se le mandó al reproductor (los paths, en orden)
  std::string player_name;                 // "Winamp"
  float list_scroll = 0;                   // los temas de la lista de la columna, cuando no entran
  bool list_reveal = false;                // que quede a la vista el que suena (si está en esa lista)
  float chats_scroll = 0;                  // la lista de chats de la columna, cuando no entran
  int chats_reveal = -1;                   // un chat que tiene que quedar a la vista (el nuevo)
  std::string version;                     // arriba a la derecha de ajustes: "bicho 23 (2026-12-10 14:05 UTC)" (vacío en el demo)
  ScanView scan;
  NowView now;
  std::string settings_err[SS_COUNT];  // aviso corto al lado del título de cada sección de ajustes
  struct FieldSpot { int zone; Rect r; };
  std::vector<FieldSpot> settings_fields;  // every settings text field as drawn, also the ones scrolled out (for Tab)
  int settings_saved = -1;             // section just saved: "saved" for a moment
  std::string roots_confirm;           // "¿sacar D:lac_under del índice? enter / esc"
  // Voz a texto: los modelos en ajustes, y el micrófono del chat.
  struct VoiceRow {
    std::string name, size, desc, status;  // status: "45%" mientras se baja
    bool recommended = false, ready = false, selected = false, downloading = false;
  };
  std::vector<VoiceRow> voice;
  enum class MicState { Off, Recording, Transcribing } mic = MicState::Off;
  bool mic_ok = true;  // hay micrófono: si no, ni el botón del chat ni el del widget, y la voz de ajustes lo dice
  float mic_level = 0;  // 0..1 mientras graba
  double mic_ms = 0;    // cuánto hace que pasa a texto (los tres puntitos titilan)
  bool stt_bubble = false;  // pasando a texto con el globo en el chat (los puntitos y la ✕ van ahí)
  int voice_lang = 0;   // en qué idioma se habla: 0 = automático (más lento), i = i18n_languages()[i - 1]
  int mic_button = 0;   // el botón del mouse para hablar: 0 ninguno, 1 atrás, 2 adelante, 3 ruedita
  int voice_engine = 0;  // 0: whisper en esta máquina, 1: Google (Gemini)
  bool voice_google_ok = true;
  bool voice_local_ok = true;  // false: Windows de 32 bits, sin whisper (ni la elección ni los modelos)
  int untagged_bands = 0;  // bandas sin etiquetar: un chat vacío avisa que etiquetadas contesta mejor  // hay api key de google (si no, "google" va grisado)
  int mic_send = 0;     // 1: lo dicho con ese botón se manda solo
  int mic_hold = 0;     // 1: el micrófono del chat graba mientras está apretado; 0: un clic graba, otro corta
  // El widget del escritorio.
  int widget = 0;          // 0 no, 1 al fondo, 2 arriba de todo
  int widget_vertical = 0; // 1: parado (60 x 540)
  double mic_rec_ms = 0;   // cuánto hace que graba (el widget muestra los segundos)
  bool thinking = false;   // el bicho está contestando (el widget baila)
  double think_ms = 0;
  std::string widget_note; // lo que contestó, unos segundos en el widget (si no puso música)
  // La letra del tema en el escritorio (y su vista previa en ajustes).
  int lyrics = 0;          // 1: se muestra
  int lyrics_pos = 3;      // 0 izquierda, 1 arriba, 2 derecha, 3 abajo
  int lyrics_size = 32, lyrics_w = 900, lyrics_h = 160;
  TextEdit lyrics_size_f, lyrics_w_f, lyrics_h_f;
  Rect screen{0, 0, 1920, 1080};  // el área de trabajo de la pantalla (para la vista previa)
  std::vector<std::string> lyric_lines;  // la letra del tema que suena (vacía: no hay)
  int lyric_now = -1;      // la línea que se canta (-1: todavía ninguna)
  bool lyrics_preview = false;  // la caja en el escritorio desde ajustes, aunque no suene nada
  std::string lyrics_status;  // en ajustes, abajo de la vista previa: de dónde salió, o que no hay

  TextEdit* field(int zone);
};

// Estado de la ventana que afecta cómo se dibuja.
struct UiState {
  Screen screen = Screen::Chat;
  int hover = Z_NONE;     // zona bajo el mouse
  int active_chat = 0;
  int focus = Z_PROMPT;   // campo con el teclado, o Z_CONVO, o Z_NONE
  bool caret_on = true;   // parpadeo
};

// Fuentes, estilos, imágenes y zonas. Se crea una vez por ventana.
class Ui {
 public:
  bool init();

  const Theme& theme(const UiState&) const { return theme_bicho(); }

  // Dibuja la ventana entera en `cv` según `s` y recalcula las zonas.
  void draw(Canvas& cv, const UiState& s, AppData& data);
  // El título de lo que suena, cuando no entra y va pasando (vacío = está quieto): se puede redibujar
  // solo eso, sobre lo que ya está dibujado.
  const Rect& marquee_rect() const { return marquee_; }
  void draw_marquee(Canvas& cv, const UiState& s, AppData& data);
  // What moves on its own in the last frame (the dancing bicho and its dots, the busy bubble, the mic button
  // while it records or transcribes); empty = nothing. Redrawing only that, clipped, saves a whole-window
  // repaint 30 times a second: on a 98 at 16 or 256 colors it is what makes the difference.
  const Rect& anim_rect() const { return anim_; }
  void add_anim(const Rect& r);
  // El widget del escritorio, entero (w x h), con sus propias zonas. `hover`: la zona bajo el mouse.
  void draw_widget(Canvas& cv, int hover, AppData& data);
  // La letra del escritorio en `box` (las líneas de data.lyric_lines, o las de muestra si no hay), con todo
  // multiplicado por `scale` (1 en el overlay; menos en la vista previa de ajustes).
  void draw_lyrics(Canvas& cv, const Rect& box, AppData& data, float scale);
  int widget_hit(int x, int y) const { return widget_zones_.hit(x, y); }
  const Zone* widget_zone(int id) const { return widget_zones_.find(id); }
  static constexpr int kWidgetW = 540, kWidgetH = 60;
  static constexpr int kWidgetVW = 60, kWidgetVH = 540;  // parado

  // Zona en (x, y) del último cuadro, o Z_NONE.
  int hit(int x, int y) const { return zones_.hit(x, y); }
  const Zone* zone(int id) const { return zones_.find(id); }
  const std::vector<Zone>& zones() const { return zones_.all(); }


  // Nunito (400, 600 y 800: una instancia por peso) e IBM Plex Mono (400 y 500).
  Font sans, sans_600, sans_800, mono, mono_medium, icons, icons_600, icons_700;
  TextStyle title_lg, body_lg, body_lg_bold, body_md, body_md_bold, body_md_medium, body_sm, body_sm_medium, body_sm_bold, mono_sm, mono_sm_bold, mono_md, label_md,
      icon_14, icon_12, icon_15,
      icon_15_semibold,  // botones de la barra (text-title-md: peso 600)
      icon_14_bold;      // "+" de "nuevo chat" (font-bold)
  Image cover42;  // tapa de mentira (demo)
  Image no_cover42, no_cover64, no_cover96;  // la de un disco sin tapa (assets/gen/no-cover.jpg, de mockups/not cover.png)
  Image avatar;   // la carita del bicho al lado de las respuestas (32 px)
  std::vector<Image> dance;  // el bicho bailando mientras piensa (32 px; kDanceFps cuadros por segundo)
  static constexpr int kDanceFps = 30;  // same as bicho/mockups/thinking.mp4

  // Usado por las pantallas mientras dibujan.
  void add_zone(const Rect& r, int id) { zones_.add(r, id); }
  Zones zones_;
  Zones widget_zones_;
  Rect marquee_;
  Rect anim_;

 private:
  // El fondo de la ventana (el degradado de abajo y la columna, con su grano): se arma una vez por tamaño.
  void backdrop(Canvas& cv, const Theme& th, const Rect& column, int split = 0, int foot = 0);
  Canvas back_;
  Rect back_col_;  // la columna con la que se armó (sin columna: la pantalla del serial)
  int back_split_ = 0, back_foot_ = 0;  // el alto de la tarjeta de arriba (lo que suena) y de la de abajo (escanear y ajustes); 0 = una sola
};

// Datos de muestra: el chat del mock, uno con formato y links, y uno con 300 mensajes.
void demo_fill(AppData& d, const Ui& ui);
// Estilos de los campos de texto (prompt y ajustes), sin contenido. demo_fill ya lo llama.
void ui_fields_init(AppData& d, const Ui& ui);
void ui_placeholders(AppData& d);

// Dónde va la caja de la letra en el área de trabajo `wa`: centrada en el borde `pos` (0 izquierda, 1 arriba,
// 2 derecha, 3 abajo), a 24 px de él, de w x h (achicada si no entra).
Rect lyrics_rect(const Rect& wa, int pos, int w, int h);
