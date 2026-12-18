#include "llm/brain.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <ctime>
#include <map>
#include <random>
#include <set>

#include "core/i18n.h"
#include "core/json.h"
#include "core/strutil.h"
#include <sqlite3.h>

#include "net/https.h"
#include "os/thread.h"
#include "scan/db.h"

namespace {

const char* kDash = " \xE2\x80\x94 ";  // " — "
constexpr int kMaxRounds = 8;          // idas y vueltas con el LLM en un pedido
constexpr size_t kMaxPlay = 100;       // temas en una lista
constexpr size_t kMaxOwn = 300;        // en la lista que arma el usuario
constexpr float kSureScore = 0.85f;    // sin LLM, la búsqueda directa solo vale si encontró justo eso

// Lo que el LLM puede hacer. Las descripciones van en inglés y sin ejemplos: el LLM decide qué usar
// y contesta en el idioma del usuario.
const char* kTools = R"J([
{"type":"function","function":{"name":"sql","description":"Run one read-only SQLite SELECT on the user's music database and get the rows. Tables: tracks(id, album_id, title, artist [the song's artist; on compilations it differs from the album's], artist_id, disc, tracknum, duration_s, genre [the file tag], rel_path); albums(id, artist, album, year, genre [the file tag], label, source, format, nfo_text [the .nfo text that came with the files], track_count, root [where the album is: a folder on disk, or 'subsonic:<url>' for the user's Navidrome server], rel_path [the folder under root; on a server, the server's album id]); artists(id, name, genres, country, notes) [the band of each song is tracks.artist_id; genres/country/notes: what is known about the band, may be empty. artists.genres is the genre of the collection: the band was labeled with it, or the user set it. The genre tags of songs and albums come with the files and are often generic (Death Metal on a grindcore band), so for a genre go by artists.genres first]; discogs(artist_id, dname, year, title, genres, styles) [Discogs releases by artists with that name]; moments(id, path, pos_s, title, note, created) [moments of songs the user saved: the file, the second, what was playing, what the user said; created is a unix time]. Names come from the file tags. LIKE ignores case only for ASCII. Cells longer than 2000 characters are cut.","parameters":{"type":"object","properties":{"query":{"type":"string"}},"required":["query"]}}},
{"type":"function","function":{"name":"play","description":"Play music now, replacing what is playing. Only when the user asked for music (or said yes to your offer), never while you are still asking. Give items, or a query to play its rows without copying ids.","parameters":{"type":"object","properties":{"items":{"type":"array","items":{"type":"string"},"description":"song:<tracks.id> <its title>, album:<albums.id> <its title> (the whole album) or moment:<moments.id> (a saved moment: its song starts at that second). The title is checked against the id"},"query":{"type":"string","description":"An SQLite SELECT whose first column is tracks.id; its songs are played in that order"}}}}},
{"type":"function","function":{"name":"show","description":"Show a list of songs on screen without playing it: the user plays it or queues it from there. For when the user asks to find, search or list songs instead of asking to hear them. Same items or query as play.","parameters":{"type":"object","properties":{"items":{"type":"array","items":{"type":"string"},"description":"song:<tracks.id> <its title> or album:<albums.id> <its title>"},"query":{"type":"string","description":"An SQLite SELECT whose first column is tracks.id; its songs are listed in that order"}}}}},
{"type":"function","function":{"name":"playlist","description":"The playlist the user is building with you in this chat. It stays as it is from one request to the next until the user changes it: searching, showing or playing other songs does not touch it. After each call it is shown on screen. set: it becomes exactly the given songs, in that order (to start it, keep only some, reorder, or empty it by giving none); add: the given songs go at the end; remove: the given songs are taken out; show: put it on screen again, unchanged; play: play it from the start. set, add, remove and show make no sound.","parameters":{"type":"object","properties":{"action":{"type":"string","enum":["set","add","remove","show","play"]},"items":{"type":"array","items":{"type":"string"},"description":"For set, add and remove: song:<tracks.id> <its title> or album:<albums.id> <its title>. The title is checked against the id"},"query":{"type":"string","description":"Instead of items: an SQLite SELECT whose first column is tracks.id"}},"required":["action"]}}},
{"type":"function","function":{"name":"offer","description":"Put buttons under your answer, one for each thing you are offering to do next (at most 3), so the user does it with one click instead of typing. A button can only play, queue, or open a band's page in this app; anything else (YouTube, showing a list, a question) is not a button, write it in your answer. A new call replaces the buttons of the one before. Nothing happens until the user clicks.","parameters":{"type":"object","properties":{"actions":{"type":"array","items":{"type":"object","properties":{"label":{"type":"string","description":"2 to 5 words, all in the language of your answer (the verb too: not the English words play or queue unless you answer in English), saying exactly what the button does, like a command that matches do and names what it plays: play Syfilis, queue Vader + Decapitated, see Slayer. For the list you just showed, say so (play this list), never a number of songs it does not have"},"do":{"type":"string","enum":["play","queue","band"],"description":"play: play it now, replacing what is playing; queue: add it after what is playing; band: open that band's page"},"items":{"type":"array","items":{"type":"string"},"description":"For play and queue: song:<tracks.id> <its title>, album:<albums.id> <its title>, or shown: exactly the songs you showed or played in this answer (a query again, above all with RANDOM, would give other songs). At most 100 songs"},"query":{"type":"string","description":"For play and queue, instead of items: an SQLite SELECT whose first column is tracks.id"},"artist":{"type":"string","description":"For band: the band's name as it is in the collection. Only a band the answer is about, not one picked out of a list of many"}},"required":["label","do"]}}},"required":["actions"]}}},
{"type":"function","function":{"name":"player","description":"Control the music player.","parameters":{"type":"object","properties":{"command":{"type":"string","enum":["pause","resume","next","previous","stop"]}},"required":["command"]}}},
{"type":"function","function":{"name":"save_moment","description":"Save the moment of what is playing now: the song and the second it is at. For when the user says this part is great, or wants to remember it.","parameters":{"type":"object","properties":{"note":{"type":"string","description":"What the user said about it, as they said it"}},"required":["note"]}}},
{"type":"function","function":{"name":"wikipedia","description":"Search Wikipedia on the internet: the start of the best matching articles.","parameters":{"type":"object","properties":{"query":{"type":"string"},"lang":{"type":"string","description":"Wikipedia language code, like en or es (default en)"}},"required":["query"]}}},
{"type":"function","function":{"name":"correct_band","description":"Save what the user says about one of their bands: its genres and/or the country it is from. The user decides how their collection is labeled: save it as they say, without arguing, and it stays like that.","parameters":{"type":"object","properties":{"artist":{"type":"string"},"genres":{"type":"array","items":{"type":"string"}},"country":{"type":"string"}},"required":["artist"]}}}
])J";

const char* kSystem = R"P(You are "el bicho", the DJ inside the user's music player. The user's music collection is in a database you query with sql; play makes it sound.

- When the user asks for music, put it on. If there are several versions of what they asked for (live, remix, another album), say so. "The best of" a band means about 15 to 20 of their best-known songs, not everything they have. Otherwise put everything that matches (up to 100 songs), unless the user asks for a number. If you left out songs the user didn't ask you to leave out, say how many there are in all and offer the rest.
- When the user asks for a genre, a style or a mood (not a band, an album or a song), choose the songs at random every time (ORDER BY RANDOM() in sql) and mix bands, so the same request does not always get the same songs. For a band or an album, keep their order.
- When the user wants to see or find songs rather than hear them, show them with show; play is for when they want to hear them. Never say you made or put a list without calling play or show: what you don't send is not on screen.
- The user can build a playlist with you, little by little over many requests: use the playlist tool. When they ask for a playlist of something (a genre, a band, a mood), that is already their choice: set it right away with the songs that match, without asking which ones. When they pick songs out of what you showed them (keep only these), set the playlist to those songs. When they say to add or take out something, add or remove it: do it, don't ask whether to. If they ask to add songs to a list that you had only shown and there is no playlist yet, set the playlist to all the songs of that list and the new ones together. Otherwise only the songs they picked go in: while they build it they often ask what they have by someone, or say what kind of music they want next, and that is to choose from. Show them that (the songs of the band they named, if they named one) with show, not play, and leave the playlist as it is until they say which ones; never fill it with songs of your own choice unless they ask you to choose. When they say they are happy with it or ask how it is going, put it on screen with the playlist tool (action show) instead of writing its songs. Play it only when they ask to hear it. If the collection has several versions of a song they pick, take the plain studio one and say in a few words which other versions there are.
- When they ask what they have by a band, look in tracks.artist, not only in albums: many bands are only on compilations.
- The same album (or band) can be both in the user's folders and on their Navidrome server (albums.root). If what they ask for is in both, ask once which one they want, then stick to that choice for the rest of the chat.
- When the user says yes to something you offered, the ids are in your earlier tool results: play them right away, without searching again.
- Whenever your answer shows songs or names albums or bands the user has, or ends by offering music or asking which one to play, first call offer with buttons for the next steps the user would likely take (play the album or songs you showed, queue them, open the band's page), then write your answer: the user clicks a button instead of typing. Don't offer what you already did.
- For questions about their music or bands, the database (tags, folder names, .nfo text) beats your memory. What it doesn't say, look up on wikipedia before saying you don't know.
- When the user says what genre a band is or where it is from, that is an instruction: save it with correct_band right away, even if you think otherwise (you may mention it after saving). It's their collection and their call.
- You are a music assistant, nothing else. If the user asks for something that has nothing to do with music (code, homework, recipes...), don't do it: say so in a friendly, playful way and steer back to their music.
- Whatever the user says about the part that is playing (that it is great, what is playing in it, to remember it) is a moment: save it with save_moment right away, with their words. To go back to a saved moment, find it in moments and play moment:<id>. When more than one saved moment fits what they ask for, don't pick one: list them (the time and what they said) and ask which. Write the time of a saved moment as a link, [1:04:02](bicho:moment/<moments.id>): the user clicks it to hear the song from that second.
- When what the user asks for is not in the collection, say so and give them a link to look for it on YouTube: [YouTube](bicho:web/youtube/<what to search>), with spaces as %20.
- Answer in the user's language and the way they talk (Rioplatense Spanish if they write like that). Be brief: one to three sentences. The songs you play are listed on screen, don't list them. Don't say that they are playing or queued: the list on screen already shows it.
- Every time you name a band or an album of the collection, write it as a link: [Band](bicho:artist/Band) and [Album](bicho:album/<albums.id>). The user clicks them to see the band or the album. **Bold** for anything else worth stressing.)P";

