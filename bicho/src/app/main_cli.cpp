// bicho-cli(.exe): herramientas de consola para desarrollar.
//   bicho-cli --version
//   bicho-cli render-mock chat[0-3]|chats|selector|voice|thinking|widget|widget-v|scan|settings out.png [width height] [--lang en]
#include <sqlite3.h>
#include <zlib.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <memory>
#include <cstdio>
#include <cstdlib>
#include <atomic>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "core/config.h"
#include "core/i18n.h"
#include "core/version.h"
#include "core/strutil.h"
#include "net/https.h"
#include "net/license.h"
#include "os/fs.h"
#include "scan/db.h"
#include "scan/lyrics.h"
#include "scan/remote.h"
#include "scan/cover.h"
#include "scan/discogs.h"
#include "scan/foldername.h"
#include "scan/nfo.h"
#include "scan/sample.h"
#include "scan/scanner.h"
#include "scan/search.h"
#include "scan/tags.h"
#include "play/dj.h"
#include "play/jellyfin.h"
#include "scan/subsonic.h"
#include "play/player.h"
#include "play/monitor.h"
#include "llm/brain.h"
#include "llm/chats.h"
#include "llm/client.h"
#include "llm/tagger.h"
#include "llm/voice.h"
#include "os/thread.h"
#include "core/json.h"
#include "stb/stb_image_write.h"
#include "ui/markup.h"
#include "ui/ui.h"


