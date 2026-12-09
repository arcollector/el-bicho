#include "llm/tagger.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <set>

#include "core/json.h"
#include "core/strutil.h"
#include "llm/brain.h"
#include "net/https.h"
#include "scan/db.h"

namespace {

// Una sola consulta SPARQL trae los candidatos de muchas bandas, con sus géneros, país, lugar y año
// ya con nombre: ~40 pedidos para 2000 bandas (antes eran 1 o más por banda).
const char* kSparqlUrl = "https://query.wikidata.org/sparql";
const size_t kWdBatch = 50;    // bandas por consulta
const int kWdGapMs = 1000;     // entre consultas, como mucho una por segundo
const int kWdGapMaxMs = 8000;  // después de cada 429 la pausa se duplica, hasta esto
const int kWdTries = 6;        // con 429: espera lo que pide Retry-After (o 30 s, 60 s, ...) antes de rendirse
const size_t kNfoBytes = 500;

double clock_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string url_encode(const std::string& s) {
  static const char* hex = "0123456789ABCDEF";
  std::string out;
  for (unsigned char c : s) {
    if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
    else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 15];
    }
  }
  return out;
}

std::string join(const std::vector<std::string>& v, const char* sep) {
  std::string out;
  for (const std::string& s : v) out += (out.empty() ? "" : sep) + s;
  return out;
}

// La pausa y la hora del último pedido son de todo el programa: una pasada nueva (la de solo
// Wikidata y la que sigue con el LLM) no arranca de cero.
std::atomic<int> g_wd_gap{kWdGapMs};
std::atomic<long long> g_wd_last{0};

// Un pedido a Wikidata, respetando la pausa entre pedidos y esperando si dice que está ocupado.
struct WdClient {
  const std::atomic<bool>* cancel = nullptr;
  std::function<void(const std::string&)> on_wait;  // avisa que Wikidata pidió esperar
  bool down = false;    // no hay internet (o Wikidata no contesta): no se insiste en esta pasada
  std::string error;
  int requests = 0;

  bool wait(int ms) {
    double until = clock_ms() + ms;
    while (clock_ms() < until) {
      if (cancel && *cancel) return false;
      sleep_ms(50);
    }
    return true;
  }

  // POST con `body` (application/x-www-form-urlencoded).
  bool post(const std::string& url, const std::string& body, std::string& out) {
    if (down) return false;
    for (int t = 0; t < kWdTries; ++t) {
      double gap = g_wd_gap - (clock_ms() - (double)g_wd_last);
      if (gap > 0 && !wait((int)gap)) return false;
      g_wd_last = (long long)clock_ms();
      HttpOptions o;
      o.max_body = 16u << 20;
      o.timeout_ms = 60000;
      o.cancel = cancel;
      HttpsResult r = http_request("POST", url, {"Content-Type: application/x-www-form-urlencoded"}, body, o);
      ++requests;
      if (r.cancelled) return false;
      if (r.ok && r.status == 200) {
        out = std::move(r.body);
        return true;
      } else if (r.ok && (r.status == 429 || r.status == 503)) {
        error = "Wikidata est\xC3\xA1 ocupado (HTTP " + std::to_string(r.status) + ")";
        // Más despacio desde ahora, y esperar lo que pide (al menos 30 s, más cada vez).
        g_wd_gap = std::min(kWdGapMaxMs, g_wd_gap * 2);
        int secs = std::max(r.retry_after, 30 * (t + 1));
        if (on_wait) on_wait("Wikidata pidi\xC3\xB3 esperar: sigo en " + std::to_string(secs) + " s");
        if (!wait(std::min(secs, 600) * 1000)) return false;
        continue;
      } else {
        error = r.ok ? "Wikidata contest\xC3\xB3 HTTP " + std::to_string(r.status) : r.error;
      }
      if (!r.ok) break;  // sin conexión: no tiene sentido reintentar enseguida
    }
    down = true;
    return false;
  }
};

// Para las que Wikidata no encontró por el nombre de la carpeta o del tag.
const char* kAliasSystem = R"P(You get artist names as they appear in a user's music folders and file tags. None of them was found on Wikidata with that exact name.