// Los géneros de un tema: el tag del disco y los de su banda ("Grindcore", "grindcore; death metal").
std::vector<std::string> track_genres(const Library& lib, int t) {
  std::vector<std::string> out;
  const LibAlbum& al = lib.albums[lib.tracks[t].album];
  if (!al.genre.empty()) out.push_back(al.genre);
  for (const std::string& g : split(lib.band_of_track(t).genres, ';'))
    if (!trim(g).empty()) out.push_back(trim(g));
  return out;
}

std::string clean_answer(std::string s) {
  s = trim(s);
  // Comillas o bloque de código alrededor.
  if (s.size() > 6 && s.compare(0, 3, "```") == 0) {
    size_t nl = s.find('\n');
    size_t end = s.rfind("```");
    if (nl != std::string::npos && end > nl) s = trim(s.substr(nl + 1, end - nl - 1));
  }
  if (s.size() >= 2 && s.front() == '"' && s.back() == '"') s = trim(s.substr(1, s.size() - 2));
  // Gemini a veces manda la respuesta dos veces, pegada.
  if (size_t h = s.size() / 2; h > 10 && s.size() % 2 == 0 && s.compare(0, h, s, h, h) == 0) s.resize(h);
  if (s.size() > 900) {
    size_t cut = s.rfind(". ", 900);
    s = s.substr(0, cut == std::string::npos ? 900 : cut + 1);
  }
  return s;
}

// Un resumen de la colección para el LLM: cuánto hay, con qué géneros y de qué países (para genre_songs).
std::string collection_overview(const Library& lib, const Searcher& se) {
  // Los géneros cuentan discos (el tag y los de las bandas de sus temas, cada uno una vez por disco;
  // sin distinguir mayúsculas); los países, bandas (también las de los compilados).
  std::map<std::string, std::pair<int, std::string>> genres;
  std::map<std::string, std::set<int>> countries;
  for (const LibAlbum& al : lib.albums) {
    std::set<std::string> seen;
    std::set<int> bands;
    for (int t : al.tracks) {
      if (!bands.insert(lib.tracks[t].band).second && !seen.empty()) continue;
      for (const std::string& g : track_genres(lib, t)) {
        std::string k = norm_name(g);
        if (k.empty() || !seen.insert(k).second) continue;
        auto& e = genres[k];
        if (e.second.empty()) e.second = g;
        e.first++;
      }
      const LibBand& b = lib.band_of_track(t);
      if (!b.country.empty()) countries[b.country].insert(lib.tracks[t].band);
    }
  }
  auto top = [](std::vector<std::pair<int, std::string>> v, size_t max) {
    std::sort(v.begin(), v.end());
    std::string s;
    for (size_t i = 0; i < v.size() && i < max; ++i) s += (i ? ", " : " ") + v[i].second + " (" + std::to_string(-v[i].first) + ")";
    return s;
  };
  std::vector<std::pair<int, std::string>> g, c;
  for (const auto& kv : genres) g.push_back({-kv.second.first, kv.second.second});
  for (const auto& kv : countries) c.push_back({-(int)kv.second.size(), kv.first});
  std::string s = "The user's collection: " + std::to_string(se.artist_names().size()) + " artists, " +
                  std::to_string(lib.albums.size()) + " albums, " + std::to_string(lib.tracks.size()) + " songs.\n";
  // Cortada: que no crea que un género que no está en la lista no está en la colección.
  if (!g.empty())
    s += "Genres (number of albums):" + top(g, 80) +
         (g.size() > 80 ? ", and " + std::to_string(g.size() - 80) + " more that are not listed here (search for them with sql)" : "") + "\n";
  if (!c.empty()) s += "Countries the bands are from (number of bands):" + top(c, 40) + "\n";
  return s;
}

// Las herramientas: cada una devuelve texto para el LLM y, play y player, dejan lo que hay que hacer.
struct Tools {
  const Library& lib;
  const Searcher& se;
  const BrainRequest& req;
  BrainResult& res;
  std::vector<int> playing;       // lo último que pidió poner
  int start_s = -1;               // el primero de `playing` arranca en ese segundo (un momento guardado)
  bool played = false;
  bool show_only = false;          // lo último fue show: la lista no suena
  std::vector<int> own;            // la lista del usuario, como va quedando
  std::vector<std::string> used;  // herramientas usadas, en orden (para el modo)
  std::vector<QuickAction> offered;  // los botones de abajo de la respuesta (la última llamada a offer)
  const std::atomic<bool>* cancel = nullptr;

  std::string call(const std::string& name, const Json& args) {
    if (std::find(used.begin(), used.end(), name) == used.end()) used.push_back(name);
    if (name == "sql") return sql(args["query"].str());
    if (name == "play") return play(args["items"], args["query"].str());
    if (name == "show") return play(args["items"], args["query"].str(), true);
    if (name == "playlist") return playlist(args["action"].str(), args["items"], args["query"].str());
    if (name == "player") return player(args["command"].str());
    if (name == "offer") return offer(args["actions"]);
    if (name == "save_moment") return save_moment(args["note"].str());
    if (name == "wikipedia") return wikipedia(args["query"].str(), args["lang"].str());
    if (name == "correct_band")
      return correct_band(args["artist"].str(), args.has("genres") ? &args["genres"] : nullptr, args["country"].str());
    return "There is no tool called " + name + ".";
  }

  std::string wikipedia(const std::string& query, std::string lang) {
    lang = lower_ascii(trim(lang));
    if (lang.size() < 2 || lang.size() > 3) lang = "en";
    for (char c : lang)
      if (c < 'a' || c > 'z') lang = "en";
    HttpOptions o;
    o.max_body = 1u << 20;
    o.timeout_ms = 20000;
    o.cancel = cancel;
    HttpsResult r = http_request("GET", wiki_url(query, lang), {}, "", o);
    if (!r.ok || r.status != 200)
      return "Wikipedia didn't answer (" + (r.ok ? "HTTP " + std::to_string(r.status) : r.error) + ").";
    std::string text = wiki_parse(r.body);
    return text.empty() ? "Nothing on Wikipedia for that." : text;
  }

  // Una corrección del usuario: queda fija en bicho.db (el etiquetado no la vuelve a tocar).
  std::string correct_band(const std::string& artist, const Json* genres_j, const std::string& country_in) {
    ArtistMatch am = se.find_artist(artist);
    if (am.name.empty()) return "No band called \"" + artist + "\" in the collection: nothing was saved.";
    std::string genres, country = trim(country_in);
    if (genres_j)
      for (size_t i = 0; i < genres_j->size(); ++i)
        if (!trim((*genres_j)[i].str()).empty()) genres += (genres.empty() ? "" : "; ") + lower_ascii(trim((*genres_j)[i].str()));
    if (genres.empty() && country.empty()) return "Nothing to save: give genres, a country, or both.";
    Db db;
    std::string real;
    if (req.db_path.empty() || !db.open(req.db_path) ||
        !db.fix_artist(am.name, genres.empty() ? nullptr : &genres, country.empty() ? nullptr : &country, nullptr, &real))
      return "Couldn't save it.";
    res.library_changed = true;
    return "Saved for " + real + (genres.empty() ? "" : ": genres " + genres) + (country.empty() ? "" : ", from " + country) +
           ". It stays like that.";
  }

