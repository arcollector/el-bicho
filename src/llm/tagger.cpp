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

const char* kApi = "https://www.wikidata.org/w/api.php?";
const int kWdGapMs = 350;     // ~170 pedidos por minuto: Wikimedia deja 200 con un User-Agent como la gente
const int kWdPerFetch = 25;   // candidatos por wbgetentities (con sus datos; el máximo es 50)
const int kWdTries = 3;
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

// El valor de un idioma: inglés, si no castellano, si no el primero que haya.
std::string lang_value(const Json& m) {
  for (const char* l : {"en", "es"})
    if (m[l]["value"].is_string()) return m[l]["value"].str();
  for (const auto& kv : m.items())
    if (kv.second["value"].is_string()) return kv.second["value"].str();
  return "";
}

std::vector<std::string> claim_ids(const Json& claims, const char* prop) {
  std::vector<std::string> out;
  const Json& list = claims[prop];
  for (size_t i = 0; i < list.size(); ++i) {
    const Json& v = list[i]["mainsnak"]["datavalue"]["value"];
    if (v["id"].is_string() && out.size() < 6) out.push_back(v["id"].str());
  }
  return out;
}

std::string claim_year(const Json& claims, const char* prop) {
  const Json& v = claims[prop][0]["mainsnak"]["datavalue"]["value"]["time"];
  std::string t = v.str();  // "+1992-01-01T00:00:00Z"
  if (t.size() >= 5 && (t[0] == '+' || t[0] == '-')) return t.substr(1, 4);
  return "";
}

// Un pedido a Wikidata, respetando la pausa entre pedidos y reintentando si está ocupado.
struct WdClient {
  const std::atomic<bool>* cancel = nullptr;
  double last = 0;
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