For each one, give the exact name or names to search on Wikidata, as the artist's Wikipedia/Wikidata label is written:
- a collaboration or split ("X & Y", "X feat. Y", "X vs. Y", "X and Y", "X, Y"): each artist on its own.
- wrong capitalization, spacing or a known misspelling: the right name.
- a folder name with extra text (years, "discography", label, format): just the artist.

Answer only with JSON: {"names":[{"n":1,"search":["Armin van Buuren","Human Resource"]}]}, with the same n. Use "search":[] when the name is already right, it's not an artist, or you don't know the artist. Never invent artists.)P";

const char* kTagSystem = R"P(You label the bands in a user's music collection.

For each band you get the user's albums by it (title, year, genre tag, label), maybe the .nfo text that came with the files, and maybe Wikidata entries found by its name. Several entries can be different artists that share the name: use the one that matches the albums, or none.

Answer only with JSON: {"bands":[{"n":1,"genres":["grindcore"],"country":"Sweden","notes":"..."}]}, one entry per band, with the same n.
- genres: 1 to 3 specific music genres, lowercase English, like "grindcore", "deathcore", "post-punk", "synth-pop". [] if you don't know.
- country: where the band is from, the country name in English. "" if you don't know.
- notes: one short sentence in English with facts about the band (city, years, style), only from the data or what you are sure of. "" if nothing.
- Trust, in this order: the Wikidata entry that matches the albums, the .nfo, the genre tags, and then what you know for sure. Never guess: for a band you don't know and the data doesn't explain, use [] and "".)P";

}  // namespace

// --- Wikidata ---------------------------------------------------------------------------------

namespace {

// Un literal de SPARQL entre comillas.
std::string sparql_str(const std::string& v) {
  std::string out = "\"";
  for (char c : v) {
    if (c == '"' || c == '\\') out += '\\';
    if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    out += c;
  }
  return out + "\"";
}

// "the haunted" → "The Haunted" (solo ASCII: para carpetas escritas en minúsculas).
std::string title_case(const std::string& v) {
  std::string out = v;
  bool start = true;
  for (char& c : out) {
    unsigned char u = (unsigned char)c;
    if (u < 0x80 && std::isalpha(u)) {
      if (start) c = (char)std::toupper(u);
      start = false;
    } else {
      start = u == ' ' || u == '-' || u == '(' || u == '/';
    }
  }
  return out;
}

// "http://www.wikidata.org/entity/Q123" → "Q123".
std::string entity_id(const Json& b, const char* var) {
  std::string v = b[var]["value"].str();
  size_t slash = v.rfind('/');
  return slash == std::string::npos ? v : v.substr(slash + 1);
}

void add_unique(std::vector<std::string>& v, const std::string& id) {
  if (!id.empty() && v.size() < 6 && std::find(v.begin(), v.end(), id) == v.end()) v.push_back(id);
}

}  // namespace

std::string wd_sparql(const std::vector<std::string>& names) {
  // Cada nombre (tal cual y en Title Case) como etiqueta o alias en inglés, castellano o "mul" (los
  // nombres propios), y solo cosas con id de artista de MusicBrainz o de Discogs: bandas y músicos,
  // no temas ni ciudades con el mismo nombre. ?q es el número del nombre en la lista.
  std::string values;
  for (size_t i = 0; i < names.size(); ++i) {
    std::vector<std::string> forms = {trim(names[i])};
    std::string tc = title_case(forms[0]);
    if (tc != forms[0]) forms.push_back(tc);
    for (const std::string& f : forms) {
      if (f.empty()) continue;
      for (const char* lang : {"en", "es", "mul"})
        values += "(" + std::to_string(i) + " " + sparql_str(f) + "@" + lang + ")";
    }
  }
  return "SELECT ?q ?item ?itemLabel ?itemDescription ?g ?gLabel ?c ?cLabel ?p ?pLabel ?d WHERE {\n"
         "VALUES (?q ?l) {" + values + "}\n"
         "?item rdfs:label|skos:altLabel ?l .\n"
         "FILTER EXISTS { ?item wdt:P434|wdt:P1953 [] }\n"
         "OPTIONAL { ?item wdt:P136 ?g }\n"
         "OPTIONAL { ?item wdt:P495 ?c }\n"
         "OPTIONAL { ?item wdt:P27 ?c }\n"
         "OPTIONAL { ?item wdt:P740 ?p }\n"
         "OPTIONAL { ?item wdt:P571|wdt:P2031|wdt:P569 ?d }\n"
         "SERVICE wikibase:label { bd:serviceParam wikibase:language \"en,es,mul\". }\n"
         "} LIMIT 20000";
}

