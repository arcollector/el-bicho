#include "llm/brain.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <ctime>
#include <map>
#include <random>
#include <cstring>
#include <set>

#include "core/json.h"
#include "core/strutil.h"
#include "scan/db.h"

namespace {

const char* kDash = " \xE2\x80\x94 ";  // " — "
constexpr int kDefaultCount = 20;
constexpr int kMaxCount = 100;
constexpr size_t kMaxArtistsInPrompt = 150;
constexpr size_t kMaxPickList = 120;    // paso C: candidatos que ve el LLM
constexpr float kSureScore = 0.85f;     // la búsqueda directa encontró justo eso (un tema, un disco)

// --- Paso A: el pedido → JSON ---------------------------------------------------------
// Corto a propósito: una placa modesta genera ~10 tokens por segundo, así que el JSON tiene que ser
// chico. El LLM no lista temas de memoria (los inventa): los elige el paso C de los que tenés.

const char* kIntentPrompt = R"P(Sos el cerebro de un reproductor de música. Leés el pedido (en castellano, a veces mal escrito) y devolvés SOLO un JSON corto, sin texto antes ni después. Omití los campos vacíos.

"mode": "best_of" (lo mejor de uno o más artistas) | "genre" (un estilo) | "mood" (un ánimo o una situación: lluvia, triste, para entrenar) | "specific" (un tema o un disco puntual) | "about" (una pregunta sobre lo que suena o sobre una banda) | "control" (pausa, seguí, siguiente, anterior, pará) | "chat" (otra cosa)
"artists": los artistas que nombra el pedido, bien escritos (corregí el tipeo)
"genres": géneros que encajan (usá los nombres de la colección)
"track": en specific, {"artist": "...", "title": "..."}
"album": en specific, {"artist": "...", "album": "..."}
"similar": en genre y mood, hasta 5 artistas de la colección que encajen; en about, hasta 8 bandas parecidas a la de la pregunta (las que conozcas)
"count": cuántos temas, si el pedido lo dice
"control": "play" | "pausa" | "siguiente" | "anterior" | "parar"

Ejemplos:
dame lo mejor de killswitch → {"mode":"best_of","artists":["Killswitch Engage"],"genres":["Metalcore"]}
poneme raining blood de slayer → {"mode":"specific","artists":["Slayer"],"track":{"artist":"Slayer","title":"Raining Blood"}}
poneme el shift de nasum → {"mode":"specific","artists":["Nasum"],"album":{"artist":"Nasum","album":"Shift"}}
algo para entrenar → {"mode":"mood","genres":["Metalcore","Hardcore"]}
de dónde son estos? (Ahora suena: Daft Punk — ...) → {"mode":"about","artists":["Daft Punk"],"similar":["Justice","Cassius","Air","Chemical Brothers"]}
qué sabés de nasum? → {"mode":"about","artists":["Nasum"],"similar":["Rotten Sound","Phobia","Napalm Death","Wormrot"]}
(En about, "similar" son parecidas a la banda de ESA pregunta: no copies las de los ejemplos.)
pausá → {"mode":"control","control":"pausa"})P";


std::string norm_genre(const std::string& g) { return norm_name(g); }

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

std::vector<std::string> str_list(const Json& j) {
  std::vector<std::string> out;
  for (size_t i = 0; i < j.size(); ++i) {
    std::string s = trim(j[i].str());
    if (!s.empty()) out.push_back(s);
  }
  if (j.is_string() && !trim(j.str()).empty()) out.push_back(trim(j.str()));
  return out;
}

std::string collection_summary(const Library& lib, const Searcher& se) {
  std::map<std::string, int> genres;
  std::map<std::string, int> artist_albums;
  for (const LibAlbum& al : lib.albums) {
    if (!al.genre.empty()) genres[al.genre]++;
    if (!al.artist.empty()) artist_albums[al.artist]++;
  }
  std::vector<std::pair<int, std::string>> g;
  for (const auto& p : genres) g.push_back({-p.second, p.first});
  std::sort(g.begin(), g.end());
  std::string s = "Géneros de la colección: ";
  for (size_t i = 0; i < g.size() && i < 60; ++i) s += (i ? ", " : "") + g[i].second;
  if (g.empty()) s += "(sin datos)";
  s += "\n";
  std::vector<std::string> names = se.artist_names();
  if (names.size() <= kMaxArtistsInPrompt) {
    s += "Artistas de la colección: ";
    for (size_t i = 0; i < names.size(); ++i) s += (i ? ", " : "") + names[i];
    s += "\n";
  } else {
    // Colección grande: los que tienen más discos.
    std::vector<std::pair<int, std::string>> a;
    for (const auto& p : artist_albums) a.push_back({-p.second, p.first});
    std::sort(a.begin(), a.end());
    s += "Algunos artistas de la colección (tiene " + std::to_string(names.size()) + "): ";
    for (size_t i = 0; i < a.size() && i < kMaxArtistsInPrompt; ++i) s += (i ? ", " : "") + a[i].second;
    s += "\n";
  }
  return s;
}

std::string history_text(const std::vector<LlmMsg>& h) {
  std::string s;
  for (const LlmMsg& m : h) {
    std::string c = m.content;
    if (c.size() > 300) c = c.substr(0, 300) + "…";
    s += (m.role == "user" ? "- usuario: " : "- bicho: ") + c + "\n";
  }
  return s;
}

// --- Paso B: lo que dijo el LLM → temas del índice -------------------------------------------

