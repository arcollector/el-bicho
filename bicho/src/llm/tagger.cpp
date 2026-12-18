#include "llm/tagger.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <map>
#include <set>
#include <tuple>

#include "core/i18n.h"
#include "core/json.h"
#include "core/strutil.h"
#include "llm/brain.h"
#include "os/fs.h"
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

const char* kSameSystem = R"P(You check artist names in a user's music collection.

Each numbered item has two names, A and B, that look alike, with the user's albums under each name, and maybe what Wikidata matched to each name (matched automatically by name: it can be wrong).

Say whether A and B are the same artist written differently: another spelling, a middle initial, punctuation, an accent, a typo, "The" or not. They are not the same when one is a collaboration of the other with someone else, a side project, a member's solo work, a tribute or cover band, or a different artist that only shares a word. If you are not sure, they are not the same.

Answer only with JSON: {"pairs":[{"n":<n>,"same":true or false,"main":"A" or "B"}]}, one entry per item, with the same n. main: when they are the same, the name the artist is usually known by.)P";

// "n sync" → "nsync": el nombre sin espacios (norm_name ya sacó signos y mayúsculas).
std::string squash(const std::string& norm) {
  std::string out;
  for (char c : norm)
    if (c != ' ') out += c;
  return out;
}

// "Q192260 Yngwie Malmsteen: ..." → "Q192260".
std::string wd_id(const std::string& wd) {
  if (wd.size() < 2 || wd[0] != 'Q') return "";
  return wd.substr(0, wd.find(' '));
}

// Cuántos cambios de letra hay de una a otra; corta en `limit` + 1.
int edit_distance(const std::string& a, const std::string& b, int limit) {
  if ((int)a.size() - (int)b.size() > limit || (int)b.size() - (int)a.size() > limit) return limit + 1;
  std::vector<int> prev(b.size() + 1), cur(b.size() + 1);
  for (size_t j = 0; j <= b.size(); ++j) prev[j] = (int)j;
  for (size_t i = 1; i <= a.size(); ++i) {
    cur[0] = (int)i;
    int row_min = cur[0];
    for (size_t j = 1; j <= b.size(); ++j) {
      cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1)});
      row_min = std::min(row_min, cur[j]);
    }
    if (row_min > limit) return limit + 1;
    std::swap(prev, cur);
  }
  return prev[b.size()];
}

// Si vale la pena preguntarle al LLM: no decide nada, solo junta los que se parecen.
bool look_alike(const SameArtistRow& x, const SameArtistRow& y) {
  std::string sx = squash(x.norm), sy = squash(y.norm);
  if (sx.empty() || sy.empty()) return false;
  if (sx == sy) return true;
  std::string qx = wd_id(x.wd);
  if (!qx.empty() && qx == wd_id(y.wd)) return true;
  std::vector<std::string> wx = split(x.norm, ' '), wy = split(y.norm, ' ');
  wx.erase(std::remove(wx.begin(), wx.end(), std::string()), wx.end());
  wy.erase(std::remove(wy.begin(), wy.end(), std::string()), wy.end());
  const std::vector<std::string>& s = wx.size() <= wy.size() ? wx : wy;
  const std::vector<std::string>& l = wx.size() <= wy.size() ? wy : wx;
  if (s.size() < l.size() && squash(join(s, " ")).size() >= 4) {
    bool all = true;
    for (const std::string& w : s) all = all && std::find(l.begin(), l.end(), w) != l.end();
    if (all) return true;
  }
  size_t n = std::min(sx.size(), sy.size());
  int limit = n >= 9 ? 2 : n >= 5 ? 1 : 0;
  return limit > 0 && edit_distance(sx, sy, limit) <= limit;
}

std::string same_side(const char* tag, const SameArtistRow& r) {
  std::string out = std::string("   ") + tag + ": " + r.name + "\n";
  if (!r.albums.empty()) out += "      albums: " + r.albums + "\n";
  if (r.loose > 0) out += "      songs on compilations: " + std::to_string(r.loose) + "\n";
  if (!r.wd.empty()) out += "      wikidata: " + r.wd.substr(0, 200) + "\n";
  return out;
}

}  // namespace

// --- El mismo artista escrito distinto ----------------------------------------------------------

