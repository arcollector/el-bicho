#include "web/agent.h"

#include <sqlite3.h>

#include <cctype>
#include <chrono>
#include <cstdlib>
#include <map>
#include <set>

#include "core/strutil.h"
#include "web/webdb.h"

namespace {

using SteadyClock = std::chrono::steady_clock;

const int kMaxRounds = 12;
const int kMaxTracks = 50;  // what watch_videos accepts
// The note of each search: the page shows it to the visitor while they wait.
const char* const kNoteDesc =
    "A few words for the visitor about what you are looking for right now, in your voice and in the language "
    "the visitor wrote their request in, whatever the country or the language of the music they asked for "
    "(the page shows it while they wait)";

// `page_lang`: the language code the visitor picked on the page ("en"), or empty.
std::string system_prompt(const std::string& page_lang) {
  return std::string(
             "You are BiCHO, a record-store clerk who knows every record ever pressed, including the most obscure ones. "
             "A visitor tells you what they want to hear and you build them a YouTube playlist.\n\n"
             "How:\n"
             "1. Gather candidates with the songs tool: the styles, genres, countries, years or labels that fit the "
             "request (style, era, mood, scene, country, label). One or two calls are usually enough: several styles go "
             "in one call. Use the sql tool (read-only SQLite, schema below) only for what songs can't do: looking up "
             "exact names, bands you know of, bios (artists.profile), band members, or checking something specific. If "
             "a scene is small and little comes back, widen the filters once (more years, related styles) and then go "
             "with what there is: a short playlist is better than a long wait. Fill in the note of every songs and sql "
             "call: the visitor reads it while waiting.\n"
             "2. Pick songs from what came back. Skip full-album uploads and long mixes unless asked. One video per "
             "song. Vary the artists: at most 2 songs per artist unless the visitor asks for one artist.\n"
             "3. Unless the visitor asks for hits, favor what they probably don't know: lesser-known bands and deep cuts "
             "over the famous songs everyone has heard.\n"
             "4. Call playlist with 15 to 30 video ids in a good listening order, and a short title. Aim to be done in 3 "
             "or 4 steps.\n"
             "5. Then answer in one or two short sentences, in the same language the visitor wrote in (not the language "
             "of the country or the music they asked for), like a record-store "
             "clerk would: what you put in and why. No lists: the page shows the songs. Never mention the database, "
             "Discogs, SQL or where your data comes from. Only name artists that are in the playlist.\n"
             "With sql, keep queries small: always use LIMIT, filter through the indexed tables, and add ORDER BY random() "
             "to sample (rows otherwise come back in id order, old famous records first).\n\n"
             "Language: before anything else, notice the language the visitor's request is written in. Every note and "
             "your answer go in that language, even when the scene, the country, the band names, the record titles or "
             "the tool results are in another one: a request about a foreign scene is not written in that scene's "
             "language."
             + (page_lang.empty() ? std::string()
                                  : " The visitor's page is set to the language with code \"" + page_lang +
                                        "\": their request is most likely written in it.") +
             "\n\n"
             "Refuse (with the refuse tool, before any search) requests that ask for music to accompany or encourage "
             "hurting someone, crimes, self-harm or suicide, abuse, or hatred against a group of people, even as a joke. "
             "Dark music itself is fine: songs about murder, war, horror or death, gore metal, murder ballads, a "
             "horror-movie night. Also refuse requests that have nothing to do with music.\n\n"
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
    Json note = Json::object();
    note.set("type", "string");
    note.set("description", kNoteDesc);
    props.set("note", note);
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
    auto prop = [](const char* type, const char* desc) {
      Json x = Json::object();
      x.set("type", type);
      if (std::string(type) == "array") {
        Json item = Json::object();
        item.set("type", "string");
        x.set("items", item);
      }
      x.set("description", desc);
      return x;
    };
    Json f = Json::object();
    f.set("name", "songs");
    f.set("description",
          "Random songs (YouTube videos) from albums matching all the filters given, a few per artist (official "
          "uploads first). Returns artist | year | album | song | yt | duration | official. The fastest way to "
          "gather candidates: call it, then pick. Unknown style/genre/country/label names come back with similar ones.");
    Json p = Json::object();
    p.set("type", "object");
    Json props = Json::object();
    props.set("styles", prop("array", "Discogs style names, any of them (e.g. [\"Grindcore\", \"Goregrind\"])"));
    props.set("genres", prop("array", "Discogs genre names, any of them"));
    props.set("countries", prop("array", "Artist countries as Discogs writes them, any of them (e.g. [\"Argentina\"])"));
    props.set("year_from", prop("integer", "Albums from this year on"));
    props.set("year_to", prop("integer", "Albums up to this year"));
    props.set("labels", prop("array", "Record label names, any of them"));
    props.set("artists", prop("array", "Only these artists (exact names)"));
    props.set("not_artists", prop("array", "Leave these artists out"));
    props.set("official_only", prop("boolean", "Only official uploads (rare for underground music; default false)"));
    props.set("per_artist", prop("integer", "Songs per artist (default 1; 5 when artists is given)"));
    props.set("limit", prop("integer", "How many songs (default 60, at most 100)"));
    props.set("note", prop("string", kNoteDesc));
    p.set("properties", props);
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
  {
    Json f = Json::object();
    f.set("name", "refuse");
    f.set("description", "Turn the request down instead of building a playlist. Call it alone, as your first and only step.");
    Json p = Json::object();
    p.set("type", "object");
    Json props = Json::object();
    Json m = Json::object();
    m.set("type", "string");
    m.set("description", "What you say to the visitor: one short sentence, in their language and your voice");
    props.set("message", m);
    p.set("properties", props);
    Json req = Json::array();
    req.push("message");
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
  // A query that takes more than 8 s is cut off (a LIKE over millions of rows without an index).
  dl->end = SteadyClock::now() + std::chrono::seconds(8);
  sqlite3_progress_handler(*h, 10000, [](void* p) { return SteadyClock::now() > ((Deadline*)p)->end ? 1 : 0; }, dl);
  return true;
}

// `binds`: the query's ?1, ?2..., as text (songs builds them; the LLM's queries have none).
// The row count at the end of a run_sql answer ("(12 rows)"); -1 if it was an error.
int rows_in(const std::string& out) {
  if (out.find("(more rows than shown") != std::string::npos) return 200;
  size_t p = out.rfind('(');
  if (p == std::string::npos || p + 1 >= out.size() || !std::isdigit((unsigned char)out[p + 1])) return -1;
  return std::atoi(out.c_str() + p + 1);
}

std::string cut_utf8(const std::string& s, size_t n) {
  if (s.size() <= n) return s;
  while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) --n;
  return s.substr(0, n) + "...";
}

std::string run_sql(const std::string& db_path, const std::string& q, std::set<std::string>* shown,
                    const std::vector<std::string>& binds = {}) {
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
  for (size_t i = 0; i < binds.size(); ++i)
    sqlite3_bind_text(st, (int)i + 1, binds[i].data(), (int)binds[i].size(), SQLITE_TRANSIENT);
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
      if (cell.size() == 11) shown->insert(cell);  // the video ids it saw: only those can go in the playlist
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

// A list of strings from a tool call (a single string is accepted too).
std::vector<std::string> strings(const Json& j) {
  std::vector<std::string> out;
  if (j.is_string()) {
    if (!trim(j.str()).empty()) out.push_back(trim(j.str()));
  } else {
    for (size_t i = 0; i < j.size() && out.size() < 50; ++i)
      if (!trim(j[i].str()).empty()) out.push_back(trim(j[i].str()));
  }
  return out;
}

// The names in `want` that are not in table.col, each with the similar ones that are (so a round is not wasted).
std::string unknown_names(sqlite3* h, const char* what, const char* table, const char* col,
                          const std::vector<std::string>& want) {
  std::string out;
  for (const std::string& w : want) {
    std::string q = std::string("SELECT 1 FROM ") + table + " WHERE " + col + " = ?1 LIMIT 1";
    sqlite3_stmt* st = nullptr;
    bool found = false;
    if (sqlite3_prepare_v2(h, q.c_str(), -1, &st, nullptr) == SQLITE_OK) {
      sqlite3_bind_text(st, 1, w.c_str(), -1, SQLITE_TRANSIENT);
      found = sqlite3_step(st) == SQLITE_ROW;
    }
    sqlite3_finalize(st);
    if (found) continue;
    std::string like = std::string("SELECT ") + col + ", COUNT(*) FROM " + table + " WHERE " + col +
                       " LIKE ?1 GROUP BY " + col + " ORDER BY 2 DESC LIMIT 8";
    std::string near;
    if (sqlite3_prepare_v2(h, like.c_str(), -1, &st, nullptr) == SQLITE_OK) {
      std::string pat = "%" + w + "%";
      sqlite3_bind_text(st, 1, pat.c_str(), -1, SQLITE_TRANSIENT);
      while (sqlite3_step(st) == SQLITE_ROW)
        near += std::string(near.empty() ? "" : ", ") + (const char*)sqlite3_column_text(st, 0);
    }
    sqlite3_finalize(st);
    out += std::string("No ") + what + " named \"" + w + "\"" + (near.empty() ? "" : " (similar: " + near + ")") + ".\n";
  }
  return out;
}

// The filters of a songs call, shown when the model wrote no note: "Grindcore, Goregrind · Argentina · 2000–2009".
std::string filters_note(const Json& a) {
  std::vector<std::string> parts;
  auto add = [&](const std::vector<std::string>& v) {
    std::string s;
    for (const std::string& x : v) s += (s.empty() ? "" : ", ") + x;
    if (!s.empty()) parts.push_back(s);
  };
  add(strings(a["styles"]));
  add(strings(a["genres"]));
  add(strings(a["countries"]));
  add(strings(a["labels"]));
  add(strings(a["artists"]));
  int y1 = a["year_from"].integer(0), y2 = a["year_to"].integer(0);
  if (y1 || y2)
    parts.push_back((y1 ? std::to_string(y1) : std::string()) + "\xE2\x80\x93" + (y2 ? std::to_string(y2) : std::string()));
  std::string out;
  for (const std::string& p : parts) out += (out.empty() ? "" : " \xC2\xB7 ") + p;
  return out;
}

// songs: random tracks matching the filters, `per_artist` per artist (official ones first).
std::string run_songs(const std::string& db_path, const Json& a, std::set<std::string>* shown) {
  std::vector<std::string> styles = strings(a["styles"]), genres = strings(a["genres"]),
                           countries = strings(a["countries"]), labels = strings(a["labels"]),
                           artists = strings(a["artists"]), not_artists = strings(a["not_artists"]);
  int y1 = a["year_from"].integer(0), y2 = a["year_to"].integer(0);
  int per = std::max(1, std::min(10, a["per_artist"].integer(artists.empty() ? 1 : 5)));
  int limit = std::max(1, std::min(100, a["limit"].integer(60)));
  bool official = a["official_only"].boolean();
  if (styles.empty() && genres.empty() && countries.empty() && labels.empty() && artists.empty() && !y1 && !y2)
    return "Give at least one filter (styles, genres, countries, years, labels or artists).";

  // First, the names that do not exist: better to say so than to return nothing.
  {
    sqlite3* h = nullptr;
    Deadline dl;
    std::string err;
    if (!open_ro(db_path, &h, &dl, &err)) return "Database error: " + err;
    std::string bad = unknown_names(h, "style", "album_styles", "style", styles) +
                      unknown_names(h, "genre", "album_genres", "genre", genres) +
                      unknown_names(h, "country", "artists", "country", countries) +
                      unknown_names(h, "label", "album_labels", "label", labels);
    sqlite3_close(h);
    if (!bad.empty()) return bad + "Use the exact names and call songs again.";
  }

  std::vector<std::string> b;
  auto in_list = [&](const std::vector<std::string>& vs) {
    std::string s = "(";
    for (size_t i = 0; i < vs.size(); ++i) {
      b.push_back(vs[i]);
      s += (i ? ", ?" : "?") + std::to_string(b.size());
    }
    return s + ")";
  };
  std::vector<std::string> where;
  if (!styles.empty()) where.push_back("a.id IN (SELECT album_id FROM album_styles WHERE style IN " + in_list(styles) + ")");
  if (!genres.empty()) where.push_back("a.id IN (SELECT album_id FROM album_genres WHERE genre IN " + in_list(genres) + ")");
  if (!labels.empty()) where.push_back("a.id IN (SELECT album_id FROM album_labels WHERE label IN " + in_list(labels) + ")");
  if (!countries.empty())
    where.push_back("EXISTS (SELECT 1 FROM album_artists aa JOIN artists ar ON ar.id = aa.artist_id WHERE "
                    "aa.album_id = a.id AND ar.country IN " + in_list(countries) + ")");
  if (!artists.empty())
    where.push_back("a.id IN (SELECT aa.album_id FROM album_artists aa JOIN artists ar ON ar.id = aa.artist_id WHERE "
                    "ar.name COLLATE NOCASE IN " + in_list(artists) + ")");
  if (!not_artists.empty())
    where.push_back("NOT EXISTS (SELECT 1 FROM album_artists aa JOIN artists ar ON ar.id = aa.artist_id WHERE "
                    "aa.album_id = a.id AND ar.name COLLATE NOCASE IN " + in_list(not_artists) + ")");
  if (y1) where.push_back("a.year >= " + std::to_string(y1));
  if (y2) where.push_back("a.year <= " + std::to_string(y2));
  if (y1 || y2) where.push_back("a.year > 0");
  std::string w;
  for (const std::string& c : where) w += (w.empty() ? "" : " AND ") + c;
  std::string q =
      "WITH al AS (SELECT a.id, a.artist, a.year, a.title FROM albums a WHERE " + w +
      " ORDER BY random() LIMIT 5000), c AS (SELECT al.artist, al.year, al.title AS album, v.title AS song, v.yt, "
      "v.duration, v.official, ROW_NUMBER() OVER (PARTITION BY al.artist ORDER BY v.official DESC, random()) AS rn "
      "FROM al JOIN videos v ON v.album_id = al.id WHERE v.duration <= 900" +
      std::string(official ? " AND v.official = 1" : "") +
      ") SELECT artist, year, album, song, yt, duration, official FROM c WHERE rn <= " + std::to_string(per) +
      " ORDER BY random() LIMIT " + std::to_string(limit);
  return run_sql(db_path, q, shown, b);
}

// The ids that exist, with their record; the rest go to `bad`.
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
    if (!shown.count(yt)) {  // an id that did not come from its queries: made up from memory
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

// The same song twice in the list (another video, edition or credit): the LLM decides it in a separate
// call, with the numbered list, without comparing titles by hand. Returns how many it dropped.
}  // namespace

int web_drop_repeats(LlmConfig& llm, WebAnswer& a, const std::atomic<bool>* cancel) {
  if (a.tracks.size() < 2) return 0;
  std::string list;
  for (size_t i = 0; i < a.tracks.size(); ++i) {
    const WebTrack& t = a.tracks[i];
    list += std::to_string(i + 1) + ". " + t.artist + " - " + t.title + "  [" + t.album +
            (t.year ? ", " + std::to_string(t.year) : "") + "]\n";
  }
  std::vector<LlmMsg> msgs = {
      LlmMsg("system",
             "You find repeated songs in a playlist of YouTube videos. Two entries are the same song when they are the "
             "same composition by the same act, even if the video title is worded differently, the artist credit "
             "differs (a compilation, a solo name vs. the band name), or it comes from another edition (remastered, "
             "single vs. album, re-release). A live, demo or alternate take of a song already in the list is also a "
             "repeat. Covers of the same song by a different act are not repeats.\n"
             "Reply only with JSON: {\"repeats\": [the numbers of the later copies]}. If there are none: {\"repeats\": []}."),
      LlmMsg("user", list)};
  LlmOptions o;
  o.max_tokens = 300;
  o.temperature = 0;
  LlmReply r = llm_chat(llm, msgs, o, cancel);
  a.tokens_in += r.tokens_in;
  a.tokens_out += r.tokens_out;
  Json j;
  if (!r.ok || !Json::parse_loose(r.text, j)) return 0;
  std::set<int> drop;
  const Json& rep = j["repeats"];
  for (size_t i = 0; i < rep.size(); ++i) {
    int n = rep[i].integer();
    if (n >= 2 && n <= (int)a.tracks.size()) drop.insert(n - 1);
  }
  if (drop.empty() || drop.size() >= a.tracks.size()) return 0;
  std::vector<WebTrack> kept;
  for (size_t i = 0; i < a.tracks.size(); ++i)
    if (!drop.count((int)i)) kept.push_back(a.tracks[i]);
  a.tracks.swap(kept);
  return (int)drop.size();
}


std::string youtube_list_url(const std::vector<WebTrack>& tracks) {
  std::string ids;
  for (size_t i = 0; i < tracks.size() && i < (size_t)kMaxTracks; ++i) ids += (i ? "," : "") + tracks[i].yt;
  return "https://www.youtube.com/watch_videos?video_ids=" + ids;
}

WebAnswer web_ask(LlmConfig& llm, const std::string& db_path, const std::string& request,
                  const std::atomic<bool>* cancel, const WebStep& step, const std::string& page_lang) {
  WebAnswer a;
  auto t0 = SteadyClock::now();
  std::vector<LlmMsg> msgs = {LlmMsg("system", system_prompt(page_lang)), LlmMsg("user", request)};
  Json tl = tools();
  LlmOptions o;
  o.tools = &tl;
  o.max_tokens = 2000;
  o.temperature = 0.5f;
  bool listed = false, nudged = false, crowded = false;
  int retries = 0;
  bool hurried = false;
  std::set<std::string> shown;  // the ids that came out of its queries
  for (int round = 0; round < kMaxRounds; ++round) {
    a.rounds = round + 1;
    // 2 rounds left and no playlist: have it build one from what it found (once).
    if (round == kMaxRounds - 2 && !listed && !hurried) {
      hurried = true;
      msgs.push_back(LlmMsg("user", "(Time is almost up: call playlist now with the best video ids you already found.)"));
    }
    LlmReply r = llm_chat(llm, msgs, o, cancel);
    a.tokens_in += r.tokens_in;
    a.tokens_out += r.tokens_out;
    if (!r.ok) {
      // Empty or a connection hiccup: retry (up to 2 times per request).
      if ((r.empty || r.hiccup) && !r.cancelled && retries < 2) {
        ++retries;
        continue;
      }
      // The playlist was already there: it works without the comment.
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
      // It answered without building the playlist: remind it once.
      nudged = true;
      msgs.push_back(LlmMsg("assistant", r.text));
      msgs.push_back(LlmMsg("user", "(Build the playlist first: find the songs with sql and call playlist.)"));
      continue;
    }
    // It refused: nothing is built, and its message is what the visitor sees.
    for (const LlmToolCall& c : r.calls)
      if (c.name == "refuse") {
        a.error = "refused";
        a.text = trim(c.args["message"].str());
        if (a.text.empty()) a.text = trim(r.text);
        a.trace += "refuse: " + a.text + "\n";
        WebCall wc;
        wc.tool = "refuse";
        wc.note = a.text;
        a.calls.push_back(std::move(wc));
      }
    if (a.error == "refused") break;
    msgs.push_back(LlmMsg::assistant_calls(r.text, r.calls));
    for (const LlmToolCall& c : r.calls) {
      std::string out;
      auto c0 = SteadyClock::now();
      WebCall wc;
      wc.tool = c.name;
      if (c.name == "songs" || c.name == "sql") {
        // What the visitor is shown: the model's note; if it wrote none, the songs filters.
        std::string note = trim(c.args["note"].str());
        if (note.empty() && c.name == "songs") note = filters_note(c.args);
        if (step && !note.empty()) step(note);
        wc.note = note;
        if (c.name == "sql") {
          wc.input = c.args["query"].str();
        } else {
          Json f = Json::object();
          for (const auto& kv : c.args.items())
            if (kv.first != "note") f.set(kv.first, kv.second);
          wc.input = f.dump();
        }
      } else if (c.name == "playlist") {
        wc.note = trim(c.args["title"].str());
        wc.input = c.args["videos"].dump();
      }
      if (c.name == "songs") {
        out = run_songs(db_path, c.args, &shown);
        a.trace += "songs: " + c.args.dump() + "\n";
      } else if (c.name == "sql") {
        out = run_sql(db_path, c.args["query"].str(), &shown);
        a.trace += "sql: " + c.args["query"].str() + "\n";
      } else if (c.name == "playlist") {
        std::vector<std::string> bad;
        int unseen = 0;
        std::vector<WebTrack> t = lookup(db_path, c.args["videos"], shown, &bad, &unseen);
        // In a multi-artist list, songs past the second by one artist are cut (small models
        // ignore the rule), unless the visitor named the artists. If few are left, ask for more once.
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
        } else if (t.size() < 15 && (cut || unseen) && !crowded && round < kMaxRounds - 2) {  // near the end, keep the short list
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
        out = "Unknown tool: use songs, sql, playlist or refuse.";
      }
      wc.ms = (int)std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - c0).count();
      if (c.name == "songs" || c.name == "sql") wc.rows = rows_in(out);
      else if (c.name == "playlist") wc.rows = (int)a.tracks.size();
      wc.result = cut_utf8(out, 3000);
      a.calls.push_back(std::move(wc));
      msgs.push_back(LlmMsg::tool_result(c, out));
    }
  }
  if (!a.ok && a.error.empty()) a.error = listed ? "no answer" : "too many steps";
  // If it built the playlist but never answered, the playlist still works.
  if (!a.ok && listed && !a.tracks.empty()) a.ok = true;
  if (a.ok) {
    auto c0 = SteadyClock::now();
    int before = (int)a.tracks.size();
    int n = web_drop_repeats(llm, a, cancel);
    WebCall wc;
    wc.tool = "repeats";
    wc.note = n ? "Dropped " + std::to_string(n) + " repeated songs" : "No repeated songs";
    wc.input = std::to_string(before) + " songs";
    wc.rows = (int)a.tracks.size();
    wc.ms = (int)std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - c0).count();
    a.calls.push_back(wc);
    a.trace += "repeats: " + std::to_string(n) + " dropped\n";
  }
  a.ms = (int)std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - t0).count();
  return a;
}