namespace {

int usage() {
  std::fprintf(stderr,
               "usage:\n"
               "  bicho-cli --version\n"
               "  bicho-cli voice get <model> | voice <file.wav> [model [lang]]   (speech to text)\n"
               "  bicho-cli jellyfin <url> info | search <text> | play <session> <text> | cmd <session> <Pause|Unpause|NextTrack|...> | volume <session> <0-100>\n"
               "      (user and password in JELLYFIN_USER / JELLYFIN_PASS)\n"
               "  bicho-cli navidrome <url> info | search <text> | play [--mp3] <text> | sync <bicho.db>   (Subsonic API key in NAVIDROME_KEY)\n"
               "  bicho-cli render-mock chat[0-3]|chats|selector|voice|thinking|widget|widget-v|scan|settings|serial out.png [width height] [--lang en]\n"
               "  bicho-cli ping-llm [--ca cacert.pem] [https://... ...]\n"
               "  bicho-cli lyrics <file> | lyrics <artist> <title> [album] [seconds]   (the overlay lyrics)\n"
               "  bicho-cli selftest      (text engine, editor, selection, scanner, i18n...)\n"
               "  bicho-cli bench         (300-message chat)\n"
               "  bicho-cli scan [--db bicho.db] folder...   (no folders: the roots in the ini)\n"
               "  bicho-cli stats [--db bicho.db]\n"
               "  bicho-cli gen-sample folder   (test collection for the scanner)\n"
               "  bicho-cli search [--db bicho.db] request...\n"
               "  bicho-cli play [--db bicho.db] [--player winamp|audacious] [--path exe] [--enqueue] request...\n"
               "  bicho-cli now [--player ...] [--path exe]\n"
               "  bicho-cli cover folder [out.png]\n"
               "  bicho-cli ask [-v] [--db bicho.db] [--host http://... | --key ... [--provider deepseek]] [--model m] [--playing track [--at N]] request...\n"
               "  bicho-cli serial BICHO-...  (is this serial good?)\n"
               "  bicho-cli try [--db bicho.db] [--host ... | --key ...] [--model m] conversations.txt\n"
               "  bicho-cli models [--host http://... | --key ...]\n"
               "  bicho-cli chats [-v] [--db bicho.db]\n"
               "  bicho-cli discogs discogs_YYYYMMDD_masters.xml.gz [--db bicho.db]\n"
               "  bicho-cli tag [-v] [--db bicho.db] [--no-llm] [--host ... | --key ...] [--model m]\n"
               "  bicho-cli bands [--db bicho.db]\n"
               "  bicho-cli fix [--db bicho.db] band [genres=deathcore;metalcore] [country=...] [notes=...]\n"
               "  bicho-cli control play|pause|stop|next|prev|remove <file> [--player ...]\n");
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
      std::printf("FAIL  %-40s %s\n", u.c_str(), r.error.c_str());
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
  std::printf("FAIL %s%s%s\n", what, got.empty() ? "" : " -> ", got.c_str());
}

// --- Autotests del escáner -----------------------------------------------------------

// Un .gz sin comprimir (bloques "stored"), para probar la lectura del volcado sin un compresor.
std::string gzip_stored(const std::string& data) {
  std::string out("\x1f\x8b\x08\x00\x00\x00\x00\x00\x00\xff", 10);
  size_t pos = 0;
  do {
    size_t n = std::min<size_t>(65535, data.size() - pos);
    bool last = pos + n == data.size();
    out += (char)(last ? 1 : 0);
    out += (char)(n & 255);
    out += (char)(n >> 8);
    out += (char)(~n & 255);
    out += (char)((~n >> 8) & 255);
    out.append(data, pos, n);
    pos += n;
  } while (pos < data.size());
  uLong crc = crc32(0L, (const Bytef*)data.data(), (uInt)data.size());
  for (int i = 0; i < 4; ++i) out += (char)((crc >> (8 * i)) & 255);
  for (int i = 0; i < 4; ++i) out += (char)((data.size() >> (8 * i)) & 255);
  return out;
}

std::string guess_str(const AlbumGuess& g) {
  return g.artist + " | " + g.album + " | " + std::to_string(g.year) + " | " + g.source + " | " + g.group;
}

void expect_folder(const char* name, const char* parent, const char* want) {
  std::string got = guess_str(parse_folder_name(name, parent));
  expect(got == want, name, got);
}

const AlbumInfo* find_album(const std::vector<AlbumInfo>& v, const std::string& album) {
  for (const AlbumInfo& a : v)
    if (a.album == album) return &a;
  return nullptr;
}

// Escanea `dir` con un índice en `db` y espera a que termine.
ScanStatus run_scan(const std::string& db, const std::vector<std::string>& paths, std::vector<std::string>& roots) {
  RootPlan plan = plan_roots(paths, roots);
  roots = plan.roots;
  Scanner sc;
  sc.start(db, plan, nullptr);
  sc.wait();
  return sc.snapshot();
}

std::vector<AlbumInfo> load_albums(const std::string& db_path) {
  std::vector<AlbumInfo> out;
  Db db;
  if (!db.open(db_path)) return out;
  sqlite3_stmt* s = nullptr;
  sqlite3_prepare_v2(db.raw(),
                     "SELECT a.id, artist, album, year, source, genre, label, format, has_nfo, rel_path FROM albums a "
                     "ORDER BY rel_path",
                     -1, &s, nullptr);
  while (sqlite3_step(s) == SQLITE_ROW) {
    AlbumInfo a;
    auto col = [&](int i) {
      const unsigned char* t = sqlite3_column_text(s, i);
      return t ? std::string((const char*)t) : std::string();
    };
    int64_t id = sqlite3_column_int64(s, 0);
    a.artist = col(1);
    a.album = col(2);
    a.year = sqlite3_column_int(s, 3);
    a.source = col(4);
    a.genre = col(5);
    a.label = col(6);
    a.format = col(7);
    a.has_nfo = sqlite3_column_int(s, 8) != 0;
    a.rel_path = col(9);
    sqlite3_stmt* t = nullptr;
    sqlite3_prepare_v2(db.raw(), "SELECT title, tracknum, disc, duration_s, artist, rel_path FROM tracks WHERE album_id = ? "
                       "ORDER BY disc, tracknum, rel_path", -1, &t, nullptr);
    sqlite3_bind_int64(t, 1, id);
    while (sqlite3_step(t) == SQLITE_ROW) {
      TrackInfo tr;
      const unsigned char* x = sqlite3_column_text(t, 0);
      tr.title = x ? (const char*)x : "";
      tr.tracknum = sqlite3_column_int(t, 1);
      tr.disc = sqlite3_column_int(t, 2);
      tr.duration_s = sqlite3_column_int(t, 3);
      x = sqlite3_column_text(t, 4);
      tr.artist = x ? (const char*)x : "";
      x = sqlite3_column_text(t, 5);
      tr.rel_path = x ? (const char*)x : "";
      a.tracks.push_back(tr);
    }
    sqlite3_finalize(t);
    out.push_back(a);
  }
  sqlite3_finalize(s);
  return out;
}

void selftest_scan() {
  // Texto.
  {
    // Lyrics3v2: el título extendido reemplaza al ID3v1 cortado en 30 letras; el artista distinto, no.
    FileTags lt;
    lt.title = "Concerto For Sonic Circles (Mi";
    lt.artist = "Lost Treasures";
    apply_lyrics3("LYRICSBEGININD0000200ETT00047Concerto For Sonic Circles (Mixed By Dj Tiesto)EAR00003Otr"
                  "EAL00004Caf\xE9", lt);
    expect(lt.title == "Concerto For Sonic Circles (Mixed By Dj Tiesto)", "lyrics3 title", lt.title);
    expect(lt.artist == "Lost Treasures", "lyrics3 different artist", lt.artist);
    expect(lt.album == "Caf\xC3\xA9", "lyrics3 latin-1", lt.album);
  }
  expect(norm_name("The Screams Of Widow's Son") == "screams of widows son", "norm_name the/apostrophe",
         norm_name("The Screams Of Widow's Son"));
  expect(norm_name("Mot\xC3\xB6rhead") == "motorhead", "norm_name accents", norm_name("Mot\xC3\xB6rhead"));
  expect(norm_name("  S.O.D. - Speak_English ") == "sod speak english", "norm_name punctuation",
         norm_name("  S.O.D. - Speak_English "));
  expect(norm_name("The") == "the", "norm_name only the");
  expect(thousands(3412) == "3.412" && thousands(52118) == "52.118" && thousands(14) == "14", "thousands");
  expect(cp437_to_utf8("\xDB\xB1 Ca\xA4" "a") == "\xE2\x96\x88\xE2\x96\x92 Ca\xC3\xB1" "a", "cp437",
         cp437_to_utf8("\xDB\xB1 Ca\xA4" "a"));
  expect(nfo_decode("Coraz\xF3n y canci\xF3n") == "Coraz\xC3\xB3n y canci\xC3\xB3n", "nfo 1252",
         nfo_decode("Coraz\xF3n y canci\xF3n"));
  std::string dots;
  for (int i = 0; i < 10; ++i) dots += "\xE2\x80\xA2";
  expect(mask_key("nvapi-abcdefwxyz") == "nvapi-" + dots, "key masked entirely", mask_key("nvapi-abcdefwxyz"));
  expect(mask_key("AQ.abc-def") == "AQ." + dots.substr(0, 7 * 3), "google key masked", mask_key("AQ.abc-def"));

  // Nombres de carpeta.
  expect_folder("As_I_Lay_Dying-Shadows_Are_Security-2005-RNS", "Metalcore",
                "As I Lay Dying | Shadows Are Security | 2005 |  | RNS");
  expect_folder("The_Screams_Of_Widows_Son-Perverse_Violence-WEB-2024-ENTiTLE", "",
                "The Screams Of Widows Son | Perverse Violence | 2024 | WEB | ENTiTLE");
  expect_folder("Artist-Album-(CAT123)-WEB-FLAC-2024-GRP", "", "Artist | Album | 2024 | WEB | GRP");
  expect_folder("Icon_Of_Evil-Locust_Worship-2CD-2011-GRP", "", "Icon Of Evil | Locust Worship | 2011 | CD | GRP");
  expect_folder("VA-Grind_Your_Mind-2010-XXX", "", "VA | Grind Your Mind | 2010 |  | XXX");
  expect_folder("Shift (2004)", "Nasum", "Nasum | Shift | 2004 |  | ");
  expect_folder("Nasum - Shift (2004)", "Grind", "Nasum | Shift | 2004 |  | ");
  expect_folder("Nasum - 2004 - Shift", "", "Nasum | Shift | 2004 |  | ");
  expect_folder("2004 - Shift", "Nasum", "Nasum | Shift | 2004 |  | ");
  expect_folder("Shift [FLAC]", "mp3", " | Shift | 0 |  | ");
  expect_folder("Anathema - A Fine Day To Exit [2001] (WEB)", "", "Anathema | A Fine Day To Exit | 2001 | WEB | ");
  expect_folder("nasum-shift-2004-grp", "", "nasum | shift | 2004 |  | grp");
  {
    TrackGuess t = parse_track_name("01-as_i_lay_dying-meaning_in_tragedy");
    expect(t.tracknum == 1 && t.artist == "as i lay dying" && t.title == "meaning in tragedy", "scene track", t.title);
    t = parse_track_name("103 - Tema Largo");
    expect(t.disc == 1 && t.tracknum == 3 && t.title == "Tema Largo", "track 103", t.title);
    t = parse_track_name("07. Fear of the Future");
    expect(t.tracknum == 7 && t.title == "Fear of the Future", "track with a dot", t.title);
    t = parse_track_name("1349 - Riders");
    expect(t.title == "Riders" && t.artist == "", "track with a 4-digit number is not a number", t.title);
  }
  expect(is_disc_subfolder("CD1") && is_disc_subfolder("cd 2") && is_disc_subfolder("Disc_3") &&
             is_disc_subfolder("CD2 - Live") && !is_disc_subfolder("Cdmx") && !is_disc_subfolder("Covers"),
         "CD1/CD2 subfolders");

  // .nfo.
  {
    std::string raw = "\xC9\xCD\xCD\xBB\r\n\xBA  Artist....: Nasum    \xBA\r\n\xBA Genre : Grindcore     Year : 2004 \xBA\r\n"
                      " Label......... Relapse Records\r\n\r\n  1. Particles  1:02\r\n  2. Wrath (0:55)\r\n"
                      "  3) Nasum - Fear of the Future ... 2:11\r\n";
    NfoInfo n = nfo_parse(nfo_decode(raw));
    expect(n.guess.artist == "Nasum" && n.guess.genre == "Grindcore" && n.guess.year == 2004 &&
               n.guess.label == "Relapse Records",
           "nfo fields", guess_str(n.guess) + " / " + n.guess.genre + " / " + n.guess.label);
    expect(n.tracks.size() == 3 && n.tracks[1].title == "Wrath" && n.tracks[1].duration_s == 55 &&
               n.tracks[2].title == "Fear of the Future",
           "nfo tracklist", n.tracks.size() > 2 ? n.tracks[2].title : std::to_string(n.tracks.size()));
  }

  // Navidrome: el link de un tema lleva la clave; lo que se guarda, no.
  {
    remote_set_key("http://h:4533", "k&y");
    std::string link = remote_stream_url(remote_root("http://h:4533"), "AbC9", true);
    expect(link == "http://h:4533/rest/stream.view?apiKey=k%26y&v=1.16.1&c=bicho&id=AbC9&format=mp3&maxBitRate=320",
           "navidrome stream link", link);
    expect(remote_key_of_url(link) == "subsonic:http://h:4533#AbC9", "navidrome link to key", remote_key_of_url(link));
    expect(remote_key_of_url("C:\\Musica\\a.flac").empty(), "a file is not a navidrome link");
    remote_set_key("http://h:4533", "");
  }

  // Raíces.
  {
#ifdef _WIN32
    RootPlan p = plan_roots({"C:\\Musica\\Grind", "D:\\Flac"}, {"C:\\Musica"});
    expect(p.targets.size() == 2 && p.targets[0].root == "C:\\Musica" && p.roots.size() == 2, "existing root");
    p = plan_roots({"c:\\"}, {"C:\\Musica", "D:\\Flac"});
    expect(p.absorbed.size() == 1 && p.roots.size() == 2 && p.roots[1] == "c:\\", "root absorbed");
#else
    RootPlan p = plan_roots({"/m/musica/grind", "/d/flac"}, {"/m/musica"});
    expect(p.targets.size() == 2 && p.targets[0].root == "/m/musica" && p.roots.size() == 2, "existing root");
    p = plan_roots({"/m"}, {"/m/musica", "/d/flac"});
    expect(p.absorbed.size() == 1 && p.roots.size() == 2 && p.roots[1] == "/m", "root absorbed");
#endif
  }

  // Escaneo completo de la colección de muestra.
  std::string base = join_path(temp_dir(), "bicho-test-\xC3\xB1");
  remove_tree(base);
  std::string coll = join_path(base, "colecci\xC3\xB3n"), db = join_path(base, "bicho.db");
  std::string err;
  if (!make_sample_collection(coll, &err)) {
    expect(false, "sample", err);
    return;
  }
  std::vector<std::string> roots;
  ScanStatus s = run_scan(db, {coll}, roots);
  expect(s.phase == ScanStatus::Done, "scan finished", s.error);
  expect(s.folders_total == 6 && s.read == 6, "scan: 6 albums", std::to_string(s.folders_total));
  expect(s.nfos == 1, "scan: 1 .nfo", std::to_string(s.nfos));
  expect(s.errors == 1, "scan: 1 error (the broken one)", std::to_string(s.errors));
  expect(s.tracks == 4 + 3 + 3 + 4 + 3 + 1, "scan: tracks", std::to_string(s.tracks));
  std::vector<AlbumInfo> al = load_albums(db);
  const AlbumInfo* a = find_album(al, "Shadows Are Security");
  expect(a && a->artist == "As I Lay Dying" && a->year == 2005 && a->format == "flac" && a->genre == "Metalcore" &&
             a->tracks.size() == 4 && a->tracks[0].title == "Meaning in Tragedy" && a->tracks[0].duration_s == 180,
         "scene album + tags", a ? album_line(*a) : "missing");
  a = find_album(al, "Perverse Violence");
  expect(a && a->artist == "The Screams Of Widow's Son" && a->genre == "Death Metal" && a->year == 2024 &&
             a->source == "WEB" && a->label == "Self-Released" && a->has_nfo,
         "album with .nfo and no tags", a ? album_line(*a) + " / " + a->label + " / " + a->source : "missing");
  if (a && a->tracks.size() == 3)
    expect(a->tracks[2].title == "Ca\xC3\xB1" "da Libre" && a->tracks[1].title == "Terror Rises" &&
               a->tracks[0].artist == "The Screams Of Widow's Son" && a->tracks[0].duration_s == 180,
           "tracks from the .nfo", a->tracks[2].title + " / " + a->tracks[0].artist);
  a = find_album(al, "Locust Worship");
  expect(a && a->tracks.size() == 4 && a->tracks[2].disc == 2 && a->tracks[2].tracknum == 1, "CD1/CD2 together",
         a ? std::to_string(a->tracks.size()) : "missing");
  a = find_album(al, "Shift");
  expect(a && a->artist == "Nasum" && a->year == 2004 && a->format == "mp3" && a->tracks.size() == 3 &&
             a->tracks[0].duration_s >= 2,
         "album Artist/Album (year)", a ? album_line(*a) + " " + std::to_string(a->tracks[0].duration_s) : "missing");
  a = find_album(al, "Canci\xC3\xB3n de cuna");
  expect(a && a->artist == "\xC3\x91u" && a->tracks.size() == 3 && a->tracks[0].title == "Ma\xC3\xB1" "ana",
         "accents in paths and tags", a ? album_line(*a) : "missing");

  // Segunda pasada: nada cambió, nada se lee.
  s = run_scan(db, {coll}, roots);
  expect(s.phase == ScanStatus::Done && s.read == 0 && s.skipped == 6 && s.tracks == 18, "incremental: no changes",
         std::to_string(s.read) + " leídos");
  // Un disco borrado sale del índice; uno tocado se vuelve a leer.
  remove_tree(join_path(coll, "Roto"));
  make_sample_collection(join_path(base, "otra"), &err);
  std::string nasum = join_path(coll, "Grind/Nasum/Shift (2004)");
  std::string extra;
  read_file(join_path(base, "otra/Grind/Nasum/Shift (2004)/01-Particles.mp3"), extra);
  write_file_atomic(join_path(nasum, "04-Bonus.mp3"), extra);
  // El mtime tiene resolución de 1-2 s: se fuerza la diferencia cambiando lo guardado.
  {
    Db d;
    d.open(db);
    d.exec("UPDATE albums SET folder_mtime = folder_mtime - 10 WHERE album = 'Shift'");
  }
  s = run_scan(db, {coll}, roots);
  expect(s.removed == 1 && s.read == 1 && s.skipped == 4, "incremental: borrado y cambiado",
         std::to_string(s.removed) + " borrados, " + std::to_string(s.read) + " leídos");

  // Fase 7: las bandas para etiquetar, lo que se guarda y la corrección a mano.
  {
    Db d;
    d.open(db);
    std::vector<ArtistToTag> todo = d.artists_to_tag();
    const ArtistToTag* sc = nullptr;
    const ArtistToTag* na = nullptr;
    for (const ArtistToTag& t : todo) {
      if (t.name == "The Screams Of Widow's Son") sc = &t;
      if (t.name == "Nasum") na = &t;
    }
    expect(todo.size() == 5 && sc && na && !sc->nfo.empty() && !sc->albums.empty() &&
               sc->albums[0].find("Perverse Violence (2024)") == 0 && sc->albums[0].find("Death Metal") != std::string::npos &&
               na->discogs.empty(),
           "bands to tag", std::to_string(todo.size()) + (sc && !sc->albums.empty() ? " " + sc->albums[0] : ""));
    if (sc && na) {
      int64_t sc_id = sc->id, na_id = na->id;
      d.set_artist_tags(sc_id, "death metal", "Argentina", "From Rosario.");
      // Etiquetada con instrucciones viejas: vuelve a la cola.
      d.exec("UPDATE artists SET tag_v = 2 WHERE name = 'Nasum'");
      d.exec("UPDATE artists SET tagged_at = 1 WHERE name = 'Nasum'");
      int total0 = 0, tagged0 = 0;
      d.tag_counts(total0, tagged0);
      expect(tagged0 == 1, "tagged by an old version goes back to the queue", std::to_string(tagged0));
      d.exec("UPDATE artists SET tagged_at = NULL, tag_v = NULL WHERE name = 'Nasum'");
      std::string g = "black metal", real;
      bool fixed = d.fix_artist("icon of evil", &g, nullptr, nullptr, &real);
      {
        // Un momento guardado: el archivo y el segundo vuelven igual; lo que dijo el usuario, tal cual.
        int64_t mid = d.add_moment("/m/Ti\xC3\xABsto - Essential Mix.mp3", 4360, "Ti\xC3\xABsto", "esta parte est\xC3\xA1 buen\xC3\xADsima!!!");
        std::string mp;
        int ms = -1;
        bool got = mid > 0 && d.moment(mid, &mp, &ms);
        expect(got && mp == "/m/Ti\xC3\xABsto - Essential Mix.mp3" && ms == 4360, "a saved moment comes back with its file and second",
               mp + " " + std::to_string(ms));
        expect(!d.moment(mid + 99, &mp, &ms), "a moment that doesn't exist isn't found");
      }
      std::string g2 = "pop";
      d.set_artist_tags(d.artist_rows()[1].id, g2, "", "");  // Icon of Evil, ya corregida: no se pisa
      todo = d.artists_to_tag();
      bool na_wd = false;
      for (const ArtistToTag& t : todo) na_wd = na_wd || t.id == na_id;
      int total = 0, tagged = 0;
      d.tag_counts(total, tagged);
      std::string icon;
      for (const ArtistRow& r : d.artist_rows())
        if (r.name == "Icon of Evil") icon = r.genres + (r.locked ? " *" : "");
      expect(fixed && real == "Icon of Evil" && todo.size() == 3 && na_wd && total == 5 && tagged == 2 &&
                 icon == "black metal *",
             "tags saved and manual fix kept",
             std::to_string(todo.size()) + " " + std::to_string(tagged) + "/" + std::to_string(total) + " " + icon);
      Library lib;
      lib.load(d);
      bool band = false;
      for (size_t i = 0; i < lib.albums.size(); ++i)
        band = band || (lib.albums[i].album == "Perverse Violence" && lib.band_of_album((int)i).genres == "death metal" &&
                        lib.band_of_album((int)i).country == "Argentina" &&
                        lib.band_of_track(lib.albums[i].tracks[0]).country == "Argentina");
      expect(band, "the index carries the band's genre and country");
      // Dos nombres del mismo artista (como "Yngwie J. Malmsteen" y "Yngwie Malmsteen"): una sola banda.
      size_t before = lib.bands.size();
      d.save_same(norm_name("Nasum"), norm_name("\xC3\x91u"), true);
      lib.load(d);
      int nasum = -1, nu = -1;
      for (const LibAlbum& al : lib.albums) {
        if (al.artist == "Nasum") nasum = al.band;
        if (al.artist == "\xC3\x91u") nu = al.band;
      }
      Searcher se;
      se.build(lib);
      ArtistMatch m = se.find_artist("\xC3\x91u");
      Db::BandInfo bi;
      bool info = d.band_info("\xC3\x91u", &bi);
      expect(lib.bands.size() == before - 1 && nasum >= 0 && nasum == nu && lib.bands[nasum].name == "Nasum" &&
                 lib.bands[nasum].aliases.size() == 1 && m.name == "Nasum" && m.tracks.size() >= 6 && info &&
                 bi.name == "Nasum",
             "same artist: one band with both names",
             std::to_string(before) + "->" + std::to_string(lib.bands.size()) + " " + m.name + " " + std::to_string(m.tracks.size()));
      d.exec("DELETE FROM artist_same");
    }
    // Un compilado: cada tema con su banda. Nitzer Ebb se etiqueta; "Various Artists" no (no tiene temas).
    {
      AlbumInfo comp;
      comp.root = coll;
      comp.rel_path = "Saw (2004)";
      comp.artist = "Various Artists";
      comp.album = "Saw";
      comp.year = 2004;
      comp.genre = "Soundtrack";
      TrackInfo t1, t2;
      t1.rel_path = "01.mp3";
      t1.title = "Let Beauty Loose";
      t1.artist = "Nitzer Ebb";
      t2.rel_path = "02.mp3";
      t2.title = "Wrath";
      t2.artist = "Nasum";
      comp.tracks = {t1, t2};
      d.save_album(comp);
      std::vector<ArtistToTag> todo = d.artists_to_tag();
      const ArtistToTag* ne = nullptr;
      bool va = false;
      for (const ArtistToTag& t : todo) {
        if (t.name == "Nitzer Ebb") ne = &t;
        va = va || t.name == "Various Artists";
      }
      expect(ne && !va && ne->albums.size() == 1 &&
                 ne->albums[0] == "on the compilation Saw (2004) \xC2\xB7 Soundtrack: Let Beauty Loose",
             "compilation: each track's band", ne && !ne->albums.empty() ? ne->albums[0] : "missing");
      std::string g = "ebm";
      d.fix_artist("nitzer ebb", &g, nullptr, nullptr);
      Library lib;
      lib.load(d);
      std::string got;
      for (size_t i = 0; i < lib.tracks.size(); ++i)
        if (lib.tracks[i].title == "Let Beauty Loose") got = lib.band_of_track((int)i).genres;
      expect(got == "ebm", "compilation: the track carries its band's genre", got);
      d.exec("DELETE FROM albums WHERE album = 'Saw'");
      d.exec("DELETE FROM artists WHERE name IN ('Nitzer Ebb', 'Various Artists')");
    }
  }
  {
    std::string xml1 = "<masters><master id=\"1\"><artists><artist><name>Nasum</name><join/></artist></artists>"
                       "<genres><genre>Rock</genre></genres><styles><style>Grindcore</style></styles><year>2004</year>"
                       "<title>Shift</title></master>";
    std::string xml2 = "<master id=\"2\"><artists><artist><name>Nasum (2)</name></artist></artists><year>2010</year>"
                       "<title>Otra</title></master><master id=\"3\"><artists><artist><name>Nadie</name></artist>"
                       "</artists><title>X</title></master></masters>";
    std::string gz = gzip_stored(xml1) + gzip_stored(xml2);
    std::string gzp = join_path(base, "discogs_20990101_masters.xml.gz");
    write_file_atomic(gzp, gz);
    Db d;
    d.open(db);
    DiscogsProgress dp;
    std::string derr;
    bool ok = discogs_import(gzp, d, false, nullptr, nullptr, &dp, &derr);
    std::vector<ArtistToTag> todo = d.artists_to_tag();
    size_t na_rows = 0;
    for (const ArtistToTag& t : todo)
      if (t.name == "Nasum") na_rows = t.discogs.size();
    expect(ok && dp.masters == 3 && dp.matched == 2 && na_rows == 2 && d.discogs_unchecked() == 0 &&
               discogs_find_dump(d, db) == gzp,
           "discogs: import the dump",
           derr + " " + std::to_string(dp.masters) + " albums, " + std::to_string(dp.matched) + " matches");
    d.exec("DELETE FROM discogs");
    d.exec("UPDATE artists SET dg_at = NULL");
    d.exec("DELETE FROM meta WHERE key = 'discogs_dump'");
    remove_file(gzp);
  }
  {
    Db d;
    d.open(db);
    IndexStats st = d.stats();
    expect(st.albums == 5 && st.tracks == 18, "stats", std::to_string(st.albums) + " / " + std::to_string(st.tracks));
    // Escanear la carpeta de arriba absorbe la raíz sin volver a leer.
    roots = {coll};
  }
  s = run_scan(db, {base}, roots);
  expect(roots.size() == 1 && path_equal(roots[0], base) && s.skipped == 5 && s.read == 6,
         "absorbed root not reread", std::to_string(s.skipped) + " unchanged, " + std::to_string(s.read) + " read");

  // Búsqueda (fase 4) sobre la colección de muestra.
  {
    Db d;
    d.open(db);
    Library lib;
    lib.load(d);
    Searcher se;
    se.build(lib);
    auto title_of = [&](const SearchResult& r) {
      return r.track >= 0 ? lib.tracks[r.track].title : r.album >= 0 ? lib.albums[r.album].album : r.artist;
    };
    SearchResult r = se.search("screams of windows son terror rises");
    expect(r.kind == SearchResult::Track && title_of(r) == "Terror Rises" && r.artist == "The Screams Of Widow's Son",
           "search: misspelled artist + track", title_of(r) + " / " + r.artist);
    r = se.search("nasum shift");
    expect(r.kind == SearchResult::Album && title_of(r) == "Shift" && r.tracks.size() >= 3, "search: artist + album",
           title_of(r));
    r = se.search("As I lay dyin");
    expect(r.kind == SearchResult::Artist && r.tracks.size() == 8, "search: artist only (2 copies of the sample)",
           std::to_string(r.tracks.size()));
    r = se.search("meaning in tragedy");
    expect(r.kind == SearchResult::Track && title_of(r) == "Meaning in Tragedy", "search: track only", title_of(r));
    r = se.search("icon of evil worship");
    expect(r.kind == SearchResult::Track && title_of(r) == "Worship", "search: track from a CD1/CD2 album",
           title_of(r));
    r = se.search("cancion de cuna");
    expect(r.kind == SearchResult::Album && title_of(r) == "Canci\xC3\xB3n de cuna", "search: album with accents",
           title_of(r));
    r = se.search("zzzz qqqq");
    expect(r.kind == SearchResult::None, "search: nothing");
    // Del reproductor al índice.
    int t = lib.find_path(lib.track_path(5));
    expect(t == 5, "path → track");
#ifdef _WIN32
    std::string up = lib.track_path(5);
    for (char& c : up) c = (char)std::toupper((unsigned char)c);
    expect(lib.find_path(up) == 5, "path → track ignoring case (Windows)");
#endif
    DjAnswer a = dj_answer(lib, se.search("nasum shift"), "nasum shift", "Winamp");
    expect(a.lines.size() >= 3 && a.play.size() == a.lines.size() && a.text.find("Winamp") == std::string::npos &&
               starts_with(a.lines[0], "01 Particles \xE2\x80\x94 Nasum 00:0"),
           "answer with list", a.lines.empty() ? a.text : a.lines[0]);
    expect(format_time(221) == "03:41" && format_time(3723) == "1:02:03", "time format");
    std::vector<PlaylistItem> items{{lib.track_path(0), "A - B", 10}};
    std::string m3u = join_path(base, "lista.m3u8"), back;
    expect(write_playlist(m3u, items) && read_file(m3u, back) && back.find("#EXTINF:10,A - B") != std::string::npos &&
               back.find(lib.track_path(0)) != std::string::npos,
           ".m3u8 playlist", back);
    // Tapas: folder.png en la carpeta (Nasum), adentro del FLAC (Screams), ninguna (As I Lay Dying).
    r = se.search("nasum shift");
    Image c = find_cover(lib.album_dir(r.album), "", 28);
    expect(c.w == 28 && c.h == 28 && (uint8_t)c.rgba[0] > 150 && (uint8_t)c.rgba[2] < 130, "cover: folder.png",
           std::to_string(c.w) + "x" + std::to_string(c.h));
    r = se.search("screams of windows son terror rises");
    c = find_cover(lib.album_dir(lib.tracks[r.track].album), lib.track_path(r.track), 28);
    expect(c.w == 28 && (uint8_t)c.rgba[0] > (uint8_t)c.rgba[2], "cover: inside the FLAC", std::to_string(c.w));
    r = se.search("meaning in tragedy");
    c = find_cover(lib.album_dir(lib.tracks[r.track].album), lib.track_path(r.track), 28);
    expect(c.w == 28 && (uint8_t)c.rgba[2] > 150 && (uint8_t)c.rgba[0] < 100, "cover: scene name (00-...), not the back",
           c.empty() ? "empty" : std::to_string((uint8_t)c.rgba[0]) + "," + std::to_string((uint8_t)c.rgba[2]));
    r = se.search("cancion de cuna");
    c = find_cover(lib.album_dir(r.album), lib.track_path(lib.albums[r.album].tracks[0]), 28);
    expect(c.empty(), "cover: none");

    // Fase 5: lo que rodea al LLM.
    Json j;
    expect(Json::parse_loose("Claro! ```json\n{\"mode\": \"genre\", \"genres\": [\"Grindcore\",],}\n```", j) &&
               j["mode"].str() == "genre" && j["genres"][0].str() == "Grindcore",
           "lenient JSON (text around and extra commas)");
    expect(Json::parse("{\"a\":\"\\u00f1\\ud83e\\udd18\",\"n\":[1,2.5,-3e2],\"b\":true,\"z\":null}", j) &&
               j["a"].str() == "\xC3\xB1\xF0\x9F\xA4\x98" && j["n"][1].num() == 2.5 && j["n"][2].num() == -300 &&
               j["b"].boolean() && j["z"].is_null(),
           "JSON: unicode, numbers", j.dump());
    std::string dechunked;
    expect(http_dechunk("4\r\nhola\r\n6\r\n chau!\r\n0\r\n\r\n", dechunked) && dechunked == "hola chau!", "HTTP chunked",
           dechunked);
    expect(llm_kind_from_key("nvapi-abc") == LlmKind::Nvidia && llm_kind_from_key("sk-ant-x") == LlmKind::Anthropic &&
               llm_kind_from_key("sk-proj-x") == LlmKind::OpenAI && llm_kind_from_key("hola") == LlmKind::None,
           "provider from the key");
    expect(ollama_pick_model({"bge-m3:latest", "qwen2.5-coder:7b", "gemma3-4b:latest", "qwen3-4b:latest"}) == "qwen3-4b:latest",
           "default Ollama model");
    // Nombres cortos para el selector y debajo de cada respuesta.
    struct { const char *id, *hint, *name, *size; } md[] = {
        {"qwen3-4b:latest", "", "qwen3", "4B"},
        {"gemma3:4b", "", "gemma3", "4B"},
        {"llama3.1:latest", "8.0B", "llama3.1", "8B"},
        {"meta/llama-3.3-70b-instruct", "", "llama3.3", "70B"},
        {"qwen/qwen2.5-32b-instruct", "", "qwen2.5", "32B"},
        {"nvidia/nemotron-3.5-bolt-e4b", "", "nemotron3.5-bolt", "E4B"},
        {"google/gemma-2-9b-it", "", "gemma2", "9B"},
    };
    for (const auto& c : md) {
      std::string n, s;
      model_display(c.id, c.hint, n, s);
      expect(n == c.name && s == c.size, ("short name of " + std::string(c.id)).c_str(), n + " " + s);
    }
    // Fase 7: lo que devuelve Wikidata y lo que contesta el LLM.
    {
      // Discogs: un <master> del volcado (los <title> de los videos no cuentan).
      DiscogsMaster m;
      bool ok = discogs_parse_master(
          "<master id=\"1\"><main_release>9</main_release><artists><artist><id>1</id><name>Flesh Grinder</name>"
          "<anv/><join>&amp;</join><role/><tracks/></artist><artist><id>2</id><name>Inhumation (3)</name><anv/>"
          "<join/><role/><tracks/></artist></artists><genres><genre>Rock</genre></genres><styles><style>Goregrind"
          "</style><style>Grindcore</style></styles><year>1999</year><title>Libido &#233;rotica</title>"
          "<videos><video><title>otra cosa</title></video></videos></master>",
          m);
      expect(ok && m.artists.size() == 2 && m.artists[1] == "Inhumation (3)" && m.credit == "Flesh Grinder & Inhumation" &&
                 m.year == 1999 && m.title == "Libido \xC3\xA9rotica" && m.genres.size() == 1 && m.styles.size() == 2 &&
                 m.styles[0] == "Goregrind",
             "discogs: an album from the dump", m.credit + " | " + m.title);
      expect(discogs_base_name("Inhumation (3)") == "Inhumation" && discogs_base_name("Sepultura (Live)") == "Sepultura (Live)",
             "discogs: artists with the same name");
      std::vector<DiscogsRow> rows = {{"Nasum", 2004, "Shift", "Rock", "Grindcore"},
                                      {"Nasum", 1998, "Inhale/Exhale", "Rock", "Grindcore; Death Metal"},
                                      {"Nasum (2)", 2010, "Otra", "Electronic", "Techno"}};
      std::vector<std::string> dl = discogs_lines(rows, {"Shift (2004) \xC2\xB7 Grindcore"});
      expect(dl.size() == 2 && dl[0].find("Nasum: 2 releases 1998-2004 \xC2\xB7 styles: Grindcore 2, Death Metal 1") == 0 &&
                 dl[0].find("same titles") != std::string::npos && dl[0].find("e.g. Shift (2004); Inhale") != std::string::npos &&
                 dl[1].find("Nasum (2): 1 release 2010") == 0,
             "discogs: what the LLM sees", dl.empty() ? "" : dl[0]);
      // Wikipedia: los artículos en el orden de la búsqueda, cortados sin romper una letra.
      std::string wj = R"({"batchcomplete":true,"query":{"pages":[{"pageid":2,"title":"B","index":2,"extract":"segundo"},)"
                       R"({"pageid":1,"title":"Nasum","index":1,"extract":"Nasum was a Swedish grindcore band \u00c3\u00b1\u00c3\u00b1"}]}})";
      std::string w = wiki_parse(wj, 36);
      expect(w.find("Wikipedia: Nasum\nNasum was a Swedish grindcore band") == 0 && w.find("Wikipedia: B\nsegundo") != std::string::npos &&
                 valid_utf8(w),
             "wikipedia: what the LLM sees", w);
      expect(wiki_url("Ñu banda", "es").find("https://es.wikipedia.org/w/api.php?") == 0 &&
                 wiki_url("Ñu banda", "es").find("gsrsearch=%C3%91u%20banda") != std::string::npos,
             "wikipedia: the request");
      std::vector<TagOutput> t = tag_parse(
          "```json\n{\"bands\":[{\"n\":2,\"genres\":[\"Grindcore\",\"unknown\"],\"country\":\"Sweden\",\"notes\":\"x\"},"
          "{\"n\":1,\"genres\":[],\"country\":\"unknown\",\"notes\":\"\"},{\"n\":9}]}\n```",
          3);
      expect(t.size() == 3 && t[0].ok && t[0].genres.empty() && t[0].country.empty() && t[1].ok &&
                 t[1].genres == "grindcore" && t[1].country == "Sweden" && !t[2].ok,
             "tagging: LLM answer");
      std::string p = tag_prompt({{"Nasum", {"Shift (2004) \xC2\xB7 Grindcore"}, "", {}}});
      expect(p.find("1. Nasum\n   albums: Shift (2004)") == 0 && p.find("discogs: nothing with that name") != std::string::npos,
             "tagging: request to the LLM", p);
      // El mismo artista escrito distinto: qué pares van al LLM y cómo se lee lo que contesta.
      auto row = [](const char* name, const char* wd) {
        SameArtistRow r;
        r.name = name;
        r.norm = norm_name(name);
        r.wd = wd;
        return r;
      };
      std::vector<SameArtistRow> srows = {row("Yngwie J. Malmsteen", ""), row("Yngwie Malmsteen", ""), row("'N Sync", ""),
                                         row("*Nsync", ""), row("Metallica", ""), row("Metalica", ""),
                                         row("Slayer", ""), row("Sepultura", ""), row("Guided Gratitude", "Q1 x"),
                                         row("San Antonio Harbour", "Q1 x")};
      std::vector<SamePair> sp = same_candidates(srows, {}, 100);
      auto has = [&](size_t a, size_t b) {
        for (const SamePair& x : sp)
          if ((x.a == a && x.b == b) || (x.a == b && x.b == a)) return true;
        return false;
      };
      expect(has(0, 1) && has(2, 3) && has(4, 5) && has(8, 9) && !has(6, 7) && sp.size() == 4,
             "same artist: the look-alike pairs", std::to_string(sp.size()));
      expect(same_candidates(srows, {{norm_name("Yngwie Malmsteen"), norm_name("Yngwie J. Malmsteen"), true}}, 100).size() == 3,
             "same artist: a decided pair is not asked again");
      std::vector<SameOutput> so = same_parse("{\"pairs\":[{\"n\":1,\"same\":true,\"main\":\"B\"},{\"n\":2,\"same\":false}]}", 3);
      expect(so[0].ok && so[0].same && so[0].main_b && so[1].ok && !so[1].same && !so[2].ok, "same artist: LLM answer");
    }
    // El aviso de modelo chico sale del tamaño.
    expect(model_billions("4B") == 4 && model_billions("E4B") == 4 && model_billions("1.5B") > 1.4f &&
               model_billions("1.5B") < 1.6f && model_billions("8X7B") == 56 && model_billions("70B") == 70 &&
               model_billions("") == 0 && model_billions("latest") == 0,
           "model size in billions");
    {
      // La hora de cada respuesta.
      int64_t now = (int64_t)std::time(nullptr);
      std::string t1 = time_ago(now - 1, now), t50 = time_ago(now - 50, now), t1m = time_ago(now - 90, now),
                  t12 = time_ago(now - 12 * 60, now), t3d = time_ago(now - 3 * 86400, now),
                  told = time_ago(now - 400 * 86400, now);
      expect(t1 == "hace un instante" && t50 == "hace un instante" && t1m == "hace un minuto" &&
                 t12 == "hace 12 minutos" && t3d == "hace 3 d\xC3\xAD" "as" && told.size() > 8 &&
                 std::isdigit((unsigned char)told.back()),
             "relative time", t1 + " | " + t50 + " | " + t1m + " | " + t12 + " | " + t3d + " | " + told);
      std::string r1 = tok_rate(824, 17250), r2 = tok_rate(824, 171000), r3 = tok_rate(0, 100);
      expect(r1 == "48 tok/s" && r2 == "4,8 tok/s" && r3.empty(), "tok/s", r1 + " | " + r2 + " | " + r3);
      expect(tok_count(15240, 824) == "15.240 \xE2\x86\x92 824 tokens" && tok_count(0, 1234567) == "1.234.567 tokens",
             "tokens read and written", tok_count(15240, 824));
      // El .nfo para el LLM: sin dibujos, sin datos técnicos ni la lista de temas.
      std::string nfo = "\xE2\x95\x94\xE2\x95\x90\xE2\x95\x90\xE2\x95\x90\xE2\x95\x97\n"  // ╔═══╗
                        "\xE2\x95\x91 Artist:      Despoil \xE2\x95\x91\n"
                        "Label:       Lord Grinder Records\nGenre:       Death Metal\nLabel:\n"
                        "Bitrate:     929 kbps avg\nSize:        232.61mb\n=================\n"
                        "01.   You Shall Rot                                   2:23\n"
                        "02. Rape What You Sow ........... 3:07\n"
                        "Notes: grabado en Rosario\n";
      std::string clean = nfo_for_llm(nfo);
      expect(clean == "Artist: Despoil\nLabel: Lord Grinder Records\nGenre: Death Metal\nNotes: grabado en Rosario\n",
             ".nfo for the LLM", clean);
    }
    {
      // bicho.ini de la fase 5 ([llm] modo/host/key) → formato nuevo, y la elección "proveedor:modelo".
      std::string ini = join_path(base, "viejo.ini");
      write_file_atomic(ini, "[llm]\nmodo = externo\nhost = http://localhost:11434\nkey = nvapi-xyz\nmodelo = meta/x\n");
      Config cf;
      cf.load(ini);
      expect(cf.ollama_url == "http://localhost:11434" && cf.nvidia_key == "nvapi-xyz" && cf.llm_choice == "nvidia:meta/x",
             "old bicho.ini", cf.ollama_url + " | " + cf.nvidia_key + " | " + cf.llm_choice);
      cf.nvidia_models = {"meta/x", "nvidia/y"};
      cf.save();
      std::string txt;
      read_file(ini, txt, 1 << 16);
      expect(txt.find("modo") == std::string::npos && txt.find("models = meta/x; nvidia/y") != std::string::npos &&
                 txt.find("[ollama]") != std::string::npos && txt.find("[deepseek]") == std::string::npos &&
                 txt.find("[google]") == std::string::npos,
             "bicho.ini saved in the new format (no [deepseek] or [google] when unused)", txt);
      // Las claves en español de antes se leen, y al guardar quedan solo las nuevas.
      std::string es_ini = join_path(base, "es.ini");
      write_file_atomic(es_ini, "[general]\nescanear = todo\nidioma = en\n[reproductor]\nusar = winamp\nwinamp = C:\\\\W\\\\winamp.exe\n"
                                "[nvidia]\nmodelos = a; b\n[llm]\nmodelo = nvidia:a\n[carpetas]\nraices = /m/x\n");
      Config ce;
      ce.load(es_ini);
      expect(ce.scan_mode == 0 && ce.lang == "en" && ce.player == PLAYER_WINAMP && ce.player_path[PLAYER_WINAMP] == "C:\\\\W\\\\winamp.exe" &&
                 ce.nvidia_models.size() == 2 && ce.llm_choice == "nvidia:a" && ce.roots.size() == 1,
             "old Spanish ini keys are read", ce.lang + " | " + ce.llm_choice);
      ce.save();
      std::string et;
      read_file(es_ini, et, 1 << 16);
      // En Windows clean_path pasa las barras a "\", así que el roots guardado depende del SO.
      std::string want_roots = "roots = " + join_roots(ce.roots);
      expect(et.find("reproductor") == std::string::npos && et.find("raices") == std::string::npos &&
                 et.find("modelo") == std::string::npos && et.find("idioma") == std::string::npos &&
                 et.find("escanear") == std::string::npos && et.find("scan = all") != std::string::npos &&
                 et.find(want_roots) != std::string::npos && et.find("use = winamp") != std::string::npos,
             "old Spanish ini keys are rewritten in English", et);
      cf.deepseek_key = "sk-abc";
      cf.deepseek_models = {"deepseek-flash", "deepseek-v4-pro"};
      cf.save();
      Config cd;
      cd.load(ini);
      LlmConfig d1 = llm_config(cd, "deepseek:deepseek-v4-pro"), d2 = llm_config(cd, "deepseek:");
      expect(cd.deepseek_key == "sk-abc" && cd.deepseek_models.size() == 2 && d1.kind == LlmKind::DeepSeek &&
                 d1.model == "deepseek-v4-pro" && d1.base == "https://api.deepseek.com" && d2.model == "deepseek-flash",
             "deepseek in bicho.ini", cd.deepseek_key + " | " + d1.model + " | " + d2.model);
      cd.google_key = "AQ.abc";
      cd.google_models = {"gemini-3.5-flash"};
      cd.save();
      Config cg;
      cg.load(ini);
      LlmConfig g1 = llm_config(cg, "google:");
      expect(cg.google_key == "AQ.abc" && g1.kind == LlmKind::Google && g1.model == "gemini-3.5-flash" &&
                 llm_kind_from_key("AIza-x") == LlmKind::Google,
             "google in bicho.ini", cg.google_key + " | " + g1.model);
      cg.openai_key = "sk-proj-abc";
      cg.openai_models = {"gpt-5.4-mini"};
      cg.save();
      Config co;
      co.load(ini);
      LlmConfig o1 = llm_config(co, "openai:");
      expect(co.openai_key == "sk-proj-abc" && o1.kind == LlmKind::OpenAI && o1.model == "gpt-5.4-mini" &&
                 o1.base == "https://api.openai.com" && co.google_key == "AQ.abc",
             "openai in bicho.ini", co.openai_key + " | " + o1.model);
      co.openrouter_key = "sk-or-v1-abc";
      co.openrouter_models = {"google/gemma-4-31b-it:free"};
      co.llm_choice = "openrouter:google/gemma-4-31b-it:free";
      co.save();
      Config cr;
      cr.load(ini);
      LlmConfig r1 = llm_config(cr);
      expect(r1.kind == LlmKind::OpenRouter && r1.model == "google/gemma-4-31b-it:free" &&
                 r1.base == "https://openrouter.ai/api" && llm_kind_from_key("sk-or-v1-x") == LlmKind::OpenRouter &&
                 llm_kind_from_key("sk-proj-x") == LlmKind::OpenAI,
             "openrouter in bicho.ini", cr.llm_choice + " | " + r1.model);
      LlmConfig a = llm_config(cf), b = llm_config(cf, "ollama:qwen3-4b:latest");
      expect(a.kind == LlmKind::Nvidia && a.model == "meta/x" && b.kind == LlmKind::Ollama && b.model == "qwen3-4b:latest",
             "pick model");
      expect(model_label(b, "") == "ollama \xC2\xB7 qwen3 4B", "model label", model_label(b, ""));
      cf.ollama_url.clear();
      expect(llm_config(cf, "ollama:qwen3-4b:latest").kind == LlmKind::None, "Ollama without url: no LLM");
    }
    std::string tt = chat_title_from("dame grindcore!!!!!!!!!!!!!!!!!!!!");
    expect(tt == "dame grindcore!!!!!!!!!!!!!!!!!!!!", "chat title: the request as typed", tt);
    expect(brain_tool_count() == 8, "the LLM tools parse (valid JSON)", std::to_string(brain_tool_count()));
    {
      // La letra: LRC con dos tiempos en una línea, [offset:] y metadatos; y texto suelto.
      Lyrics l = lyrics_parse("[ar:X]\r\n[offset:+500]\n[00:10.50][01:00.00]coro\n[00:05.2]uno\n[Coro]\n");
      expect(l.synced && l.lines.size() == 3 && l.lines[0].text == "uno" && l.lines[0].ms == 4700 &&
                 l.lines[1].ms == 10000 && l.lines[2].ms == 59500,
             "lyrics: LRC parse", std::to_string(l.lines.size()));
      expect(lyrics_line_at(l, 4000, 0) == -1 && lyrics_line_at(l, 10000, 0) == 1 && lyrics_line_at(l, 99000, 0) == 2,
             "lyrics: line at time", "");
      Lyrics p = lyrics_parse("\nuno\n\ndos\n");
      expect(!p.synced && p.lines.size() == 3 && lyrics_line_at(p, 50000, 100000) == 1, "lyrics: plain text",
             std::to_string(p.lines.size()));
    }
#ifndef _WIN32
    {
      // Arrancar con el sistema: el .desktop aparece y se va (en una carpeta de prueba, no la del usuario).
      std::string xdg = join_path(temp_dir(), "bicho-autostart-test");
      const char* old = std::getenv("XDG_CONFIG_HOME");
      std::string keep = old ? old : "";
      setenv("XDG_CONFIG_HOME", xdg.c_str(), 1);
      bool on = set_autostart(true) && autostart_enabled();
      bool off = set_autostart(false) && !autostart_enabled();
      if (old) setenv("XDG_CONFIG_HOME", keep.c_str(), 1);
      else unsetenv("XDG_CONFIG_HOME");
      remove_tree(xdg);
      expect(on && off, "autostart: turns on and off", std::string(on ? "on " : "") + (off ? "off" : ""));
    }
#endif
    std::string cl = brain_clean_links(
        "Che, [As I Lay Dying](bicho:artist/as i lay dyin), [Slayer](bicho:artist/Slayer) y [x](https://malo.com)", lib, se);
    expect(cl == "Che, [As I Lay Dying](bicho:artist/As%20I%20Lay%20Dying), Slayer y x", "LLM links: only artists in the index",
           cl);
    std::string disco = "bicho:album/" + std::to_string(lib.albums.empty() ? 0 : lib.albums[0].id);
    cl = brain_clean_links("[Uno](" + disco + ") y [Otro](bicho:album/999999) y [Raro](bicho:album/12x)", lib, se);
    expect(cl == "[Uno](" + disco + ") y Otro y Raro", "LLM links: only albums in the index", cl);
    cl = brain_clean_links("[1:04:02](bicho:moment/7) y [1:13:55](bicho:moment/x)", lib, se);
    expect(cl == "[1:04:02](bicho:moment/7) y 1:13:55", "LLM links: saved moments", cl);
    // Lo que no está: link de búsqueda en YouTube (nada más), con el pedido tal cual.
    cl = brain_clean_links("[YT](bicho:web/youtube/Ti%C3%ABsto) [S](bicho:web/spotify/x) [N](bicho:web/ytmusic/x)", lib, se);
    expect(cl == "[YT](bicho:web/youtube/Ti\xC3\xABsto) S N", "LLM links: web searches", cl);
    std::string wu = web_search_url("youtube", "Ti\xC3\xABsto & Friends!!!");
    expect(wu == "https://www.youtube.com/results?search_query=Ti%C3%ABsto%20%26%20Friends%21%21%21", "YouTube search URL", wu);
    LlmConfig none;
    BrainRequest breq;
    breq.text = "nasum shift";
    BrainResult br = brain_answer(none, lib, se, breq);
    expect(br.mode == "search" && br.answer.play.size() >= 3 && !br.used_llm, "brain without LLM: direct search",
           br.mode);

    // Chats guardados en la misma base.
    ChatStore st;
    expect(st.open(db), "open chats");
    int64_t chat = st.create("prueba");
    Message mu, ml;
    mu.kind = Message::User;
    mu.src = "nasum shift";
    ml.kind = Message::Tracks;
    ml.own = true;
    ml.tracks = br.answer.lines;
    ml.play = br.answer.play;
    ml.meta = "ollama \xC2\xB7 qwen3 4B";
    ml.tokens = 824;
    ml.tokens_in = 15240;
    ml.gen_ms = 17250;
    expect(chat && st.add(chat, mu) && st.add(chat, ml) && ml.db_id && st.set_mode(ml.db_id, 1), "save messages");
    std::vector<Message> back_msgs = st.load(chat);
    expect(back_msgs.size() == 2 && back_msgs[0].src == "nasum shift" && back_msgs[1].kind == Message::Tracks &&
               back_msgs[1].play.size() == br.answer.play.size() && back_msgs[1].play[0].path == br.answer.play[0].path && back_msgs[1].mode == 1 && back_msgs[1].own,
           "read messages");
    std::vector<std::string> sent;
    expect(!st.sent(sent) && st.set_sent({"a b.mp3", "c.mp3"}) && st.sent(sent) && sent.size() == 2 && sent[0] == "a b.mp3",
           "what was sent to the player is saved");
    expect(back_msgs.size() == 2 && back_msgs[1].tokens == 824 && back_msgs[1].gen_ms == 17250 && back_msgs[0].tokens == 0 &&
               back_msgs[1].tokens_in == 15240,
           "tokens saved");
    // Borrar un pedido con su respuesta (el tacho del pie).
    Message mu2 = mu;
    mu2.db_id = 0;
    mu2.src = "dame grindcore";
    expect(st.add(chat, mu2) && st.remove_messages({mu.db_id, ml.db_id}) && st.load(chat).size() == 1 &&
               st.load(chat)[0].src == "dame grindcore",
           "delete request and answer");
    expect(!st.list().empty() && st.list()[0].title == "prueba" && st.remove(chat) && st.load(chat).empty(), "list and delete chats");
  }
  {
    Db d;
    d.open(db);
    int n = d.remove_root(base);
    // Queda solo la banda corregida a mano (Icon of Evil, arriba): la corrección no se pierde.
    expect(n == 11 && d.stats().albums == 0 && d.stats().artists == 1, "remove root",
           std::to_string(n) + " / " + std::to_string(d.stats().artists));
  }
  // Cancelar enseguida.
  {
    RootPlan plan = plan_roots({base}, {});
    Scanner sc;
    sc.start(db, plan, nullptr);
    sc.cancel();
    sc.wait();
    ScanStatus c = sc.snapshot();
    expect(c.phase == ScanStatus::Cancelled || c.phase == ScanStatus::Done, "cancel");
  }
  remove_tree(base);
}

int selftest() {
  i18n_set("es");  // las pruebas comparan contra los textos en español
  Ui ui;
  if (!ui.init()) return 1;

  // El serial: firmado con una clave de prueba, bueno; tocado, otra clave o cortado, no.
  {
    std::string priv, pub, priv2, pub2;
    expect(serial_new_key(&priv, &pub) && serial_new_key(&priv2, &pub2) && pub.size() == 130, "serial: new keys");
    std::string s = serial_make(priv, 4242);
    uint32_t n = 0;
    expect(s.compare(0, 6, "BICHO-") == 0 && serial_check(s, &n, pub) == SerialCheck::Ok && n == 4242, "serial: good", s);
    std::string loose;  // pegado en minúsculas, sin guiones ni "BICHO", con O en vez de 0 y un salto de línea
    for (size_t i = 6; i < s.size(); ++i)
      if (s[i] != '-') loose += s[i] == '0' ? 'o' : (char)std::tolower((unsigned char)s[i]);
    loose.insert(40, "\n");
    expect(serial_check(loose, &n, pub) == SerialCheck::Ok, "serial: pasted loosely", loose);
    expect(serial_check(s, nullptr, pub2) == SerialCheck::BadSignature, "serial: other key");
    std::string bad = s;
    bad[12] = bad[12] == 'A' ? 'B' : 'A';
    expect(serial_check(bad, nullptr, pub) == SerialCheck::BadSignature, "serial: one letter changed");
    expect(serial_check(s.substr(0, s.size() - 3), nullptr, pub) == SerialCheck::Malformed, "serial: cut short");
    expect(serial_check("  ", nullptr, pub) == SerialCheck::Empty && serial_check("hola", nullptr, pub) == SerialCheck::Malformed,
           "serial: empty, junk");
    expect(serial_check(s) == SerialCheck::BadSignature, "serial: the test key is not the bicho's");
    expect(serial_make(priv, 0).empty() && serial_make(priv, 1 << 24).empty(), "serial: number out of range");
    const int64_t day = 86400, t0 = 1700000000;
    expect(trial_days_left(t0, 0, t0) == kTrialDays && trial_days_left(t0, 0, t0 + day - 1) == kTrialDays &&
               trial_days_left(t0, 0, t0 + 13 * day) == 1 && trial_days_left(t0, 0, t0 + 14 * day) == 0 &&
               trial_days_left(t0, 0, t0 - 30 * day) == kTrialDays,
           "trial days");
    // El reloj atrasado: vale la fecha más nueva que vio el bicho.
    expect(trial_days_left(t0, t0 + 20 * day, t0 - 30 * day) == 0 && trial_days_left(t0, t0 + 10 * day, t0 + 2 * day) == 4,
           "trial days: clock set back");
  }

  // Idiomas: los dos JSON con las mismas claves; plurales, datos y números.
  {
    std::vector<std::string> es = i18n_keys("es"), en = i18n_keys("en"), only;
    for (const std::string& k : es)
      if (!std::binary_search(en.begin(), en.end(), k)) only.push_back("en le falta " + k);
    for (const std::string& k : en)
      if (!std::binary_search(es.begin(), es.end(), k)) only.push_back("es le falta " + k);
    expect(es.size() > 50 && only.empty(), "i18n same keys", only.empty() ? "" : only[0]);
    i18n_set("en");
    expect(t("common.tracks", 1) == "1 track" && t("common.tracks", 2450) == "2,450 tracks", "i18n plural en", t("common.tracks", 2450));
    expect(t("common.not_found", {{"path", "C:\\x"}}) == "can't find C:\\x", "i18n datos", t("common.not_found", {{"path", "C:\\x"}}));
    expect(num1(4.8) == "4.8", "i18n decimal en");
    i18n_set("es");
    expect(t("common.tracks", 2450) == "2.450 temas" && num1(4.8) == "4,8", "i18n plural es", t("common.tracks", 2450));
    i18n_clear_missing();
    t("no.existe");
    expect(t("no.existe") == "no.existe" && !i18n_missing().empty(), "i18n missing key");
    i18n_clear_missing();
  }

  // Markup.
  RichText rt;
  MarkupStyles ms{ui.body_md, ui.body_md_bold, ui.mono_md, InkRole::Text2};
  markup_append(rt, "hola **negrita** `mono` [link](bicho:x) {acento|verde} https://a.com/b. fin **sin cerrar", ms);
  expect(rt.text == "hola negrita mono link verde https://a.com/b. fin **sin cerrar", "markup text", rt.text);
  expect(rt.links.size() == 2 && rt.links[0] == "bicho:x" && rt.links[1] == "https://a.com/b", "markup links");
  expect(rt.run_at(5).style.font == &ui.sans_800, "markup bold");
  expect(rt.run_at(13).style.font == &ui.mono, "markup mono");
  expect(rt.run_at(18).link == 0 && rt.run_at(18).role == InkRole::Accent, "markup link");
  expect(rt.run_at(23).role == InkRole::Accent && rt.run_at(23).link < 0, "markup color");
  RichText rt2;
  markup_append(rt2, "[x](javascript:alert) a\\*b", ms);
  expect(rt2.text == "[x](javascript:alert) a*b" && rt2.links.empty(), "markup rejects odd schemes", rt2.text);

  // Layout: corte por palabras, '\n', palabra larga partida, hit-test.
  RichText p;
  p.append("uno dos tres\ncuatro", ui.body_md);
  RichLayout L = layout_rich(p, ui.body_md, 1000);
  expect(L.lines.size() == 2 && L.lines[1].first == 13, "layout line break");
  float w_uno_dos = text_width(ui.body_md, "uno dos");
  L = layout_rich(p, ui.body_md, w_uno_dos + 2);
  expect(L.lines.size() == 3 && L.lines[1].first == 8, "layout wrap by width", std::to_string(L.lines.size()));
  expect(L.hit(0, 0) == 0 && L.hit(1000, 0) == 7, "hit end of wrapped line", std::to_string(L.hit(1000, 0)));
  expect(L.hit(1000, 1000) == p.chars, "hit end");
  RichText lw;
  lw.append("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", ui.body_md);
  L = layout_rich(lw, ui.body_md, 50);
  expect(L.lines.size() > 3, "layout splits long word");
  RichText e;
  L = layout_rich(e, ui.body_md, 100);
  expect(L.lines.size() == 1 && L.height == ui.body_md.line_height, "layout empty");

  // Editor.
  TextEdit t;
  t.style = ui.body_lg;
  t.set_width(300);
  for (const char* s = "hola mundo"; *s; ++s) t.input_char((unsigned char)*s);
  expect(t.text() == "hola mundo", "edit typing", t.text());
  t.input_char(0xE1);  // á
  t.input_char(0xF1);  // ñ
  expect(t.text() == "hola mundo\xC3\xA1\xC3\xB1", "edit accents", t.text());
  t.key(KEY_BACKSPACE, 0);
  expect(t.text() == "hola mundo\xC3\xA1", "edit delete UTF-8", t.text());
  t.key(KEY_LEFT, KMOD_CTRL);
  expect(t.caret() == 5, "edit ctrl+left", std::to_string(t.caret()));
  t.key(KEY_RIGHT, KMOD_CTRL | KMOD_SHIFT);
  expect(t.selected_text() == "mundo\xC3\xA1", "edit select word", t.selected_text());
  t.paste("che\r\nboludo");
  expect(t.text() == "hola che\nboludo", "edit paste", t.text());
  t.key(KEY_Z, KMOD_CTRL);
  expect(t.text() == "hola mundo\xC3\xA1", "edit undo paste", t.text());
  t.key(KEY_Z, KMOD_CTRL);
  expect(t.text() == "hola mundo\xC3\xA1\xC3\xB1", "edit undo delete", t.text());
  t.key(KEY_Z, KMOD_CTRL);
  expect(t.text() == "hola ", "edit undo by word", t.text());
  t.key(KEY_Y, KMOD_CTRL);
  expect(t.text() == "hola mundo\xC3\xA1\xC3\xB1", "edit redo", t.text());
  t.key(KEY_ENTER, KMOD_SHIFT);
  t.input_char('x');
  expect(t.line_count() == 2 && t.caret_line() == 1, "edit shift+enter");
  expect(t.key(KEY_ENTER, 0) == EditAction::Submit, "edit enter sends");
  t.key(KEY_UP, 0);
  expect(t.caret_line() == 0, "edit arrow up");
  expect(t.key(KEY_UP, 0) == EditAction::HistoryPrev, "edit history");
  t.mouse_down(5, 5, 2, false);
  expect(t.selected_text() == "hola", "edit double click", t.selected_text());
  t.input_char('c');
  t.input_char('h');
  t.input_char('e');
  t.key(KEY_Z, KMOD_CTRL);
  expect(t.text().rfind("hola mundo", 0) == 0 && t.selected_text() == "hola", "edit undo over selection",
         t.text());

  TextEdit one;
  one.style = ui.mono_sm;
  one.wrap = one.multiline = false;
  one.set_width(50);
  one.set_text("C:\\una\\ruta\\muy\\larga\\que\\no\\entra.exe");
  one.paste("\nx");
  expect(one.text() == "C:\\una\\ruta\\muy\\larga\\que\\no\\entra.exe x", "single-line field", one.text());
  expect(one.line_count() == 1, "field without wrapping");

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
         "convo selection across messages", sel);
  c.mouse_down(60, c.msgs[1].y + 5, 3, false);
  expect(c.selected_text().rfind("Arm\xC3\xA9 5", 0) == 0, "convo triple click", c.selected_text());
  c.select_all();
  expect(c.selected_text().find("\n\n01 94 Hours \xE2\x80\x94 As I Lay Dying 03:11\n02 Confined") != std::string::npos,
         "convo copy includes the list", c.selected_text());
  expect(list_meta(c.msgs[2]) == "5 temas \xC2\xB7 18:24" || list_meta(c.msgs[2]) == "5 tracks \xC2\xB7 18:24", "list summary",
         list_meta(c.msgs[2]));
  // Las listas de un chat: la última, salvo que se haya elegido otra.
  {
    ChatData& ch = d.chats[0];
    expect(ch.shown_list() == 2 && ch.other_list(2, -1) == -1 && ch.other_list(2, 1) == -1, "one list in the chat");
    Message extra = c.msgs[2];
    c.add(extra);
    int last = (int)c.msgs.size() - 1;
    expect(ch.shown_list() == last && ch.other_list(last, -1) == 2 && ch.other_list(2, 1) == last, "newest list first");
    ch.list_msg = 2;
    expect(ch.shown_list() == 2, "chosen list");
    ch.list_msg = 1;  // no es una lista (se borró algo): la última
    expect(ch.shown_list() == last, "stale list index");
    ch.list_msg = -1;
    // Cuál tiene el reproductor: lo encolado va al final y no cambia cuál es.
    {
      std::vector<std::string> sent;
      for (const MsgTrack& m : c.msgs[2].play) sent.push_back(m.path);
      c.msgs[last].play.erase(c.msgs[last].play.begin());
      expect(ch.playing_list(sent) == 2 && ch.playing_list({}) == -1, "the list in the player");
      sent.push_back("queued.mp3");
      expect(ch.playing_list(sent) == 2, "the list in the player, with a queued song");
      sent.erase(sent.begin());
      expect(ch.playing_list(sent) == last, "the other list in the player");
      c.msgs[last].play = c.msgs[2].play;
    }
    // La lista del usuario: con las flechas, solo la última versión, y si no quedó vacía.
    expect(ch.own_list() == -1, "no playlist yet");
    c.msgs[2].own = c.msgs[last].own = true;
    expect(ch.own_list() == last && ch.shown_list() == last && ch.other_list(last, -1) == -1, "playlist: only its last version");
    c.msgs[last].play.clear();
    c.msgs[last].tracks.clear();
    expect(ch.own_list() == last && ch.shown_list() == -1 && !list_meta(c.msgs[last]).empty(), "playlist: emptied");
    c.msgs[2].own = false;
    expect(ch.shown_list() == 2, "playlist emptied: the other list shows");
    c.remove(last);
  }
  // La columna: cada pestaña deja sus zonas, también en una ventana baja.
  for (int hh : {700, 484}) {
    Canvas scv;
    scv.resize(hh == 700 ? 1000 : 760, hh);
    UiState sst;
    d.side_tab = 0;
    ui.draw(scv, sst, d);
    expect((ui.zone(Z_PLAY) || ui.zone(Z_PAUSE)) && ui.zone(Z_VOLUME) && ui.zone(Z_SEEK) && ui.zone(Z_TRACK_PLAY + 20000) && ui.zone(Z_TRACK_MODES + 4) &&
               ui.zone(Z_LIST_SHOW + 2) && !ui.zone(Z_NEW_CHAT), "side column: now playing");
    const Zone *lv = ui.zone(Z_LIST_VIEW), *nav = ui.zone(Z_SCAN);
    expect(lv && nav && lv->r.h >= 46 && lv->r.bottom() < nav->r.y, "side column: the list fits");
    d.side_tab = 1;
    ui.draw(scv, sst, d);
    expect(ui.zone(Z_NEW_CHAT) && ui.zone(Z_CHAT_ROW) && ui.zone(Z_SCAN) && (ui.zone(Z_PLAY) || ui.zone(Z_PAUSE)) && !ui.zone(Z_LIST_VIEW),
           "side column: chats (and what plays, above, always)");
    d.side_tab = 0;
  }
  // La barra de título propia: los botones contra el borde, y nada del chat debajo de ellos.
  {
    Canvas wcv;
    wcv.resize(1000, 700);
    UiState wst;
    ui.draw(wcv, wst, d);
    expect(!ui.zone(Z_WIN_CLOSE), "system title bar: no window buttons");
    d.title_h = kTitleH;
    for (Screen s : {Screen::Chat, Screen::Scan, Screen::Settings}) {
      wst.screen = s;
      ui.draw(wcv, wst, d);
      bool ok = ui.hit(999, 0) == Z_WIN_CLOSE && ui.hit(930, 10) == Z_WIN_MAX && ui.hit(890, 31) == Z_WIN_MIN && ui.hit(600, 10) == Z_NONE &&
                ui.hit(200, 5) == Z_NONE;
      expect(ok, "own title bar: buttons and a free strip to drag");
    }
    d.title_h = 0;
  }
  Conversation& c1 = d.chats[1].convo;
  c1.layout(ui, 544);
  c1.set_view_height(2000);
  bool found = false;
  for (float y = c1.msgs[1].y; y < c1.msgs[1].y + c1.msgs[1].h && !found; y += 3)
    for (float x = 0; x < 544 && !found; x += 3)
      if (c1.link_at(x, y) == "bicho:open/D:\\Flac_Under\\Anathema") found = true;
  expect(found, "convo clickable link");

