#include "web/agent.h"

#include <sqlite3.h>

#include <chrono>
#include <map>
#include <set>

#include "core/strutil.h"
#include "web/webdb.h"

namespace {

using SteadyClock = std::chrono::steady_clock;

const int kMaxRounds = 12;
const int kMaxTracks = 50;  // lo que acepta watch_videos

std::string system_prompt() {
  return std::string(
             "You are BiCHO, a record-store clerk who knows every record ever pressed, including the most obscure ones. "
             "A visitor tells you what they want to hear and you build them a YouTube playlist.\n\n"
             "How:\n"
             "1. Query the database with the sql tool (read-only SQLite, schema below). Find albums that fit the request: "
             "style, era, mood, scene, country (artists.country), label. Use your own knowledge of the bands too, and "
             "check that they are in it.\n"
             "2. Pick songs from the videos of those albums. Prefer official = 1 when there is one, but most underground "
             "and older music only has fan uploads (official = 0): those are fine, do not filter them out. Skip "
             "full-album uploads and long mixes "
             "(duration > 900) unless asked. One video per song. Vary the artists: at most 2 songs per artist unless the "
             "visitor asks for one artist.\n"
             "3. Unless the visitor asks for hits, favor what they probably don't know: lesser-known bands and deep cuts "
             "over the famous songs everyone has heard.\n"
             "4. Call playlist with 15 to 30 video ids in a good listening order, and a short title.\n"
             "5. Then answer in one or two short sentences, in the same language the visitor wrote in, like a record-store "
             "clerk would: what you put in and why. No lists: the page shows the songs. Never mention the database, "
             "Discogs, SQL or where your data comes from. Only name artists that are in "
             "the playlist.\n"
             "Keep queries small: always use LIMIT, and filter through album_styles / album_genres. Rows come back in id "
             "order (old, famous records first): to sample, add ORDER BY random(), and spread the picks over the whole "
             "period the visitor asked for.\n"
             "To get many different artists at once, take one song per artist, for example:\n"
             "  SELECT a.artist, a.year, v.yt, v.title FROM album_styles s JOIN albums a ON a.id = s.album_id JOIN videos v "
             "ON v.album_id = a.id WHERE s.style = 'Slowcore' AND v.official = 1 AND v.duration <= 900 GROUP BY a.artist "
             "ORDER BY random() LIMIT 60\n\n"
             "Database:\n") +
         webdb_schema_for_llm();
}

Json tools() {
  Json t = Json::array();
  {
    Json f = Json::object();
    f.set("name", "sql");
    f.set("description", "Run one read-only SQLite query on the database. Returns up to 200 rows.");
    Json p = Json::object();
    p.set("type", "object");
    Json props = Json::object();
    Json q = Json::object();
    q.set("type", "string");
    q.set("description", "The SELECT query");
    props.set("query", q);
    p.set("properties", props);
    Json req = Json::array();
    req.push("query");
    p.set("required", req);
    f.set("parameters", p);
    Json w = Json::object();
    w.set("type", "function");
    w.set("function", f);
    t.push(w);
  }
  {
    Json f = Json::object();
    f.set("name", "playlist");
    f.set("description", "Give the visitor the playlist: the video ids (videos.yt) in listening order, and a title.");
    Json p = Json::object();
    p.set("type", "object");
    Json props = Json::object();
    Json title = Json::object();
    title.set("type", "string");
    title.set("description", "A short title for the playlist, in the visitor's language");
    props.set("title", title);
    Json vids = Json::object();
    vids.set("type", "array");
    Json item = Json::object();
    item.set("type", "string");
    vids.set("items", item);
    vids.set("description", "Video ids (11 characters each), 15 to 30");
    props.set("videos", vids);
    Json one = Json::object();
    one.set("type", "boolean");
    one.set("description", "true only if the visitor named the artists they want (then more than 2 songs per artist is fine)");
    props.set("requested_artists", one);
    p.set("properties", props);
    Json req = Json::array();
    req.push("videos");
    p.set("required", req);
    f.set("parameters", p);
    Json w = Json::object();
    w.set("type", "function");
    w.set("function", f);
    t.push(w);
  }
  return t;
}

struct Deadline {
  SteadyClock::time_point end;
};

bool open_ro(const std::string& path, sqlite3** h, Deadline* dl, std::string* err) {
  if (sqlite3_open_v2(path.c_str(), h, SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX, nullptr) != SQLITE_OK) {
    *err = *h ? sqlite3_errmsg(*h) : "can't open the database";
    sqlite3_close(*h);
    *h = nullptr;
    return false;
  }
  // Una consulta que tarda más de 8 s se corta (un LIKE sobre millones de filas sin índice).
  dl->end = SteadyClock::now() + std::chrono::seconds(8);
  sqlite3_progress_handler(*h, 10000, [](void* p) { return SteadyClock::now() > ((Deadline*)p)->end ? 1 : 0; }, dl);
  return true;
}

std::string run_sql(const std::string& db_path, const std::string& q, std::set<std::string>* shown) {
  if (trim(q).empty()) return "Write the query.";
  sqlite3* h = nullptr;
  Deadline dl;
  std::string err;
  if (!open_ro(db_path, &h, &dl, &err)) return "Database error: " + err;
  sqlite3_stmt* st = nullptr;
  if (sqlite3_prepare_v2(h, q.c_str(), -1, &st, nullptr) != SQLITE_OK) {
    std::string e = std::string("SQL error: ") + sqlite3_errmsg(h);
    sqlite3_close(h);
    return e;
  }
  const int kMaxRows = 200;
  const size_t kMaxChars = 16000;
  std::string out;
  int cols = sqlite3_column_count(st), rows = 0, rc;
  for (int c = 0; c < cols; ++c) out += (c ? " | " : "") + std::string(sqlite3_column_name(st, c));
  out += "\n";
  bool more = false;
  while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
    if (rows >= kMaxRows || out.size() > kMaxChars) {
      more = true;
      break;
    }
    for (int c = 0; c < cols; ++c) {
      const unsigned char* v = sqlite3_column_text(st, c);
      std::string cell = v ? std::string((const char*)v, (size_t)sqlite3_column_bytes(st, c)) : "NULL";
      if (cell.size() == 11) shown->insert(cell);  // los ids de video que vio: solo esos puede poner en la lista
      for (char& ch : cell)
        if (ch == '\n' || ch == '\r' || ch == '\t') ch = ' ';
      if (cell.size() > 300) {
        size_t cut = 300;
        while (cut > 0 && ((unsigned char)cell[cut] & 0xC0) == 0x80) --cut;
        cell = cell.substr(0, cut) + "...";
      }
      out += (c ? " | " : "") + cell;
    }
    out += "\n";
    ++rows;
  }
  if (rc == SQLITE_INTERRUPT) out += "(the query took too long and was stopped: use the indexed tables and a LIMIT)\n";
  else if (rc != SQLITE_ROW && rc != SQLITE_DONE) out += std::string("SQL error: ") + sqlite3_errmsg(h) + "\n";
  out += more ? "(more rows than shown: narrow the query)" : "(" + std::to_string(rows) + (rows == 1 ? " row)" : " rows)");
  sqlite3_finalize(st);
  sqlite3_close(h);
  return out;
}