std::vector<SamePair> same_candidates(const std::vector<SameArtistRow>& rows,
                                      const std::vector<std::tuple<std::string, std::string, bool>>& decided, size_t max) {
  std::set<std::pair<std::string, std::string>> done;
  for (const auto& d : decided) {
    done.insert({std::get<0>(d), std::get<1>(d)});
    done.insert({std::get<1>(d), std::get<0>(d)});
  }
  // Solo se comparan los que comparten algo (una palabra, el Wikidata, el principio o el final del
  // nombre): con miles de bandas, todos contra todos no da.
  std::map<std::string, std::vector<size_t>> bucket;
  for (size_t i = 0; i < rows.size(); ++i) {
    std::string s = squash(rows[i].norm);
    std::set<std::string> keys;
    for (const std::string& w : split(rows[i].norm, ' '))
      if (w.size() >= 3) keys.insert("w:" + w);
    if (!wd_id(rows[i].wd).empty()) keys.insert("q:" + wd_id(rows[i].wd));
    if (s.size() >= 4) {
      keys.insert("p:" + s.substr(0, 4));
      keys.insert("s:" + s.substr(s.size() - 4));
    }
    for (const std::string& k : keys) bucket[k].push_back(i);
  }
  std::set<std::pair<size_t, size_t>> seen;
  std::vector<SamePair> out;
  for (const auto& kv : bucket) {
    const std::vector<size_t>& v = kv.second;
    if (v.size() < 2 || v.size() > 60) continue;  // una palabra que está en todos lados no dice nada
    for (size_t i = 0; i < v.size(); ++i)
      for (size_t j = i + 1; j < v.size(); ++j) {
        if (!seen.insert({v[i], v[j]}).second) continue;
        const SameArtistRow &x = rows[v[i]], &y = rows[v[j]];
        if (done.count({x.norm, y.norm}) || !look_alike(x, y)) continue;
        out.push_back({v[i], v[j]});
      }
  }
  std::sort(out.begin(), out.end(), [&](const SamePair& p, const SamePair& q) {
    return rows[p.a].norm != rows[q.a].norm ? rows[p.a].norm < rows[q.a].norm : rows[p.b].norm < rows[q.b].norm;
  });
  if (out.size() > max) out.resize(max);
  return out;
}

std::string same_prompt(const std::vector<SameArtistRow>& rows, const std::vector<SamePair>& batch) {
  std::string out;
  for (size_t i = 0; i < batch.size(); ++i) {
    out += std::to_string(i + 1) + ".\n";
    out += same_side("A", rows[batch[i].a]);
    out += same_side("B", rows[batch[i].b]);
  }
  return out;
}

std::vector<SameOutput> same_parse(const std::string& reply, size_t n) {
  std::vector<SameOutput> out(n);
  Json j;
  if (!Json::parse_loose(reply, j)) return out;
  const Json& list = j["pairs"].is_array() ? j["pairs"] : j;
  for (size_t i = 0; i < list.size(); ++i) {
    const Json& p = list[i];
    int k = p["n"].integer(0);
    if (k < 1 || (size_t)k > n) continue;
    SameOutput& o = out[k - 1];
    const Json& s = p["same"];
    if (s.type() == Json::Bool) o.same = s.boolean();
    else if (s.is_string()) o.same = iequals_ascii(trim(s.str()), "true") || iequals_ascii(trim(s.str()), "yes");
    else continue;
    o.ok = true;
    o.main_b = iequals_ascii(trim(p["main"].str()), "B");
  }
  return out;
}