struct Plan {
  std::vector<int> tracks;                 // lo que suena, en orden
  std::vector<std::string> artists_found;  // como están en el índice
  std::vector<std::string> artists_missing;
  std::vector<std::string> tracks_missing; // "Parallels (As I Lay Dying)"
  std::vector<std::string> albums_found;   // "Shift (Nasum)"
  std::vector<std::string> genres_used;
  int album = -1;                          // un disco entero (specific)
};

// Mezcla y elige `n`, con como mucho `per_album` temas del mismo disco en la primera vuelta.
std::vector<int> diverse_pick(const Library& lib, std::vector<int> pool, size_t n, std::mt19937& rng,
                              int per_album = 2) {
  std::shuffle(pool.begin(), pool.end(), rng);
  std::vector<int> out;
  std::map<int, int> per;
  std::vector<int> rest;
  for (int t : pool) {
    if (out.size() >= n) break;
    if (per[lib.tracks[t].album]++ < per_album) out.push_back(t);
    else rest.push_back(t);
  }
  for (int t : rest) {
    if (out.size() >= n) break;
    out.push_back(t);
  }
  return out;
}

std::string track_label(const Library& lib, int t) {
  const LibTrack& tr = lib.tracks[t];
  return track_artist(lib, t) + kDash + (tr.title.empty() ? tr.rel_path : tr.title);
}

std::string tok(const LlmReply& r) {
  if (!r.tokens_in && !r.tokens_out) return "";
  return "(" + std::to_string(r.tokens_in) + " \xE2\x86\x92 " + std::to_string(r.tokens_out) + " tokens)";
}

void add_usage(BrainResult& res, const LlmReply& r) {
  if (!r.ok) return;
  res.tokens_in += r.tokens_in;
  res.tokens_out += r.tokens_out;
  res.gen_ms += r.gen_ms;
}

// Paso C: el LLM elige de una lista numerada. Devuelve índices dentro de `items`.
std::vector<int> llm_pick(LlmConfig& llm, const std::string& request, const std::vector<std::string>& items,
                          size_t want, const std::string& what, const std::atomic<bool>* cancel, BrainResult& res,
                          bool* failed) {
  std::string list;
  for (size_t i = 0; i < items.size(); ++i) list += std::to_string(i + 1) + ". " + items[i] + "\n";
  std::vector<LlmMsg> msgs = {
      {"system", "Elegís música de una lista para un pedido. Devolvés SOLO JSON: {\"pick\": [números]}, "
                 "con los números de la lista que mejor encajan, del que más encaja al que menos."},
      {"user", "Pedido: " + request + "\nElegí hasta " + std::to_string(want) + " " + what + ":\n" + list}};
  LlmOptions o;
  o.json = true;
  o.max_tokens = 400;
  o.temperature = 0.4f;
  LlmReply r = llm_chat(llm, msgs, o, cancel);
  add_usage(res, r);
  res.log += "C: " + std::to_string(r.ms) + " ms " + tok(r) + " " + (r.ok ? r.text : "error: " + r.error) + "\n";
  std::vector<int> out;
  Json j;
  if (!r.ok || !Json::parse_loose(r.text, j)) {
    *failed = true;
    return out;
  }
  const Json& p = j["pick"].is_array() ? j["pick"] : j["picks"];
  std::set<int> seen;
  for (size_t i = 0; i < p.size(); ++i) {
    int n = p[i].integer(0) - 1;
    if (n >= 0 && n < (int)items.size() && seen.insert(n).second) out.push_back(n);
  }
  return out;
}

// --- Paso D: la respuesta --------------------------------------------------------------------

const char* kAnswerPrompt = R"P(Sos "el bicho", el que pone la música: un amigo porteño que sabe un montón de metal, electrónica y lo que venga. Contestás en castellano rioplatense (vos, dale, che), corto y con onda; alguna puteada suave está bien.

Reglas:
- Una o dos oraciones. Si es una pregunta sobre una banda o lo que suena, hasta cuatro.
- Le hablás al usuario de vos: "tenés", "te puse". Los datos dicen "el usuario": ese es él.
- Variá el arranque: no empieces siempre con "Che" ni con "Dale", y nada de negrita en las muletillas.
- Los datos dicen qué temas pusiste vos (todos son de la colección del usuario: los tiene). Contalo con tus palabras: cuántos temas (el número exacto de los datos) y de quién. Podés nombrar uno o dos temas de los datos, pero no enumeres la lista: se muestra aparte.
- Si pidió "todos" o varios y pusiste uno solo, decí que es el único que tiene. Si los datos dicen que no hay otras versiones, decilo también.
- Si no encontraste nada, decilo y no digas que algo suena.
- No digas que ya está sonando ni nombres el reproductor: eso lo agrega el programa.
- Si los datos dicen que falta algo ("no tiene nada de X", "no tiene X"), mencionalo ("no tenés X").
- Si te dicen que te equivocaste o que tiene más, mirá la conversación anterior y los datos: si los datos dicen que es el único, explicalo sin pelear.
- No inventes datos. Si no sabés algo, decí "ni idea".
- Preguntas sobre una banda: de dónde son, qué estilo, cuándo arrancaron, lo que sepas seguro. Si los datos traen un .nfo o una carpeta, eso manda sobre lo que sabés, y decí de dónde lo sacaste en pocas palabras ("según el .nfo del disco", con el nombre real del disco). Los números de la colección copialos exactos de los datos, sin hacer cuentas, y nombrá los parecidos que el usuario tiene, si hay.
- Si no estás seguro del país, del año o del estilo y los datos no lo dicen, decí que no sabés. Es mejor "ni idea de dónde son" que inventar.
- No digas que algo sale del .nfo si el .nfo no lo dice. No deduzcas el país ni el estilo por los parecidos, por el sello ni por la carpeta.
- Formato permitido: **negrita**, `mono` para nombres de discos, y links a artistas así: [Nombre](bicho:artista/Nombre), solo para artistas que aparecen en los datos.
- Nada de listas, títulos ni comillas alrededor de la respuesta.)P";