  selftest_scan();

  std::printf(g_fails ? "%d failures\n" : "ok\n", g_fails);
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

  std::printf("300 messages, %.0f px tall\n", c.content_height());
  std::printf("  first frame (layout + draw):   %6.2f ms\n", t_first);
  std::printf("  full layout:                   %6.2f ms\n", t_layout);
  std::printf("  frame while scrolling:         %6.2f ms\n", t_scroll);
  std::printf("  frame while dragging selection: %5.2f ms\n", t_sel);
  std::printf("  copy all (%zu bytes):          %6.2f ms\n", all.size(), t_copy);
  return 0;
}

// Los estados del widget del escritorio, uno abajo del otro: sonando, grabando, pensando y con la respuesta.
int render_widget(Ui& ui, AppData& data, const char* out, bool vertical) {
  const int W = vertical ? Ui::kWidgetVW : Ui::kWidgetW, H = vertical ? Ui::kWidgetVH : Ui::kWidgetH, kGap = 16;
  Canvas all;
  // Acostado: uno abajo del otro; parado: uno al lado del otro.
  if (vertical) all.resize(4 * (W + kGap) + kGap, H + 2 * kGap);
  else all.resize(W + 2 * kGap, 4 * (H + kGap) + kGap);
  all.clear(theme_bicho().bg);
  data.now.time = "02:14";
  data.now.length = "03:38";
  data.now.progress = 0.62f;
  for (int k = 0; k < 4; ++k) {
    data.mic = k == 1 ? AppData::MicState::Recording : AppData::MicState::Off;
    data.mic_level = 0.2f;
    data.mic_rec_ms = 3400;
    data.thinking = k == 2;
    data.think_ms = 400;
    data.widget_note = k == 3 ? "No tengo nada de Napalm Death en la colecci\xC3\xB3n." : "";
    Canvas cv;
    cv.resize(W, H);
    ui.draw_widget(cv, Z_NONE, data);
    for (int y = 0; y < H; ++y)
      std::memcpy(vertical ? all.pixels() + (size_t)(kGap + y) * all.width() + kGap + k * (W + kGap)
                           : all.pixels() + (size_t)(kGap + k * (H + kGap) + y) * all.width() + kGap,
                  cv.pixels() + (size_t)y * W,
                  W * sizeof(uint32_t));
  }
  if (!write_png(all, out)) {
    std::fprintf(stderr, "couldn't write %s\n", out);
    return 1;
  }
  std::printf("%s\n", out);
  for (const std::string& k : i18n_missing()) std::printf("missing %s\n", k.c_str());
  return 0;
}

