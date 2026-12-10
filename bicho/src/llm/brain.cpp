#include "llm/brain.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <ctime>
#include <map>
#include <random>
#include <set>

#include "core/json.h"
#include "core/strutil.h"
#include "net/https.h"
#include "scan/db.h"

namespace {

const char* kDash = " \xE2\x80\x94 ";  // " — "
constexpr int kMaxRounds = 8;          // idas y vueltas con el LLM en un pedido
constexpr size_t kMaxPlay = 100;       // temas en una lista
constexpr size_t kMaxSongLines = 80;   // temas en la respuesta de una herramienta
constexpr float kSureScore = 0.85f;    // sin LLM, la búsqueda directa solo vale si encontró justo eso

// Lo que el LLM puede hacer. Las descripciones van en inglés y sin ejemplos: el LLM decide qué usar
// y contesta en el idioma del usuario.
const char* kTools = R"J([
{"type":"function","function":{"name":"search","description":"Search the user's music collection by artist, album or song name (typos are fine). Returns the matching artists, albums and songs, each with an id to use with the other tools.","parameters":{"type":"object","properties":{"query":{"type":"string","description":"an artist, album or song name"}},"required":["query"]}}},
{"type":"function","function":{"name":"artist_songs","description":"Everything the user has by an artist: their albums (year, genre) and songs, with ids. Use it to choose their best or best-known songs.","parameters":{"type":"object","properties":{"artist":{"type":"string"}},"required":["artist"]}}},
{"type":"function","function":{"name":"genre_songs","description":"A varied sample of the user's songs by genre (of the album or of the band) and/or by the country the bands are from, with ids. Use the genre and country names of the collection.","parameters":{"type":"object","properties":{"genres":{"type":"array","items":{"type":"string"}},"country":{"type":"string"}}}}},
{"type":"function","function":{"name":"correct_band","description":"Save a correction the user makes about one of their bands: its genres and/or the country it is from. It stays like that.","parameters":{"type":"object","properties":{"artist":{"type":"string"},"genres":{"type":"array","items":{"type":"string"}},"country":{"type":"string"}},"required":["artist"]}}},
{"type":"function","function":{"name":"album_info","description":"One album of the user: year, genre, label, folder name, the .nfo text that came with the files, its songs, and the other albums the user has by that artist. Use it to answer questions about a band.","parameters":{"type":"object","properties":{"album":{"type":"string","description":"an album id, like album:35"}},"required":["album"]}}},
{"type":"function","function":{"name":"play","description":"Play music now, replacing what is playing. Items are ids from the other tools: song:N, album:N (the whole album) or artist:Name (everything by them).","parameters":{"type":"object","properties":{"items":{"type":"array","items":{"type":"string"}}},"required":["items"]}}},
{"type":"function","function":{"name":"wikipedia","description":"Search Wikipedia on the internet: the start of the best matching articles. For facts the collection doesn't have (where a band is from, its history, hits and charts of an era, what a genre is). It only gives text: to play something, find it in the collection with the other tools.","parameters":{"type":"object","properties":{"query":{"type":"string"},"lang":{"type":"string","description":"Wikipedia language code, like en or es (default en)"}},"required":["query"]}}},
{"type":"function","function":{"name":"player","description":"Control the music player.","parameters":{"type":"object","properties":{"command":{"type":"string","enum":["pause","resume","next","previous","stop"]}},"required":["command"]}}}
])J";

const char* kSystem = R"P(You are "el bicho", the DJ that lives inside the user's music player. You only know the user's music collection through your tools.

- When the user asks for music, put some on right away; only ask back if you really can't tell what they want. "The best of" an artist means about 15 to 20 of their best-known songs; a playlist for a genre, a mood or an activity, about 20 songs (for a mood or an activity, pick genres of the collection that fit and use genre_songs).
- To play something, find it with the tools and call play with the ids they gave you. Only play makes music sound: saying you put something on without calling it does nothing. Never invent songs, albums or ids, and never show the ids to the user: they are only for the tools.
- A name can be an artist, an album or a song: when unsure, use search. Before saying the user has or doesn't have something, check with the tools. If they ask for "all" of something and there is only one, say it's the only one.
- For questions about a band, search it and look at album_info: the .nfo and the folder name of the user's files beat your own memory. If they don't say, and you are not sure, look it up with wikipedia; if it's not there either, say you don't know instead of guessing.
- Answer in the user's language and the way they talk (if they write Rioplatense Spanish, answer like a friend from Buenos Aires). Be brief: one to three sentences.
- After playing something, say in a few words what you put on. Don't list every song (the list is shown on screen) and don't name the player app.
- Formatting: **bold**, `backticks` for album names, and links to artists as [Name](bicho:artista/Name), only for artists you found with the tools.)P";