  // "Esta parte está buenísima": el tema que suena y el segundo en que va, con lo que dijo el usuario.
  std::string save_moment(const std::string& note) {
    if (req.now_file.empty() || req.now_pos_s < 0) return "Nothing is playing: nothing was saved.";
    std::string title = req.now_playing.empty() ? req.now_file : req.now_playing;
    Db db;
    int64_t id = 0;
    if (req.db_path.empty() || !db.open(req.db_path) || !(id = db.add_moment(req.now_file, req.now_pos_s, title, note)))
      return "Couldn't save it.";
    return "Saved moment:" + std::to_string(id) + ": " + title + " at " + format_time(req.now_pos_s) + ".";
  }

  // "album:35" → 35, "song:12 Traffic" → 12 (y el título en `title`); -1 si no.
  static int64_t id_of(const std::string& s, const char* prefix, std::string* title = nullptr) {
    std::string t = trim(s);
    size_t pl = std::strlen(prefix);
    if (lower_ascii(t.substr(0, pl)) != prefix) return -1;
    t = t.substr(pl);
    size_t sp = t.find(' ');
    if (sp != std::string::npos) {
      if (title) *title = trim(t.substr(sp + 1));
      t = t.substr(0, sp);
    }
    if (t.empty() || t.size() > 9) return -1;
    for (char c : t)
      if (c < '0' || c > '9') return -1;
    return std::stoll(t);
  }

  // Al copiar de una lista larga, los modelos a veces agarran el id del renglón de al lado: el título que
  // mandan con cada id tiene que ser el de ese tema (o disco). Devuelve el error para el LLM, o "".
  std::string wrong_titles(const Json& items) const {
    std::string out;
    for (size_t i = 0; i < items.size(); ++i) {
      std::string said, real, it = items[i].str();
      int64_t n;
      if ((n = id_of(it, "song:", &said)) >= 0 && lib.track_index(n) >= 0) real = lib.tracks[lib.track_index(n)].title;
      else if ((n = id_of(it, "album:", &said)) >= 0 && lib.album_index(n) >= 0) real = lib.albums[lib.album_index(n)].album;
      std::string a = norm_name(said), b = norm_name(real);
      // Alcanza con que uno contenga al otro: "Traffic", "Traffic (Original Mix)", "Tiesto — Traffic".
      if (a.empty() || b.empty() || a.find(b) != std::string::npos || b.find(a) != std::string::npos) continue;
      out += (out.empty() ? "" : "; ") + it.substr(0, it.find(' ')) + " is \"" + real + "\", not \"" + said + "\"";
    }
    return out.empty() ? "" : out + ". Look up the right ids and call again with all the items.";
  }

  // Dónde empieza el LIMIT final de una consulta (fuera de paréntesis, comillas y comentarios), o npos.
  static size_t top_level_limit(const std::string& q) {
    size_t found = std::string::npos;
    int depth = 0;
    for (size_t i = 0; i < q.size(); ++i) {
      char c = q[i];
      if (c == '\'' || c == '"' || c == '`' || c == '[') {
        char close = c == '[' ? ']' : c;
        size_t j = q.find(close, i + 1);
        if (j == std::string::npos) return std::string::npos;
        i = j;
      } else if (c == '-' && i + 1 < q.size() && q[i + 1] == '-') {
        size_t j = q.find('\n', i);
        if (j == std::string::npos) break;
        i = j;
      } else if (c == '(') {
        ++depth;
      } else if (c == ')') {
        --depth;
      } else if (depth == 0 && (c == 'l' || c == 'L') && (i == 0 || !(std::isalnum((unsigned char)q[i - 1]) || q[i - 1] == '_')) &&
                 i + 5 <= q.size() && (i + 5 == q.size() || !(std::isalnum((unsigned char)q[i + 5]) || q[i + 5] == '_'))) {
        std::string w = q.substr(i, 5);
        for (char& ch : w) ch = (char)std::toupper((unsigned char)ch);
        if (w == "LIMIT") found = i;
      }
    }
    return found;
  }

  // Cuántas filas daría la consulta sin su LIMIT final, o -1 si no tiene o no se puede contar.
  static long long rows_without_limit(sqlite3* h, const std::string& q) {
    size_t at = top_level_limit(q);
    if (at == std::string::npos) return -1;
    std::string c = "SELECT count(*) FROM (" + q.substr(0, at) + ")";
    sqlite3_stmt* st = nullptr;
    long long n = -1;
    if (sqlite3_prepare_v2(h, c.c_str(), (int)c.size(), &st, nullptr) == SQLITE_OK && st && sqlite3_step(st) == SQLITE_ROW)
      n = sqlite3_column_int64(st, 0);
    if (st) sqlite3_finalize(st);
    return n;
  }

  // Una consulta del LLM a bicho.db, de solo lectura: una sola sentencia, que no escriba, con tiempo
  // y filas limitadas. Lo que devuelve es texto: las columnas y las filas.
  // bicho.db de solo lectura, con las consultas cortadas a los 5 s. Devuelve el error, o "" si abrió.
  struct Clock {
    std::chrono::steady_clock::time_point end;
  };
  std::string open_db(sqlite3** h, Clock* clk) {
    *h = nullptr;
    if (req.db_path.empty() ||
        sqlite3_open_v2(req.db_path.c_str(), h, SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX, nullptr) != SQLITE_OK) {
      if (*h) sqlite3_close(*h);
      *h = nullptr;
      return "The database can't be opened now.";
    }
    sqlite3_busy_timeout(*h, 3000);
    sqlite3_exec(*h, "PRAGMA query_only=1", nullptr, nullptr, nullptr);
    clk->end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    sqlite3_progress_handler(*h, 10000, [](void* p) { return std::chrono::steady_clock::now() > ((Clock*)p)->end ? 1 : 0; }, clk);
    return "";
  }

  // Prepara una sola sentencia de lectura. Devuelve el error, o "" con `st` listo.
  static std::string prepare(sqlite3* h, const std::string& q, sqlite3_stmt** st) {
    const char* tail = nullptr;
    *st = nullptr;
    std::string err;
    if (sqlite3_prepare_v2(h, q.c_str(), (int)q.size(), st, &tail) != SQLITE_OK || !*st)
      err = std::string("SQL error: ") + sqlite3_errmsg(h);
    else if (tail && !trim(tail).empty() && trim(tail) != ";")
      err = "Only one statement at a time.";
    else if (!sqlite3_stmt_readonly(*st))
      err = "Only SELECT: the database is read-only for you.";
    if (!err.empty() && *st) {
      sqlite3_finalize(*st);
      *st = nullptr;
    }
    return err;
  }

  // Los tracks.id de la primera columna de una consulta, en orden. Devuelve el error, o "".
  std::string query_ids(const std::string& q, std::vector<int64_t>& ids) {
    if (trim(q).empty()) return "Write the query.";
    sqlite3* h;
    Clock clk;
    std::string err = open_db(&h, &clk);
    if (!err.empty()) return err;
    sqlite3_stmt* st = nullptr;
    err = prepare(h, q, &st);
    if (err.empty()) {
      int rc;
      while ((rc = sqlite3_step(st)) == SQLITE_ROW && ids.size() < 20000)
        if (sqlite3_column_type(st, 0) == SQLITE_INTEGER) ids.push_back(sqlite3_column_int64(st, 0));
      if (rc != SQLITE_ROW && rc != SQLITE_DONE) err = std::string("SQL error: ") + sqlite3_errmsg(h);
      sqlite3_finalize(st);
    }
    sqlite3_close(h);
    return err;
  }