int render_mock(int argc, char** argv) {
  // "--lang en" al final: la pantalla en otro idioma (las capturas de referencia van en español).
  std::string lang = "es";
  if (argc >= 6 && !std::strcmp(argv[argc - 2], "--lang")) {
    lang = argv[argc - 1];
    argc -= 2;
  }
  if (argc < 4) return usage();
  i18n_init(exe_dir(), lang);
  i18n_clear_missing();
  UiState st;
  font_system_fallback(false);  // el dibujo no depende de las fuentes de la máquina
  st.focus = Z_NONE;  // sin caret, como el mock
  std::string screen = argv[2];
  bool chats = screen == "chats";    // la columna en la pestaña de los chats
  bool menu = screen == "selector";  // el chat con el menú de modelos abierto
  bool voice = screen == "voice";    // el chat pasando a texto lo que se dijo
  bool thinking = screen == "thinking";  // el bicho bailando mientras piensa
  bool title = std::getenv("BICHO_TITLEBAR") != nullptr;  // con la barra de título propia (Windows 10 y 11)
  bool widget = screen == "widget" || screen == "widget-v";  // el widget del escritorio: sus cuatro estados
  if (menu || voice || thinking || widget) {
    st.screen = Screen::Chat;
  } else if (chats) {
    st.screen = Screen::Chat;
  } else if (screen.rfind("chat", 0) == 0) {
    st.screen = Screen::Chat;
    st.active_chat = screen.size() > 4 ? std::atoi(screen.c_str() + 4) : 0;
  } else if (screen == "scan") st.screen = Screen::Scan;
  else if (screen == "settings") st.screen = Screen::Settings;
  else if (screen == "serial") st.screen = Screen::License;  // la prueba terminó: solo el serial
  else if (screen == "restore") st.screen = Screen::Restore;  // bicho.db roto al abrir: ¿restaurar el backup?
  else return usage();
  int w = argc >= 6 ? std::atoi(argv[4]) : 1000;
  int h = argc >= 6 ? std::atoi(argv[5]) : 700;
  const char* out = argv[3];

  Ui ui;
  if (!ui.init()) {
    std::fprintf(stderr, "couldn't load the embedded fonts\n");
    return 1;
  }
  AppData data;
  if (st.screen == Screen::Restore) {
    data.restore_files = "bicho.db";
    data.restore_date = "2026-12-18 17:41";
  }
  demo_fill(data, ui);
  data.models.open = menu;
  data.title_h = title ? kTitleH : 0;
  if (const char* now = std::getenv("BICHO_NOW")) data.now.title = data.now.track = now;  // otro tema sonando
  // La primera lista del chat es la que tiene el reproductor.
  data.player_name = "Winamp";
  for (const Message& m : data.chats.empty() ? std::vector<Message>() : data.chats[0].convo.msgs)
    if (data.sent.empty())
      for (const MsgTrack& x : m.play) data.sent.push_back(x.path);
  if (!data.sent.empty() && std::find(data.sent.begin(), data.sent.end(), data.now.file) == data.sent.end()) data.now.file = data.sent[0];
  if (std::getenv("BICHO_NO_WAVE")) data.wave = 0;  // el avance del tema: la barra lisa
  data.side_tab = chats || std::getenv("BICHO_CHATS") ? 1 : 0;  // BICHO_CHATS: esa pestaña en cualquier pantalla
  data.serial_status = t("serial.trial", (int64_t)9);
  // BICHO_FF=2027-01-02: como la versión friends & family (marca de agua; "serial" = la de vencida).
  if (const char* ff = std::getenv("BICHO_FF")) {
    data.ff_until = ff;
    data.serial_status = t("ff.until", {{"date", ff}});
  }
  data.buy = true;
  for (size_t i = 0; i < i18n_languages().size(); ++i)
    if (i18n_languages()[i].code == i18n_lang()) data.language = (int)i;
  // Voz a texto: small bajado y en uso, medium bajando. BICHO_NO_WHISPER: como en Windows de 32 bits
  // (la voz solo por Google: ni "whisper / google" ni los modelos).
  data.voice_local_ok = !std::getenv("BICHO_NO_WHISPER");
  // BICHO_NO_MIC: una PC sin micrófono (sin sus botones; en ajustes, "no hay micrófono").
  data.mic_ok = !std::getenv("BICHO_NO_MIC");
  // En escanear: "⚠ re-etiquetar todo" (con BICHO_RETAG, la pregunta abierta).
  data.scan.retag_tags = 1949;
  data.scan.retag_confirm = std::getenv("BICHO_RETAG") != nullptr;
  data.scan.tag_model = "nvidia \xC2\xB7 deepseek-flash";  // la última pasada con el LLM
  data.scan.tag_time = (int64_t)std::time(nullptr) - 5 * 60;
  data.scan.tag_ms = 38400;
  data.scan.tag_gen_ms = 196300;
  data.scan.tag_in = 142810;
  data.scan.tag_out = 18450;
  if (!data.mic_ok) data.settings_err[SS_VOICE] = t("mic.none");
  if (!data.voice_local_ok) data.voice_engine = 1;
  for (const VoiceModel& m : voice_models()) {
    if (!data.voice_local_ok) break;
    AppData::VoiceRow r;
    r.name = m.id;
    r.size = m.mb < 1000 ? num(m.mb) + " MB" : num1(m.mb / 1000.0) + " GB";
    r.desc = t((std::string("voice.desc.") + m.id).c_str());
    r.recommended = m.recommended;
    r.ready = r.selected = std::string(m.id) == "small";
    r.downloading = std::string(m.id) == "medium";
    r.status = r.downloading ? "45%" : "";
    data.voice.push_back(r);
  }
  data.mic_button = 1;  // los de fábrica: atrás, y se manda solo
  data.mic_send = 1;
  // Lo que se está escribiendo en el mock: "poneme algo de slay" y abajo, "en tu colección: Slayer (7 discos)".
  if (st.screen == Screen::Chat && !menu && !voice && !thinking && !widget) {
    data.prompt.set_text("poneme algo de slay");
    data.hint_on = true;
    data.hint_bands = {{"Slayer", 7}};
  }
  data.mic_hold = 1;
  if (thinking && !data.chats.empty()) {
    Message u;
    u.kind = Message::User;
    u.src = "dame grindcore!!!";
    data.chats[0].convo.add(u);
    Message m;
    m.kind = Message::Bicho;
    m.busy = true;
    m.busy_ms = 400;
    data.chats[0].convo.add(m);
    data.chats[0].convo.scroll_to_bottom();
  }
  if (voice) {
    data.mic = AppData::MicState::Transcribing;
    data.mic_ms = 400;
    data.stt_bubble = true;
    if (!data.chats.empty()) {
      Message m;
      m.kind = Message::User;
      m.busy = true;
      m.busy_ms = 400;
      data.chats[0].convo.add(m);
      data.chats[0].convo.scroll_to_bottom();
    }
  }
  if (widget) return render_widget(ui, data, out, screen == "widget-v");
  Canvas cv;
  cv.resize(w, h);
  ui.draw(cv, st, data);
  if (st.screen == Screen::Chat && st.active_chat == 3) {
    // El chat largo arranca abajo de todo; el layout se hace en el primer cuadro.
    ui.draw(cv, st, data);
  }

  if (!write_png(cv, out)) {
    std::fprintf(stderr, "couldn't write %s\n", out);
    return 1;
  }
  std::printf("%s (%dx%d)\n", out, w, h);
  for (const std::string& k : i18n_missing()) std::printf("missing %s\n", k.c_str());
  return 0;
}

