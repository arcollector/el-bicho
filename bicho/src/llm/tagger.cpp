#include "llm/tagger.h"

#include <algorithm>
#include <map>

#include "core/json.h"
#include "core/strutil.h"
#include "llm/brain.h"
#include "scan/db.h"
#include "scan/discogs.h"

namespace {

const size_t kNfoBytes = 500;

std::string join(const std::vector<std::string>& v, const char* sep) {
  std::string out;
  for (const std::string& s : v) out += (out.empty() ? "" : sep) + s;
  return out;
}

const char* kTagSystem = R"P(You label the bands in a user's music collection.

For each band you get the user's albums by it (title, year, genre tag, label), maybe the .nfo text that came with the files, and maybe Discogs artists with that name, with their releases, years, genres and styles. Discogs numbers different artists that share a name ("Inhumation", "Inhumation (2)", "Inhumation (3)"): use the one whose titles and years match the user's albums, or none if none fits.

Answer only with JSON: {"bands":[{"n":<n>,"genres":[<genres>],"country":"<country>","notes":"<notes>"}]}, one entry per band, with the same n.
- genres: 1 to 3 specific music genres, lowercase English, like "grindcore", "goregrind", "deathcore", "post-punk", "synth-pop". [] if you don't know.
- country: where the band is from, the country name in English. "" if you don't know.
- notes: one short sentence in English with facts about the band (city, years, style), only from the data or what you are sure of. "" if nothing.
- Discogs styles are specific subgenres (Goregrind, Crust, Powerviolence...): for the matching Discogs artist, base the genres on its most frequent styles.
- The genre tags and the "Genre:" line of a .nfo are coarse hints, not the answer: the ID3 genre list has no grindcore, goregrind, crust, powerviolence, slam and many other subgenres, so those releases are tagged "Death Metal", "Metal", "Hardcore" and so on.
- Trust, in this order: the Discogs artist that matches the albums, what you know for sure about the band, the rest of the .nfo text (reviews, descriptions, label), and last the genre tags. Never guess: for a band you don't know and the data doesn't explain, use the genre tags if there are any, otherwise [] and "".)P";