// Link a un artista del índice (clic = suena lo de ese artista).
std::string artist_link(const std::string& name) {
  return "[" + md_escape(name) + "](" + artist_url(name) + ")";
}

std::string join_names(const std::vector<std::string>& v, bool links) {
  std::string s;
  for (size_t i = 0; i < v.size(); ++i) {
    s += i == 0 ? "" : i + 1 == v.size() ? " y " : ", ";
    s += links ? artist_link(v[i]) : md_escape(v[i]);
  }
  return s;
}

// La respuesta armada por el código: para listas con un LLM local (redactar le cuesta segundos
// y a veces inventa temas) y cuando el LLM falla en el paso D. Varias frases para no repetir.
std::string template_text(const Library& lib, const Plan& p, const std::string& mode, std::mt19937& rng) {
  auto pick = [&](std::initializer_list<const char*> v) {
    std::vector<const char*> a(v);
    return std::string(a[rng() % a.size()]);
  };
  auto fill = [](std::string s, const char* key, const std::string& val) {
    for (size_t at = s.find(key); at != std::string::npos; at = s.find(key, at + val.size())) s.replace(at, std::strlen(key), val);
    return s;
  };
  size_t n = p.tracks.size();
  std::string s;
  if (n == 0) {
    s = pick({"No encontré nada de eso en tu colección.", "Ni idea, no tenés nada que encaje con eso.",
              "Busqué y nada: en tu colección no hay algo así."});
  } else if (p.album >= 0) {
    const LibAlbum& al = lib.albums[p.album];
    std::string y = al.year ? " (" + std::to_string(al.year) + ")" : "";
    s = pick({"Puse **{al}** de {ar}{y}, {n}.", "Ahí va el **{al}** de {ar} entero{y}: {n}.", "Sale **{al}**{y} de {ar}, {n}."});
    s = fill(fill(fill(fill(s, "{al}", md_escape(al.album)), "{ar}", artist_link(al.artist)), "{y}", y),
             "{n}", std::to_string(n) + (n == 1 ? " tema" : " temas"));
  } else if (n == 1 && mode == "specific") {
    const LibTrack& t = lib.tracks[p.tracks[0]];
    const LibAlbum& al = lib.albums[t.album];
    std::string y = al.year ? " (" + std::to_string(al.year) + ")" : "";
    s = pick({"Ahí va **{t}** de {ar}, del disco `{al}`{y}.", "Dale: **{t}**, de {ar} (`{al}`{y}).",
              "Sale **{t}** de {ar}, del `{al}`{y}."});
    s = fill(fill(fill(fill(s, "{t}", md_escape(t.title.empty() ? t.rel_path : t.title)), "{ar}",
                       artist_link(track_artist(lib, p.tracks[0]))), "{al}", md_escape(al.album)), "{y}", y);
  } else {
    // Los artistas que más aparecen en la lista.
    std::map<std::string, int> by;
    for (int t : p.tracks) by[track_artist(lib, t)]++;
    std::vector<std::pair<int, std::string>> v;
    for (const auto& kv : by) v.push_back({-kv.second, kv.first});
    std::sort(v.begin(), v.end());
    std::vector<std::string> top;
    for (size_t i = 0; i < v.size() && i < 3; ++i) top.push_back(v[i].second);
    std::string ns = std::to_string(n);
    if (mode == "best_of" && !p.artists_found.empty()) {
      s = pick({"Te junté {n} de lo mejor de {a}.", "Ahí van {n} clásicos de {a}.", "{n} temas de {a}, de lo mejorcito que tenés."});
      s = fill(fill(s, "{n}", ns), "{a}", join_names(p.artists_found, true));
    } else if (mode == "genre" && !p.genres_used.empty()) {
      std::vector<std::string> g(p.genres_used.begin(), p.genres_used.begin() + std::min<size_t>(2, p.genres_used.size()));
      s = pick({"{n} temas de {g}: {a}{mas}.", "Ahí va un set de {g}, con {a}{mas}.", "Puse {n} de {g}: {a}{mas}."});
      s = fill(fill(fill(fill(s, "{n}", ns), "{g}", join_names(g, false)), "{a}", join_names(top, true)), "{mas}",
               v.size() > top.size() ? " y más" : "");
    } else {
      s = pick({"Armé {n} temas para eso, con {a}{mas}.", "Para eso van {n} temas: {a}{mas}.", "Te puse {n}: {a}{mas}."});
      s = fill(fill(fill(s, "{n}", ns), "{a}", join_names(top, true)), "{mas}", v.size() > top.size() ? " y compañía" : "");
    }
  }
  if (!p.tracks_missing.empty()) {
    s += " No tenés **" + md_escape(p.tracks_missing[0]) + "**";
    if (p.tracks_missing.size() > 1) s += " ni " + std::to_string(p.tracks_missing.size() - 1) + " más";
    s += ".";
  }
  if (!p.artists_missing.empty()) s += " De **" + md_escape(p.artists_missing[0]) + "** no tenés nada.";
  return s;
}