std::string year_str(int y) { return y ? std::to_string(y) : std::string("year unknown"); }

// "grindcore; death metal, Sweden" (fase 7), o vacío si la banda no está etiquetada.
std::string band_desc(const LibBand& b) {
  std::string s = b.genres;
  if (!b.country.empty()) s += (s.empty() ? "" : ", ") + b.country;
  return s;
}

std::string song_line(const Library& lib, int t) {
  const LibTrack& tr = lib.tracks[t];
  const LibAlbum& al = lib.albums[tr.album];
  // En un compilado, la banda de cada tema.
  std::string band = tr.band != al.band ? band_desc(lib.band_of_track(t)) : "";
  return "song:" + std::to_string(t) + " " + (tr.title.empty() ? tr.rel_path : tr.title) + kDash +
         track_artist(lib, t) + " (album:" + std::to_string(tr.album) + " " + al.album + ", " + year_str(al.year) + ")" +
         (band.empty() ? "" : " [the band: " + band + "]");
}

std::string album_line(const Library& lib, int a) {
  const LibAlbum& al = lib.albums[a];
  std::string band = band_desc(lib.band_of_album(a));
  return "album:" + std::to_string(a) + " " + al.album + kDash + al.artist + " (" + year_str(al.year) +
         (al.genre.empty() ? "" : ", " + al.genre) + "), " + std::to_string(al.tracks.size()) +
         (al.tracks.size() == 1 ? " song" : " songs") + (band.empty() ? "" : "; the band: " + band);
}

// Los géneros de un tema: el tag del disco y los de su banda ("Grindcore", "grindcore; death metal").
std::vector<std::string> track_genres(const Library& lib, int t) {
  std::vector<std::string> out;
  const LibAlbum& al = lib.albums[lib.tracks[t].album];
  if (!al.genre.empty()) out.push_back(al.genre);
  for (const std::string& g : split(lib.band_of_track(t).genres, ';'))
    if (!trim(g).empty()) out.push_back(trim(g));
  return out;
}

// Último tramo de la ruta del disco: en la escena trae año, idioma o país y el grupo.
std::string folder_of(const LibAlbum& al) {
  std::string f = al.rel_path;
  size_t slash = f.find_last_of('/');
  return slash == std::string::npos ? f : f.substr(slash + 1);
}

// ¿El género del disco encaja con uno pedido? Palabra por palabra en alguna de las dos direcciones:
// "death metal" ↔ "Death Metal", "melodic death metal" ← "Death Metal", pero "metalcore" ≠ "metal".
bool genre_match(const std::string& tag_norm, const std::string& want_norm) {
  if (tag_norm.empty() || want_norm.empty()) return false;
  if (tag_norm == want_norm) return true;
  std::vector<std::string> a = split(tag_norm, ' '), b = split(want_norm, ' ');
  auto subset = [](const std::vector<std::string>& x, const std::vector<std::string>& y) {
    for (const std::string& w : x)
      if (std::find(y.begin(), y.end(), w) == y.end()) return false;
    return true;
  };
  return subset(a, b) || subset(b, a);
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
  if (!g.empty()) s += "Genres (number of albums):" + top(g, 80) + "\n";
  if (!c.empty()) s += "Countries the bands are from (number of bands):" + top(c, 40) + "\n";
  return s;
}

// Las herramientas: cada una devuelve texto para el LLM y, play y player, dejan lo que hay que hacer.
struct Tools {
  const Library& lib;
  const Searcher& se;
  const BrainRequest& req;
  BrainResult& res;
  std::mt19937 rng;
  std::vector<int> playing;       // lo último que pidió poner
  bool played = false;
  bool found = false;             // alguna búsqueda devolvió música para poner
  bool asked_about = false;       // miró un disco con album_info: es una pregunta, no un pedido de música
  std::vector<std::string> used;  // herramientas usadas, en orden (para el modo)
  const std::atomic<bool>* cancel = nullptr;