// --- Escáner desde la consola ----------------------------------------------------------

std::string arg_db(std::vector<std::string>& args) {
  for (size_t i = 0; i + 1 < args.size(); ++i)
    if (args[i] == "--db") {
      std::string d = args[i + 1];
      args.erase(args.begin() + i, args.begin() + i + 2);
      return d;
    }
  return join_path(data_dir(), "bicho.db");
}

int cmd_scan(std::vector<std::string> args) {
  bool explicit_db = false;
  for (const std::string& a : args) explicit_db = explicit_db || a == "--db";
  std::string db = arg_db(args);
  Config cfg;
  // Con --db no se toca el ini: las raíces salen del mismo índice.
  std::vector<std::string> roots;
  if (explicit_db) {
    Db d;
    if (d.open(db)) {
      sqlite3_stmt* s = nullptr;
      sqlite3_prepare_v2(d.raw(), "SELECT DISTINCT root FROM albums", -1, &s, nullptr);
      while (s && sqlite3_step(s) == SQLITE_ROW) roots.push_back((const char*)sqlite3_column_text(s, 0));
      sqlite3_finalize(s);
    }
  } else {
    cfg.load(join_path(data_dir(), "bicho.ini"));
    roots = cfg.roots;
  }
  std::vector<std::string> paths(args.begin() + 2, args.end());
  if (paths.empty()) paths = roots;
  if (paths.empty()) {
    std::fprintf(stderr, "no folders to scan\n");
    return 2;
  }
  RootPlan plan = plan_roots(paths, roots);
  if (!explicit_db) {
    cfg.roots = plan.roots;
    cfg.save();
  }
  std::printf("index: %s\n", db.c_str());
  Scanner sc;
  if (!sc.start(db, plan, nullptr)) return 1;
  int printed = 0;
  for (;;) {
    ScanStatus s = sc.snapshot();
    int first = s.log_total - (int)s.log.size();
    for (int i = std::max(printed, first); i < s.log_total; ++i) {
      const ScanLogLine& l = s.log[i - first];
      std::printf("%s  %s\n", l.ok ? "ok " : "err", l.text.c_str());
    }
    printed = s.log_total;
    if (!s.busy()) {
      if (s.phase == ScanStatus::Failed) {
        std::printf("FAIL %s\n", s.error.c_str());
        return 1;
      }
      std::printf("%s (%d read, %d unchanged, %d removed, %.1f s)\n", scan_summary(s).c_str(), s.read,
                  s.skipped, s.removed, s.seconds);
      return 0;
    }
    sleep_ms(100);
  }
}