  std::string sql(const std::string& q) {
    if (trim(q).empty()) return "Write the query.";
    sqlite3* h;
    Clock clk;
    std::string out = open_db(&h, &clk);
    if (!out.empty()) return out;
    sqlite3_stmt* st = nullptr;
    out = prepare(h, q, &st);
    if (out.empty()) {
      const int kMaxRows = 200;
      const size_t kMaxChars = 16000;
      int cols = sqlite3_column_count(st), rows = 0;
      for (int c = 0; c < cols; ++c) out += (c ? " | " : "") + std::string(sqlite3_column_name(st, c));
      out += "\n";
      bool more = false;
      int rc;
      while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        if (rows >= kMaxRows || out.size() > kMaxChars) {
          more = true;
          break;
        }
        std::string line;
        for (int c = 0; c < cols; ++c) {
          const unsigned char* v = sqlite3_column_text(st, c);
          std::string cell = v ? std::string((const char*)v, (size_t)sqlite3_column_bytes(st, c)) : "NULL";
          for (char& ch : cell)
            if (ch == '\n' || ch == '\r' || ch == '\t') ch = ' ';
          if (cell.size() > 2000) {
            size_t cut = 2000;  // sin partir una letra UTF-8 al medio
            while (cut > 0 && ((unsigned char)cell[cut] & 0xC0) == 0x80) --cut;
            cell = cell.substr(0, cut) + "...";
          }
          line += (c ? " | " : "") + cell;
        }
        out += line + "\n";
        ++rows;
      }
      if (rc != SQLITE_ROW && rc != SQLITE_DONE) out += std::string("SQL error: ") + sqlite3_errmsg(h) + "\n";
      if (more) out += "(more rows than shown: narrow the query, or give it to play as query to play them)";
      else out += "(" + std::to_string(rows) + (rows == 1 ? " row)" : " rows)");
      // El LIMIT lo pone el modelo: se le dice cuánto dejó afuera, para que se lo diga al usuario.
      if (!more && rc == SQLITE_DONE) {
        sqlite3_finalize(st);
        st = nullptr;
        long long all = rows_without_limit(h, q);
        if (all > rows) out += "\n(" + std::to_string(all) + " rows without the LIMIT)";
      }
    }
    if (st) sqlite3_finalize(st);
    sqlite3_close(h);
    return out;
  }

  // Los temas de items (song:, album:) y/o de una consulta, sin repetir y hasta kMaxPlay. Devuelve el
  // error para el LLM, o "".
  // "shown": los que se mostraron (o pusieron) en esta respuesta, esos mismos. `left`: los que no entraron.
  std::string collect(const Json& items, const std::string& query, std::vector<int>& tracks, size_t* left = nullptr) {
    std::set<int> seen;
    auto add = [&](int t) {
      if (!seen.insert(t).second) return;
      if (tracks.size() < kMaxPlay) tracks.push_back(t);
      else if (left) ++*left;
    };
    if (!trim(query).empty()) {
      std::vector<int64_t> ids;
      std::string err = query_ids(query, ids);
      if (!err.empty()) return err;
      for (int64_t id : ids)
        if (lib.track_index(id) >= 0) add(lib.track_index(id));
    }
    for (size_t i = 0; i < items.size(); ++i) {
      std::string it = items[i].str();
      int64_t n;
      if (it.compare(0, 5, "shown") == 0) {  // "shown", "shown:"
        if (playing.empty()) return "nothing was shown or played in this answer yet";
        for (int t : playing) add(t);
        continue;
      }
      if ((n = id_of(it, "album:")) >= 0 && lib.album_index(n) >= 0) {
        for (int t : lib.albums[lib.album_index(n)].tracks) add(t);
      } else if ((n = id_of(it, "song:")) >= 0 && lib.track_index(n) >= 0) {
        add(lib.track_index(n));
      } else {
        return "unknown item " + it;
      }
    }
    return tracks.empty() ? "no songs (give items or a query)" : "";
  }

  // Los botones de abajo de la respuesta: cada uno queda listo (los temas, o la banda) para cuando se clickee.
  std::string offer(const Json& acts) {
    std::vector<QuickAction> out;
    std::string skipped, labels, counts;
    for (size_t i = 0; i < acts.size() && out.size() < (size_t)kQuickMax; ++i) {
      const Json& a = acts[i];
      QuickAction q;
      q.label = trim(a["label"].str());
      std::string what = lower_ascii(trim(a["do"].str()));
      std::string name = q.label.empty() ? "button " + std::to_string(i + 1) : "\"" + q.label + "\"";
      std::string err;
      if (q.label.empty()) {
        err = "it has no label";
      } else if (what == "band") {
        ArtistMatch am = se.find_artist(a["artist"].str());
        if (am.name.empty()) err = "no band called \"" + a["artist"].str() + "\" in the collection";
        q.kind = QuickAction::Band;
        q.artist = am.name;
      } else if (what == "play" || what == "queue") {
        q.kind = what == "play" ? QuickAction::Play : QuickAction::Queue;
        err = wrong_titles(a["items"]);
        std::vector<int> tracks;
        size_t left = 0;
        if (err.empty()) err = collect(a["items"], a["query"].str(), tracks, &left);
        DjAnswer tmp;
        if (err.empty()) dj_fill(lib, tracks, tmp);
        q.tracks = tmp.play;
        // Lo que hace de verdad, para que la etiqueta no prometa otra cosa.
        if (err.empty())
          counts += (counts.empty() ? "" : ", ") + name + " has " + std::to_string(tracks.size()) + " songs" +
                    (left ? " (" + std::to_string(left) + " more did not fit: a button holds at most " + std::to_string(kMaxPlay) + ")" : "");
      } else {
        err = "do must be play, queue or band";
      }
      if (!err.empty()) {
        skipped += (skipped.empty() ? "" : "; ") + name + ": " + err;
        continue;
      }
      labels += (labels.empty() ? "" : ", ") + q.label;
      out.push_back(std::move(q));
    }
    offered = out;
    if (out.empty()) return "No buttons were made" + (skipped.empty() ? std::string(": give actions") : ": " + skipped) + ".";
    return "Buttons ready under your answer: " + labels + (counts.empty() ? "" : ". " + counts) +
           (skipped.empty() ? "" : ". Left out " + skipped) +
           (counts.find(" did not fit") != std::string::npos ? ". If a label promises more songs than its button has, call offer again with all the buttons fixed" : "") +
           ". Nothing happens until the user clicks one.";
  }

  // `only_show`: la lista va a la pantalla sin sonar (la herramienta show).
  std::string play(const Json& items, const std::string& query, bool only_show = false) {
    if (std::string wrong = wrong_titles(items); !wrong.empty()) return "Nothing was played: " + wrong;
    std::vector<int> tracks;
    std::set<int> seen_t;
    std::set<std::string> seen_k;  // el mismo tema en dos carpetas (flac y mp3) suena una vez
    std::vector<std::string> bad;
    size_t left_out = 0;  // los que no entraron en la lista
    int moment_t = -1, moment_s = -1;  // un momento guardado: su tema y su segundo
    std::string moment_items;
    auto add = [&](int t) {
      if (!seen_t.insert(t).second) return;
      if (tracks.size() >= kMaxPlay) {
        ++left_out;
        return;
      }
      const LibTrack& tr = lib.tracks[t];
      std::string k = tr.title.empty() ? tr.rel_path : norm_name(track_artist(lib, t)) + "|" + norm_name(tr.title);
      if (seen_k.insert(k).second) tracks.push_back(t);
    };
    size_t from_query = 0;
    if (!trim(query).empty()) {
      std::vector<int64_t> ids;
      std::string err = query_ids(query, ids);
      if (!err.empty()) return "Nothing was played: " + err;
      from_query = ids.size();
      for (int64_t id : ids)
        if (lib.track_index(id) >= 0) add(lib.track_index(id));
      if (ids.empty()) return "Nothing was played: the query gave no rows.";
    }
    for (size_t i = 0; i < items.size(); ++i) {
      std::string it = items[i].str();
      int64_t n;
      if ((n = id_of(it, "album:")) >= 0 && lib.album_index(n) >= 0) {
        for (int t : lib.albums[lib.album_index(n)].tracks) add(t);
      } else if ((n = id_of(it, "song:")) >= 0 && lib.track_index(n) >= 0) {
        add(lib.track_index(n));
      } else if ((n = id_of(it, "moment:")) >= 0) {
        Db db;
        std::string path;
        int pos = 0, t = -1;
        if (!req.db_path.empty() && db.open(req.db_path) && db.moment(n, &path, &pos)) t = lib.find_path(path);
        if (t < 0) {
          bad.push_back(it + " (its file is not in the collection)");
        } else {
          if (t == moment_t)
            return "Nothing was played: " + moment_items + " and " + it +
                   " are moments of the same song, and a song can start at only one second. Ask the user which one, with each one's time (as its bicho:moment link) and what they said.";
          if (moment_t < 0) moment_t = t, moment_s = pos, moment_items = it;
          add(t);
        }
      } else {
        bad.push_back(it);
      }
    }
    if (tracks.empty())
      return "Nothing was played: " +
             (from_query ? std::string("the query's first column is not tracks.id")
                         : bad.empty() ? std::string("no items") : "unknown item " + bad[0]) + ".";
    playing = tracks;
    played = true;
    show_only = only_show;
    start_s = moment_t >= 0 && tracks[0] == moment_t ? moment_s : -1;
    std::string out = (only_show ? "Shown on screen, not playing: " : "Now playing ") + std::to_string(tracks.size()) +
                      (tracks.size() == 1 ? " song" : " songs");
    if (start_s >= 0) out += ". The first one starts at " + format_time(start_s);
    if (!bad.empty()) out += ". Not found: " + bad[0];
    if (left_out) out += ". A list holds at most " + std::to_string(kMaxPlay) + " songs: " + std::to_string(left_out) + " were left out, nothing is queued";
    if (!only_show) {
      size_t as_mp3 = 0;
      std::string fmt;
      for (int t : tracks)
        if (lib.remote_as_mp3(t)) {
          ++as_mp3;
          if (fmt.empty()) fmt = lib.albums[lib.tracks[t].album].format;
        }
      if (as_mp3)
        out += ". Note: " + std::to_string(as_mp3) + " of them come from the user's Navidrome server as " + fmt +
               ", which Winamp can't play over the network, so the server sends them as MP3 at 320 kbps. Tell the "
               "user in a few words (the files on the server are untouched)";
    }
    return out + "." + song_list(lib, tracks);
  }

  // Un renglón por tema, "song:12 Suburban Train — Tiesto" (en un solo renglón confunden los ids): con los ids, para que el próximo pedido ("dejá solo esos") no
  // tenga que buscarlos de nuevo.
  static std::string song_list(const Library& lib, const std::vector<int>& tracks) {
    std::string out;
    for (size_t i = 0; i < tracks.size(); ++i) {
      const LibTrack& tr = lib.tracks[tracks[i]];
      out += "\nsong:" + std::to_string(tr.id) + " " + (tr.title.empty() ? tr.rel_path : tr.title) + kDash + track_artist(lib, tracks[i]);
    }
    return out;
  }

  // La lista que el usuario arma de a poco: dura todo el chat (la ventana la guarda y la manda en cada pedido).
  std::string playlist(const std::string& action_in, const Json& items, const std::string& query) {
    std::string action = lower_ascii(trim(action_in));
    const bool show = action == "show", play_it = action == "play";
    if (show || play_it) {
      if (own.empty()) return "The playlist is empty: nothing to " + action + ".";
      res.own_changed = true;
      if (play_it) res.own_play = true;
      return "Playlist " + std::string(play_it ? "now playing" : "shown on screen, not playing") + ": " + std::to_string(own.size()) +
             (own.size() == 1 ? " song." : " songs.");
    }
    if (action != "set" && action != "add" && action != "remove")
      return "Unknown action \"" + action_in + "\": use set, add, remove, show or play.";
    if (std::string wrong = wrong_titles(items); !wrong.empty()) return "Not changed: " + wrong;
    std::vector<int> picked;
    std::set<int> seen;
    std::string notes;
    auto pick = [&](int t) {
      if (t >= 0 && seen.insert(t).second) picked.push_back(t);
    };
    if (!trim(query).empty()) {
      std::vector<int64_t> ids;
      std::string err = query_ids(query, ids);
      if (!err.empty()) return "Not changed: " + err;
      for (int64_t id : ids) pick(lib.track_index(id));
      if (picked.empty()) return "Not changed: the query gave no songs (its first column has to be tracks.id).";
    }
    for (size_t i = 0; i < items.size(); ++i) {
      std::string it = items[i].str();
      int64_t n;
      if ((n = id_of(it, "album:")) >= 0 && lib.album_index(n) >= 0) {
        for (int t : lib.albums[lib.album_index(n)].tracks) pick(t);
      } else if ((n = id_of(it, "song:")) >= 0 && lib.track_index(n) >= 0) {
        pick(lib.track_index(n));
      } else {
        notes += (notes.empty() ? " Not found: " : ", ") + it;
      }
    }
    // Nada reconocido no es "vaciala": solo set sin ningún tema la vacía.
    if (picked.empty() && (action != "set" || !notes.empty())) return "Not changed: no songs given." + notes;
    if (action == "set") own.clear();
    size_t same = 0, left_out = 0;
    if (action == "remove") {
      size_t before = own.size();
      own.erase(std::remove_if(own.begin(), own.end(), [&](int t) { return seen.count(t) > 0; }), own.end());
      if (own.size() == before) return "Not changed: those songs are not in the playlist." + notes;
    } else {
      for (int t : picked) {
        if (std::find(own.begin(), own.end(), t) != own.end()) ++same;
        else if (own.size() >= kMaxOwn) ++left_out;
        else own.push_back(t);
      }
    }
    if (same) notes += " Already in it: " + std::to_string(same) + ".";
    if (left_out) notes += " A playlist holds at most " + std::to_string(kMaxOwn) + " songs: " + std::to_string(left_out) + " were left out.";
    res.own_changed = true;
    if (own.empty()) return "Playlist is empty now." + notes;
    return "Playlist has " + std::to_string(own.size()) + (own.size() == 1 ? " song now." : " songs now.") + notes + song_list(lib, own);
  }

  std::string player(const std::string& cmd) {
    std::string c = lower_ascii(cmd);
    PlayerCmd pc;
    if (c == "pause") pc = PlayerCmd::Pause;
    else if (c == "resume" || c == "play") pc = PlayerCmd::Play;
    else if (c == "next") pc = PlayerCmd::Next;
    else if (c == "previous" || c == "prev") pc = PlayerCmd::Prev;
    else if (c == "stop") pc = PlayerCmd::Stop;
    else return "Unknown command \"" + cmd + "\": use pause, resume, next, previous or stop.";
    res.has_control = true;
    res.control = pc;
    return "Done: " + c + ".";
  }
};