bool wd_parse_sparql(const std::string& json, std::map<int, std::vector<WdEntity>>& by_q,
                     std::map<std::string, std::string>& names) {
  Json j;
  if (!Json::parse(json, j) || !j["results"]["bindings"].is_array()) return false;
  const Json& rows = j["results"]["bindings"];
  for (size_t r = 0; r < rows.size(); ++r) {
    const Json& b = rows[r];
    int q = std::atoi(b["q"]["value"].str().c_str());
    std::string id = entity_id(b, "item");
    if (id.empty()) continue;
    std::vector<WdEntity>& list = by_q[q];
    WdEntity* e = nullptr;
    for (WdEntity& x : list)
      if (x.id == id) e = &x;
    if (!e) {
      if (list.size() >= 5) continue;  // con 5 candidatos por nombre alcanza
      list.push_back(WdEntity());
      e = &list.back();
      e->id = id;
      e->label = b["itemLabel"]["value"].str();
      e->description = b["itemDescription"]["value"].str();
    }
    // Cada fila trae un género, un país, un lugar y una fecha: se juntan.
    struct Ref { const char* var; const char* label; std::vector<std::string>* ids; };
    const Ref refs[] = {{"g", "gLabel", &e->genre_ids}, {"c", "cLabel", &e->country_ids}, {"p", "pLabel", &e->place_ids}};
    for (const Ref& ref : refs) {
      if (!b[ref.var].is_object()) continue;
      std::string rid = entity_id(b, ref.var);
      add_unique(*ref.ids, rid);
      std::string name = b[ref.label]["value"].str();
      if (!rid.empty() && !name.empty() && name != rid) names[rid] = name;
    }
    std::string d = b["d"]["value"].str();  // "1992-01-01T00:00:00Z"
    if (e->since.empty() && d.size() >= 4 && std::isdigit((unsigned char)d[0])) e->since = d.substr(0, 4);
  }
  return true;
}

std::string wd_line(const WdEntity& e, const std::map<std::string, std::string>& names) {
  auto named = [&](const std::vector<std::string>& ids) {
    std::vector<std::string> v;
    for (const std::string& id : ids) {
      auto it = names.find(id);
      if (it != names.end() && !it->second.empty()) v.push_back(it->second);
    }
    return join(v, ", ");
  };
  std::string out = e.id + " " + e.label;
  if (!e.description.empty()) out += ": " + e.description;
  std::string g = named(e.genre_ids), c = named(e.country_ids), p = named(e.place_ids);
  if (!g.empty()) out += " \xC2\xB7 genres: " + g;
  if (!c.empty()) out += " \xC2\xB7 country: " + c;
  if (!p.empty()) out += " \xC2\xB7 formed in: " + p;
  if (!e.since.empty()) out += " \xC2\xB7 since " + e.since;
  return out;
}

// --- El LLM -------------------------------------------------------------------------------------

std::string tag_prompt(const std::vector<TagInput>& batch) {
  std::string out;
  for (size_t i = 0; i < batch.size(); ++i) {
    const TagInput& b = batch[i];
    out += std::to_string(i + 1) + ". " + b.name + "\n";
    out += "   albums: " + join(b.albums, "; ") + "\n";
    if (!b.nfo.empty()) {
      std::string nfo = b.nfo;
      for (char& c : nfo)
        if (c == '\n') c = ' ';
      out += "   .nfo: " + nfo + "\n";
    }
    if (!b.wd.empty()) {
      out += "   wikidata:\n";
      for (const std::string& l : split(b.wd, '\n'))
        if (!trim(l).empty()) out += "   - " + l + "\n";
    } else {
      out += "   wikidata: nothing found\n";
    }
  }
  return out;
}