  std::string call(const std::string& name, const Json& args) {
    if (std::find(used.begin(), used.end(), name) == used.end()) used.push_back(name);
    // Lo que devuelve música termina recordando cómo se pone: los modelos chicos, con la lista a la vista,
    // contestan "ahí están sonando" y no llaman a play.
    const char* to_play = "\n(To make any of these sound, call play with their ids; listing them in your answer plays nothing. "
                          "For facts about a band or an album, like where they are from, album_info has the .nfo.)";
    bool had = found;
    found = false;
    std::string out;
    if (name == "search") out = search(arg(args, "query"));
    else if (name == "artist_songs") out = artist_songs(arg(args, "artist"));
    else if (name == "genre_songs") out = genre_songs(list(args, "genres"), arg(args, "country"));
    if (name == "search" || name == "artist_songs" || name == "genre_songs") {
      if (found) out += to_play;
      found = found || had;
      return out;
    }
    found = had;
    if (name == "album_info") {
      asked_about = true;
      return album_info(arg(args, "album"));
    }
    if (name == "play") return play(list(args, "items"));
    if (name == "player") return player(arg(args, "command"));
    if (name == "wikipedia") {
      std::string lang = lower_ascii(trim(arg(args, "lang")));
      if (lang.size() < 2 || lang.size() > 3) lang = "en";
      for (char c : lang)
        if (c < 'a' || c > 'z') lang = "en";
      HttpOptions o;
      o.max_body = 1u << 20;
      o.timeout_ms = 20000;
      o.cancel = cancel;
      HttpsResult r = http_request("GET", wiki_url(arg(args, "query"), lang), {}, "", o);
      if (!r.ok || r.status != 200)
        return "Wikipedia didn't answer (" + (r.ok ? "HTTP " + std::to_string(r.status) : r.error) + "): you can't look it up now.";
      std::string text = wiki_parse(r.body);
      return text.empty() ? "Nothing on Wikipedia for that." : text;
    }
    if (name == "correct_band") {
      asked_about = true;  // no es un pedido de música
      return correct_band(arg(args, "artist"), args.has("genres") ? &args["genres"] : nullptr,
                          args.has("country") ? &args["country"] : nullptr);
    }
    return "There is no tool called " + name + ".";
  }