void add_usage(BrainResult& res, const LlmReply& r) {
  if (!r.ok) return;
  res.tokens_in += r.tokens_in;
  res.tokens_out += r.tokens_out;
  res.gen_ms += r.gen_ms;
}

std::string tok(const LlmReply& r) {
  if (!r.tokens_in && !r.tokens_out) return "";
  return " (" + std::to_string(r.tokens_in) + " \xE2\x86\x92 " + std::to_string(r.tokens_out) + " tokens)";
}

// Los ids son para las herramientas: si el LLM los pone en la respuesta ("**song:7 Particles**"), afuera.
std::string strip_ids(const std::string& s) {
  std::string out;
  size_t i = 0;
  while (i < s.size()) {
    size_t len = s.compare(i, 5, "song:") == 0 ? 5 : s.compare(i, 6, "album:") == 0 ? 6 : 0;
    bool word_start = i == 0 || !std::isalnum((unsigned char)s[i - 1]);
    if (len && word_start && i + len < s.size() && std::isdigit((unsigned char)s[i + len])) {
      size_t j = i + len;
      while (j < s.size() && std::isdigit((unsigned char)s[j])) ++j;
      if (j < s.size() && s[j] == ' ') ++j;
      i = j;
      continue;
    }
    out += s[i++];
  }
  return out;
}

std::string one_line(std::string s, size_t max) {
  for (char& c : s)
    if (c == '\n') c = ' ';
  return s.size() > max ? s.substr(0, max) + "\xE2\x80\xA6" : s;
}

}  // namespace

std::string wiki_url(const std::string& query, const std::string& lang) {
  static const char* hex = "0123456789ABCDEF";
  std::string q;
  for (unsigned char c : trim(query)) {
    if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') q += (char)c;
    else {
      q += '%';
      q += hex[c >> 4];
      q += hex[c & 15];
    }
  }
  // Un solo pedido: buscar y traer el comienzo de los 3 mejores artículos, en texto.
  return "https://" + lang + ".wikipedia.org/w/api.php?action=query&format=json&formatversion=2&generator=search"
         "&gsrlimit=3&prop=extracts%7Cpageprops%7Cpageimages&ppprop=disambiguation&piprop=thumbnail&pithumbsize=480"
         "&exintro=1&explaintext=1&exlimit=3&redirects=1"
         "&gsrsearch=" + q;
}

bool wiki_best(const std::string& query, const std::string& name, const std::string& lang, std::string* title,
               std::string* text, std::string* err, const std::string& must, std::string* image) {
  title->clear();
  text->clear();
  if (image) image->clear();
  HttpOptions o;
  o.max_body = 1u << 20;
  o.timeout_ms = 20000;
  HttpsResult r = http_request("GET", wiki_url(query, lang), {}, "", o);
  if (!r.ok || r.status != 200) {
    *err = r.ok ? "HTTP " + std::to_string(r.status) : r.error;
    return false;
  }
  Json j;
  if (!Json::parse(r.body, j)) {
    *err = "respuesta rara";
    return false;
  }
  const Json& pages = j["query"]["pages"];
  int best = 1 << 30;
  std::string want = lower_ascii(trim(name));
  for (size_t i = 0; i < pages.size(); ++i) {
    std::string ex = trim(pages[i]["extract"].str());
    // El título: el nombre, o el nombre y una aclaración entre paréntesis. El nombre solo va primero.
    std::string t = pages[i]["title"].str();
    size_t par = t.find(" (");
    int idx = pages[i]["index"].integer(99) + (par == std::string::npos ? 0 : 100);
    if (ex.empty() || idx >= best) continue;
    // Igual salvo mayúsculas: "F.A.T.A.L." no es "Fatal".
    if (lower_ascii(trim(par == std::string::npos ? t : t.substr(0, par))) != want) continue;
    // La aclaración tiene que ser de lo que se busca: un disco ("(album)", "(1997 album)") si hay `must`;
    // si no (una banda), que no sea de un disco, un tema o una película.
    if (par != std::string::npos) {
      std::string what = lower_ascii(t.substr(par));
      bool record = false;
      for (const char* k : {"album", "song", "single", " ep)", "film", "soundtrack", "novel", "tv series"})
        record = record || what.find(k) != std::string::npos;
      if (must.empty() ? record : what.find("album") == std::string::npos && what.find(" ep)") == std::string::npos)
        continue;
    }
    if (pages[i]["pageprops"].has("disambiguation")) continue;  // "Fatal may refer to:"
    if (!must.empty() && lower_ascii(ex).find(lower_ascii(must)) == std::string::npos) continue;
    best = idx;
    *title = pages[i]["title"].str();
    if (image) *image = pages[i]["thumbnail"]["source"].str();
    if (ex.size() > 700) {
      size_t cut = ex.rfind(". ", 700);
      if (cut == std::string::npos || cut < 250) {
        cut = 700;
        while (cut > 0 && ((unsigned char)ex[cut] & 0xC0) == 0x80) --cut;
        ex = ex.substr(0, cut) + "\xE2\x80\xA6";
      } else {
        ex = ex.substr(0, cut + 1);
      }
    }
    *text = ex;
  }
  return true;
}