std::vector<TagOutput> tag_parse(const std::string& reply, size_t n) {
  std::vector<TagOutput> out(n);
  Json j;
  if (!Json::parse_loose(reply, j)) return out;
  const Json& list = j["bands"].is_array() ? j["bands"] : j;
  for (size_t i = 0; i < list.size(); ++i) {
    const Json& b = list[i];
    int k = b["n"].integer(0);
    if (k < 1 || (size_t)k > n) continue;
    TagOutput& t = out[k - 1];
    t.ok = true;
    std::vector<std::string> g;
    const Json& gs = b["genres"];
    if (gs.is_array()) {
      for (size_t x = 0; x < gs.size() && g.size() < 3; ++x) {
        std::string s = trim(lower_ascii(gs[x].str()));
        if (!s.empty() && s != "unknown") g.push_back(s);
      }
    } else if (gs.is_string()) {
      for (const std::string& s : split(gs.str(), ','))
        if (!trim(s).empty() && g.size() < 3) g.push_back(trim(lower_ascii(s)));
    }
    t.genres = join(g, "; ");
    t.country = trim(b["country"].str());
    if (iequals_ascii(t.country, "unknown")) t.country.clear();
    t.notes = trim(b["notes"].str());
  }
  return out;
}

std::string alias_prompt(const std::vector<std::string>& names) {
  std::string out;
  for (size_t i = 0; i < names.size(); ++i) out += std::to_string(i + 1) + ". " + names[i] + "\n";
  return out;
}

std::vector<std::vector<std::string>> alias_parse(const std::string& reply, size_t n) {
  std::vector<std::vector<std::string>> out(n);
  Json j;
  if (!Json::parse_loose(reply, j)) return out;
  const Json& list = j["names"].is_array() ? j["names"] : j;
  for (size_t i = 0; i < list.size(); ++i) {
    const Json& b = list[i];
    int k = b["n"].integer(0);
    if (k < 1 || (size_t)k > n) continue;
    const Json& s = b["search"];
    for (size_t x = 0; s.is_array() && x < s.size() && out[k - 1].size() < 4; ++x) {
      std::string v = trim(s[x].str());
      if (!v.empty() && std::find(out[k - 1].begin(), out[k - 1].end(), v) == out[k - 1].end()) out[k - 1].push_back(v);
    }
  }
  return out;
}

// --- El etiquetado ------------------------------------------------------------------------------