// Los ids que existen, con su disco; los que no, a `bad`.
std::vector<WebTrack> lookup(const std::string& db_path, const Json& ids, const std::set<std::string>& shown,
                             std::vector<std::string>* bad, int* unseen) {
  std::vector<WebTrack> out;
  sqlite3* h = nullptr;
  Deadline dl;
  std::string err;
  if (!open_ro(db_path, &h, &dl, &err)) return out;
  sqlite3_stmt* st = nullptr;
  sqlite3_prepare_v2(h,
                     "SELECT v.title, v.duration, a.artist, a.title, a.year FROM videos v JOIN albums a ON a.id = v.album_id "
                     "WHERE v.yt = ?1 ORDER BY v.official DESC LIMIT 1",
                     -1, &st, nullptr);
  std::set<std::string> seen;
  for (size_t i = 0; st && i < ids.size() && (int)out.size() < kMaxTracks; ++i) {
    std::string yt = trim(ids[i].str());
    if (yt.size() != 11 || !seen.insert(yt).second) {
      if (yt.size() != 11 && !yt.empty()) bad->push_back(yt);
      continue;
    }
    if (!shown.count(yt)) {  // un id que no salió de sus consultas: inventado de memoria
      ++*unseen;
      continue;
    }
    sqlite3_bind_text(st, 1, yt.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) {
      WebTrack t;
      t.yt = yt;
      t.title = (const char*)sqlite3_column_text(st, 0);
      t.duration = sqlite3_column_int(st, 1);
      t.artist = (const char*)sqlite3_column_text(st, 2);
      t.album = (const char*)sqlite3_column_text(st, 3);
      t.year = sqlite3_column_int(st, 4);
      out.push_back(t);
    } else {
      bad->push_back(yt);
    }
    sqlite3_reset(st);
  }
  sqlite3_finalize(st);
  sqlite3_close(h);
  return out;
}

}  // namespace

std::string youtube_list_url(const std::vector<WebTrack>& tracks) {
  std::string ids;
  for (size_t i = 0; i < tracks.size() && i < (size_t)kMaxTracks; ++i) ids += (i ? "," : "") + tracks[i].yt;
  return "https://www.youtube.com/watch_videos?video_ids=" + ids;
}