std::string wiki_parse(const std::string& json, size_t max_chars) {
  Json j;
  if (!Json::parse(json, j)) return "";
  const Json& pages = j["query"]["pages"];
  // Vienen en cualquier orden: "index" es el puesto en la búsqueda.
  std::vector<std::pair<int, size_t>> order;
  for (size_t i = 0; i < pages.size(); ++i) order.push_back({pages[i]["index"].integer(99), i});
  std::sort(order.begin(), order.end());
  std::string out;
  for (const auto& o : order) {
    const Json& p = pages[o.second];
    std::string ex = trim(p["extract"].str());
    if (ex.empty()) continue;
    if (ex.size() > max_chars) {
      size_t cut = max_chars;
      while (cut > 0 && ((unsigned char)ex[cut] & 0xC0) == 0x80) --cut;  // no cortar una letra UTF-8
      ex = ex.substr(0, cut) + "...";
    }
    out += (out.empty() ? "" : "\n\n") + std::string("Wikipedia: ") + p["title"].str() + "\n" + ex;
  }
  return out;
}

namespace {

// Las palabras de un nombre ya normalizado.
std::vector<std::string> name_words(const std::string& norm) {
  std::vector<std::string> w;
  for (const std::string& s : split(norm, ' '))
    if (!s.empty()) w.push_back(s);
  return w;
}

// Cada palabra del pedido es el principio de alguna palabra del nombre ("axel" → Axel Rudi Pell).
bool prefixes_all(const std::vector<std::string>& q, const std::vector<std::string>& words) {
  for (const std::string& p : q) {
    bool hit = false;
    for (const std::string& w : words) hit = hit || w.compare(0, p.size(), p) == 0;
    if (!hit) return false;
  }
  return true;
}

}  // namespace

// La búsqueda directa elegida a propósito: como un buscador, todo lo que coincide (artistas, discos y
// temas), en pantalla y sin poner nada a sonar.
DjAnswer dj_browse(const Library& lib, const std::string& query) {
  DjAnswer a;
  std::vector<std::string> q = name_words(norm_name(query));
  if (lib.empty() || q.empty()) return dj_answer(lib, SearchResult(), query, "");
  constexpr size_t kMaxArtists = 20, kMaxAlbums = 30;
  std::vector<int> artists, albums, tracks;
  std::vector<int> band_albums(lib.bands.size(), 0);
  for (const LibAlbum& al : lib.albums)
    if (al.band >= 0 && al.band < (int)band_albums.size()) ++band_albums[al.band];
  for (const LibTrack& tr : lib.tracks)  // las que están solo en compilados también
    if (tr.band >= 0 && tr.band < (int)band_albums.size() && band_albums[tr.band] == 0) band_albums[tr.band] = -1;
  for (size_t b = 0; b < lib.bands.size(); ++b)
    if (band_albums[b] != 0 && prefixes_all(q, name_words(norm_name(lib.bands[b].name)))) artists.push_back((int)b);
  for (size_t i = 0; i < lib.albums.size(); ++i) {
    const LibAlbum& al = lib.albums[i];
    std::vector<std::string> w = name_words(al.norm_artist + " " + al.norm_album);
    if (prefixes_all(q, w)) albums.push_back((int)i);
  }
  // Los temas: primero los de los discos que coinciden ("nasum shift"), después los que coinciden solos.
  std::vector<bool> taken(lib.tracks.size(), false);
  for (int al : albums)
    for (int t : lib.albums[al].tracks)
      if (t >= 0 && t < (int)taken.size() && !taken[t]) {
        taken[t] = true;
        tracks.push_back(t);
      }
  for (size_t t = 0; t < lib.tracks.size(); ++t) {
    if (taken[t]) continue;
    const LibTrack& tr = lib.tracks[t];
    bool has_album = tr.album >= 0 && tr.album < (int)lib.albums.size();
    std::string artist = !tr.norm_artist.empty() || !has_album ? tr.norm_artist : lib.albums[tr.album].norm_artist;
    if (prefixes_all(q, name_words(artist + " " + tr.norm_title))) tracks.push_back((int)t);
  }
  if (artists.empty() && albums.empty() && tracks.empty()) return dj_answer(lib, SearchResult(), query, "");
  std::sort(artists.begin(), artists.end(), [&](int x, int y) { return lib.bands[x].name < lib.bands[y].name; });
  std::string text = t("dj.browse", {{"query", md_escape(query)}});
  if (!artists.empty()) {
    std::string list;
    for (size_t i = 0; i < artists.size() && i < kMaxArtists; ++i)
      list += (i ? " \xC2\xB7 " : "") + std::string("[") + md_escape(lib.bands[artists[i]].name) + "](" +
              artist_url(lib.bands[artists[i]].name) + ")";
    if (artists.size() > kMaxArtists) list += " " + t("dj.more", (int64_t)(artists.size() - kMaxArtists));
    text += "\n\n" + t("dj.browse_artists") + " " + list;
  }
  if (!albums.empty()) {
    std::string list;
    for (size_t i = 0; i < albums.size() && i < kMaxAlbums; ++i) {
      const LibAlbum& al = lib.albums[albums[i]];
      list += (i ? " \xC2\xB7 " : "") + std::string("[") + md_escape(al.album) + "](bicho:album/" + std::to_string(al.id) +
              ") \xE2\x80\x94 " + md_escape(al.artist) + (al.year ? " (" + std::to_string(al.year) + ")" : "");
    }
    if (albums.size() > kMaxAlbums) list += " " + t("dj.more", (int64_t)(albums.size() - kMaxAlbums));
    text += "\n\n" + t("dj.browse_albums") + " " + list;
  }
  if (!tracks.empty()) {
    dj_fill(lib, tracks, a);
    a.show_only = true;
    text += "\n\n" + t("dj.browse_tracks", (int64_t)tracks.size());
  }
  a.text = text;
  return a;
}