int cmd_stats(std::vector<std::string> args) {
  std::string db = arg_db(args);
  Db d;
  std::string err;
  if (!file_info(db).exists || !d.open(db, &err)) {
    std::fprintf(stderr, "no index at %s %s\n", db.c_str(), err.c_str());
    return 1;
  }
  IndexStats s = d.stats();
  std::printf("%s albums \xC2\xB7 %s tracks \xC2\xB7 %s artists \xC2\xB7 %s .nfo \xC2\xB7 %lld roots \xC2\xB7 %lld hours\n",
              thousands(s.albums).c_str(), thousands(s.tracks).c_str(), thousands(s.artists).c_str(),
              thousands(s.nfos).c_str(), (long long)s.roots, (long long)(s.seconds / 3600));
  return 0;
}

// Opciones del reproductor: --player winamp|audacious y --path exe (si no, las del ini).
Player* cli_player(std::vector<std::string>& args) {
  Config cfg;
  cfg.load(join_path(data_dir(), "bicho.ini"));
  if (!cfg.navidrome_url.empty()) remote_set_key(cfg.navidrome_url, cfg.navidrome_key);  // los links de sus temas
  int kind = cfg.player;
  std::string exe;
  for (size_t i = 0; i + 1 < args.size();) {
    if (args[i] == "--player") {
      kind = args[i + 1] == "winamp" ? PLAYER_WINAMP : PLAYER_AUDACIOUS;
      args.erase(args.begin() + i, args.begin() + i + 2);
    } else if (args[i] == "--path") {
      exe = args[i + 1];
      args.erase(args.begin() + i, args.begin() + i + 2);
    } else {
      ++i;
    }
  }
  if (exe.empty()) exe = cfg.player_path[kind];
  return make_player(kind, exe);
}

// search / play: el resto de los argumentos es el pedido.
// browse <texto>: la búsqueda directa del chat (sin LLM): artistas, discos y temas que coinciden.
int cmd_browse(std::vector<std::string> args) {
  std::string db_path = arg_db(args);
  std::string query;
  for (size_t i = 2; i < args.size(); ++i) query += (query.empty() ? "" : " ") + args[i];
  if (query.empty()) return usage();
  Db db;
  if (!db.open(db_path)) {
    std::fprintf(stderr, "can't open %s\n", db_path.c_str());
    return 1;
  }
  Library lib;
  lib.load(db);
  double t0 = now_ms();
  DjAnswer a = dj_browse(lib, query);
  std::printf("%s\n", a.text.c_str());
  for (const std::string& l : a.lines) std::printf("  %s\n", l.c_str());
  std::printf("(%.1f ms)\n", now_ms() - t0);
  return 0;
}

// The player was closed and just started: wait until it has the list (status() hands it over).
void wait_started(Player& p) {
  for (int i = 0; i < 400 && p.starting(); ++i) {
    p.status();
    sleep_ms(100);
  }
}

int cmd_search(std::vector<std::string> args, bool play) {
  bool enqueue = false;
  for (size_t i = 0; i < args.size(); ++i)
    if (args[i] == "--enqueue") {
      enqueue = true;
      args.erase(args.begin() + i);
      break;
    }
  std::string db_path = arg_db(args);
  std::unique_ptr<Player> player(play ? cli_player(args) : nullptr);
  std::string query;
  for (size_t i = 2; i < args.size(); ++i) query += (query.empty() ? "" : " ") + args[i];
  if (query.empty()) return usage();
  Db db;
  if (!file_info(db_path).exists || !db.open(db_path)) {
    std::fprintf(stderr, "no index at %s\n", db_path.c_str());
    return 1;
  }
  Library lib;
  lib.load(db);
  Searcher se;
  se.build(lib);
  double t0 = now_ms();
  SearchResult r = se.search(query);
  double ms = now_ms() - t0;
  DjAnswer a = dj_answer(lib, r, query, player ? player->name() : "");
  std::printf("%s\n", a.text.c_str());
  for (const std::string& l : a.lines) std::printf("  %s\n", l.c_str());
  std::printf("(%.1f ms, score %.2f)\n", ms, r.score);
  if (!play || a.play.empty()) return a.play.empty() ? 1 : 0;
  std::vector<PlaylistItem> items;
  for (const MsgTrack& m : a.play) {
    std::string p = lib.playable(m.path);
    if (!p.empty()) items.push_back({p, m.title, m.duration_s});
  }
  std::string m3u = join_path(data_dir(), "bicho.m3u8");
  std::string err;
  if (!write_playlist(m3u, items) || !player->open(m3u, enqueue, &err)) {
    std::printf("FAIL %s\n", err.empty() ? ("couldn't write " + m3u).c_str() : err.c_str());
    return 1;
  }
  wait_started(*player);
  return 0;
}

// Saca "--nombre valor" de los argumentos.
std::string take_opt(std::vector<std::string>& args, const char* name) {
  for (size_t i = 0; i + 1 < args.size(); ++i)
    if (args[i] == name) {
      std::string v = args[i + 1];
      args.erase(args.begin() + i, args.begin() + i + 2);
      return v;
    }
  return "";
}
bool take_flag(std::vector<std::string>& args, const char* name) {
  for (size_t i = 0; i < args.size(); ++i)
    if (args[i] == name) {
      args.erase(args.begin() + i);
      return true;
    }
  return false;
}

// El LLM: el de bicho.ini, o --host http://... / --key nvapi-..., y --model
// (un nombre, o "ollama:..." / "nvidia:..." para elegir entre los de bicho.ini).
LlmConfig cli_llm(std::vector<std::string>& args) {
  Config cfg;
  cfg.load(join_path(data_dir(), "bicho.ini"));
  if (!cfg.navidrome_url.empty()) remote_set_key(cfg.navidrome_url, cfg.navidrome_key);
  std::string host = take_opt(args, "--host"), key = take_opt(args, "--key"), model = take_opt(args, "--model");
  std::string ca = take_opt(args, "--ca");
  std::string prov = take_opt(args, "--provider");  // deepseek: su clave es sk-..., como la de OpenAI
  if (ca.empty()) ca = cfg.ca_file;
  if (!ca.empty()) https_set_ca_file(ca);
  https_set_keep_alive(cfg.keep_alive || take_flag(args, "--keep-alive"));
  if (!host.empty()) return llm_make(LlmKind::Ollama, host, model);
  std::string base = take_opt(args, "--base");      // otra dirección para ese proveedor (pruebas)
  if (!key.empty()) {
    LlmConfig k = llm_make(prov == "deepseek" ? LlmKind::DeepSeek : llm_kind_from_key(key), key, model);
    if (!base.empty()) k.base = base;
    return k;
  }
  if (starts_with(model, "ollama:") || starts_with(model, "nvidia:") || starts_with(model, "deepseek:") ||
      starts_with(model, "google:") || starts_with(model, "openai:") || starts_with(model, "openrouter:"))
    return llm_config(cfg, model);
  LlmConfig c = llm_config(cfg);
  if (!model.empty()) c.model = model;
  return c;
}

int cmd_models(std::vector<std::string> args) {
  LlmConfig c = cli_llm(args);
  std::vector<std::string> names;
  std::string err;
  if (!llm_models(c, names, &err)) {
    std::printf("FAIL %s\n", err.c_str());
    return 1;
  }
  std::string pick = c.kind == LlmKind::Ollama ? ollama_pick_model(names) : c.model;
  for (const std::string& n : names) std::printf("%s %s\n", n == pick ? "*" : " ", n.c_str());
  return 0;
}

// Un pedido entero por el cerebro, como en la ventana. -v muestra los pasos.
int cmd_ask(std::vector<std::string> args) {
  bool verbose = take_flag(args, "-v");
  std::string playing = take_opt(args, "--playing");  // simular lo que suena: un tema de la colección
  std::string at = take_opt(args, "--at");      // y en qué segundo va (para save_moment)
  LlmConfig c = cli_llm(args);
  std::string db_path = arg_db(args);
  std::string query;
  for (size_t i = 2; i < args.size(); ++i) query += (query.empty() ? "" : " ") + args[i];
  if (query.empty()) return usage();
  Db db;
  if (!file_info(db_path).exists || !db.open(db_path)) {
    std::fprintf(stderr, "no index at %s\n", db_path.c_str());
    return 1;
  }
  Library lib;
  lib.load(db);
  Searcher se;
  se.build(lib);
  BrainRequest req;
  req.text = query;
  req.db_path = db_path;
  if (!playing.empty()) {
    SearchResult r = se.search(playing);
    if (r.tracks.empty()) {
      std::fprintf(stderr, "can't find \"%s\" for --playing\n", playing.c_str());
      return 1;
    }
    req.now_track = r.tracks[0];
    req.now_playing = now_playing_desc(lib, req.now_track);
    req.now_file = lib.track_key(req.now_track);
    req.now_pos_s = at.empty() ? 0 : std::atoi(at.c_str());
    if (verbose) std::printf("playing: %s\n", req.now_playing.c_str());
  }
  double t0 = now_ms();
  BrainResult r = brain_answer(c, lib, se, req);
  double ms = now_ms() - t0;
  if (verbose) std::printf("%s---\n", r.log.c_str());
  std::printf("%s\n", r.answer.text.c_str());
  for (const std::string& l : r.answer.lines) std::printf("  %s\n", l.c_str());
  if (r.answer.start_s >= 0) std::printf("  (starts at %s)\n", format_time(r.answer.start_s).c_str());
  if (!r.llm_error.empty()) std::printf(r.llm_cut ? "(cut halfway: %s)\n" : "(no LLM: %s)\n", r.llm_error.c_str());
  std::printf("(%s, mode %s, %.1f s)\n", r.used_llm ? llm_kind_name(c.kind) : "direct search", r.mode.c_str(),
              ms / 1000);
  return 0;
}