// Atajo sin LLM: "poneme terror rises de los screams of windows son" ya se encuentra con la
// búsqueda directa si se sacan las palabras de relleno. Solo vale para un tema o un disco seguros.
SearchResult direct_search(const Searcher& se, const std::string& text) {
  static const char* filler[] = {"poneme", "pone", "ponme", "pon", "pone", "pasame", "pasa", "dame", "da", "mandame",
                                 "tirame", "quiero", "queria", "escuchar", "oir", "reproduci", "reproducir", "play",
                                 "tema", "temas", "cancion", "canciones", "disco", "album", "el", "la", "los", "las",
                                 "de", "del", "un", "una", "a", "che", "porfa", "por", "favor", "algo", "me", "y"};
  std::string stripped;
  for (const std::string& w : split(norm_name(text), ' ')) {
    if (w.empty()) continue;
    bool f = false;
    for (const char* x : filler) f = f || w == x;
    if (!f) stripped += (stripped.empty() ? "" : " ") + w;
  }
  SearchResult a = se.search(text), b = stripped.empty() ? SearchResult() : se.search(stripped);
  return b.score > a.score ? b : a;
}

SearchResult quick_search(const Searcher& se, const std::string& text) {
  SearchResult r = direct_search(se, text);
  if ((r.kind == SearchResult::Track || r.kind == SearchResult::Album) && r.score >= kSureScore) return r;
  return SearchResult();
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


// --- Preguntas sobre una banda ("¿de dónde son estos?") ------------------------------------------
// Los datos los arma el código: el disco que suena (o el de la banda que se nombra), la carpeta, el
// .nfo y lo que tenés de ellos. El LLM pone lo que sabe, pero el .nfo manda.
std::string about_facts(const Library& lib, const Searcher& se, const BrainRequest& req, const Plan& p,
                        const std::vector<std::string>& similar, std::string& log) {
  int now = req.now_track >= 0 && req.now_track < (int)lib.tracks.size() ? req.now_track : -1;
  std::string now_artist = now >= 0 ? track_artist(lib, now) : "";
  // De quién se pregunta: la banda que nombra el pedido o, si no nombra ninguna, la que suena.
  std::string subject;
  bool in_collection = true;
  if (!p.artists_found.empty()) subject = p.artists_found[0];
  else if (!p.artists_missing.empty()) subject = p.artists_missing[0], in_collection = false;
  else if (now >= 0) subject = now_artist;
  if (subject.empty()) return "";
  std::string f = "Pregunta sobre: " + subject + "\n";
  if (!in_collection) {
    log += "about: " + subject + " (no está en la colección)\n";
    return f + subject + " no está en la colección del usuario.\n";
  }

  // Sus discos, del más viejo al más nuevo; aparte, los compilados donde aparece (soundtracks, VA).
  ArtistMatch m = se.find_artist(subject);
  std::vector<int> albums, comps;
  for (int t : m.tracks) {
    int al = lib.tracks[t].album;
    std::vector<int>& v = norm_name(lib.albums[al].artist) == norm_name(subject) ? albums : comps;
    if (std::find(v.begin(), v.end(), al) == v.end()) v.push_back(al);
  }
  auto by_year = [&](int a, int b) { return lib.albums[a].year < lib.albums[b].year; };
  std::sort(albums.begin(), albums.end(), by_year);
  std::sort(comps.begin(), comps.end(), by_year);
  // El disco del que se sacan los datos: el que suena si es de esta banda (y no un compilado); si no,
  // el más nuevo de ellos. El .nfo de un compilado habla del compilado, no de la banda.
  int disc = -1;
  if (now >= 0 && norm_name(now_artist) == norm_name(subject) &&
      std::find(albums.begin(), albums.end(), lib.tracks[now].album) != albums.end())
    disc = lib.tracks[now].album;
  else if (!albums.empty())
    disc = albums.back();

  if (disc >= 0) {
    const LibAlbum& al = lib.albums[disc];
    f += std::string(disc == (now >= 0 ? lib.tracks[now].album : -2) ? "Disco que suena: " : "Disco: ") + al.album +
         (al.year ? " (" + std::to_string(al.year) + ")" : "") + "\n";
    // La carpeta (el último tramo de la ruta): en la escena trae año, idioma o país y el grupo.
    std::string folder = al.rel_path;
    size_t slash = folder.find_last_of('/');
    if (slash != std::string::npos) folder = folder.substr(slash + 1);
    if (!folder.empty()) f += "Carpeta: " + folder + "\n";
    AlbumNotes notes;
    Db db;
    bool have = !req.db_path.empty() && db.open(req.db_path) && db.album_notes(al.id, notes);
    std::string tags;
    if (!al.genre.empty()) tags += "género " + al.genre;
    if (have && !notes.label.empty()) tags += (tags.empty() ? "" : ", ") + std::string("sello ") + notes.label;
    if (!tags.empty()) f += "Etiquetas del disco: " + tags + "\n";
    std::string nfo = have ? nfo_for_llm(notes.nfo) : "";
    if (!nfo.empty()) f += ".nfo de " + al.album + " (si contradice lo que sabés, manda el .nfo):\n" + nfo;
    log += "about: " + subject + ", disco " + al.album + (nfo.empty() ? " (sin .nfo)" : " (con .nfo)") + "\n";
  }

  // Lo que tenés de ellos (la cuenta ya hecha: los modelos chicos restan mal).
  bool playing_own = disc >= 0 && now >= 0 && disc == lib.tracks[now].album;
  f += "El usuario tiene " + std::to_string(albums.size()) + (albums.size() == 1 ? " disco de " : " discos de ") +
       subject;
  if (playing_own) {
    size_t more = albums.size() - 1;
    f += more == 0 ? " (el que está sonando, y ningún otro)"
                   : " (el que está sonando y " + std::to_string(more) + (more == 1 ? " más)" : " más)");
  }
  for (size_t i = 0; i < albums.size() && i < 8; ++i) {
    const LibAlbum& al = lib.albums[albums[i]];
    f += (i ? ", " : ": ") + al.album + (al.year ? " (" + std::to_string(al.year) + ")" : "");
  }
  if (albums.size() > 8) f += " y " + std::to_string(albums.size() - 8) + " más";
  f += "\n";
  if (!comps.empty()) {
    f += "Aparece en " + std::to_string(comps.size()) + (comps.size() == 1 ? " compilado" : " compilados");
    for (size_t i = 0; i < comps.size() && i < 4; ++i) {
      const LibAlbum& al = lib.albums[comps[i]];
      f += (i ? ", " : ": ") + al.album + (al.year ? " (" + std::to_string(al.year) + ")" : "");
    }
    f += " (son de varios artistas: no dicen nada de la banda)\n";
  }

  // Parecidos: los propone el LLM (paso A) y quedan solo los que tenés.
  std::vector<std::string> have_sim;
  for (const std::string& s : similar) {
    ArtistMatch a = se.find_artist(s);
    if (a.name.empty() || a.score < 0.9f || norm_name(a.name) == norm_name(subject)) continue;
    if (std::find(have_sim.begin(), have_sim.end(), a.name) == have_sim.end()) have_sim.push_back(a.name);
  }
  if (!have_sim.empty()) {
    f += "Parecidos que el usuario tiene:";
    for (size_t i = 0; i < have_sim.size() && i < 4; ++i) f += (i ? ", " : " ") + have_sim[i];
    f += "\n";
  } else if (!similar.empty()) {
    f += "El usuario no tiene bandas parecidas a esa.\n";
  }
  return f;
}
}  // namespace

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