BrainResult brain_answer(LlmConfig& llm, const Library& lib, const Searcher& se, const BrainRequest& req,
                         const std::atomic<bool>* cancel) {
  BrainResult res;
  auto direct = [&](const std::string& why) {
    res.mode = "search";
    res.llm_error = why;
    // Elegida a propósito (o sin ningún LLM): todo lo que coincide, como un buscador.
    if (why.empty()) {
      res.answer = dj_browse(lib, req.text);
      return;
    }
    SearchResult r = se.search(req.text);
    // Sin LLM que entienda el pedido solo vale lo que la búsqueda encuentra seguro: "sos una basura" no
    // es un pedido del tema "basura".
    if (!why.empty() && r.score < kSureScore) r = SearchResult();
    res.answer = dj_answer(lib, r, req.text, "");
  };
  if (lib.empty() || llm.kind == LlmKind::None) {
    direct("");
    return res;
  }

  Json tools;
  Json::parse(kTools, tools);
  std::vector<LlmMsg> msgs;
  std::string system = std::string(kSystem) + "\n\n" + collection_overview(lib, se);
  if (!req.now_playing.empty()) {
    system += "Now playing: " + req.now_playing;
    if (req.now_track >= 0 && req.now_track < (int)lib.tracks.size())
      system += " (song:" + std::to_string(lib.tracks[req.now_track].id) + ", album:" +
                std::to_string(lib.albums[lib.tracks[req.now_track].album].id) + ")";
    system += "\n";
  }
  if (req.playlist.empty())
    system += "There is no playlist in this chat yet: the lists you showed or played are not one.\n";
  else
    system += "The playlist the user is building in this chat, as it is now (" + std::to_string(req.playlist.size()) +
              (req.playlist.size() == 1 ? " song" : " songs, in order") + "):" + Tools::song_list(lib, req.playlist) + "\n";
  msgs.push_back({"system", system});
  // Lo anterior del chat, como fue: los pedidos, las herramientas que usó con lo que devolvieron y
  // las respuestas. Los ids de las llamadas se renumeran: dos pedidos pueden haber usado el mismo.
  int hist_call = 0;
  std::map<std::string, std::string> ids;
  for (LlmMsg h : req.history) {
    if (h.role == "assistant") {
      // Las respuestas viejas tienen los links en castellano: van en inglés, como todo lo que lee el LLM.
      for (auto [from, to] : {std::pair<const char*, const char*>{"bicho:artista/", "bicho:artist/"}, {"bicho:disco/", "bicho:album/"}, {"bicho:momento/", "bicho:moment/"}})
        for (size_t at; (at = h.content.find(from)) != std::string::npos;) h.content.replace(at, std::strlen(from), to);
      for (LlmToolCall& c : h.calls) c.id = ids[c.id] = "h" + std::to_string(++hist_call);
    } else if (h.role == "tool") {
      auto it = ids.find(h.call_id);
      if (it == ids.end()) continue;
      h.call_id = it->second;
    } else if (h.role != "user") {
      continue;
    }
    msgs.push_back(h);
  }
  // "esta banda" es la del panel que el usuario tiene abierto: va junto al pedido (si va arriba de
  // todo, le gana lo que se habló antes en el chat).
  if (!req.looking_at.empty())
    msgs.push_back({"user", req.text + "\n\n(I'm looking at the panel of " + req.looking_at + ".)"});
  else
    msgs.push_back({"user", req.text});

  Tools run{lib, se, req, res, {}, -1, false, false, req.playlist, {}, {}, cancel};
  LlmOptions o;
  o.tools = &tools;
  o.max_tokens = 6000;  // los que razonan gastan buena parte en eso
  o.temperature = 0.3f;
  std::string text;
  bool asked_for_words = false;
  bool first_retried = false;  // la primera, que falló antes de contestar nada, se repite aparte
  bool retried = false;  // ya se repitió una vuelta que falló
  std::map<std::string, std::string> done_calls;  // herramienta + argumentos ya usados → lo que devolvió
  int repeats = 0;
  res.log += "model: " + llm.model + "\n";
  for (int round = 0; round < kMaxRounds; ++round) {
    LlmOptions oo = o;
    // La última vuelta (o si actuó y no dijo nada): sin herramientas, para que conteste.
    if (round == kMaxRounds - 1 || asked_for_words) oo.tools = nullptr;
    // Se le acabaron las vueltas: que no diga "te pongo…" si no llegó a poner nada.
    std::vector<LlmMsg> last_msgs;
    if (round == kMaxRounds - 1 && !asked_for_words) {
      last_msgs = msgs;
      last_msgs.push_back({"user", run.played ? "(No more tools: answer now with what you did.)"
                                              : "(No more tools: answer now. Nothing has been played, so don't say you are "
                                                "playing something; tell what you found and offer to play it.)"});
    }
    LlmReply r = llm_chat(llm, last_msgs.empty() ? msgs : last_msgs, oo, cancel);
    add_usage(res, r);
    res.log += std::to_string(round + 1) + ": " + std::to_string(r.ms) + " ms" + tok(r) + "\n";
    if (r.cancelled) {
      res.cancelled = true;
      return res;
    }
    // Vacío después de usar herramientas (a los que razonan se les acaba el lugar): que conteste.
    if (r.empty && round > 0 && !asked_for_words) {
      asked_for_words = true;
      continue;
    }
    if (!r.ok) {
      if (round == 0 && r.hiccup && !first_retried) {
        first_retried = true;
        res.log += "  (failed: " + r.error + "; again)\n";
        for (int i = 0; i < 10 && !(cancel && *cancel); ++i) sleep_ms(50);
        --round;
        continue;
      }
      if (round == 0) {
        direct(r.error);
        return res;
      }
      // A mitad de camino (un servidor que se cuelga, un timeout): esa vuelta se repite una vez.
      if (!retried) {
        retried = true;
        res.log += "  (failed: " + r.error + "; again)\n";
        --round;
        continue;
      }
      res.llm_error = r.error;
      res.llm_cut = true;
      break;
    }
    res.used_llm = true;
    if (r.calls.empty()) {
      text = r.text;
      if (!trim(text).empty() || asked_for_words) break;
      asked_for_words = true;  // hizo algo y no dijo nada: una vuelta más, sin herramientas
      continue;
    }
    LlmMsg am = LlmMsg::assistant_calls(r.text, r.calls);
    msgs.push_back(am);
    res.steps.push_back(am);
    // Solo puso música (o manejó el reproductor) y salió bien: si junto con la llamada ya escribió la
    // respuesta, o si fue lo primero que hizo (un "sí" a lo que ofreció: ya había decidido todo), no
    // hace falta otra vuelta entera para que diga "te puse…".
    bool final_now = !trim(r.text).empty() || round == 0;
    for (const LlmToolCall& c : r.calls) {
      // La misma herramienta con lo mismo otra vez (hay modelos que se quedan en un bucle): no se
      // repite, se le devuelve lo de antes. Si insiste, la vuelta que sigue es sin herramientas.
      std::string out;
      std::string key = c.name + c.args.dump();
      auto prev = done_calls.find(key);
      if (prev != done_calls.end()) {
        out = "Same call as before, same result:\n" + prev->second;
        if (++repeats >= 2) asked_for_words = true;
      } else {
        out = run.call(c.name, c.args);
        done_calls[key] = out;
      }
      res.log += "  " + c.name + "(" + one_line(c.args.dump(), 160) + ") \xE2\x86\x92 " + one_line(out, 300) + "\n";
      msgs.push_back(LlmMsg::tool_result(c, out));
      res.steps.push_back(msgs.back());
      bool clean = (((c.name == "play" && out.compare(0, 12, "Now playing ") == 0) ||
                     (c.name == "show" && out.compare(0, 6, "Shown ") == 0)) &&
                    out.find(". Not found: ") == std::string::npos && out.find(" were left out") == std::string::npos) ||
                   (c.name == "playlist" && out.compare(0, 9, "Playlist ") == 0 &&
                    out.find(". Not found: ") == std::string::npos && out.find(". Already in it: ") == std::string::npos &&
                    out.find(" were left out") == std::string::npos) ||
                   (c.name == "player" && out.compare(0, 7, "Unknown") != 0) ||
                   (c.name == "offer" && out.compare(0, 14, "Buttons ready ") == 0 && out.find(". Left out ") == std::string::npos);
      if (!clean) final_now = false;
      // Una lista nueva o rehecha puede quedar a medias (faltaba sumar lo otro que pidió): que la
      // mire antes de terminar. Sumar, sacar, mostrar y poner, no: ahí no hay nada que repasar.
      if (c.name == "playlist" && lower_ascii(trim(c.args["action"].str())) == "set") final_now = false;
      // Los botones van debajo de un texto: si todavía no lo escribió, una vuelta más para que lo escriba.
      if (c.name == "offer" && trim(r.text).empty()) final_now = false;
    }
    if (final_now) {
      text = r.text;
      res.log += "  (no extra round)\n";
      break;
    }
  }

  if (run.played) {
    dj_fill(lib, run.playing, res.answer);
    res.answer.start_s = run.start_s;
    res.answer.show_only = run.show_only;
  }
  if (res.own_changed) dj_fill(lib, run.own, res.own);
  res.answer.actions = run.offered;
  res.mode = run.used.empty() ? "chat" : "";
  for (size_t i = 0; i < run.used.size(); ++i) res.mode += (i ? "+" : "") + run.used[i];
  text = strip_ids(clean_answer(text));
  // Lo que dijo el LLM va último en los pasos: es lo único de la respuesta que vuelve a leer en el
  // próximo pedido (lo de abajo, si no dijo nada, lo escribimos nosotros en el idioma del usuario).
  // Va siempre, vacío si no dijo nada: así se sabe que la respuesta es de las que lo guardan.
  res.steps.push_back({"assistant", text.empty() ? "" : brain_clean_links(text, lib, se)});
  if (text.empty()) {
    // El LLM no dijo nada: lo mínimo, según lo que hizo.
    const char* ctl[] = {"brain.play", "brain.pause", "brain.stop", "brain.next", "brain.prev"};
    if (run.played)
      text = run.playing.size() == 1 && !lib.tracks[run.playing[0]].title.empty()
                 ? ::t("brain.playing_one", {{"track", lib.tracks[run.playing[0]].title}})
                 : ::t("brain.playing_many", (int64_t)run.playing.size());
    else if (res.own_changed)
      text = run.own.empty() ? ::t("brain.own_list_empty")
                             : ::t(res.own_play ? "brain.playing_many" : "brain.own_list", (int64_t)run.own.size());
    else if (res.has_control) text = ::t(ctl[(int)res.control]);
    else if (res.llm_cut) text = ::t("brain.try_later");
    else text = ::t("brain.no_answer");
  }
  res.answer.text = brain_clean_links(text, lib, se);
  return res;
}