bool same_pending(Db& db) { return !same_candidates(db.artists_for_same(), db.same_decisions(), 1).empty(); }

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
  const auto t0 = std::chrono::steady_clock::now();
  auto since = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); };
  double ms_before = 0;  // lo que ya llevaba la pasada antes de esta sesión
  int done0 = -1;        // las etiquetadas al empezar a preguntarle al LLM (para cuánto falta)
  auto report = [&] {
    st.ms = ms_before + since();
    st.sess_ms = since();
    if (done0 >= 0 && st.done > done0 && st.total > st.done)
      st.eta_ms = since() / (st.done - done0) * (st.total - st.done);
    if (progress) progress(st);
  };
  // Cada pedido al LLM queda también en un texto al lado del índice (tagging.log), uno por línea.
  const std::string log_path = (path_parent(db_path).empty() ? std::string(".") : path_parent(db_path)) + "/tagging.log";
  auto stamp = [] {
    std::time_t now = std::time(nullptr);
    char buf[32] = {};
    if (std::tm* tm = std::localtime(&now)) std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M:%S", tm);
    return std::string(buf);
  };
  auto file_log = [&](const std::string& s) { append_file(log_path, stamp() + "  " + s + "\n"); };
  auto secs = [](double ms) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f s", ms / 1000.0);
    return std::string(buf);
  };
  bool logged = false;  // la línea de arranque, recién con el primer pedido
  auto count = [&](const LlmReply& r, const char* step, size_t n, double took) {
    if (!logged) {
      logged = true;
      file_log("--- " + st.label + "  start  [" + std::to_string(st.done) + "/" + std::to_string(st.total) + " tagged]");
    }
    if (!r.ok) {
      if (!r.cancelled) file_log(st.label + "  " + step + "  " + std::to_string(n) + " in batch  " + secs(took) + "  ERROR " + r.error);
      return;
    }
    ++st.llm_calls;
    st.tokens_in += r.tokens_in;
    st.tokens_out += r.tokens_out;
    st.gen_ms += r.gen_ms;
    ++st.sess_calls;
    st.sess_in += r.tokens_in;
    st.sess_out += r.tokens_out;
    st.sess_gen_ms += r.gen_ms;
    file_log(st.label + "  " + step + "  " + std::to_string(n) + " in batch  " + secs(took) + " (gen " + secs(r.gen_ms) +
             ")  " + std::to_string(r.tokens_in) + " in / " + std::to_string(r.tokens_out) + " out tokens  [" +
             std::to_string(st.done) + "/" + std::to_string(st.total) + " tagged]");
  };
  Db db;
  std::string err;
  if (!db.open(db_path, &err)) {
    st.phase = TagStatus::Failed;
    st.error = ::t("db.open_failed", {{"error", err}});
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
    log(::t("db.save_failed", {{"error", db.error()}}));
    return false;
  };
  // Lo gastado en la pasada queda en el índice ("modelo\tempezó\tms\tgen_ms\tin\tout\tpedidos"): si el bicho
  // se cierra en el medio, la próxima sesión sigue sumando. Al terminar todo pasa a "tag_last".
  st.label = model_label(o.llm);
  st.run_start = (int64_t)std::time(nullptr);
  {
    std::vector<std::string> f = split(db.meta("tag_run"), '\t');
    if (f.size() == 7) {
      st.run_start = std::atoll(f[1].c_str());
      ms_before = std::atof(f[2].c_str());
      st.gen_ms = std::atof(f[3].c_str());
      st.tokens_in = std::atoi(f[4].c_str());
      st.tokens_out = std::atoi(f[5].c_str());
      st.llm_calls = std::atoi(f[6].c_str());
    }
  }
  auto spent = [&](int64_t when) {
    return st.label + "\t" + std::to_string(when) + "\t" + std::to_string((int64_t)st.ms) + "\t" +
           std::to_string((int64_t)st.gen_ms) + "\t" + std::to_string(st.tokens_in) + "\t" + std::to_string(st.tokens_out) +
           "\t" + std::to_string(st.llm_calls);
  };
  auto persist = [&] {
    st.ms = ms_before + since();
    db.set_meta("tag_run", spent(st.run_start));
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
    else log(::t("tag.discogs_stats", {{"bands", std::to_string(dp.bands)}, {"masters", std::to_string(dp.masters)}, {"matched", std::to_string(dp.matched)}}));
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
  done0 = st.done;
  // Ollama: lo que entra en 8192 tokens. Los de internet tienen lugar de sobra: tandas más grandes,
  // menos pedidos (con 12, 1.900 bandas tardaban casi una hora).
  size_t step = (size_t)std::max(1, o.llm.kind == LlmKind::Ollama ? o.batch : std::max(o.batch, 30));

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
        double t_ask = since();
        LlmReply r = llm_chat(cfg, msgs, lo, cancel);
        count(r, "tag", b - a, since() - t_ask);
        if (r.ok) persist();
        if (r.cancelled) return true;
        if (!r.ok && r.empty) {
          if (b - a > 1) {
            size_t mid = a + (b - a) / 2;
            log(::t("tag.empty_retry"));
            return ask(a, mid, 0) && ask(mid, b, 0);
          }
          if (tries < 1) return ask(a, b, tries + 1);
          log(::t("tag.empty_band", {{"band", todo[a].name}}));
          return true;
        }
        if (!r.ok) {
          // Sin LLM no se etiqueta: queda para la próxima (lo de Discogs ya está guardado).
          st.phase = TagStatus::Failed;
          st.error = ::t("tag.no_answer", {{"error", r.error}});
          log(st.error);
          report();
          return false;
        }
        std::vector<TagOutput> outs = tag_parse(r.text, in.size());
        for (size_t i = a; i < b; ++i) {
          const TagOutput& t = outs[i - a];
          if (!t.ok) {
            log(::t("tag.skipped", {{"band", todo[i].name}}));
            continue;
          }
          save([&] { return db.set_artist_tags(todo[i].id, t.genres, t.country, t.notes); });
          log(todo[i].name + ": [" + t.genres + "] " + t.country + (t.notes.empty() ? "" : " \xC2\xB7 " + t.notes));
        }
        // Las que volvieron sin respuesta (la respuesta se cortó en max_tokens, o se la salteó) se vuelven a
        // pedir en tandas más chicas: se juntan al final del tramo y se parte a la mitad.
        std::vector<ArtistToTag> ok_part, miss_part;
        for (size_t i = a; i < b; ++i) (outs[i - a].ok ? ok_part : miss_part).push_back(todo[i]);
        if (miss_part.empty()) return true;
        size_t s = a + ok_part.size();
        std::move(ok_part.begin(), ok_part.end(), todo.begin() + (std::ptrdiff_t)a);
        std::move(miss_part.begin(), miss_part.end(), todo.begin() + (std::ptrdiff_t)s);
        if (b - s > 1) {
          size_t mid = s + (b - s) / 2;
          return ask(s, mid, 0) && ask(mid, b, 0);
        }
        if (tries < 1) return ask(s, b, tries + 1);
        return true;
      };
      if (!ask(from, to, 0)) return st;
      if (cancelled()) break;
    } else {
      for (size_t i = from; i < to; ++i) {
        std::string g = discogs_only(todo[i].discogs);
        if (g.empty()) continue;
        save([&] { return db.set_artist_tags(todo[i].id, g, "", ""); });
        log(todo[i].name + ": [" + g + "] " + ::t("tag.discogs_only"));
      }
    }
    st.done = base + (int)to;
    report();
  }

  // 3. El mismo artista escrito distinto: los pares que se parecen, al LLM en tandas. Si no contesta,
  // quedan para la próxima (no es un error del etiquetado).
  if (use_llm && !cancelled()) {
    std::vector<SameArtistRow> rows = db.artists_for_same();
    std::vector<SamePair> pairs = same_candidates(rows, db.same_decisions(), 150);
    const size_t kSameBatch = 15;
    for (size_t from = 0; from < pairs.size() && !cancelled(); from += kSameBatch) {
      while (o.hold && *o.hold && !cancelled()) sleep_ms(200);
      if (cancelled()) break;
      std::vector<SamePair> in(pairs.begin() + (std::ptrdiff_t)from,
                               pairs.begin() + (std::ptrdiff_t)std::min(pairs.size(), from + kSameBatch));
      st.current = rows[in[0].a].name + " \xC2\xB7 " + rows[in[0].b].name;
      report();
      std::vector<LlmMsg> msgs = {{"system", kSameSystem}, {"user", same_prompt(rows, in)}};
      LlmOptions lo;
      lo.json = true;
      lo.max_tokens = 8000;
      lo.temperature = 0.1f;
      LlmConfig cfg = o.llm;
      double t_ask = since();
      LlmReply r = llm_chat(cfg, msgs, lo, cancel);
      count(r, "same-artist", in.size(), since() - t_ask);
      if (r.ok) persist();
      if (r.cancelled) break;
      if (!r.ok) {
        log(::t("tag.no_answer", {{"error", r.error}}));
        break;
      }
      std::vector<SameOutput> outs = same_parse(r.text, in.size());
      for (size_t i = 0; i < in.size(); ++i) {
        if (!outs[i].ok) continue;  // sin respuesta: se pregunta la próxima
        const SameArtistRow &a = rows[in[i].a], &b = rows[in[i].b];
        const SameArtistRow& main = outs[i].main_b ? b : a;
        const SameArtistRow& other = outs[i].main_b ? a : b;
        save([&] { return db.save_same(main.norm, other.norm, outs[i].same); });
        log(outs[i].same ? other.name + " = " + main.name : a.name + " \xE2\x89\xA0 " + b.name);
      }
    }
  }
  st.current.clear();
  st.phase = cancelled() ? TagStatus::Cancelled : TagStatus::Done;
  if (logged) {
    st.ms = ms_before + since();
    file_log(std::string("--- ") + (st.phase == TagStatus::Done ? "done" : "stopped") + "  [" + std::to_string(st.done) + "/" +
             std::to_string(st.total) + " tagged]  this stretch: " + std::to_string(st.sess_calls) + " requests, " +
             secs(since()) + ", " + std::to_string(st.sess_in) + " in / " + std::to_string(st.sess_out) +
             " out tokens  |  whole pass: " + std::to_string(st.llm_calls) + " requests, " + secs(st.ms) + ", " +
             std::to_string(st.tokens_in) + " in / " + std::to_string(st.tokens_out) + " out tokens");
  }
  // Terminó todo: lo gastado pasa a "la última pasada" y la próxima empieza de cero.
  if (st.phase == TagStatus::Done && use_llm && st.llm_calls > 0) {
    int left_all = 0, left_tagged = 0;
    db.tag_counts(left_all, left_tagged);
    if (left_tagged >= left_all) {
      st.ms = ms_before + since();
      db.set_meta("tag_last", spent((int64_t)std::time(nullptr)));
      db.set_meta("tag_run", "");
    }
  }
  st.eta_ms = -1;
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