  // Una corrección del usuario: queda fija en bicho.db (el etiquetado no la vuelve a tocar).
  std::string correct_band(const std::string& artist, const Json* genres_j, const Json* country_j) {
    ArtistMatch am = se.find_artist(artist);
    if (am.name.empty()) return "The user has nothing by \"" + artist + "\": nothing was saved.";
    std::string genres, country;
    if (genres_j) {
      Json wrap = Json::object();
      wrap.set("g", *genres_j);
      for (const std::string& g : list(wrap, "g")) genres += (genres.empty() ? "" : "; ") + lower_ascii(g);
    }
    if (country_j) country = trim(country_j->str());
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

  // Los modelos chicos a veces mandan un número o una lista donde va texto: se acepta igual.
  static std::string arg(const Json& a, const char* key) {
    const Json& v = a[key];
    if (v.is_string()) return trim(v.str());
    if (v.type() == Json::Number) return std::to_string(v.integer());
    if (v.is_array() && v.size()) return trim(v[0].str());
    return "";
  }
  static std::vector<std::string> list(const Json& a, const char* key) {
    std::vector<std::string> out;
    const Json& v = a[key];
    if (v.is_array()) {
      for (size_t i = 0; i < v.size(); ++i) {
        std::string s = v[i].is_string() ? v[i].str() : v[i].type() == Json::Number ? std::to_string(v[i].integer()) : "";
        if (!trim(s).empty()) out.push_back(trim(s));
      }
    } else if (v.is_string()) {
      for (const std::string& s : split(v.str(), ','))
        if (!trim(s).empty()) out.push_back(trim(s));
    }
    return out;
  }
  // "album:35", "35" o "album 35" → 35; -1 si no.
  static int id_of(const std::string& s, const char* prefix) {
    std::string t = lower_ascii(trim(s));
    size_t pl = std::strlen(prefix);
    if (t.compare(0, pl, prefix) == 0) t = trim(t.substr(pl));
    if (!t.empty() && (t[0] == ':' || t[0] == '#')) t = trim(t.substr(1));
    if (t.empty() || t.size() > 9) return -1;
    for (char c : t)
      if (c < '0' || c > '9') return -1;
    return std::stoi(t);
  }

  // Los discos donde el artista es el del disco, y aparte los compilados donde aparece; por año.
  // Lo que se sabe de un artista (fase 7), también si solo está en compilados: "About them: ...".
  std::string about(const ArtistMatch& m) const {
    for (int t : m.tracks) {
      const LibBand& b = lib.band_of_track(t);
      if (norm_name(b.name) != norm_name(m.name)) continue;
      std::string d = band_desc(b);
      if (!b.notes.empty()) d += (d.empty() ? "" : ". ") + b.notes;
      return d.empty() ? "" : "About them: " + d + "\n";
    }
    return "";
  }

  void albums_of(const ArtistMatch& m, std::vector<int>& own, std::vector<int>& comps) const {
    for (int t : m.tracks) {
      int al = lib.tracks[t].album;
      std::vector<int>& v = norm_name(lib.albums[al].artist) == norm_name(m.name) ? own : comps;
      if (std::find(v.begin(), v.end(), al) == v.end()) v.push_back(al);
    }
    auto by_year = [&](int a, int b) { return lib.albums[a].year < lib.albums[b].year; };
    std::sort(own.begin(), own.end(), by_year);
    std::sort(comps.begin(), comps.end(), by_year);
  }

  std::string search(const std::string& q) {
    if (q.empty()) return "Say what to search for.";
    std::string out;
    ArtistMatch am = se.find_artist(q);
    if (!am.name.empty()) {
      std::vector<int> own, comps;
      albums_of(am, own, comps);
      out += "Artist: " + am.name + " (artist:" + am.name + "), " + std::to_string(am.tracks.size()) +
             (am.tracks.size() == 1 ? " song" : " songs") + " in the collection.\n" + about(am);
      if (!own.empty()) out += "Their albums:\n";
      for (size_t i = 0; i < own.size() && i < 20; ++i) out += "- " + album_line(lib, own[i]) + "\n";
      if (own.size() > 20) out += "- and " + std::to_string(own.size() - 20) + " more albums\n";
      if (!comps.empty()) {
        out += "Also on " + std::to_string(comps.size()) + " compilations of several artists:\n";
        for (size_t i = 0; i < comps.size() && i < 6; ++i) out += "- " + album_line(lib, comps[i]) + "\n";
      }
    }
    SearchResult r = se.search(q);
    if (r.kind == SearchResult::Album && r.score >= 0.6f) out += "Best album match: " + album_line(lib, r.album) + "\n";
    if (r.kind == SearchResult::Track && r.score >= 0.6f) out += "Best song match: " + song_line(lib, r.track) + "\n";
    // Los temas y discos con eso en el nombre: versiones, remixes, en vivo.
    std::string nq = norm_name(q);
    if (nq.size() >= 3) {
      std::vector<int> songs;
      for (size_t t = 0; t < lib.tracks.size(); ++t)
        if (norm_name(lib.tracks[t].title).find(nq) != std::string::npos) songs.push_back((int)t);
      if (!songs.empty()) {
        out += "Songs with \"" + q + "\" in the title (" + std::to_string(songs.size()) + "):\n";
        for (size_t i = 0; i < songs.size() && i < 25; ++i) out += "- " + song_line(lib, songs[i]) + "\n";
        if (songs.size() > 25) out += "- and " + std::to_string(songs.size() - 25) + " more\n";
      }
      std::vector<int> albums;
      for (size_t a = 0; a < lib.albums.size(); ++a)
        if (lib.albums[a].norm_album.find(nq) != std::string::npos) albums.push_back((int)a);
      if (!albums.empty()) {
        out += "Albums with \"" + q + "\" in the name:\n";
        for (size_t i = 0; i < albums.size() && i < 10; ++i) out += "- " + album_line(lib, albums[i]) + "\n";
      }
    }
    if (out.empty()) out = "Nothing in the user's collection matches \"" + q + "\".";
    else found = true;
    return out;
  }

  std::string artist_songs(const std::string& name) {
    ArtistMatch am = se.find_artist(name);
    if (am.name.empty()) return "The user has nothing by \"" + name + "\".";
    found = true;
    std::vector<int> own, comps;
    albums_of(am, own, comps);
    std::vector<int> albums = own;
    albums.insert(albums.end(), comps.begin(), comps.end());
    std::string out = am.name + " (artist:" + am.name + "): " + std::to_string(own.size()) +
                      (own.size() == 1 ? " album" : " albums") + " of their own, " + std::to_string(am.tracks.size()) +
                      " songs in total.\n" + about(am);
    size_t shown = 0;
    for (int a : albums) {
      out += album_line(lib, a) + (std::find(comps.begin(), comps.end(), a) != comps.end() ? " [compilation]" : "") + ":\n";
      for (int t : lib.albums[a].tracks) {
        if (norm_name(track_artist(lib, t)) != norm_name(am.name)) continue;
        if (shown++ >= kMaxSongLines) continue;
        out += "  song:" + std::to_string(t) + " " + (lib.tracks[t].title.empty() ? lib.tracks[t].rel_path : lib.tracks[t].title) + "\n";
      }
    }
    if (shown > kMaxSongLines) out += "(and " + std::to_string(shown - kMaxSongLines) + " more songs not listed)\n";
    return out;
  }

  // Por género (el tag del disco o los de la banda) y/o por el país de la banda.
  std::string genre_songs(const std::vector<std::string>& genres, const std::string& country) {
    std::vector<std::string> want;
    for (const std::string& g : genres)
      if (!norm_name(g).empty()) want.push_back(norm_name(g));
    std::string where = norm_name(country);
    if (want.empty() && where.empty()) return "Give some genres, a country, or both.";
    std::vector<int> pool;
    std::set<std::string> matched;
    // Tema por tema: en un compilado cada uno tiene su banda (Nitzer Ebb en el soundtrack de Saw).
    for (size_t t = 0; t < lib.tracks.size(); ++t) {
      if (!where.empty() && norm_name(lib.band_of_track((int)t).country) != where) continue;
      bool ok = want.empty();
      for (const std::string& g : track_genres(lib, (int)t)) {
        for (const std::string& w : want)
          if (genre_match(norm_name(g), w)) {
            matched.insert(g);
            ok = true;
          }
      }
      if (ok) pool.push_back((int)t);
    }
    if (pool.empty())
      return where.empty() ? "No albums in the collection have those genres. Use the collection's genre names."
                           : "No songs in the collection match. Use the collection's genre and country names.";
    found = true;
    // Variado: mezclado y como mucho 3 por artista.
    std::shuffle(pool.begin(), pool.end(), rng);
    std::map<std::string, int> per;
    std::vector<int> pick;
    for (int t : pool) {
      if (pick.size() >= 60) break;
      if (per[norm_name(track_artist(lib, t))]++ >= 3) continue;
      pick.push_back(t);
    }
    std::string out;
    if (!matched.empty()) {
      out = "Genres found: ";
      size_t i = 0;
      for (const std::string& g : matched) out += (i++ ? ", " : "") + g;
      out += ". ";
    }
    if (!where.empty()) out += "Bands from " + country + ". ";
    out += std::to_string(pool.size()) + " songs in total by " + std::to_string(per.size()) +
           " artists. A varied sample:\n";
    for (int t : pick) out += "- " + song_line(lib, t) + "\n";
    return out;
  }

  std::string album_info(const std::string& id) {
    int a = id_of(id, "album");
    if (a < 0 || a >= (int)lib.albums.size()) {
      SearchResult r = se.search(id);  // el nombre en lugar del id
      if (r.kind == SearchResult::Album && r.score >= 0.6f) a = r.album;
      else return "Unknown album \"" + id + "\": use an album id from search, like album:35.";
    }
    const LibAlbum& al = lib.albums[a];
    std::string out = album_line(lib, a) + "\n";
    if (!lib.band_of_album(a).notes.empty()) out += "About the band: " + lib.band_of_album(a).notes + "\n";
    if (!folder_of(al).empty()) out += "Folder: " + folder_of(al) + "\n";
    AlbumNotes notes;
    Db db;
    bool have = !req.db_path.empty() && db.open(req.db_path) && db.album_notes(al.id, notes);
    if (have && !notes.label.empty()) out += "Label: " + notes.label + "\n";
    std::string nfo = have ? nfo_for_llm(notes.nfo) : "";
    out += nfo.empty() ? "No .nfo came with this album.\n"
                       : ".nfo that came with the files (if it contradicts what you know, the .nfo wins):\n" + nfo + "\n";
    out += "Songs:\n";
    for (size_t i = 0; i < al.tracks.size() && i < 40; ++i) out += "- " + song_line(lib, al.tracks[i]) + "\n";
    ArtistMatch am = se.find_artist(al.artist);
    if (!am.name.empty()) {
      std::vector<int> own, comps;
      albums_of(am, own, comps);
      out += "The user has " + std::to_string(own.size()) + (own.size() == 1 ? " album" : " albums") + " by " +
             am.name + (own.size() == 1 ? " (this one)" : "") + ":";
      for (size_t i = 0; i < own.size() && i < 10; ++i) out += (i ? ", " : " ") + lib.albums[own[i]].album + " (" + year_str(lib.albums[own[i]].year) + ")";
      out += "\n";
      if (norm_name(al.artist) != norm_name(am.name) || std::find(comps.begin(), comps.end(), a) != comps.end())
        out += "This is a compilation of several artists: its .nfo says nothing about any one band.\n";
    }
    return out;
  }

  std::string play(const std::vector<std::string>& items) {
    std::vector<int> tracks;
    std::set<int> seen_t;
    std::set<std::string> seen_k;  // el mismo tema en dos carpetas (flac y mp3) suena una vez
    std::vector<std::string> bad;
    auto add = [&](int t) {
      if (tracks.size() >= kMaxPlay || !seen_t.insert(t).second) return;
      const LibTrack& tr = lib.tracks[t];
      std::string k = tr.title.empty() ? tr.rel_path : norm_name(track_artist(lib, t)) + "|" + norm_name(tr.title);
      if (seen_k.insert(k).second) tracks.push_back(t);
    };
    for (const std::string& it : items) {
      std::string l = lower_ascii(it);
      int n;
      if (l.compare(0, 7, "artist:") == 0) {
        ArtistMatch am = se.find_artist(trim(it.substr(7)));
        if (am.name.empty()) bad.push_back(it);
        for (int t : am.tracks) add(t);
      } else if ((n = id_of(it, "album")) >= 0 && l.compare(0, 5, "album") == 0 && n < (int)lib.albums.size()) {
        for (int t : lib.albums[n].tracks) add(t);
      } else if ((n = id_of(it, "song")) >= 0 && n < (int)lib.tracks.size()) {
        add(n);
      } else {
        // Un nombre en lugar de un id: vale si la búsqueda lo encuentra seguro.
        SearchResult r = se.search(it);
        if (r.kind != SearchResult::None && r.score >= kSureScore) for (int t : r.tracks) add(t);
        else bad.push_back(it);
      }
    }
    if (tracks.empty()) return "Nothing was played: " + (bad.empty() ? std::string("no items") : "unknown ids " + bad[0]) +
                               ". Use the ids from the other tools.";
    playing = tracks;
    played = true;
    std::string out = "Now playing " + std::to_string(tracks.size()) + (tracks.size() == 1 ? " song" : " songs") + ":";
    for (size_t i = 0; i < tracks.size() && i < 5; ++i) {
      const LibTrack& tr = lib.tracks[tracks[i]];
      out += (i ? "; " : " ") + track_artist(lib, tracks[i]) + kDash + (tr.title.empty() ? tr.rel_path : tr.title);
    }
    if (tracks.size() > 5) out += "; and " + std::to_string(tracks.size() - 5) + " more";
    if (!bad.empty()) out += ". Not found: " + bad[0];
    return out + ".";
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
         "&gsrlimit=3&prop=extracts&exintro=1&explaintext=1&exlimit=3&redirects=1&gsrsearch=" + q;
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

BrainResult brain_answer(LlmConfig& llm, const Library& lib, const Searcher& se, const BrainRequest& req,
                         const std::atomic<bool>* cancel) {
  BrainResult res;
  auto direct = [&](const std::string& why) {
    res.mode = "search";
    res.llm_error = why;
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
      system += " (song:" + std::to_string(req.now_track) + ", album:" + std::to_string(lib.tracks[req.now_track].album) + ")";
    system += "\n";
  }
  msgs.push_back({"system", system});
  // Lo anterior del chat. "Ya suena en Winamp." lo agrega la ventana: si el LLM lo ve, lo copia.
  // Una respuesta que puso música va como fue: la llamada a play, lo que devolvió y después el texto.
  // Si el LLM solo ve "ya suenan" sin la llamada, la próxima vez lo dice sin llamar a play.
  int hist_call = 0;
  for (size_t i = 0; i < req.history.size(); ++i) {
    LlmMsg h = req.history[i];
    if (h.role == "played") continue;  // ya va con su respuesta
    if (h.role == "assistant") {
      size_t at = h.content.rfind(" Ya suena en ");
      if (at != std::string::npos) h.content.erase(at);
      std::vector<int> tracks;
      if (i + 1 < req.history.size() && req.history[i + 1].role == "played") {
        const std::string& paths = req.history[i + 1].content;
        for (size_t p = 0; p < paths.size();) {
          size_t e = paths.find('\n', p);
          if (e == std::string::npos) e = paths.size();
          int t = lib.find_path(paths.substr(p, e - p));
          if (t >= 0) tracks.push_back(t);
          p = e + 1;
        }
      }
      if (!tracks.empty()) {
        LlmToolCall c;
        c.id = "hist" + std::to_string(++hist_call);
        c.name = "play";
        Json items = Json::array();
        for (size_t k = 0; k < tracks.size() && k < 20; ++k) items.push("song:" + std::to_string(tracks[k]));
        c.args = Json::object();
        c.args.set("items", items);
        // Sin nombres y en pasado: con los nombres, un modelo chico los toma por lo que suena ahora
        // (su respuesta, que viene después, ya dice qué puso).
        std::string out = "Done: " + std::to_string(tracks.size()) + (tracks.size() == 1 ? " song was" : " songs were") +
                          " put on (back then).";
        msgs.push_back(LlmMsg::assistant_calls("", {c}));
        msgs.push_back(LlmMsg::tool_result(c, out));
      }
    }
    msgs.push_back(h);
  }
  // Lo que suena, también al lado del pedido: arriba de todo queda lejos y, con el chat de antes en
  // el medio, un modelo chico contesta por lo que sonaba antes.
  std::string now;
  if (!req.now_playing.empty() && !req.history.empty()) now = "(Player note, now playing: " + req.now_playing + ")\n";
  msgs.push_back({"user", now + req.text});

  Tools run{lib, se, req, res, std::mt19937((unsigned)std::time(nullptr) ^ (unsigned)req.text.size()), {}, false, false, false, {}, cancel};
  LlmOptions o;
  o.tools = &tools;
  o.max_tokens = 6000;  // los que razonan (nemotron lightning) gastan buena parte en eso
  o.temperature = 0.3f;
  std::string text;
  bool asked_for_words = false;
  int nudges = 0;  // avisos de "encontraste y no pusiste": hasta dos
  bool looked = false;  // ya se le avisó que contestó sin mirar
  std::set<std::string> done_calls;  // herramienta + argumentos ya usados
  res.log += "modelo: " + llm.model + "\n";
  for (int round = 0; round < kMaxRounds; ++round) {
    LlmOptions oo = o;
    // La última vuelta (o si actuó y no dijo nada): sin herramientas, para que conteste.
    if (round == kMaxRounds - 1 || asked_for_words) oo.tools = nullptr;
    LlmReply r = llm_chat(llm, msgs, oo, cancel);
    add_usage(res, r);
    res.log += std::to_string(round + 1) + ": " + std::to_string(r.ms) + " ms" + tok(r) + "\n";
    if (r.cancelled) {
      res.cancelled = true;
      return res;
    }
    // Vacío después de usar herramientas (a los que "piensan" se les acaba el lugar): que conteste.
    if (r.empty && round > 0 && !asked_for_words) {
      asked_for_words = true;
      continue;
    }
    if (!r.ok) {
      if (round == 0) {
        direct(r.error);
        return res;
      }
      res.llm_error = r.error;
      break;
    }
    res.used_llm = true;
    if (r.calls.empty()) {
      text = r.text;
      // Contestó sin mirar nada: los modelos chicos dicen "ya suena" o contestan de memoria. Una
      // vuelta más con el aviso; si era una charla, contesta de nuevo.
      if (round == 0 && !trim(text).empty() && !looked) {
        looked = true;
        msgs.push_back({"assistant", text});
        msgs.push_back({"user", "(Note from the music player, not from the user: you answered without checking anything "
                                "with the tools. Answer the user's last message again, and if it is about music, their "
                                "collection, a band or what is playing, use the tools first.)"});
        res.log += "  (aviso: contestó sin usar herramientas)\n";
        continue;
      }
      // Encontró música y no puso nada: los modelos chicos dicen "te lo pongo" y no llaman a play.
      // Una vuelta más con el aviso; si era una pregunta, contesta de nuevo.
      if (!trim(text).empty() && run.found && !run.played && !res.has_control && !run.asked_about && nudges < 2 && round < kMaxRounds - 2) {
        ++nudges;
        asked_for_words = false;  // con herramientas: tiene que poder llamar a play
        msgs.push_back({"assistant", text});
        msgs.push_back({"user", "(Note from the music player, not from the user: you found songs but didn't call play, so "
                                "none of them is sounding. If the user wanted to hear music, call play now with those ids. "
                                "If they only asked a question, answer it again.)"});
        res.log += "  (aviso: encontró música y no puso nada)\n";
        continue;
      }
      if (!trim(text).empty() || asked_for_words) break;
      asked_for_words = true;  // hizo algo y no dijo nada: una vuelta más, sin herramientas
      continue;
    }
    LlmMsg am = LlmMsg::assistant_calls(r.text, r.calls);
    msgs.push_back(am);
    for (const LlmToolCall& c : r.calls) {
      // La misma herramienta con lo mismo otra vez: algunos modelos se quedan en un bucle. No se
      // repite, y la vuelta que sigue es sin herramientas, para que conteste.
      std::string out;
      if (!done_calls.insert(c.name + c.args.dump()).second) {
        out = "Already done: you called " + c.name + " with exactly this before. Now answer the user.";
        asked_for_words = true;
      } else {
        out = run.call(c.name, c.args);
      }
      res.log += "  " + c.name + "(" + one_line(c.args.dump(), 160) + ") \xE2\x86\x92 " + one_line(out, 300) + "\n";
      msgs.push_back(LlmMsg::tool_result(c, out));
    }
  }

  if (run.played) dj_fill(lib, run.playing, res.answer);
  res.mode = run.used.empty() ? "chat" : "";
  for (size_t i = 0; i < run.used.size(); ++i) res.mode += (i ? "+" : "") + run.used[i];
  text = strip_ids(clean_answer(text));
  if (text.empty()) {
    // El LLM no dijo nada: lo mínimo, según lo que hizo.
    const char* ctl[] = {"Dale.", "Pausa.", "Listo, parado.", "Va el que sigue.", "Va el anterior."};
    if (run.played)
      text = run.playing.size() == 1 ? "Ahí va un tema." : "Ahí van " + std::to_string(run.playing.size()) + " temas.";
    else if (res.has_control) text = ctl[(int)res.control];
    else text = "No me sali\xC3\xB3 una respuesta.";
  }
  res.answer.text = brain_clean_links(text, se);
  return res;
}

std::string artist_url(const std::string& name) {
  static const char* hex = "0123456789ABCDEF";
  std::string u = "bicho:artista/";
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

std::string brain_clean_links(const std::string& s, const Searcher& se) {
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
        const std::string pre = "bicho:artista/";
        bool keep = false;
        if (url.compare(0, pre.size(), pre) == 0) {
          ArtistMatch m = se.find_artist(url_unescape(url.substr(pre.size())));
          if (!m.name.empty()) {
            out += "[" + text + "](" + artist_url(m.name) + ")";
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