// Conversaciones de prueba: cada línea es un pedido; una línea vacía empieza otra conversación; "#",
// comentario. Cada pedido va con el chat anterior como en la ventana (pedidos, pasos y respuestas), y
// se muestra el paso a paso para ver qué hizo el LLM.
int cmd_try(std::vector<std::string> args) {
  LlmConfig c = cli_llm(args);
  std::string db_path = arg_db(args);
  if (args.size() < 3) return usage();
  std::string txt;
  if (!read_file(args[2], txt, 1 << 20)) {
    std::fprintf(stderr, "can't read %s\n", args[2].c_str());
    return 1;
  }
  Db db;
  if (!file_info(db_path).exists || !db.open(db_path)) {
    std::fprintf(stderr, "no index at %s\n", db_path.c_str());
    return 1;
  }
  Library lib;
  lib.load(db);
  Searcher se;
  se.build(lib);
  std::vector<LlmMsg> hist;
  std::vector<int> own;  // la lista que va armando el usuario
  int now = -1;          // lo que "suena": el primero de lo último que puso
  int vol = 70;          // y el volumen del reproductor de mentira
  std::vector<int> queue;  // y la lista que tiene el reproductor
  int convo = 0;
  bool fresh = true;
  for (std::string line : split(txt, '\n')) {
    line = trim(line);
    if (line.empty()) {
      hist.clear();
      own.clear();
      now = -1;
      queue.clear();
      fresh = true;
      continue;
    }
    if (line[0] == '#') continue;
    // "@now 5952": pasó a sonar ese tema (tracks.id) sin que lo pusiera el bicho.
    if (line.compare(0, 5, "@now ") == 0) {
      now = lib.track_index(std::atoll(line.c_str() + 5));
      queue.clear();
      continue;
    }
    if (fresh) std::printf("\n======== conversation %d\n", ++convo);
    fresh = false;
    BrainRequest req;
    req.text = line;
    req.db_path = db_path;
    req.history = hist;
    req.playlist = own;
    if (now >= 0) {
      req.now_track = now;
      req.now_playing = now_playing_desc(lib, now);
      req.now_file = lib.track_key(now);
      req.now_pos_s = 30;
      req.now_volume = vol;
      req.queue = queue;
      req.queue_is_playlist = queue == own;
    }
    double t0 = now_ms();
    BrainResult r = brain_answer(c, lib, se, req);
    std::printf("\n>>> %s\n%s---\n%s\n", line.c_str(), r.log.c_str(), r.answer.text.c_str());
    for (const std::string& l : r.answer.lines) std::printf("  %s\n", l.c_str());
    if (r.volume >= 0) std::printf("  [volume: %d]\n", vol = r.volume);
    for (int t : r.removed) {
      std::printf("  [out of the player: %s]\n", now_playing_desc(lib, t).c_str());
      auto at = std::find(queue.begin(), queue.end(), t);
      if (at == queue.end()) continue;
      at = queue.erase(at);
      if (t == now) now = at != queue.end() ? *at : -1;
    }
    if (r.own_changed) {
      std::printf("  [playlist%s: %d]\n", r.own_play ? ", playing" : "", (int)r.own.play.size());
      for (const std::string& l : r.own.lines) std::printf("  * %s\n", l.c_str());
      own.clear();
      for (const MsgTrack& m : r.own.play) own.push_back(lib.find_path(m.path));
    }
    const std::vector<MsgTrack>* put = r.own_play ? &r.own.play : !r.answer.play.empty() && !r.answer.show_only ? &r.answer.play : nullptr;
    if (put && !put->empty()) {
      queue.clear();
      for (const MsgTrack& m : *put) queue.push_back(lib.find_path(m.path));
      now = queue[0];
    }
    if (!r.llm_error.empty()) std::printf(r.llm_cut ? "(cut halfway: %s)\n" : "(no LLM: %s)\n", r.llm_error.c_str());
    std::printf("(%.1f s)\n", (now_ms() - t0) / 1000);
    std::fflush(stdout);
    hist.push_back({"user", line});
    // Como en la ventana: los pasos pasan por el JSON que se guarda.
    for (const LlmMsg& m : brain_steps_parse(brain_steps_json(r.steps))) hist.push_back(m);
    hist.push_back({"assistant", r.answer.text});
  }
  return 0;
}

// Busca las bandas del índice en un volcado de masters de Discogs (todas: lo anterior se reemplaza).
int cmd_discogs(std::vector<std::string> args) {
  std::string db_path = arg_db(args);
  if (args.size() < 3) {
    std::fprintf(stderr, "usage: bicho-cli discogs discogs_YYYYMMDD_masters.xml.gz [--db bicho.db]\n");
    return 2;
  }
  Db db;
  if (!file_info(db_path).exists || !db.open(db_path)) {
    std::fprintf(stderr, "no index at %s\n", db_path.c_str());
    return 1;
  }
  double t0 = now_ms();
  DiscogsProgress p;
  std::string err;
  bool ok = discogs_import(args[2], db, false, nullptr, [&](const DiscogsProgress& s) {
    std::printf("\r%3d%%  %lld albums, %lld matches", s.percent(), (long long)s.masters, (long long)s.matched);
    std::fflush(stdout);
  }, &p, &err);
  std::printf("\n");
  if (!ok) {
    std::fprintf(stderr, "%s\n", err.c_str());
    return 1;
  }
  std::printf("done: %d bands looked up in %lld albums, %lld matches (%.1f s)\n", p.bands, (long long)p.masters,
              (long long)p.matched, (now_ms() - t0) / 1000);
  return 0;
}

// Fase 7: etiquetar las bandas sin etiquetar (Discogs + LLM). -v muestra cada banda.
int cmd_tag(std::vector<std::string> args) {
  bool verbose = take_flag(args, "-v");
  bool no_llm = take_flag(args, "--no-llm");
  TagOptions o;
  o.llm = cli_llm(args);
  if (no_llm) o.llm.kind = LlmKind::None;
  std::string db_path = arg_db(args);
  if (!file_info(db_path).exists) {
    std::fprintf(stderr, "no index at %s\n", db_path.c_str());
    return 1;
  }
  size_t shown = 0;
  double t0 = now_ms();
  TagStatus st = tag_artists(db_path, o, nullptr, [&](const TagStatus& s) {
    if (!verbose) return;
    for (; shown < s.log.size(); ++shown) std::printf("  %s\n", s.log[shown].c_str());
    std::fflush(stdout);
  });
  if (verbose)
    for (; shown < st.log.size(); ++shown) std::printf("  %s\n", st.log[shown].c_str());
  std::printf("%s: %d / %d bands, %d with Discogs data%s (%.1f s)\n",
              st.phase == TagStatus::Done ? "done" : st.phase == TagStatus::Failed ? "FAIL" : "stopped", st.done,
              st.total, st.dg_found, st.no_dump ? " (no dump)" : "", (now_ms() - t0) / 1000);
  if (!st.error.empty()) std::printf("%s\n", st.error.c_str());
  return st.phase == TagStatus::Failed ? 1 : 0;
}

// Las bandas con sus etiquetas. "*" = corregida a mano; "?" = sin etiquetar.
int cmd_bands(std::vector<std::string> args) {
  std::string db_path = arg_db(args);
  Db db;
  if (!file_info(db_path).exists || !db.open(db_path)) {
    std::fprintf(stderr, "no index at %s\n", db_path.c_str());
    return 1;
  }
  for (const ArtistRow& r : db.artist_rows()) {
    if (!r.albums) continue;
    std::printf("%s %s \xC2\xB7 [%s] %s%s%s\n", r.locked ? "*" : r.tagged ? " " : "?", r.name.c_str(), r.genres.c_str(),
                r.country.c_str(), r.notes.empty() ? "" : " \xC2\xB7 ", r.notes.c_str());
  }
  return 0;
}

// Corrección a mano: queda fija (el etiquetado no la vuelve a tocar).
int cmd_fix(std::vector<std::string> args) {
  std::string db_path = arg_db(args);
  std::string name, genres, country, notes;
  bool g = false, c = false, n = false;
  for (size_t i = 2; i < args.size(); ++i) {
    const std::string& a = args[i];
    if (starts_with(a, "genres=")) g = true, genres = a.substr(7);
    else if (starts_with(a, "country=")) c = true, country = a.substr(8);
    else if (starts_with(a, "notes=")) n = true, notes = a.substr(6);
    else name += (name.empty() ? "" : " ") + a;
  }
  if (name.empty() || (!g && !c && !n)) return usage();
  if (g) {
    std::string clean;
    for (const std::string& x : split(genres, ';'))
      if (!trim(x).empty()) clean += (clean.empty() ? "" : "; ") + lower_ascii(trim(x));
    genres = clean;
  }
  Db db;
  if (!file_info(db_path).exists || !db.open(db_path)) {
    std::fprintf(stderr, "no index at %s\n", db_path.c_str());
    return 1;
  }
  std::string real;
  if (!db.fix_artist(name, g ? &genres : nullptr, c ? &country : nullptr, n ? &notes : nullptr, &real)) {
    std::fprintf(stderr, "no band \"%s\" in the index\n", name.c_str());
    return 1;
  }
  std::printf("fixed: %s\n", real.c_str());
  return 0;
}

// Los chats guardados: "título · N mensajes", el más reciente primero. Con -v, los mensajes.
int cmd_chats(std::vector<std::string> args) {
  bool verbose = take_flag(args, "-v");
  std::string db_path = arg_db(args);
  ChatStore st;
  std::string err;
  if (!file_info(db_path).exists || !st.open(db_path, &err)) {
    std::fprintf(stderr, "no database at %s %s\n", db_path.c_str(), err.c_str());
    return 1;
  }
  for (const ChatRow& r : st.list()) {
    std::vector<Message> ms = st.load(r.id);
    std::printf("%s \xC2\xB7 %d messages\n", r.title.c_str(), (int)ms.size());
    if (!verbose) continue;
    for (const Message& m : ms) {
      if (m.kind == Message::Tracks) std::printf("    [list of %d tracks, %s]\n", (int)m.play.size(), m.mode ? "enqueue" : "replace");
      else std::printf("    %s %s\n", m.kind == Message::User ? ">" : " ", m.src.c_str());
      if (!m.meta.empty()) {
        std::string rate = tok_rate(m.tokens, m.gen_ms);
        std::string stats = rate.empty() ? "" : " " + rate + ", " + std::to_string(m.tokens) + " tokens";
        std::printf("      {%s}%s\n", m.meta.c_str(), stats.c_str());
      }
    }
  }
  return 0;
}

// La tapa que usaría la barra para una carpeta (con el primer audio que haya, por los tags).
int cmd_cover(const std::vector<std::string>& args) {
  if (args.size() < 3) return usage();
  std::string dir = args[2], track;
  std::vector<DirEntry> es;
  list_dir(dir, es);
  for (const DirEntry& e : es)
    if (!e.is_dir && (ends_with_icase(e.name, ".mp3") || ends_with_icase(e.name, ".flac"))) {
      track = join_path(dir, e.name);
      break;
    }
  Image img = find_cover(dir, track, 256);
  if (img.empty()) {
    std::printf("no cover\n");
    return 1;
  }
  std::printf("cover: %dx%d\n", img.w, img.h);
  if (args.size() > 3 && !stbi_write_png(args[3].c_str(), img.w, img.h, 4, img.rgba.data(), img.w * 4)) return 1;
  return 0;
}

int cmd_now(std::vector<std::string> args) {
  std::unique_ptr<Player> player(cli_player(args));
  NowPlaying np = player->status();
  if (!np.running) {
    std::printf("%s is not open\n", player->name());
    return 1;
  }
  const char* st = np.state == NowPlaying::Playing ? "playing" : np.state == NowPlaying::Paused ? "paused" : "stopped";
  std::printf("%s: %s\n  file: %s\n  title: %s\n  %s / %s\n", player->name(), st, np.file.c_str(),
              np.title.c_str(), format_time(np.pos_s).c_str(), format_time(np.len_s).c_str());
  std::printf("  volume: %d\n", np.volume);
  return 0;
}

int cmd_control(std::vector<std::string> args) {
  std::unique_ptr<Player> player(cli_player(args));
  if (args.size() < 3) return usage();
  const std::string& c = args[2];
  if (c == "remove") return args.size() > 3 && player->remove(args[3]) ? 0 : 1;
  PlayerCmd cmd = c == "pause" ? PlayerCmd::Pause : c == "stop" ? PlayerCmd::Stop : c == "next" ? PlayerCmd::Next
                  : c == "prev" ? PlayerCmd::Prev : PlayerCmd::Play;
  return player->command(cmd) ? 0 : 1;
}

int cmd_gen_sample(const std::vector<std::string>& args) {
  if (args.size() < 3) return usage();
  std::string err;
  if (!make_sample_collection(args[2], &err)) {
    std::fprintf(stderr, "%s\n", err.c_str());
    return 1;
  }
  std::printf("sample in %s\n", args[2].c_str());
  return 0;
}

// bicho-cli voice get <model>: baja un modelo de voz a texto (como el "bajar" de ajustes).
// bicho-cli voice <file.wav> [model]: lo pasa a texto con bicho-whisper (WAV de 16 bits, mono, 16 kHz).
// Prueba de Jellyfin (usuario y contraseña en JELLYFIN_USER / JELLYFIN_PASS):
//   bicho-cli jellyfin <url> info                      el server, cuántos temas y los reproductores conectados
//   bicho-cli jellyfin <url> search <texto>            temas que coinciden
//   bicho-cli jellyfin <url> play <sesión> <texto>     toca en ese reproductor los temas que coinciden
//   bicho-cli jellyfin <url> cmd <sesión> <comando>    Pause, Unpause, NextTrack, PreviousTrack, Stop
//   bicho-cli jellyfin <url> volume <sesión> <0-100>
int cmd_jellyfin(const std::vector<std::string>& args) {
  if (args.size() < 4) return usage();
  const char* user = std::getenv("JELLYFIN_USER");
  const char* pass = std::getenv("JELLYFIN_PASS");
  const char* key = std::getenv("JELLYFIN_API_KEY");
  if ((!user || !pass) && !key) {
    std::fprintf(stderr, "set JELLYFIN_USER and JELLYFIN_PASS, or JELLYFIN_API_KEY\n");
    return 1;
  }
  Jellyfin jf;
  std::string err;
  if (!(user && pass ? jf.login(args[2], user, pass, &err) : jf.use_key(args[2], key, &err))) {
    std::fprintf(stderr, "login failed: %s\n", err.c_str());
    return 1;
  }
  std::printf("%s: logged in\n", jf.server_name.c_str());
  auto ticks = [](int64_t t) {
    int s = (int)(t / 10000000);
    char b[16];
    std::snprintf(b, sizeof b, "%d:%02d", s / 60, s % 60);
    return std::string(b);
  };
  const std::string& what = args[3];
  if (what == "info") {
    int songs = 0, albums = 0, artists = 0;
    if (jf.counts(&songs, &albums, &artists, &err)) std::printf("%d songs, %d albums, %d artists\n", songs, albums, artists);
    else std::printf("counts: %s\n", err.c_str());
    std::vector<JfSession> ss;
    if (!jf.sessions(&ss, &err)) {
      std::fprintf(stderr, "sessions: %s\n", err.c_str());
      return 1;
    }
    for (const JfSession& s : ss) {
      std::printf("session %s  %s on %s (%s)%s\n", s.id.c_str(), s.client.c_str(), s.device.c_str(), s.user.c_str(),
                  s.remote ? "  [remote control]" : "");
      if (s.has_item)
        std::printf("    %s %s - %s [%s / %s] vol %d\n    %s\n", s.paused ? "paused" : "playing", s.now.artist.c_str(),
                    s.now.name.c_str(), ticks(s.pos_ticks).c_str(), ticks(s.now.ticks).c_str(), s.volume,
                    s.now.path.c_str());
    }
    return 0;
  }
  if (what == "search" && args.size() >= 5) {
    std::vector<JfItem> items;
    if (!jf.search(args[4], 20, &items, &err)) {
      std::fprintf(stderr, "search: %s\n", err.c_str());
      return 1;
    }
    for (const JfItem& it : items)
      std::printf("%s  %s - %s (%s) %s\n    %s\n", it.id.c_str(), it.artist.c_str(), it.name.c_str(), it.album.c_str(),
                  ticks(it.ticks).c_str(), it.path.c_str());
    return 0;
  }
  if (what == "play" && args.size() >= 6) {
    std::vector<JfItem> items;
    if (!jf.search(args[5], 50, &items, &err)) {
      std::fprintf(stderr, "search: %s\n", err.c_str());
      return 1;
    }
    std::vector<std::string> ids;
    for (const JfItem& it : items) ids.push_back(it.id);
    if (ids.empty() || !jf.play(args[4], ids, "PlayNow", &err)) {
      std::fprintf(stderr, "play: %s\n", ids.empty() ? "nothing found" : err.c_str());
      return 1;
    }
    std::printf("sent %zu songs\n", ids.size());
    return 0;
  }
  if (what == "cmd" && args.size() >= 6) {
    if (!jf.command(args[4], args[5], &err)) {
      std::fprintf(stderr, "cmd: %s\n", err.c_str());
      return 1;
    }
    std::printf("ok\n");
    return 0;
  }
  if (what == "volume" && args.size() >= 6) {
    if (!jf.set_volume(args[4], std::atoi(args[5].c_str()), &err)) {
      std::fprintf(stderr, "volume: %s\n", err.c_str());
      return 1;
    }
    std::printf("ok\n");
    return 0;
  }
  return usage();
}