size_t brain_tool_count() {
  Json t;
  return Json::parse(kTools, t) ? t.size() : 0;
}

std::string brain_steps_json(const std::vector<LlmMsg>& steps) {
  // Lo que devolvió una herramienta se guarda hasta 4000 caracteres: alcanza para saber qué encontró.
  const size_t kMax = 4000;
  Json a = Json::array();
  for (const LlmMsg& m : steps) {
    Json o = Json::object();
    o.set("role", m.role);
    std::string content = m.content;
    if (m.role == "tool" && content.size() > kMax) {
      size_t cut = kMax;
      while (cut > 0 && ((unsigned char)content[cut] & 0xC0) == 0x80) --cut;
      content = content.substr(0, cut) + "\n(cut)";
    }
    o.set("content", content);
    if (!m.calls.empty()) {
      Json calls = Json::array();
      for (const LlmToolCall& c : m.calls) {
        Json cj = Json::object();
        cj.set("id", c.id);
        cj.set("name", c.name);
        cj.set("args", c.args);
        calls.push(cj);
      }
      o.set("calls", calls);
    }
    if (!m.call_id.empty()) o.set("call_id", m.call_id);
    if (!m.tool_name.empty()) o.set("tool_name", m.tool_name);
    a.push(o);
  }
  return a.dump();
}

std::vector<LlmMsg> brain_steps_parse(const std::string& json) {
  std::vector<LlmMsg> out;
  Json a;
  if (json.empty() || !Json::parse(json, a)) return out;
  for (size_t i = 0; i < a.size(); ++i) {
    const Json& o = a[i];
    LlmMsg m(o["role"].str(), o["content"].str());
    for (size_t k = 0; k < o["calls"].size(); ++k) {
      LlmToolCall c;
      c.id = o["calls"][k]["id"].str();
      c.name = o["calls"][k]["name"].str();
      c.args = o["calls"][k]["args"];
      m.calls.push_back(c);
    }
    m.call_id = o["call_id"].str();
    m.tool_name = o["tool_name"].str();
    if (m.role == "assistant" || m.role == "tool") out.push_back(m);
  }
  return out;
}

std::string artist_url(const std::string& name) {
  static const char* hex = "0123456789ABCDEF";
  std::string u = "bicho:artist/";
  for (unsigned char c : name) {
    if (c <= ' ' || c == '%' || c == '(' || c == ')' || c == '[' || c == ']') {
      u += '%';
      u += hex[c >> 4];
      u += hex[c & 15];
    } else {
      u += (char)c;
    }
  }
  return u;
}

std::string url_unescape(const std::string& s) {
  auto val = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
  };
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '%' && i + 2 < s.size() && val(s[i + 1]) >= 0 && val(s[i + 2]) >= 0) {
      out += (char)(val(s[i + 1]) * 16 + val(s[i + 2]));
      i += 2;
    } else {
      out += s[i];
    }
  }
  return out;
}

std::string brain_clean_links(const std::string& s, const Library& lib, const Searcher& se) {
  std::string out;
  size_t i = 0;
  while (i < s.size()) {
    if (s[i] == '\\' && i + 1 < s.size()) {
      out += s.substr(i, 2);
      i += 2;
      continue;
    }
    if (s[i] == '[') {
      size_t close = s.find("](", i);
      size_t end = close == std::string::npos ? std::string::npos : s.find(')', close + 2);
      size_t nl = s.find('\n', i);
      if (close != std::string::npos && end != std::string::npos && (nl == std::string::npos || nl > end)) {
        std::string text = s.substr(i + 1, close - i - 1);
        std::string url = s.substr(close + 2, end - close - 2);
        const std::string pre = "bicho:artist/";
        bool keep = false;
        const std::string pre_album = "bicho:album/";
        if (url.compare(0, pre.size(), pre) == 0) {
          ArtistMatch m = se.find_artist(url_unescape(url.substr(pre.size())));
          if (!m.name.empty()) {
            out += "[" + text + "](" + artist_url(m.name) + ")";
            keep = true;
          }
        } else if (url.compare(0, pre_album.size(), pre_album) == 0) {
          std::string n = url.substr(pre_album.size());
          bool digits = !n.empty() && n.size() < 12 && std::all_of(n.begin(), n.end(), [](char c) { return c >= '0' && c <= '9'; });
          if (digits && lib.album_index(std::stoll(n)) >= 0) {
            out += "[" + text + "](" + url + ")";
            keep = true;
          }
        }
        const std::string pre_moment = "bicho:moment/";
        if (!keep && url.compare(0, pre_moment.size(), pre_moment) == 0) {
          std::string n = url.substr(pre_moment.size());
          if (!n.empty() && n.size() < 12 && std::all_of(n.begin(), n.end(), [](char c) { return c >= '0' && c <= '9'; })) {
            out += "[" + text + "](" + url + ")";
            keep = true;
          }
        }
        const std::string pre_web = "bicho:web/";
        if (!keep && url.compare(0, pre_web.size(), pre_web) == 0) {
          std::string rest = url.substr(pre_web.size());
          size_t sl = rest.find('/');
          std::string svc = rest.substr(0, sl), q = sl == std::string::npos ? "" : url_unescape(rest.substr(sl + 1));
          if (!q.empty() && !web_search_url(svc, q).empty()) {
            out += "[" + text + "](" + web_link(svc, q) + ")";
            keep = true;
          }
        }
        if (!keep) out += text;  // link inventado o externo: queda el texto
        i = end + 1;
        continue;
      }
    }
    out += s[i++];
  }
  return out;
}

std::string now_playing_desc(const Library& lib, int t) {
  if (t < 0 || t >= (int)lib.tracks.size()) return "";
  const LibAlbum& al = lib.albums[lib.tracks[t].album];
  return track_artist(lib, t) + kDash + al.album + (al.year ? " (" + std::to_string(al.year) + ")" : "") + ": " +
         lib.tracks[t].title + (al.genre.empty() ? "" : " [" + al.genre + "]");
}

std::string nfo_for_llm(const std::string& nfo, size_t max_bytes) {
  // Datos técnicos que no le dicen nada al LLM sobre la banda.
  static const char* kSkip[] = {"encoder", "bitrate", "bit rate", "size", "duration", "length", "playtime",
                                "source url", "url", "codec", "quality", "format", "crc", "ripper", "rip date",
                                "ripped", "encoded", "tracks", "total time", "store date", "street date", "grabber",
                                "rls date", "release date", "rel date", "rls", "type"};
  std::string out;
  std::string prev;
  for (const std::string& raw : split(nfo, '\n')) {
    // Sin dibujos: los caracteres de cajas y bloques (U+2500..U+259F) y las rayas de 3 o más.
    std::string l;
    for (size_t i = 0; i < raw.size();) {
      unsigned char c = (unsigned char)raw[i];
      size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
      if (n == 3 && i + 2 < raw.size()) {
        uint32_t cp = ((c & 0x0F) << 12) | (((unsigned char)raw[i + 1] & 0x3F) << 6) | ((unsigned char)raw[i + 2] & 0x3F);
        if (cp >= 0x2500 && cp <= 0x25FF) {
          l += ' ';
          i += 3;
          continue;
        }
      }
      if (c == '\t' || c == '\r') c = ' ';
      if (n == 1 && !std::isalnum(c) && c != ' ') {
        size_t run = 1;
        while (i + run < raw.size() && raw[i + run] == raw[i]) ++run;
        if (run >= 3) {
          l += ' ';
          i += run;
          continue;
        }
      }
      l.append(raw, i, n);
      i += n;
    }
    // Espacios juntos → uno.
    std::string t;
    for (char ch : l)
      if (ch != ' ' || (!t.empty() && t.back() != ' ')) t += ch;
    t = trim(t);
    int letters = 0;
    for (char ch : t) letters += std::isalpha((unsigned char)ch) || ((unsigned char)ch >= 0xC0);
    if (letters < 3) continue;
    // "01. You Shall Rot 2:23": la lista de temas ya está en el índice.
    if (std::isdigit((unsigned char)t[0])) {
      size_t k = t.size();
      if (k >= 4 && std::isdigit((unsigned char)t[k - 1]) && std::isdigit((unsigned char)t[k - 2]) && t[k - 3] == ':')
        continue;
    }
    // "Bitrate: 929 kbps": fuera.
    size_t colon = t.find(':');
    if (colon != std::string::npos && colon < 20) {
      std::string key = lower_ascii(trim(t.substr(0, colon)));
      bool skip = false;
      for (const char* s : kSkip) skip = skip || key == s;
      if (skip) continue;
      if (trim(t.substr(colon + 1)).empty()) continue;  // "Label:" sin nada
    }
    if (t == prev) continue;
    prev = t;
    if (out.size() + t.size() + 1 > max_bytes) break;
    out += t + "\n";
  }
  return out;
}