// Sin LLM, solo lo seguro: un único artista de Discogs con ese nombre → sus estilos más usados.
std::string discogs_only(const std::vector<DiscogsRow>& rows) {
  std::map<std::string, int> styles, genres;
  std::string name;
  for (const DiscogsRow& r : rows) {
    if (name.empty()) name = r.dname;
    if (r.dname != name) return "";
    for (const std::string& s : split(r.styles, ';'))
      if (!trim(s).empty()) ++styles[lower_ascii(trim(s))];
    for (const std::string& s : split(r.genres, ';'))
      if (!trim(s).empty()) ++genres[lower_ascii(trim(s))];
  }
  std::map<std::string, int>& use = styles.empty() ? genres : styles;
  std::vector<std::pair<std::string, int>> v(use.begin(), use.end());
  std::stable_sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
  std::vector<std::string> g;
  for (size_t i = 0; i < v.size() && i < 3; ++i) g.push_back(v[i].first);
  return join(g, "; ");
}

}  // namespace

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
    if (!b.discogs.empty()) {
      out += "   discogs:\n";
      for (const std::string& l : b.discogs) out += "   - " + l + "\n";
    } else {
      out += "   discogs: nothing with that name\n";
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
  // El escáner puede estar escribiendo en el índice a la vez: si está ocupado se reintenta, para no
  // perder lo que decidió el LLM.
  auto save = [&](const std::function<bool()>& write) {
    for (int k = 0; k < 120; ++k) {
      if (write()) return true;
      if (cancelled()) return false;
      sleep_ms(500);
    }
    log("no pude guardar en el \xC3\xADndice: " + db.error());
    return false;
  };
  int all = 0, tagged_before = 0;
  db.tag_counts(all, tagged_before);
  st.total = all;
  st.done = tagged_before;

  // 1. Las bandas que todavía no se buscaron en Discogs: una sola pasada por el volcado.
  std::string dump = o.discogs_dump.empty() ? discogs_find_dump(db, db_path) : o.discogs_dump;
  st.no_dump = dump.empty();
  if (!dump.empty() && db.discogs_unchecked() > 0) {
    st.reading = true;
    st.current = "leyendo discogs";
    report();
    DiscogsProgress dp;
    std::string derr;
    bool ok = discogs_import(dump, db, true, cancel, [&](const DiscogsProgress& p) {
      st.read_percent = p.percent();
      st.current = "leyendo discogs " + std::to_string(p.percent()) + "% \xC2\xB7 " + std::to_string(p.bands) + " bandas";
      report();
    }, &dp, &derr);
    st.reading = false;
    if (cancelled()) {
      st.phase = TagStatus::Cancelled;
      st.current.clear();
      report();
      return st;
    }
    if (!ok) log("discogs: " + derr);  // se sigue con el LLM solo
    else log("discogs: " + std::to_string(dp.bands) + " bandas buscadas en " + std::to_string(dp.masters) +
             " discos, " + std::to_string(dp.matched) + " coincidencias");
    db.tag_counts(all, tagged_before);  // las que trajeron datos nuevos vuelven a la cola
    st.total = all;
    st.done = tagged_before;
  }

  std::vector<ArtistToTag> todo = db.artists_to_tag();
  int base = std::max(0, all - (int)todo.size());
  st.total = base + (int)todo.size();
  st.done = base;
  for (const ArtistToTag& a : todo)
    if (!a.discogs.empty()) ++st.dg_found;
  report();
  bool use_llm = o.llm.kind != LlmKind::None;
  size_t step = (size_t)std::max(1, o.batch);

  // 2. El LLM decide, en tandas.
  for (size_t from = 0; from < todo.size(); from += step) {
    if (cancelled()) break;
    size_t to = std::min(todo.size(), from + step);
    if (use_llm) {
      // Una tanda. Si el LLM contesta vacío (los que razonan, como Nemotron, a veces se gastan todo
      // pensando) se parte en dos y se pide de nuevo; una banda sola que sigue vacía queda para la próxima.
      std::function<bool(size_t, size_t, int)> ask = [&](size_t a, size_t b, int tries) -> bool {
        while (o.hold && *o.hold && !cancelled()) sleep_ms(200);
        if (cancelled()) return true;
        std::vector<TagInput> in;
        for (size_t i = a; i < b; ++i) {
          const ArtistToTag& x = todo[i];
          in.push_back({x.name, x.albums, x.nfo.empty() ? "" : nfo_for_llm(x.nfo, kNfoBytes),
                        discogs_lines(x.discogs, x.albums)});
        }
        st.current = todo[a].name + (b - a > 1 ? " \xE2\x80\xA6 " + todo[b - 1].name : "");
        report();
        std::vector<LlmMsg> msgs = {{"system", kTagSystem}, {"user", tag_prompt(in)}};
        LlmOptions lo;
        lo.json = true;
        lo.max_tokens = 12000;  // los que razonan (nemotron) gastan una parte en eso
        lo.temperature = 0.1f;
        LlmConfig cfg = o.llm;
        LlmReply r = llm_chat(cfg, msgs, lo, cancel);
        if (r.cancelled) return true;
        if (!r.ok && r.empty) {
          if (b - a > 1) {
            size_t mid = a + (b - a) / 2;
            log("el LLM contest\xC3\xB3 vac\xC3\xADo: pido de a menos bandas");
            return ask(a, mid, 0) && ask(mid, b, 0);
          }
          if (tries < 1) return ask(a, b, tries + 1);
          log(todo[a].name + ": el LLM contest\xC3\xB3 vac\xC3\xADo (queda para la pr\xC3\xB3xima)");
          return true;
        }
        if (!r.ok) {
          // Sin LLM no se etiqueta: queda para la próxima (lo de Discogs ya está guardado).
          st.phase = TagStatus::Failed;
          st.error = "el LLM no contest\xC3\xB3: " + r.error;
          log(st.error);
          report();
          return false;
        }
        std::vector<TagOutput> outs = tag_parse(r.text, in.size());
        for (size_t i = a; i < b; ++i) {
          const TagOutput& t = outs[i - a];
          if (!t.ok) {
            log(todo[i].name + ": el LLM no la etiquet\xC3\xB3 (queda para la pr\xC3\xB3xima)");
            continue;
          }
          save([&] { return db.set_artist_tags(todo[i].id, t.genres, t.country, t.notes); });
          log(todo[i].name + ": [" + t.genres + "] " + t.country + (t.notes.empty() ? "" : " \xC2\xB7 " + t.notes));
        }
        return true;
      };
      if (!ask(from, to, 0)) return st;
      if (cancelled()) break;
    } else {
      for (size_t i = from; i < to; ++i) {
        std::string g = discogs_only(todo[i].discogs);
        if (g.empty()) continue;
        save([&] { return db.set_artist_tags(todo[i].id, g, "", ""); });
        log(todo[i].name + ": [" + g + "] (solo Discogs)");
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