namespace {

// ¿El pedido trae alguna palabra de orden al reproductor? ("pasá", "pausa", "el que sigue", "pará").
bool says_control(const std::string& text) {
  static const char* kWords[] = {"paus", "segui", "sigu", "proxim", "salt", "pasa", "anterior", "volve", "atras",
                                 "para", "stop", "play", "reanud", "frena", "cort", "next", "prev", "skip",
                                 "otro", "otra", "arranca", "continu", "calla", "silenci", "dale", "despaus"};
  for (const std::string& w : split(norm_name(text), ' '))
    for (const char* k : kWords)
      if (w.compare(0, std::strlen(k), k) == 0) return true;
  return false;
}

// ¿Pide música? ("dame", "poneme", "quiero escuchar"): entonces no es una pregunta sobre la banda.
bool asks_music(const std::string& text) {
  static const char* kWords[] = {"dame", "pone", "pasame", "quiero", "tirame", "mandame", "reproduc", "escuch", "toca"};
  for (const std::string& w : split(norm_name(text), ' '))
    for (const char* k : kWords)
      if (w.compare(0, std::strlen(k), k) == 0) return true;
  return false;
}

// Lo que puso el programa, para que el LLM lo cuente: cuántos temas, de quién, qué faltó.
// `songs` = false: solo cuánto tiene de cada artista (una charla, no suena nada).
std::string list_facts(const Library& lib, const Searcher& se, const Plan& p, bool songs = true) {
  auto year = [](int y) { return y ? " (" + std::to_string(y) + ")" : std::string(); };
  auto join = [](const std::vector<std::string>& v) {
    std::string s;
    for (size_t i = 0; i < v.size(); ++i) s += (i ? ", " : "") + v[i];
    return s;
  };
  std::string s;
  size_t n = p.tracks.size();
  if (!songs) {
  } else if (n == 0) {
    s += "No encontraste nada en la colección para ese pedido: no pusiste ningún tema.\n";
  } else if (p.album >= 0) {
    const LibAlbum& al = lib.albums[p.album];
    s += "Pusiste el disco " + al.album + " de " + al.artist + year(al.year) + ": " + std::to_string(n) +
         (n == 1 ? " tema" : " temas") + (al.genre.empty() ? "" : ", género " + al.genre) + ".\n";
  } else {
    s += "Pusiste " + std::to_string(n) + (n == 1 ? " tema" : " temas") + " de la colección del usuario (los tiene todos):\n";
    for (size_t i = 0; i < n && i < 10; ++i) {
      const LibAlbum& al = lib.albums[lib.tracks[p.tracks[i]].album];
      s += "- " + track_label(lib, p.tracks[i]) + " (disco " + al.album + year(al.year) + ")\n";
    }
    if (n > 10) {
      std::map<std::string, int> by;
      for (int t : p.tracks) by[track_artist(lib, t)]++;
      std::vector<std::pair<int, std::string>> v;
      for (const auto& kv : by) v.push_back({-kv.second, kv.first});
      std::sort(v.begin(), v.end());
      s += "- y " + std::to_string(n - 10) + " más. Por artista:";
      for (size_t i = 0; i < v.size() && i < 6; ++i) s += (i ? ", " : " ") + v[i].second + " " + std::to_string(-v[i].first);
      if (v.size() > 6) s += " y " + std::to_string(v.size() - 6) + " artistas más";
      s += "\n";
    }
  }
  // Un tema solo: ¿hay otras versiones (remixes, en vivo) o es el único?
  if (songs && n == 1 && p.album < 0) {
    const LibTrack& one = lib.tracks[p.tracks[0]];
    std::string key = norm_name(one.title), who = norm_name(track_artist(lib, p.tracks[0]));
    std::set<std::string> versions;
    for (size_t t = 0; t < lib.tracks.size(); ++t) {
      if ((int)t == p.tracks[0] || key.empty()) continue;
      std::string tn = norm_name(lib.tracks[t].title);
      if (tn.compare(0, key.size(), key) != 0) continue;
      bool same = tn == key && norm_name(track_artist(lib, (int)t)) == who;  // otra copia del mismo
      if (!same) versions.insert(track_label(lib, (int)t));
    }
    if (versions.empty()) {
      s += "Es el único tema con ese nombre que tiene: no hay otras versiones ni remixes.\n";
    } else {
      std::vector<std::string> v(versions.begin(), versions.end());
      if (v.size() > 5) v.resize(5);
      s += "También tiene otras versiones con ese nombre (no las pusiste): " + join(v) + "\n";
    }
  }
  if (!p.artists_found.empty()) {
    s += "Cuánto tiene de cada artista:";
    for (size_t i = 0; i < p.artists_found.size() && i < 6; ++i) {
      ArtistMatch m = se.find_artist(p.artists_found[i]);
      std::set<int> albums;
      for (int t : m.tracks) albums.insert(lib.tracks[t].album);
      s += (i ? ", " : " ") + p.artists_found[i] + " (" + std::to_string(albums.size()) +
           (albums.size() == 1 ? " disco, " : " discos, ") + std::to_string(m.tracks.size()) + " temas)";
    }
    s += "\n";
  }
  if (!p.genres_used.empty()) {
    std::vector<std::string> g(p.genres_used.begin(), p.genres_used.begin() + std::min<size_t>(4, p.genres_used.size()));
    s += "Géneros: " + join(g) + "\n";
  }
  if (!p.artists_missing.empty()) s += "No tiene nada de: " + join(p.artists_missing) + "\n";
  if (!p.tracks_missing.empty()) s += "No tiene: " + join(p.tracks_missing) + "\n";
  return s;
}

// Paso D: el LLM redacta la respuesta con lo que hizo el programa. Si falla, una frase armada.
void write_answer(LlmConfig& llm, const Library& lib, const Searcher& se, const BrainRequest& req, const Plan& p,
                  const std::string& mode, const std::vector<std::string>& similar, BrainResult& res,
                  std::mt19937& rng, const std::atomic<bool>* cancel) {
  bool is_talk = mode == "about" || mode == "chat";
  std::string facts = "Pedido: " + req.text + "\n";
  if (!req.now_playing.empty()) facts += "Ahora suena: " + req.now_playing + "\n";
  if (mode == "about") {
    facts += about_facts(lib, se, req, p, similar, res.log);
  } else if (mode == "chat") {
    facts += list_facts(lib, se, p, false);
  } else {
    facts += list_facts(lib, se, p);
  }
  if (!req.history.empty()) facts = "Conversación anterior:\n" + history_text(req.history) + "\n" + facts;
  LlmOptions od;
  od.max_tokens = 350;
  od.temperature = 0.7f;
  res.log += "D, datos:\n" + facts;
  LlmReply rd = llm_chat(llm, {{"system", kAnswerPrompt}, {"user", facts}}, od, cancel);
  add_usage(res, rd);
  res.log += "D: " + std::to_string(rd.ms) + " ms " + tok(rd) + "\n";
  if (rd.cancelled) {
    res.cancelled = true;
    return;
  }
  if (rd.ok && !trim(rd.text).empty()) {
    res.used_llm = true;
    res.answer.text = brain_clean_links(clean_answer(rd.text), se);
  } else {
    res.answer.text = is_talk ? "Ni idea, che: no me llega la respuesta del LLM." : template_text(lib, p, mode, rng);
    res.llm_error = rd.ok ? std::string(llm_kind_name(llm.kind)) + " contestó vacío" : rd.error;
  }
}

}  // namespace