  bool get(const std::string& url, std::string& out) {
    if (down) return false;
    for (int t = 0; t < kWdTries; ++t) {
      double gap = kWdGapMs - (clock_ms() - last);
      if (gap > 0 && !wait((int)gap)) return false;
      last = clock_ms();
      HttpOptions o;
      o.max_body = 16u << 20;
      o.timeout_ms = 30000;
      o.cancel = cancel;
      HttpsResult r = http_request("GET", url, {}, "", o);
      ++requests;
      if (r.cancelled) return false;
      if (r.ok && r.status == 200) {
        out = std::move(r.body);
        return true;
      } else if (r.ok && (r.status == 429 || r.status == 503)) {
        error = "Wikidata est\xC3\xA1 ocupado (HTTP " + std::to_string(r.status) + ")";
        if (!wait(5000 * (t + 1))) return false;  // piden esperar al menos 5 s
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

const char* kTagSystem = R"P(You label the bands in a user's music collection.

For each band you get the user's albums by it (title, year, genre tag, label), maybe the .nfo text that came with the files, and maybe Wikidata entries found by its name. Several entries can be different artists that share the name: use the one that matches the albums, or none.

Answer only with JSON: {"bands":[{"n":1,"genres":["grindcore"],"country":"Sweden","notes":"..."}]}, one entry per band, with the same n.
- genres: 1 to 3 specific music genres, lowercase English, like "grindcore", "deathcore", "post-punk", "synth-pop". [] if you don't know.
- country: where the band is from, the country name in English. "" if you don't know.
- notes: one short sentence in English with facts about the band (city, years, style), only from the data or what you are sure of. "" if nothing.
- Trust, in this order: the Wikidata entry that matches the albums, the .nfo, the genre tags, and then what you know for sure. Never guess: for a band you don't know and the data doesn't explain, use [] and "".)P";

}  // namespace

// --- Wikidata ---------------------------------------------------------------------------------

std::string wd_search_url(const std::string& name) {
  // Lo que la búsqueda entiende como sintaxis ("-" adelante niega, comillas, asteriscos) se saca:
  // quedan letras, números y espacios.
  std::string q;
  for (size_t i = 0; i < name.size();) {
    size_t at = i;
    uint32_t cp = utf8_next(name, i);
    if (cp >= 0x80 || std::isalnum((int)cp)) q.append(name, at, i - at);
    else if (cp == '\'' || cp == '&') q += (char)cp;
    else if (!q.empty() && q.back() != ' ') q += ' ';
  }
  q = trim(q);
  return std::string(kApi) + "action=query&list=search&format=json&formatversion=2&srnamespace=0&srlimit=5&srprop=&srsearch=" +
         url_encode(q + " haswbstatement:P434|P1953");
}

std::vector<std::string> wd_parse_search(const std::string& json) {
  std::vector<std::string> out;
  Json j;
  if (!Json::parse(json, j)) return out;
  const Json& list = j["query"]["search"];
  for (size_t i = 0; i < list.size(); ++i) {
    std::string t = list[i]["title"].str();
    if (t.size() > 1 && t[0] == 'Q') out.push_back(t);
  }
  return out;
}

bool wd_parse_entities(const std::string& json, std::vector<WdEntity>& out) {
  Json j;
  if (!Json::parse(json, j) || !j["entities"].is_object()) return false;
  for (const auto& kv : j["entities"].items()) {
    const Json& e = kv.second;
    if (e.has("missing")) continue;
    WdEntity w;
    w.id = kv.first;
    w.label = lang_value(e["labels"]);
    w.description = lang_value(e["descriptions"]);
    const Json& c = e["claims"];
    w.genre_ids = claim_ids(c, "P136");
    w.country_ids = claim_ids(c, "P495");
    if (w.country_ids.empty()) w.country_ids = claim_ids(c, "P27");
    w.place_ids = claim_ids(c, "P740");
    for (const char* p : {"P571", "P2031", "P569"})
      if (w.since.empty()) w.since = claim_year(c, p);
    out.push_back(std::move(w));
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
  std::vector<ArtistToTag> todo = db.artists_to_tag();
  st.total = (int)todo.size();
  report();
  bool use_llm = o.llm.kind != LlmKind::None;
  WdClient wd;
  wd.cancel = cancel;

  size_t step = (size_t)std::max(1, o.batch);
  for (size_t from = 0; from < todo.size(); from += step) {
    if (cancelled()) break;
    size_t to = std::min(todo.size(), from + step);

    // 1. Wikidata, para las que no se buscaron todavía.
    std::map<size_t, std::vector<WdEntity>> found;  // banda → candidatos (los de esta pasada)
    std::vector<std::string> ids;
    for (size_t i = from; i < to && !wd.down; ++i) {
      ArtistToTag& a = todo[i];
      if (a.wd_done) continue;
      st.current = a.name;
      report();
      std::string body;
      if (!wd.get(wd_search_url(a.name), body)) break;
      std::vector<std::string> hits = wd_parse_search(body);
      log(a.name + ": Wikidata " + (hits.empty() ? std::string("nada") : join(hits, " ")));
      std::vector<WdEntity>& cands = found[i];  // aunque no haya nada: queda buscada
      for (const std::string& h : hits) {
        ids.push_back(h);
        WdEntity e;
        e.id = h;
        cands.push_back(e);
      }
    }
    if (cancelled()) break;
    // Los datos de los candidatos, de a varios por pedido.
    std::map<std::string, WdEntity> ents;
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    for (size_t k = 0; k < ids.size() && !wd.down; k += kWdPerFetch) {
      std::vector<std::string> part(ids.begin() + k, ids.begin() + std::min(ids.size(), k + kWdPerFetch));
      std::string body;
      if (!wd.get(std::string(kApi) + "action=wbgetentities&format=json&props=labels%7Cdescriptions%7Cclaims&languages=en%7Ces&ids=" +
                      url_encode(join(part, "|")),
                  body))
        break;
      std::vector<WdEntity> v;
      wd_parse_entities(body, v);
      for (WdEntity& e : v) ents[e.id] = std::move(e);
    }
    // Los nombres de los géneros, países y lugares.
    std::set<std::string> refs;
    for (const auto& kv : ents)
      for (const auto* list : {&kv.second.genre_ids, &kv.second.country_ids, &kv.second.place_ids})
        refs.insert(list->begin(), list->end());
    std::vector<std::string> rv(refs.begin(), refs.end());
    std::map<std::string, std::string> names;
    for (size_t k = 0; k < rv.size() && !wd.down; k += 50) {
      std::vector<std::string> part(rv.begin() + k, rv.begin() + std::min(rv.size(), k + 50));
      std::string body;
      if (!wd.get(std::string(kApi) + "action=wbgetentities&format=json&props=labels&languages=en%7Ces&ids=" +
                      url_encode(join(part, "|")),
                  body))
        break;
      std::vector<WdEntity> v;
      wd_parse_entities(body, v);
      for (const WdEntity& e : v) names[e.id] = e.label;
    }
    if (cancelled()) break;
    // Sin Wikidata no se etiqueta: lo que falta queda para la próxima (al abrir o al escanear).
    if (wd.down) {
      st.phase = TagStatus::Failed;
      st.error = "sin Wikidata (" + wd.error + "): queda para la pr\xC3\xB3xima";
      log(st.error);
      report();
      return st;
    }
    {
      for (auto& kv : found) {
        ArtistToTag& a = todo[kv.first];
        std::vector<std::string> lines;
        for (WdEntity& c : kv.second) {
          auto it = ents.find(c.id);
          if (it == ents.end()) continue;
          c = it->second;
          lines.push_back(wd_line(c, names));
        }
        a.wd = join(lines, "\n");
        a.wd_done = true;
        db.set_artist_wd(a.id, a.wd);
        if (!a.wd.empty()) ++st.wd_found;
      }
    }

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
        db.set_artist_tags(todo[i].id, t.genres, t.country, t.notes);
        log(todo[i].name + ": [" + t.genres + "] " + t.country + (t.notes.empty() ? "" : " \xC2\xB7 " + t.notes));
      }
    } else {
      // Sin LLM, solo lo seguro: un único candidato con exactamente ese nombre.
      for (auto& kv : found) {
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
        db.set_artist_tags(a.id, join(g, "; "), join(c, ""), only->description);
        log(a.name + ": [" + join(g, "; ") + "] " + join(c, "") + " (solo Wikidata)");
      }
    }
    st.done = (int)to;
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
  on_change_ = std::move(on_change);
  cancel_ = false;
  {
    Lock l(mu_);
    st_ = TagStatus();
    st_.phase = TagStatus::Running;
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