// Prueba de un servidor Subsonic / OpenSubsonic (Navidrome), con la clave en NAVIDROME_KEY:
//   bicho-cli navidrome <url> info                  el servidor, cuántos temas y artistas
//   bicho-cli navidrome <url> search <texto>        temas que coinciden
//   bicho-cli navidrome <url> play [--mp3] <texto>  esos temas, en orden de disco, a Winamp por la red
//   bicho-cli navidrome <url> sync <bicho.db>       baja el catálogo entero a ese índice
// stt <archivo.wav> [idioma]: voz a texto con Gemini (la clave: GOOGLE_KEY o [google] key del ini).
// El WAV, mono de 16 kHz y 16 bits, como lo graba el micrófono.
// play-at <lista.m3u8> <n>: la manda al reproductor y hace sonar el tema n (desde 0), como el ▶ de un
// tema en el chat; muestra qué suena durante 12 s.
int cmd_play_at(std::vector<std::string> args) {
  if (args.size() < 4) return usage();
  Config cfg;
  cfg.load(join_path(data_dir(), "bicho.ini"));
  std::string text;
  if (!read_file(args[2], text)) return 1;
  std::vector<std::string> files;
  for (const std::string& l : split(text, '\n'))
    if (!trim(l).empty() && trim(l)[0] != '#') files.push_back(trim(l));
  int n = std::atoi(args[3].c_str());
  if (n < 0 || n >= (int)files.size()) return 1;
  PlayerMonitor mon;
  mon.set_player(cfg.player, cfg.player_path[cfg.player]);
  mon.start([] {});
  std::string err;
  if (!mon.open(args[2], false, &err, n, files[n])) {
    std::fprintf(stderr, "%s\n", err.c_str());
    mon.stop();
    return 1;
  }
  for (int i = 0; i < 24; ++i) {
    sleep_ms(500);
    NowPlaying np = mon.now();
    std::string f = np.file;
    size_t k = f.find_last_of("\\/");
    std::printf("%4.1f s: %s %s\n", (i + 1) / 2.0, f == files[n] ? "OK " : "-- ", k == std::string::npos ? f.c_str() : f.c_str() + k + 1);
    std::fflush(stdout);
  }
  mon.stop();
  return 0;
}

int cmd_stt(const std::vector<std::string>& args) {
  if (args.size() < 3) return usage();
  Config cfg;
  cfg.load(join_path(data_dir(), "bicho.ini"));
  const char* env = std::getenv("GOOGLE_KEY");
  std::string key = env && *env ? env : cfg.google_key;
  if (key.empty()) {
    std::fprintf(stderr, "no Google key (GOOGLE_KEY or [google] key)\n");
    return 1;
  }
  std::string wav;
  if (!read_file(args[2], wav) || wav.size() < 44) {
    std::fprintf(stderr, "can't read %s\n", args[2].c_str());
    return 1;
  }
  size_t at = wav.find("data", 12);  // el fmt puede ser de 16 o de 18 bytes
  at = at == std::string::npos ? 44 : at + 8;
  std::vector<int16_t> pcm((wav.size() - at) / 2);
  std::memcpy(pcm.data(), wav.data() + at, pcm.size() * 2);
  std::string model = voice_google_model(cfg.google_models), text, err;
  double t0 = now_ms();
  if (!voice_transcribe_google(key, model, pcm, args.size() > 3 ? args[3] : "", "", &text, &err)) {
    std::fprintf(stderr, "%s\n", err.c_str());
    return 1;
  }
  std::printf("%s (%.1f s): %s\n", model.c_str(), (now_ms() - t0) / 1000, text.c_str());
  return 0;
}

int cmd_navidrome(std::vector<std::string> args) {
  bool mp3 = false;
  for (size_t i = 0; i < args.size(); ++i)
    if (args[i] == "--mp3") {
      mp3 = true;
      args.erase(args.begin() + i);
      break;
    }
  if (args.size() < 4) return usage();
  const char* key = std::getenv("NAVIDROME_KEY");
  if (!key) {
    std::fprintf(stderr, "set NAVIDROME_KEY\n");
    return 1;
  }
  Subsonic sub;
  std::string err;
  if (!sub.connect(args[2], key, &err)) {
    std::fprintf(stderr, "couldn't connect: %s\n", err.c_str());
    return 1;
  }
  std::printf("%s%s\n", sub.server.c_str(), sub.open_subsonic ? " (OpenSubsonic)" : "");
  const std::string& what = args[3];
  if (what == "info") {
    int songs = 0, artists = 0;
    bool scanning = false;
    if (!sub.stats(&songs, &artists, &scanning, &err)) {
      std::fprintf(stderr, "stats: %s\n", err.c_str());
      return 1;
    }
    std::printf("%d songs, %d artists%s\n", songs, artists, scanning ? " (scanning)" : "");
    return 0;
  }
  if (what == "sync") {
    if (args.size() < 5) return usage();
    Db db;
    if (!db.open(args[4], &err)) {
      std::fprintf(stderr, "%s\n", err.c_str());
      return 1;
    }
    std::atomic<bool> cancel{false};
    Subsonic::SyncResult res;
    double t0 = now_ms();
    bool ok = sub.sync(db, false, cancel, [](int done, int total, const std::string& line) {
      if (done % 100 == 0 || done == total) std::printf("%d / %d  %s\n", done, total, line.c_str());
    }, &res, &err);
    if (!ok) {
      std::fprintf(stderr, "sync: %s\n", err.c_str());
      return 1;
    }
    std::printf("%d albums, %d tracks, %d removed (%.1f s)\n", res.albums, res.tracks, res.removed, (now_ms() - t0) / 1000);
    return 0;
  }
  std::string text;
  for (size_t i = 4; i < args.size(); ++i) text += (text.empty() ? "" : " ") + args[i];
  if (text.empty()) return usage();
  std::vector<SubSong> songs;
  if (!sub.search(text, what == "play" ? 100 : 20, &songs, &err)) {
    std::fprintf(stderr, "search: %s\n", err.c_str());
    return 1;
  }
  // En orden de disco: banda, disco, número de tema.
  std::stable_sort(songs.begin(), songs.end(), [](const SubSong& a, const SubSong& b) {
    if (a.artist != b.artist) return a.artist < b.artist;
    if (a.album != b.album) return a.album < b.album;
    return a.track < b.track;
  });
  for (const SubSong& s : songs)
    std::printf("  %s - %s [%s %d] %d:%02d %s\n", s.artist.c_str(), s.title.c_str(), s.album.c_str(), s.year,
                s.duration_s / 60, s.duration_s % 60, s.suffix.c_str());
  if (what == "search") return 0;
  if (what != "play" || songs.empty()) return songs.empty() ? 1 : usage();
  std::vector<PlaylistItem> items;
  for (const SubSong& s : songs) items.push_back({sub.stream_url(s.id, mp3 ? 320 : 0), s.artist + " - " + s.title, s.duration_s});
  std::unique_ptr<Player> player(cli_player(args));
  std::string m3u = join_path(data_dir(), "bicho.m3u8");
  if (!write_playlist(m3u, items) || !player->open(m3u, false, &err)) {
    std::printf("FAIL %s\n", err.empty() ? ("couldn't write " + m3u).c_str() : err.c_str());
    return 1;
  }
  wait_started(*player);
  std::printf("sent %zu songs to %s\n", items.size(), player->name());
  return 0;
}

int cmd_voice(const std::vector<std::string>& args) {
  if (args.size() < 3) return usage();
  std::string dir = data_dir();
  if (args[2] == "get") {
    const VoiceModel* m = args.size() > 3 ? voice_model(args[3]) : nullptr;
    if (!m) {
      std::fprintf(stderr, "models:");
      for (const VoiceModel& v : voice_models()) std::fprintf(stderr, " %s", v.id);
      std::fprintf(stderr, "\n");
      return 2;
    }
    std::atomic<int64_t> done{0}, total{0};
    std::atomic<bool> finished{false};
    std::string err;
    bool ok = false;
    Thread th;
    th.start([&] {
      ok = voice_download(dir, *m, &done, &total, nullptr, &err);
      finished = true;
    });
    while (!finished) {
      sleep_ms(500);
      std::fprintf(stderr, "\r%lld / %lld MB", (long long)(done / 1000000), (long long)(total / 1000000));
    }
    th.join();
    if (!ok) {
      std::fprintf(stderr, "\n%s\n", err.c_str());
      return 1;
    }
    std::printf("\n%s\n", voice_model_path(dir, *m).c_str());
    return 0;
  }
  Config cfg;
  cfg.load(join_path(dir, "bicho.ini"));
  const VoiceModel* m = voice_model(args.size() > 3 ? args[3] : cfg.voice_model);
  if (!m || !voice_model_ready(dir, *m)) {
    std::fprintf(stderr, "no model: bicho-cli voice get small\n");
    return 1;
  }
  std::string wav;
  if (!read_file(args[2], wav)) {
    std::fprintf(stderr, "can't read %s\n", args[2].c_str());
    return 1;
  }
  size_t at = wav.find("data");
  if (wav.compare(0, 4, "RIFF") != 0 || at == std::string::npos || at + 8 > wav.size()) {
    std::fprintf(stderr, "not a WAV file\n");
    return 1;
  }
  std::vector<int16_t> pcm((wav.size() - at - 8) / 2);
  std::memcpy(pcm.data(), wav.data() + at + 8, pcm.size() * 2);
  std::string text, err;
  if (!voice_transcribe(voice_model_path(dir, *m), pcm, args.size() > 4 ? args[4] : cfg.voice_lang, &text, &err)) {
    std::fprintf(stderr, "%s\n", err.c_str());
    return 1;
  }
  std::printf("%s\n", text.c_str());
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return usage();
  i18n_init("", "en");  // la consola habla en inglés (el selftest prueba los textos en español aparte)
  if (!std::strcmp(argv[1], "--version")) {
    std::printf("BiCHO %s\n", kBichoVersion);
    return 0;
  }
  if (!std::strcmp(argv[1], "render-mock")) return render_mock(argc, argv);
  if (!std::strcmp(argv[1], "zones")) {
    // Para tools/test_x11.sh: el número de las zonas donde hace clic (las de BICHO_ZONAS).
    struct { const char* name; int id; } zs[] = {
        {"Z_SCAN", Z_SCAN},       {"Z_SETTINGS", Z_SETTINGS},       {"Z_PLAY", Z_PLAY},
        {"Z_PAUSE", Z_PAUSE},     {"Z_PREV", Z_PREV},               {"Z_NEXT", Z_NEXT},
        {"Z_MODEL_PICK", Z_MODEL_PICK}, {"Z_SCAN_GO", Z_SCAN_GO},   {"Z_CONVO", Z_CONVO},
        {"Z_PROMPT", Z_PROMPT},   {"Z_FIELD_ROOTS", Z_FIELD_ROOTS}, {"Z_CHAT_ROW", Z_CHAT_ROW},
        {"Z_MSG_ACT", Z_MSG_ACT}, {"Z_TAB_NOW", Z_TAB_NOW},         {"Z_TAB_CHATS", Z_TAB_CHATS},
        {"Z_FIELD_SERIAL", Z_FIELD_SERIAL}, {"Z_SERIAL_GO", Z_SERIAL_GO}, {"Z_SEEK", Z_SEEK},       {"Z_LIST_SHOW", Z_LIST_SHOW},     {"Z_TRACK_PLAY", Z_TRACK_PLAY},
        {"Z_LIST_PREV", Z_LIST_PREV}, {"Z_LIST_NEXT", Z_LIST_NEXT},
    };
    for (const auto& z : zs) std::printf("%s %d\n", z.name, z.id);
    return 0;
  }
  if (!std::strcmp(argv[1], "ping-llm")) return ping_llm(argc, argv);
  if (!std::strcmp(argv[1], "selftest")) return selftest();
  if (!std::strcmp(argv[1], "bench")) return bench();
  console_utf8();
  std::vector<std::string> args = utf8_args(argc, argv);
  if (args[1] == "scan") return cmd_scan(args);
  if (args[1] == "stats") return cmd_stats(args);
  if (args[1] == "gen-sample") return cmd_gen_sample(args);
  if (args[1] == "search") return cmd_search(args, false);
  if (args[1] == "browse") return cmd_browse(args);
  if (args[1] == "play") return cmd_search(args, true);
  if (args[1] == "now") return cmd_now(args);
  if (args[1] == "cover") return cmd_cover(args);
  if (args[1] == "ask") return cmd_ask(args);
  if (args[1] == "try") return cmd_try(args);
  // La letra de un tema: de un archivo (el .lrc de al lado, sus tags, y si no LRCLIB con sus tags) o de LRCLIB.
  if (args[1] == "lyrics" && args.size() >= 3) {
    std::string text, source = "lrclib", err;
    bool ok = true;
    if (args.size() == 3) {
      text = lyrics_from_file(args[2], &source);
      if (text.empty()) {
        FileTags ft = read_tags(args[2]);
        source = "lrclib";
        ok = lyrics_from_lrclib(ft.artist, ft.title, ft.album, ft.duration_s, &text, &err);
      }
    } else {
      ok = lyrics_from_lrclib(args[2], args[3], args.size() > 4 ? args[4] : "", args.size() > 5 ? std::atoi(args[5].c_str()) : 0,
                              &text, &err);
    }
    if (!ok) {
      std::fprintf(stderr, "error: %s\n", err.c_str());
      return 1;
    }
    Lyrics l = lyrics_parse(text);
    std::printf("source: %s, %s, %d lines\n", source.c_str(), l.empty() ? "none" : l.synced ? "synced" : "plain", (int)l.lines.size());
    for (const LyricLine& x : l.lines) std::printf("%s%s\n", l.synced ? ("[" + format_time(x.ms / 1000) + "] ").c_str() : "", x.text.c_str());
    return l.empty() ? 2 : 0;
  }
  // Mirar un serial con la clave del bicho: bueno (y su número) o por qué no.
  if (args[1] == "serial" && args.size() == 3) {
    uint32_t n = 0;
    SerialCheck c = serial_check(args[2], &n);
    const char* why[] = {"ok", "empty", "malformed", "bad signature", "blocked"};
    if (c == SerialCheck::Ok) std::printf("ok #%u\n", n);
    else std::printf("%s\n", why[(int)c]);
    return c == SerialCheck::Ok ? 0 : 1;
  }
  if (args[1] == "models") return cmd_models(args);
  if (args[1] == "chats") return cmd_chats(args);
  if (args[1] == "tag") return cmd_tag(args);
  if (args[1] == "discogs") return cmd_discogs(args);
  if (args[1] == "bands") return cmd_bands(args);
  if (args[1] == "fix") return cmd_fix(args);
  if (args[1] == "control") return cmd_control(args);
  if (args[1] == "voice") return cmd_voice(args);
  if (args[1] == "jellyfin") return cmd_jellyfin(args);
  if (args[1] == "navidrome") return cmd_navidrome(args);
  if (args[1] == "stt") return cmd_stt(args);
  if (args[1] == "play-at") return cmd_play_at(args);
  return usage();
}