BrainResult brain_answer(LlmConfig& llm, const Library& lib, const Searcher& se, const BrainRequest& req,
                         const std::atomic<bool>* cancel) {
  BrainResult res;
  std::mt19937 rng((unsigned)std::time(nullptr) ^ (unsigned)req.text.size());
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
  // Un tema o un disco que la búsqueda directa ya encuentra seguro: sin el paso A, y el LLM solo
  // redacta la respuesta.
  SearchResult q = quick_search(se, req.text);
  if (q.kind != SearchResult::None) {
    Plan p;
    p.tracks = q.tracks;
    if (q.kind == SearchResult::Album) p.album = q.album;
    res.mode = "specific";
    res.log += "atajo: búsqueda directa (puntaje " + std::to_string(q.score).substr(0, 4) + ")\n";
    dj_fill(lib, p.tracks, res.answer);
    write_answer(llm, lib, se, req, p, "specific", {}, res, rng, cancel);
    return res;
  }

  // --- A ---
  std::string ctx = collection_summary(lib, se);
  std::string user = ctx;
  if (!req.now_playing.empty()) user += "Ahora suena: " + req.now_playing + "\n";
  if (!req.history.empty()) user += "Conversación anterior:\n" + history_text(req.history);
  user += "\nPedido: " + req.text;
  LlmOptions oa;
  oa.json = true;
  oa.max_tokens = 700;
  oa.temperature = 0.2f;
  LlmReply ra = llm_chat(llm, {{"system", kIntentPrompt}, {"user", user}}, oa, cancel);
  add_usage(res, ra);
  res.log += "modelo: " + llm.model + "\nA: " + std::to_string(ra.ms) + " ms " + tok(ra) + "\n";
  if (ra.cancelled) {
    res.cancelled = true;
    return res;
  }
  Json in;
  if (!ra.ok) {
    direct(ra.error);
    return res;
  }
  res.log += ra.text + "\n";
  if (!Json::parse_loose(ra.text, in)) {
    direct(std::string(llm_kind_name(llm.kind)) + " no devolvió un JSON que se entienda");
    return res;
  }
  res.used_llm = true;
  std::string mode = lower_ascii(trim(in["mode"].str()));
  res.mode = mode;

  // --- Control del reproductor ---
  // Los modelos chicos a veces toman "tengo más que ese" por "siguiente": una orden tiene que traer
  // alguna palabra de orden. Si no, es una charla.
  if (mode == "control" && !says_control(req.text)) {
    res.log += "control sin palabra de orden: charla\n";
    mode = res.mode = "chat";
  }
  // Y "dame algo de metallica" como pregunta sobre la banda: si pide música, es lo mejor de esa banda.
  if (mode == "about" && asks_music(req.text) && !str_list(in["artists"]).empty()) {
    res.log += "about con pedido de música: best_of\n";
    mode = res.mode = "best_of";
  }
  if (mode == "control") {
    std::string c = lower_ascii(in["control"].str());
    res.has_control = true;
    if (c.find("paus") != std::string::npos) res.control = PlayerCmd::Pause;
    else if (c.find("sig") != std::string::npos || c.find("next") != std::string::npos) res.control = PlayerCmd::Next;
    else if (c.find("ant") != std::string::npos || c.find("prev") != std::string::npos) res.control = PlayerCmd::Prev;
    else if (c.find("par") != std::string::npos || c.find("stop") != std::string::npos) res.control = PlayerCmd::Stop;
    else res.control = PlayerCmd::Play;
    const char* txt[] = {"Dale.", "Pausa.", "Listo, parado.", "Va el que sigue.", "Va el anterior."};
    res.answer.text = txt[(int)res.control];
    return res;
  }

  // --- B ---
  Plan p;
  int count = in["count"].integer(kDefaultCount);
  if (count <= 0) count = kDefaultCount;
  count = std::min(count, kMaxCount);
  std::set<int> used;
  std::set<std::string> seen;  // el mismo tema en dos carpetas (flac y mp3, copias) suena una vez
  auto add = [&](int t) {
    if (!used.insert(t).second) return false;
    const LibTrack& tr = lib.tracks[t];
    std::string key = tr.title.empty() ? tr.rel_path : norm_name(track_artist(lib, t)) + "|" + norm_name(tr.title);
    if (!seen.insert(key).second) return false;
    p.tracks.push_back(t);
    return true;
  };

  std::vector<ArtistMatch> artists;
  for (const std::string& a : str_list(in["artists"])) {
    ArtistMatch m = se.find_artist(a);
    if (m.name.empty()) p.artists_missing.push_back(a);
    else if (std::find(p.artists_found.begin(), p.artists_found.end(), m.name) == p.artists_found.end()) {
      p.artists_found.push_back(m.name);
      artists.push_back(m);
    }
  }
  // Temas y discos concretos ("track" / "album", o en plural con listas).
  auto objects = [&](const char* one, const char* many) {
    std::vector<Json> out;
    if (in[one].is_object()) out.push_back(in[one]);
    for (size_t i = 0; i < in[many].size(); ++i)
      if (in[many][i].is_object()) out.push_back(in[many][i]);
    return out;
  };
  std::vector<Json> jt = objects("track", "tracks");
  for (size_t i = 0; i < jt.size(); ++i) {
    std::string a = trim(jt[i]["artist"].str()), t = trim(jt[i]["title"].str());
    if (t.empty()) continue;
    SearchResult r = se.search(a + " " + t);
    bool ok = r.kind == SearchResult::Track && r.score >= 0.75f;
    // Que sea del artista pedido (si el artista está): "Confined" de otro no vale.
    if (ok && !a.empty()) {
      ArtistMatch am = se.find_artist(a);
      if (!am.name.empty() && norm_name(am.name) != norm_name(r.artist)) ok = false;
    }
    if (ok) add(r.track);
    else p.tracks_missing.push_back(t + (a.empty() ? "" : " (" + a + ")"));
  }
  // Discos.
  std::vector<Json> jal = objects("album", "albums");
  for (size_t i = 0; i < jal.size(); ++i) {
    std::string a = trim(jal[i]["artist"].str()), al = trim(jal[i]["album"].str());
    if (al.empty()) continue;
    SearchResult r = se.search(a + " " + al);
    if (r.kind == SearchResult::Album && r.score >= 0.7f) {
      for (int t : r.tracks) add(t);
      if (p.album < 0) p.album = r.album;
      p.albums_found.push_back(lib.albums[r.album].album + " (" + lib.albums[r.album].artist + ")");
    } else {
      p.tracks_missing.push_back("el disco " + al + (a.empty() ? "" : " (" + a + ")"));
    }
  }

  if (mode == "specific") {
    if (p.tracks.empty()) {
      // El LLM no lo ubicó: el pedido tal cual en la búsqueda directa.
      SearchResult r = direct_search(se, req.text);
      if (r.kind == SearchResult::Album) p.album = r.album;
      for (int t : r.tracks) add(t);
      // Lo encontró el pedido tal cual: lo que el LLM creyó que faltaba era esto mismo ("surburban
      // train" como artista).
      if (!p.tracks.empty()) {
        p.tracks_missing.clear();
        p.artists_missing.clear();
      }
    }
  } else if (mode == "best_of") {
    // Lo que tenés de esos artistas. Si es más de lo pedido, el LLM elige los más conocidos
    // de tus títulos (paso C): así no inventa temas que no existen.
    p.tracks_missing.clear();
    size_t want = (size_t)std::min(count, 30);
    std::vector<int> pool;
    for (const ArtistMatch& m : artists)
      for (int t : m.tracks)
        if (!used.count(t)) pool.push_back(t);
    if (pool.size() + p.tracks.size() <= want) {
      for (int t : pool) add(t);
    } else {
      // Un título por tema (las copias del mismo tema en otros discos no cuentan dos veces).
      std::vector<int> uniq;
      std::set<std::string> titles;
      for (int t : diverse_pick(lib, pool, pool.size(), rng, 1000))
        if (titles.insert(norm_name(lib.tracks[t].title)).second) uniq.push_back(t);
      if (uniq.size() > kMaxPickList) uniq.resize(kMaxPickList);
      std::vector<std::string> items;
      for (int t : uniq) items.push_back(track_label(lib, t) + " [" + lib.albums[lib.tracks[t].album].album + "]");
      bool failed = false;
      std::vector<int> pick = llm_pick(llm, "los temas más conocidos y mejores de esos artistas (" + req.text + ")",
                                       items, want, "temas", cancel, res, &failed);
      if (cancel && cancel->load()) {
        res.cancelled = true;
        return res;
      }
      for (int k : pick) add(uniq[k]);
      if (p.tracks.size() < std::min<size_t>(want, 5))
        for (int t : uniq) {
          if (p.tracks.size() >= want) break;
          add(t);
        }
    }
  } else if (mode == "genre" || mode == "mood") {
    std::vector<std::string> genres = str_list(in["genres"]);
    std::vector<std::string> gnorm;
    for (const std::string& g : genres) gnorm.push_back(norm_genre(g));
    std::vector<int> pool;
    std::set<int> in_pool;
    for (size_t al = 0; al < lib.albums.size(); ++al) {
      std::string tag = norm_genre(lib.albums[al].genre);
      bool hit = false;
      for (size_t k = 0; k < gnorm.size(); ++k)
        if (genre_match(tag, gnorm[k])) {
          hit = true;
          if (std::find(p.genres_used.begin(), p.genres_used.end(), lib.albums[al].genre) == p.genres_used.end())
            p.genres_used.push_back(lib.albums[al].genre);
        }
      if (hit)
        for (int t : lib.albums[al].tracks)
          if (in_pool.insert(t).second) pool.push_back(t);
    }
    std::vector<std::string> sim = str_list(in["similar"]);
    for (const ArtistMatch& m : artists)
      for (int t : m.tracks)
        if (in_pool.insert(t).second) pool.push_back(t);
    for (const std::string& s : sim) {
      ArtistMatch m = se.find_artist(s);
      if (m.name.empty()) continue;
      if (std::find(p.artists_found.begin(), p.artists_found.end(), m.name) == p.artists_found.end())
        p.artists_found.push_back(m.name);
      for (int t : m.tracks)
        if (in_pool.insert(t).second) pool.push_back(t);
    }
    for (int t : p.tracks) in_pool.insert(t);
    res.log += "B: " + std::to_string(pool.size()) + " candidatos\n";

    bool failed = false;
    if (pool.empty()) {
      // Nada por género ni por artista: el LLM elige discos de una muestra de la colección.
      std::vector<int> albums(lib.albums.size());
      for (size_t i = 0; i < albums.size(); ++i) albums[i] = (int)i;
      std::shuffle(albums.begin(), albums.end(), rng);
      if (albums.size() > kMaxPickList) albums.resize(kMaxPickList);
      std::vector<std::string> items;
      for (int al : albums) {
        const LibAlbum& a = lib.albums[al];
        items.push_back(a.artist + kDash + a.album + " (" + (a.genre.empty() ? "?" : a.genre) +
                        (a.year ? ", " + std::to_string(a.year) : "") + ")");
      }
      std::vector<int> pick = llm_pick(llm, req.text, items, 8, "discos", cancel, res, &failed);
      if (cancel && cancel->load()) {
        res.cancelled = true;
        return res;
      }
      for (int k : pick)
        for (int t : lib.albums[albums[k]].tracks) pool.push_back(t);
    } else if (mode == "mood" && pool.size() > (size_t)count) {
      // Un ánimo sobre muchos candidatos: el LLM elige por título de una muestra.
      std::vector<int> sample = diverse_pick(lib, pool, kMaxPickList, rng, 3);
      std::vector<std::string> items;
      for (int t : sample) items.push_back(track_label(lib, t) + " [" + lib.albums[lib.tracks[t].album].genre + "]");
      std::vector<int> pick = llm_pick(llm, req.text, items, (size_t)count, "temas", cancel, res, &failed);
      if (cancel && cancel->load()) {
        res.cancelled = true;
        return res;
      }
      if (!pick.empty()) {
        pool.clear();
        for (int k : pick) pool.push_back(sample[k]);
        for (int t : pool) add(t);
      }
    }
    if ((int)p.tracks.size() < count) {
      std::vector<int> rest;
      for (int t : pool)
        if (!used.count(t)) rest.push_back(t);
      for (int t : diverse_pick(lib, rest, rest.size(), rng)) {
        if ((int)p.tracks.size() >= count) break;
        add(t);
      }
    }
  }
  if ((int)p.tracks.size() > count && mode != "specific") p.tracks.resize((size_t)count);
  res.log += "B: " + std::to_string(p.tracks.size()) + " temas\n";

  // Pidió música y no salió nada con lo del LLM: la búsqueda directa, por las dudas.
  if (p.tracks.empty() && mode != "about" && mode != "chat") {
    SearchResult r = se.search(req.text);
    if (r.kind != SearchResult::None) {
      for (int t : r.tracks) add(t);
      if (r.kind == SearchResult::Album) {
        p.album = r.album;
        p.albums_found.push_back(lib.albums[r.album].album + " (" + r.artist + ")");
      }
      else if (!r.artist.empty() && p.artists_found.empty()) p.artists_found.push_back(r.artist);
    }
  }
  dj_fill(lib, p.tracks, res.answer);

  // --- D ---
  write_answer(llm, lib, se, req, p, mode, str_list(in["similar"]), res, rng, cancel);
  return res;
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