WebAnswer web_ask(LlmConfig& llm, const std::string& db_path, const std::string& request,
                  const std::atomic<bool>* cancel) {
  WebAnswer a;
  auto t0 = SteadyClock::now();
  std::vector<LlmMsg> msgs = {LlmMsg("system", system_prompt()), LlmMsg("user", request)};
  Json tl = tools();
  LlmOptions o;
  o.tools = &tl;
  o.max_tokens = 2000;
  o.temperature = 0.5f;
  bool listed = false, nudged = false, crowded = false;
  int retries = 0;
  bool hurried = false;
  std::set<std::string> shown;  // los ids que salieron en sus consultas
  for (int round = 0; round < kMaxRounds; ++round) {
    a.rounds = round + 1;
    // Quedan 2 vueltas y no hay lista: que la arme con lo que ya encontró (una vez).
    if (round == kMaxRounds - 2 && !listed && !hurried) {
      hurried = true;
      msgs.push_back(LlmMsg("user", "(Time is almost up: call playlist now with the best video ids you already found.)"));
    }
    LlmReply r = llm_chat(llm, msgs, o, cancel);
    a.tokens_in += r.tokens_in;
    a.tokens_out += r.tokens_out;
    if (!r.ok) {
      // Vacía o un tropiezo de conexión: se repite (hasta 2 veces por pedido).
      if ((r.empty || r.hiccup) && !r.cancelled && retries < 2) {
        ++retries;
        continue;
      }
      // La lista ya estaba: sin el comentario, igual sirve.
      if (listed) {
        a.ok = true;
        break;
      }
      a.error = r.error;
      break;
    }
    if (r.calls.empty()) {
      if (listed) {
        a.text = trim(r.text);
        a.ok = true;
        break;
      }
      if (nudged) {
        a.error = "no playlist";
        a.text = trim(r.text);
        break;
      }
      // Contestó sin armar la lista: una vez se le recuerda.
      nudged = true;
      msgs.push_back(LlmMsg("assistant", r.text));
      msgs.push_back(LlmMsg("user", "(Build the playlist first: find the songs with sql and call playlist.)"));
      continue;
    }
    msgs.push_back(LlmMsg::assistant_calls(r.text, r.calls));
    for (const LlmToolCall& c : r.calls) {
      std::string out;
      if (c.name == "sql") {
        out = run_sql(db_path, c.args["query"].str(), &shown);
        a.trace += "sql: " + c.args["query"].str() + "\n";
      } else if (c.name == "playlist") {
        std::vector<std::string> bad;
        int unseen = 0;
        std::vector<WebTrack> t = lookup(db_path, c.args["videos"], shown, &bad, &unseen);
        // En una lista de varios artistas, a partir del tercer tema de un mismo artista se corta (los modelos chicos
        // no hacen caso), salvo que el visitante haya nombrado los artistas. Si quedan pocos, una vez se le pide más.
        std::map<std::string, int> per;
        for (const WebTrack& w : t) per[w.artist]++;
        size_t cut = 0;
        bool asked = c.args["requested_artists"].boolean();
        if (!asked && per.size() >= 2) {
          std::map<std::string, int> n;
          std::vector<WebTrack> kept;
          for (const WebTrack& w : t)
            if (++n[w.artist] <= 2) kept.push_back(w);
          cut = t.size() - kept.size();
          t.swap(kept);
        }
        if (t.empty()) {
          out = unseen ? "Not done: those ids did not come from your sql results. Only use videos.yt values your queries returned."
                       : "Not done: none of those ids is in videos.yt. Use ids from the videos table.";
        } else if (t.size() < 15 && (cut || unseen) && !crowded && round < kMaxRounds - 2) {  // al final, la corta
          crowded = true;
          out = "Not done: only " + std::to_string(t.size()) + " left (at most 2 songs per artist, and only ids your sql returned)." +
                " Find more with sql and call playlist again with 15 to 30 ids.";
        } else {
          a.tracks = t;
          a.title = trim(c.args["title"].str());
          listed = true;
          std::string who;
          std::set<std::string> named;
          for (const WebTrack& w : t)
            if (named.insert(w.artist).second) who += (who.empty() ? "" : ", ") + w.artist;
          out = "Done: " + std::to_string(t.size()) + " songs in the playlist, by " + who + ".";
          if (cut) out += " Cut " + std::to_string(cut) + " songs (more than 2 by one artist).";
          if (!bad.empty() || unseen) out += " Left out: " + std::to_string(bad.size() + unseen) + " ids that were not in your results.";
          out += " Now answer the visitor, naming only these artists.";
        }
        a.trace += "playlist: " + std::to_string(t.size()) + " ok, " + std::to_string(bad.size()) + " bad, " +
                   std::to_string(unseen) + " invented, " + std::to_string(cut) + " cut\n";
      } else {
        out = "Unknown tool: use sql or playlist.";
      }
      msgs.push_back(LlmMsg::tool_result(c, out));
    }
  }
  if (!a.ok && a.error.empty()) a.error = listed ? "no answer" : "too many steps";
  // Si armó la lista pero no llegó a contestar, la lista sirve igual.
  if (!a.ok && listed && !a.tracks.empty()) a.ok = true;
  a.ms = (int)std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - t0).count();
  return a;
}