TagStatus tag_artists(const std::string& db_path, const TagOptions& o, const std::atomic<bool>* cancel,
                      const std::function<void(const TagStatus&)>& progress) {
  TagStatus st;
  st.phase = TagStatus::Running;
  auto cancelled = [&] { return cancel && *cancel; };
  auto log = [&](const std::string& s) {
    st.log.push_back(s);
    if (st.log.size() > 400) st.log.erase(st.log.begin());
  };
  auto report = [&] {
    if (progress) progress(st);
  };
  Db db;
  std::string err;
  if (!db.open(db_path, &err)) {
    st.phase = TagStatus::Failed;
    st.error = "no pude abrir el \xC3\xADndice: " + err;
    return st;
  }
  // El escáner puede estar escribiendo en el índice a la vez: si está ocupado se reintenta, para no
  // perder lo que se trajo de Wikidata o lo que decidió el LLM.
  auto save = [&](const std::function<bool()>& write) {
    for (int k = 0; k < 120; ++k) {
      if (write()) return true;
      if (cancelled()) return false;
      sleep_ms(500);
    }
    log("no pude guardar en el \xC3\xADndice: " + db.error());
    return false;
  };
  // Para que el avance cuente todas las bandas, no solo las que faltan.
  int all = 0, tagged_before = 0;
  db.tag_counts(all, tagged_before);
  WdClient wd;
  wd.cancel = cancel;
  wd.on_wait = [&](const std::string& m) {
    st.current = m;
    log(m);
    report();
  };
  size_t step = (size_t)std::max(1, o.batch);
  auto fail_wd = [&] {
    // Sin Wikidata no se etiqueta: lo que falta queda para la próxima (al abrir o al escanear).
    st.phase = TagStatus::Failed;
    st.error = "sin Wikidata (" + wd.error + "): queda para la pr\xC3\xB3xima";
    log(st.error);
    report();
    return st;
  };

  bool use_alias = o.llm.kind != LlmKind::None;  // el LLM corrige los nombres que no se encuentran
  // Busca en Wikidata, en una sola consulta, las bandas `which` de `todo` que no se buscaron todavía
  // y lo guarda en el índice. Deja los candidatos en `found` y los nombres de géneros y países en
  // `names`. false: Wikidata no contesta. Si se cortó, vuelve sin guardar nada.
  auto lookup = [&](std::vector<ArtistToTag>& todo, const std::vector<size_t>& which,
                    std::map<size_t, std::vector<WdEntity>>& found, std::map<std::string, std::string>& names) {
    std::vector<size_t> ask;
    std::vector<std::string> qnames;
    for (size_t i : which)
      if (!todo[i].wd_done) {
        ask.push_back(i);
        qnames.push_back(todo[i].name);
      }
    if (ask.empty()) return true;
    st.current = qnames.front() + (qnames.size() > 1 ? " \xE2\x80\xA6 " + qnames.back() : "");
    report();
    std::string body;
    if (!wd.post(kSparqlUrl, "format=json&query=" + url_encode(wd_sparql(qnames)), body)) return cancelled();
    std::map<int, std::vector<WdEntity>> by_q;
    if (!wd_parse_sparql(body, by_q, names)) {
      wd.error = "Wikidata contest\xC3\xB3 algo que no entiendo";
      wd.down = true;
      return false;
    }
    if (cancelled()) return true;

    // Las que no aparecieron: el LLM dice cómo se llaman de verdad (colaboraciones separadas,
    // mayúsculas, carpetas con texto de más) y se buscan todas juntas en una segunda consulta.
    std::vector<size_t> miss;  // posiciones en `ask`
    for (size_t k = 0; k < ask.size(); ++k)
      if (by_q[(int)k].empty()) miss.push_back(k);
    if (use_alias && !miss.empty()) {
      while (o.hold && *o.hold && !cancelled()) sleep_ms(200);
      if (cancelled()) return true;
      std::vector<std::string> mnames;
      for (size_t k : miss) mnames.push_back(qnames[k]);
      st.current = "el llm revisa " + std::to_string(miss.size()) + " nombres que Wikidata no encontr\xC3\xB3";
      report();
      LlmOptions lo;
      lo.json = true;
      lo.max_tokens = 4000;
      lo.temperature = 0.0f;
      LlmConfig cfg = o.llm;
      LlmReply r = llm_chat(cfg, {{"system", kAliasSystem}, {"user", alias_prompt(mnames)}}, lo, cancel);
      if (r.cancelled) return true;
      if (!r.ok) {
        use_alias = false;  // sin LLM, lo que no se encontró queda así (no se traba la búsqueda)
        log("el LLM no contest\xC3\xB3 por los nombres: " + r.error);
      } else {
        std::vector<std::vector<std::string>> al = alias_parse(r.text, mnames.size());
        std::vector<std::string> flat;  // los nombres a buscar
        std::vector<size_t> owner;      // de qué banda (posición en `ask`) es cada uno
        for (size_t m = 0; m < miss.size(); ++m) {
          for (const std::string& s : al[m]) {
            if (s == mnames[m]) continue;  // ya se buscó así
            flat.push_back(s);
            owner.push_back(miss[m]);
          }
          if (!al[m].empty()) log(mnames[m] + " \xE2\x86\x92 " + join(al[m], " / "));
        }
        if (!flat.empty()) {
          std::string body2;
          if (!wd.post(kSparqlUrl, "format=json&query=" + url_encode(wd_sparql(flat)), body2)) return cancelled();
          std::map<int, std::vector<WdEntity>> by_f;
          if (wd_parse_sparql(body2, by_f, names))
            for (size_t f = 0; f < flat.size(); ++f)
              for (const WdEntity& e : by_f[(int)f]) {
                std::vector<WdEntity>& dst = by_q[(int)owner[f]];
                bool dup = false;
                for (const WdEntity& x : dst) dup = dup || x.id == e.id;
                if (!dup && dst.size() < 6) dst.push_back(e);
              }
        }
      }
      if (cancelled()) return true;
    }
    for (size_t k = 0; k < ask.size(); ++k) {
      ArtistToTag& a = todo[ask[k]];
      std::vector<WdEntity>& cands = by_q[(int)k];
      std::vector<std::string> lines, ids;
      for (const WdEntity& c : cands) {
        lines.push_back(wd_line(c, names));
        ids.push_back(c.id);
      }
      log(a.name + ": Wikidata " + (ids.empty() ? std::string("nada") : join(ids, " ")));
      a.wd = join(lines, "\n");
      a.wd_done = true;
      save([&] { return db.set_artist_wd(a.id, a.wd); });
      if (!a.wd.empty()) ++st.wd_found;
      found[ask[k]] = cands;
    }
    return true;
  };

  // Mientras se escanea: solo Wikidata, para las bandas que el escáner va agregando. El LLM las
  // etiqueta después, todas juntas, cuando se sabe qué discos tiene cada una.
  if (o.wd_only) {
    st.wd_only = true;
    while (!cancelled()) {
      std::vector<ArtistToTag> todo = db.artists_to_tag(false);
      std::vector<size_t> which;
      int searched = 0;
      for (size_t i = 0; i < todo.size(); ++i) {
        if (todo[i].wd_done) ++searched;
        else if (which.size() < kWdBatch) which.push_back(i);
      }
      // De todas las bandas (el escáner va agregando): las ya etiquetadas más las ya buscadas.
      db.tag_counts(all, tagged_before);
      int base = std::max(0, all - (int)todo.size());
      st.total = all;
      st.done = base + searched;
      if (which.empty()) {
        if (!o.follow || !*o.follow) break;
        st.current.clear();
        report();
        for (int k = 0; k < 10 && *o.follow && !cancelled(); ++k) sleep_ms(100);
        continue;
      }
      std::map<size_t, std::vector<WdEntity>> found;
      std::map<std::string, std::string> names;
      if (!lookup(todo, which, found, names)) return fail_wd();
      if (cancelled()) break;
      st.done = base + searched + (int)which.size();
      report();
    }
    st.current.clear();
    st.phase = cancelled() ? TagStatus::Cancelled : TagStatus::Done;
    report();
    return st;
  }

  std::vector<ArtistToTag> todo = db.artists_to_tag();
  // De todas las bandas: las que ya estaban etiquetadas cuentan como hechas.
  int base = std::max(0, all - (int)todo.size());
  st.total = base + (int)todo.size();
  st.done = base;
  report();
  bool use_llm = o.llm.kind != LlmKind::None;

  // 1. Wikidata, para las que no se buscaron todavía: de a kWdBatch por consulta.
  std::map<size_t, std::vector<WdEntity>> found;  // banda → candidatos (los de esta pasada)
  std::map<std::string, std::string> names;
  {
    std::vector<size_t> which;
    for (size_t i = 0; i <= todo.size() && !cancelled(); ++i) {
      if (i < todo.size() && !todo[i].wd_done) which.push_back(i);
      if (which.size() == kWdBatch || (i == todo.size() && !which.empty())) {
        if (!lookup(todo, which, found, names)) return fail_wd();
        which.clear();
      }
    }
  }

  for (size_t from = 0; from < todo.size(); from += step) {
    if (cancelled()) break;
    size_t to = std::min(todo.size(), from + step);

    // 2. El LLM decide, en una tanda.
    if (use_llm) {
      while (o.hold && *o.hold && !cancelled()) sleep_ms(200);
      if (cancelled()) break;
      std::vector<TagInput> in;
      for (size_t i = from; i < to; ++i) {
        const ArtistToTag& a = todo[i];
        in.push_back({a.name, a.albums, a.nfo.empty() ? "" : nfo_for_llm(a.nfo, kNfoBytes), a.wd});
      }
      st.current = todo[from].name + (to - from > 1 ? " \xE2\x80\xA6 " + todo[to - 1].name : "");
      report();
      std::vector<LlmMsg> msgs = {{"system", kTagSystem}, {"user", tag_prompt(in)}};
      LlmOptions lo;
      lo.json = true;
      lo.max_tokens = 6000;  // los que razonan (nemotron) gastan una parte en eso
      lo.temperature = 0.1f;
      LlmConfig cfg = o.llm;
      LlmReply r = llm_chat(cfg, msgs, lo, cancel);
      if (r.cancelled) break;
      if (!r.ok) {
        // Sin LLM no se etiqueta: queda para la próxima (lo de Wikidata ya está guardado).
        st.phase = TagStatus::Failed;
        st.error = "el LLM no contest\xC3\xB3: " + r.error;
        log(st.error);
        report();
        return st;
      }
      std::vector<TagOutput> outs = tag_parse(r.text, in.size());
      for (size_t i = from; i < to; ++i) {
        const TagOutput& t = outs[i - from];
        if (!t.ok) {
          log(todo[i].name + ": el LLM no la etiquet\xC3\xB3 (queda para la pr\xC3\xB3xima)");
          continue;
        }
        save([&] { return db.set_artist_tags(todo[i].id, t.genres, t.country, t.notes); });
        log(todo[i].name + ": [" + t.genres + "] " + t.country + (t.notes.empty() ? "" : " \xC2\xB7 " + t.notes));
      }
    } else {
      // Sin LLM, solo lo seguro: un único candidato con exactamente ese nombre.
      for (auto& kv : found) {
        if (kv.first < from || kv.first >= to) continue;  // las de esta tanda
        ArtistToTag& a = todo[kv.first];
        const WdEntity* only = nullptr;
        int same = 0;
        for (const WdEntity& c : kv.second)
          if (!c.label.empty() && norm_name(c.label) == norm_name(a.name)) {
            only = &c;
            ++same;
          }
        if (same != 1) continue;
        std::vector<std::string> g, c;
        for (const std::string& id : only->genre_ids)
          if (names.count(id) && g.size() < 3) g.push_back(lower_ascii(names[id]));
        for (const std::string& id : only->country_ids)
          if (names.count(id) && c.empty()) c.push_back(names[id]);
        save([&] { return db.set_artist_tags(a.id, join(g, "; "), join(c, ""), only->description); });
        log(a.name + ": [" + join(g, "; ") + "] " + join(c, "") + " (solo Wikidata)");
      }
    }
    st.done = base + (int)to;
    report();
  }
  st.current.clear();
  st.phase = cancelled() ? TagStatus::Cancelled : TagStatus::Done;
  report();
  return st;
}

Tagger::~Tagger() {
  cancel();
  wait();
}

bool Tagger::start(const std::string& db_path, const TagOptions& o, std::function<void()> on_change) {
  if (busy()) return false;
  wait();
  db_path_ = db_path;
  opt_ = o;
  opt_.hold = &hold_;
  if (opt_.wd_only) opt_.follow = &follow_;
  on_change_ = std::move(on_change);
  cancel_ = false;
  {
    Lock l(mu_);
    st_ = TagStatus();
    st_.phase = TagStatus::Running;
    st_.wd_only = o.wd_only;
  }
  return thread_.start([this] {
    TagStatus end = tag_artists(db_path_, opt_, &cancel_, [this](const TagStatus& s) {
      {
        Lock l(mu_);
        st_ = s;
      }
      if (on_change_) on_change_();
    });
    {
      Lock l(mu_);
      st_ = end;
    }
    if (on_change_) on_change_();
  });
}

void Tagger::cancel() { cancel_ = true; }
void Tagger::wait() { thread_.join(); }

TagStatus Tagger::snapshot() {
  Lock l(mu_);
  return st_;
}

bool Tagger::busy() {
  Lock l(mu_);
  return st_.busy();
}
