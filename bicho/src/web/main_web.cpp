// bicho-web: the web bicho's server (Linux, on the VPS, behind Caddy).
//   bicho-web build discogs_YYYYMMDD_masters.xml.gz [..._releases.xml.gz] [..._artists.xml.gz] web.db
//   bicho-web ask   [--db web.db] [--ini bicho.ini] [--model provider:model] [--lang en] [--out answer.json] "request"
//   bicho-web eval  [--db web.db] [--ini bicho.ini] [--model ...] [--jobs 4] [--out eval-out.txt] web/eval.txt
//   bicho-web serve [--db web.db] [--ini bicho.ini] [--model ...] [--port 8080] [--host 127.0.0.1]
//                   [--public folder] [--log web-log.db] [--per-ip 3] [--cap-usd 5] [--busy 8]
//                   [--admin-pass x] [--admin-secret y] [--tests eval.txt]   (without a password, the /admin panel does not work)
// LLM keys: the ones in bicho.ini (--ini) or the variables DEEPSEEK_KEY, OPENROUTER_KEY, OPENAI_KEY, NVIDIA_KEY.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sqlite3.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <mbedtls/sha256.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "core/config.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/strutil.h"
#include "llm/client.h"
#include "os/fs.h"
#include "web/agent.h"
#include "web/webdb.h"

namespace {

struct Opts {
  std::string db = "web.db", ini, model = "deepseek:deepseek-chat", host = "127.0.0.1", pub = "public",
              log = "web-log.db", out = "eval-out.txt", admin_pass, admin_secret, tests, lang;
  int port = 8080, per_ip = 3, busy = 8, jobs = 4;
  double cap_usd = 5;
  std::vector<std::string> rest;
};

Opts parse(int argc, char** argv, int from) {
  Opts o;
  for (int i = from; i < argc; ++i) {
    std::string a = argv[i];
    auto val = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
    if (a == "--db") o.db = val();
    else if (a == "--ini") o.ini = val();
    else if (a == "--model") o.model = val();
    else if (a == "--host") o.host = val();
    else if (a == "--port") o.port = std::atoi(val().c_str());
    else if (a == "--public") o.pub = val();
    else if (a == "--log") o.log = val();
    else if (a == "--per-ip") o.per_ip = std::atoi(val().c_str());
    else if (a == "--busy") o.busy = std::atoi(val().c_str());
    else if (a == "--jobs") o.jobs = std::atoi(val().c_str());
    else if (a == "--out") o.out = val();
    else if (a == "--cap-usd") o.cap_usd = std::atof(val().c_str());
    else if (a == "--admin-pass") o.admin_pass = val();
    else if (a == "--admin-secret") o.admin_secret = val();
    else if (a == "--tests") o.tests = val();
    else if (a == "--lang") o.lang = val();
    else o.rest.push_back(a);
  }
  if (o.admin_pass.empty())
    if (const char* v = std::getenv("BICHO_ADMIN_PASS"); v) o.admin_pass = v;
  if (o.admin_secret.empty())
    if (const char* v = std::getenv("BICHO_ADMIN_SECRET"); v) o.admin_secret = v;
  return o;
}

void keys_from_env(Config& cfg) {
  auto env = [](const char* n, std::string& dst) {
    if (const char* v = std::getenv(n); v && *v) dst = v;
  };
  env("DEEPSEEK_KEY", cfg.deepseek_key);
  env("OPENROUTER_KEY", cfg.openrouter_key);
  env("OPENAI_KEY", cfg.openai_key);
  env("NVIDIA_KEY", cfg.nvidia_key);
}

LlmConfig make_llm(const Opts& o) {
  Config cfg;
  if (!o.ini.empty()) cfg.load(o.ini);
  keys_from_env(cfg);
  LlmConfig c = llm_config(cfg, o.model);
  c.timeout_ms = 60000;
  return c;
}

Json answer_json(const WebAnswer& a) {
  Json j = Json::object();
  j.set("ok", a.ok);
  j.set("text", a.text);
  j.set("title", a.title);
  if (!a.tracks.empty()) j.set("url", youtube_list_url(a.tracks));
  Json ts = Json::array();
  for (const WebTrack& t : a.tracks) {
    Json x = Json::object();
    x.set("yt", t.yt);
    x.set("artist", t.artist);
    x.set("title", t.title);
    x.set("album", t.album);
    x.set("year", t.year);
    x.set("duration", t.duration);
    ts.push(x);
  }
  j.set("tracks", ts);
  if (!a.ok) j.set("error", a.error);
  return j;
}

int cmd_build(const Opts& o) {
  // Dumps are recognized by name (discogs_YYYYMMDD_masters/releases/artists.xml.gz); the last one is the db.
  WebDbInputs in;
  for (size_t i = 0; i + 1 < o.rest.size(); ++i) {
    const std::string& p = o.rest[i];
    if (p.find("masters") != std::string::npos) in.masters = p;
    else if (p.find("releases") != std::string::npos) in.releases = p;
    else if (p.find("artists") != std::string::npos) in.artists = p;
  }
  if (o.rest.size() < 2 || in.masters.empty()) {
    std::fprintf(stderr, "usage: bicho-web build discogs_*_masters.xml.gz [discogs_*_releases.xml.gz] "
                         "[discogs_*_artists.xml.gz] web.db\n");
    return 2;
  }
  std::string err;
  WebDbStats st;
  time_t t0 = std::time(nullptr);
  std::string last;
  bool ok = webdb_build(in, o.rest.back(), nullptr,
                        [&](const char* stage, int64_t b, int64_t total, const WebDbStats& s) {
                          if (last != stage) {
                            if (!last.empty()) std::fprintf(stderr, "\n");
                            last = stage;
                            std::fprintf(stderr, "%s (%lld s)\n", stage, (long long)(std::time(nullptr) - t0));
                          }
                          if (total)
                            std::fprintf(stderr, "\r%3d%%  %lld albums, %lld releases, %lld artists",
                                         (int)(b * 100 / total), (long long)s.albums, (long long)s.releases,
                                         (long long)s.artists);
                        },
                        &st, &err);
  std::fprintf(stderr, "\n");
  if (!ok) {
    std::fprintf(stderr, "error: %s\n", err.c_str());
    return 1;
  }
  std::printf("masters: %lld\nreleases: %lld (main of a master: %lld, without master: %lld)\nalbums: %lld\n"
              "artists: %lld (bios: %lld, band members: %lld)\nvideos: %lld (official: %lld)\n%lld s\n",
              (long long)st.masters, (long long)st.releases, (long long)st.main_releases,
              (long long)st.single_releases, (long long)st.albums, (long long)st.artists, (long long)st.profiles,
              (long long)st.members, (long long)st.videos, (long long)st.official,
              (long long)(std::time(nullptr) - t0));
  return 0;
}

int cmd_ask(const Opts& o) {
  if (o.rest.size() != 1) {
    std::fprintf(stderr, "usage: bicho-web ask [--db web.db] [--ini bicho.ini] [--model p:m] [--lang en] [--out answer.json] \"request\"\n");
    return 2;
  }
  LlmConfig llm = make_llm(o);
  if (llm.kind == LlmKind::None) {
    std::fprintf(stderr, "no LLM: give --ini or a key variable, and --model\n");
    return 2;
  }
  WebAnswer a = web_ask(llm, o.db, o.rest[0], nullptr,
                        [](const std::string& note) { std::fprintf(stderr, "> %s\n", note.c_str()); }, o.lang);
  std::fprintf(stderr, "%s", a.trace.c_str());
  std::fprintf(stderr, "%d ms, %d rounds, %d tokens in, %d out\n", a.ms, a.rounds, a.tokens_in, a.tokens_out);
  if (!a.ok) std::fprintf(stderr, "error: %s\n", a.error.c_str());
  std::printf("%s\n\n%s\n", a.title.c_str(), a.text.c_str());
  for (size_t i = 0; i < a.tracks.size(); ++i) {
    const WebTrack& t = a.tracks[i];
    std::printf("%2zu. %s - %s  [%s, %d]  %s\n", i + 1, t.artist.c_str(), t.title.c_str(), t.album.c_str(), t.year,
                t.yt.c_str());
  }
  if (!a.tracks.empty()) std::printf("\n%s\n", youtube_list_url(a.tracks).c_str());
  // --out: the answer as the page gets it (for the page's ready-made examples).
  if (!o.out.empty() && a.ok && !write_file_atomic(o.out, answer_json(a).dump())) {
    std::fprintf(stderr, "can't write %s\n", o.out.c_str());
    return 1;
  }
  return a.ok ? 0 : 1;
}

// The fixed test: each line of the file is a request (not the empty ones or those starting with #). Runs
// --jobs at a time and writes one line per request, the summary, and the full playlists to --out.
int cmd_eval(const Opts& o) {
  if (o.rest.size() != 1) {
    std::fprintf(stderr, "usage: bicho-web eval [--db] [--ini] [--model p:m] [--jobs 4] [--out eval-out.txt] requests.txt\n");
    return 2;
  }
  std::string text;
  if (!read_file(o.rest[0], text)) {
    std::fprintf(stderr, "can't read %s\n", o.rest[0].c_str());
    return 2;
  }
  std::vector<std::string> qs;
  for (const std::string& l : split(text, '\n')) {
    std::string q = trim(l);
    if (!q.empty() && q[0] != '#') qs.push_back(q);
  }
  LlmConfig llm = make_llm(o);
  if (llm.kind == LlmKind::None) {
    std::fprintf(stderr, "no LLM: give --ini or a key variable, and --model\n");
    return 2;
  }
  std::vector<WebAnswer> res(qs.size());
  std::atomic<size_t> next{0};
  std::vector<std::thread> pool;
  for (int j = 0; j < std::max(1, o.jobs); ++j)
    pool.emplace_back([&]() {
      for (size_t i; (i = next.fetch_add(1)) < qs.size();) {
        LlmConfig c = llm;
        res[i] = web_ask(c, o.db, qs[i]);
        std::fprintf(stderr, ".");
      }
    });
  for (std::thread& t : pool) t.join();
  std::fprintf(stderr, "\n");

  std::string out;
  int ok = 0;
  long long tin = 0, tout = 0;
  std::vector<int> times;
  std::printf("%-4s %-46s %6s %3s %4s %4s %3s %8s\n", "ok", "request", "s", "rnd", "trk", "art", "max", "tokens");
  for (size_t i = 0; i < qs.size(); ++i) {
    const WebAnswer& a = res[i];
    std::map<std::string, int> per;
    int mx = 0;
    for (const WebTrack& t : a.tracks) mx = std::max(mx, ++per[t.artist]);
    ok += a.ok;
    tin += a.tokens_in;
    tout += a.tokens_out;
    times.push_back(a.ms);
    std::string q = qs[i].size() > 46 ? qs[i].substr(0, 43) + "..." : qs[i];
    std::printf("%-4s %-46s %6.1f %3d %4zu %4zu %3d %8d%s%s\n", a.ok ? "ok" : "FAIL", q.c_str(), a.ms / 1000.0, a.rounds,
                a.tracks.size(), per.size(), mx, a.tokens_in + a.tokens_out, a.ok ? "" : "  ", a.ok ? "" : a.error.c_str());
    out += "### " + qs[i] + "\n" + (a.ok ? "" : "ERROR: " + a.error + "\n") + a.title + "\n" + a.text + "\n";
    for (const WebTrack& t : a.tracks)
      out += "  " + t.artist + " - " + t.title + "  [" + t.album + ", " + std::to_string(t.year) + "]\n";
    out += "\n" + a.trace + "\n";
  }
  std::sort(times.begin(), times.end());
  std::printf("\n%d/%zu ok, median %.1f s, max %.1f s, tokens %lld in + %lld out\n", ok, qs.size(),
              times.empty() ? 0 : times[times.size() / 2] / 1000.0, times.empty() ? 0 : times.back() / 1000.0, tin, tout);
  if (!write_file_atomic(o.out, out)) std::fprintf(stderr, "can't write %s\n", o.out.c_str());
  return 0;
}

// Repeat-filter test: each line "artist | title | record | year"; says which ones it would drop.
int cmd_repeats(const Opts& o) {
  std::string text;
  if (o.rest.size() != 1 || !read_file(o.rest[0], text)) {
    std::fprintf(stderr, "usage: bicho-web repeats [--ini] [--model p:m] songs.txt   (artist | title | album | year)\n");
    return 2;
  }
  WebAnswer a;
  for (const std::string& l : split(text, '\n')) {
    std::vector<std::string> f = split(l, '|');
    if (f.size() < 2) continue;
    WebTrack t;
    t.artist = trim(f[0]);
    t.title = trim(f[1]);
    if (f.size() > 2) t.album = trim(f[2]);
    if (f.size() > 3) t.year = std::atoi(trim(f[3]).c_str());
    t.yt = std::to_string(a.tracks.size() + 1);
    a.tracks.push_back(t);
  }
  LlmConfig llm = make_llm(o);
  std::vector<WebTrack> before = a.tracks;
  int n = web_drop_repeats(llm, a);
  std::set<std::string> kept;
  for (const WebTrack& t : a.tracks) kept.insert(t.yt);
  for (const WebTrack& t : before)
    std::printf("%s %s - %s\n", kept.count(t.yt) ? "   " : "OUT", t.artist.c_str(), t.title.c_str());
  std::printf("%d dropped, %d tokens\n", n, a.tokens_in + a.tokens_out);
  return 0;
}

// --- The server --------------------------------------------------------------------------------------

// One log query, with just what is needed.
struct Stmt {
  sqlite3_stmt* st = nullptr;
  Stmt(sqlite3* db, const std::string& sql) {
    if (db) sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr);
  }
  ~Stmt() { sqlite3_finalize(st); }
  Stmt& bind(int i, const std::string& s) {
    sqlite3_bind_text(st, i, s.c_str(), (int)s.size(), SQLITE_TRANSIENT);
    return *this;
  }
  Stmt& bind(int i, long long v) {
    sqlite3_bind_int64(st, i, (sqlite3_int64)v);
    return *this;
  }
  Stmt& bind(int i, int v) { return bind(i, (long long)v); }
  Stmt& bind(int i, double v) {
    sqlite3_bind_double(st, i, v);
    return *this;
  }
  bool row() { return st && sqlite3_step(st) == SQLITE_ROW; }
  void run() {
    if (st) sqlite3_step(st);
  }
  long long i(int c) { return sqlite3_column_int64(st, c); }
  double d(int c) { return sqlite3_column_double(st, c); }
  std::string s(int c) {
    const unsigned char* v = sqlite3_column_text(st, c);
    return v ? std::string((const char*)v, (size_t)sqlite3_column_bytes(st, c)) : "";
  }
};

// What the panel changes (saved in the log, applies at once).
struct Settings {
  std::string model;
  int per_ip = 3;
  double cap_usd = 5;                     // what may be spent per day (UTC)
  bool online = true;                     // off: the page says it will be back soon
  double price_in = 0.28, price_out = 0.42;  // USD per million tokens
};

struct Request {
  std::string method, path, body, ip, cookie;
  std::map<std::string, std::string> query;
  bool stream = false, https = false;
};

std::string url_decode(const std::string& s) {
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '+') out += ' ';
    else if (s[i] == '%' && i + 2 < s.size() && std::isxdigit((unsigned char)s[i + 1]) &&
             std::isxdigit((unsigned char)s[i + 2])) {
      out += (char)std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16);
      i += 2;
    } else out += s[i];
  }
  return out;
}

std::string hex(const unsigned char* p, size_t n) {
  static const char* d = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; ++i) {
    s += d[p[i] >> 4];
    s += d[p[i] & 15];
  }
  return s;
}

std::string random_hex(size_t bytes) {
  std::vector<unsigned char> b(bytes);
  FILE* f = std::fopen("/dev/urandom", "rb");
  if (f) {
    size_t got = std::fread(b.data(), 1, bytes, f);
    (void)got;
    std::fclose(f);
  }
  return hex(b.data(), bytes);
}

std::string sha256_hex(const std::string& s, size_t bytes = 32) {
  unsigned char out[32];
  mbedtls_sha256((const unsigned char*)s.data(), s.size(), out, 0);
  return hex(out, std::min<size_t>(bytes, 32));
}

// The models the panel offers (another one can be typed).
const char* kModels[] = {"deepseek:deepseek-chat", "deepseek:deepseek-reasoner", "openrouter:deepseek/deepseek-chat",
                         "openrouter:openai/gpt-5.4-nano"};

struct Server {
  Opts o;
  Config cfg;
  LlmConfig llm;
  Settings set;
  std::string secret;                 // for the visitor hash (the hash changes every day)
  std::mutex mu;                      // everything below and the log
  std::map<std::string, int> asking;  // requests in flight per IP (hash), so several cannot sneak in at once
  std::map<std::string, time_t> sessions;  // panel sessions: token -> expiry
  int today = 0;
  std::atomic<int> running{0};
  sqlite3* log = nullptr;
  time_t started = std::time(nullptr);
  // The fixed test running from the panel.
  bool testing = false;
  int test_done = 0, test_total = 0;

  static int day() { return (int)(std::time(nullptr) / 86400); }

  void exec(const char* sql) { sqlite3_exec(log, sql, nullptr, nullptr, nullptr); }

  std::string get_setting(const std::string& k, const std::string& def) {
    Stmt q(log, "SELECT v FROM settings WHERE k = ?1");
    q.bind(1, k);
    return q.row() ? q.s(0) : def;
  }

  void put_setting(const std::string& k, const std::string& v) {
    Stmt(log, "INSERT OR REPLACE INTO settings(k, v) VALUES(?1, ?2)").bind(1, k).bind(2, v).run();
  }

  void open_log() {
    if (sqlite3_open_v2(o.log.c_str(), &log, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
                        nullptr) != SQLITE_OK) {
      std::fprintf(stderr, "can't open the log %s\n", o.log.c_str());
      sqlite3_close(log);
      log = nullptr;
      return;
    }
    exec("PRAGMA journal_mode=WAL");
    // What was asked and what came out. Of the visitor, only a hash that changes daily (to count visitors).
    exec("CREATE TABLE IF NOT EXISTS asks(at INTEGER, q TEXT, ok INTEGER, n INTEGER, title TEXT, text TEXT, "
         "ms INTEGER, rounds INTEGER, tokens_in INTEGER, tokens_out INTEGER, error TEXT, trace TEXT)");
    for (const char* c : {"model TEXT", "cost REAL DEFAULT 0", "visitor TEXT", "rating INTEGER DEFAULT 0",
                          "rated_at INTEGER", "tracks TEXT", "calls TEXT"})
      exec(("ALTER TABLE asks ADD COLUMN " + std::string(c)).c_str());  // fails if it is already there: no matter
    exec("CREATE INDEX IF NOT EXISTS asks_at ON asks(at)");
    exec("CREATE TABLE IF NOT EXISTS settings(k TEXT PRIMARY KEY, v TEXT)");
    exec("CREATE TABLE IF NOT EXISTS tests(q TEXT PRIMARY KEY, added INTEGER, from_ask INTEGER)");
    exec("CREATE TABLE IF NOT EXISTS test_runs(id INTEGER PRIMARY KEY, at INTEGER, model TEXT, total INTEGER, "
         "ok INTEGER, median_ms INTEGER, tokens INTEGER, cost REAL, done INTEGER DEFAULT 0)");
    exec("CREATE TABLE IF NOT EXISTS test_results(run INTEGER, q TEXT, ok INTEGER, n INTEGER, artists INTEGER, "
         "ms INTEGER, cost REAL, error TEXT, title TEXT)");
    // The per-IP limit: the playlists that came out (in the last 24 h) and blocked IPs with their expiry.
    // The IP is not stored: a hash with the secret.
    exec("CREATE TABLE IF NOT EXISTS ip_lists(ip TEXT, at INTEGER)");
    exec("CREATE INDEX IF NOT EXISTS ip_lists_ip ON ip_lists(ip, at)");
    exec("CREATE TABLE IF NOT EXISTS ip_blocks(ip TEXT PRIMARY KEY, until INTEGER)");
    // Each time the page is opened (the page itself reports it): the visitor as in asks, the referring site,
    // whether it is a phone and whether it is the installed app.
    exec("CREATE TABLE IF NOT EXISTS visits(at INTEGER, visitor TEXT, ref TEXT, mobile INTEGER, app INTEGER)");
    exec("CREATE INDEX IF NOT EXISTS visits_at ON visits(at)");
    // Each time a ready-made example is tapped on the page (they cost no LLM, so they are not in asks).
    exec("CREATE TABLE IF NOT EXISTS examples(at INTEGER, visitor TEXT, q TEXT)");
    exec("CREATE INDEX IF NOT EXISTS examples_at ON examples(at)");
    // Requests bounced before the LLM: by the limit, overload, the page switched off or the money cap.
    exec("CREATE TABLE IF NOT EXISTS bounces(at INTEGER, visitor TEXT, q TEXT, reason TEXT)");
    exec("CREATE INDEX IF NOT EXISTS bounces_at ON bounces(at)");
    exec("CREATE INDEX IF NOT EXISTS asks_visitor ON asks(visitor, q)");

    // The fixed test starts from the --tests file (the first time).
    Stmt cnt(log, "SELECT count(*) FROM tests");
    if (cnt.row() && cnt.i(0) == 0 && !o.tests.empty()) {
      std::string text;
      if (read_file(o.tests, text))
        for (const std::string& l : split(text, '\n')) {
          std::string q = trim(l);
          if (!q.empty() && q[0] != '#')
            Stmt(log, "INSERT OR IGNORE INTO tests VALUES(?1, ?2, 0)").bind(1, q).bind(2, (long long)std::time(nullptr)).run();
        }
    }

    secret = get_setting("secret", "");
    if (secret.empty()) put_setting("secret", secret = random_hex(16));
    set.model = get_setting("model", o.model);
    set.per_ip = std::atoi(get_setting("per_ip", std::to_string(o.per_ip)).c_str());
    set.cap_usd = std::atof(get_setting("cap_usd", std::to_string(o.cap_usd)).c_str());
    set.online = get_setting("online", "1") == "1";
    set.price_in = std::atof(get_setting("price_in", "0.28").c_str());
    set.price_out = std::atof(get_setting("price_out", "0.42").c_str());
    // Requests from before the panel had no cost: use today's prices.
    Stmt(log, "UPDATE asks SET cost = (tokens_in * ?1 + tokens_out * ?2) / 1e6 WHERE model IS NULL AND coalesce(cost, 0) = 0")
        .bind(1, set.price_in).bind(2, set.price_out).run();
  }

  double cost_of(int tin, int tout) const { return (tin * set.price_in + tout * set.price_out) / 1e6; }

  double spent_since(long long from) {
    Stmt q(log, "SELECT coalesce(sum(cost), 0) FROM asks WHERE at >= ?1");
    q.bind(1, from);
    return q.row() ? q.d(0) : 0;
  }

  static Json tracks_json(const std::vector<WebTrack>& tracks) {
    Json ts = Json::array();
    for (const WebTrack& t : tracks) {
      Json x = Json::object();
      x.set("yt", t.yt);
      x.set("artist", t.artist);
      x.set("title", t.title);
      x.set("album", t.album);
      x.set("year", t.year);
      x.set("duration", t.duration);
      ts.push(x);
    }
    return ts;
  }

  static Json calls_json(const std::vector<WebCall>& calls) {
    Json cs = Json::array();
    for (const WebCall& c : calls) {
      Json x = Json::object();
      x.set("tool", c.tool);
      x.set("note", c.note);
      x.set("input", c.input);
      x.set("result", c.result);
      x.set("rows", c.rows);
      x.set("ms", c.ms);
      cs.push(x);
    }
    return cs;
  }

  void write_log(const std::string& q, const WebAnswer& a, const std::string& visitor) {
    std::lock_guard<std::mutex> l(mu);
    if (!log) return;
    Stmt st(log,
            "INSERT INTO asks(at, q, ok, n, title, text, ms, rounds, tokens_in, tokens_out, error, trace, model, cost, "
            "visitor, tracks, calls) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15,?16,?17)");
    st.bind(1, (long long)std::time(nullptr)).bind(2, q).bind(3, a.ok ? 1 : 0).bind(4, (int)a.tracks.size());
    st.bind(5, a.title).bind(6, a.text).bind(7, a.ms).bind(8, a.rounds).bind(9, a.tokens_in).bind(10, a.tokens_out);
    st.bind(11, a.error).bind(12, a.trace).bind(13, set.model).bind(14, cost_of(a.tokens_in, a.tokens_out));
    st.bind(15, visitor).bind(16, tracks_json(a.tracks).dump()).bind(17, calls_json(a.calls).dump());
    st.run();
  }

  static void send_all(int fd, const std::string& s) {
    size_t off = 0;
    while (off < s.size()) {
      ssize_t n = ::send(fd, s.data() + off, s.size() - off, MSG_NOSIGNAL);
      if (n <= 0) return;
      off += (size_t)n;
    }
  }

  static void reply(int fd, int code, const std::string& type, const std::string& body, const std::string& extra = "",
                    const char* cache = "no-store", bool head = false) {
    const char* msg = code == 200 ? "OK" : code == 301 ? "Moved Permanently" : code == 302 ? "Found" : code == 400 ? "Bad Request" : code == 401
                      ? "Unauthorized" : code == 404 ? "Not Found" : code == 409 ? "Conflict" : code == 429
                      ? "Too Many Requests" : code == 503 ? "Service Unavailable" : "Error";
    send_all(fd, "HTTP/1.1 " + std::to_string(code) + " " + msg + "\r\nContent-Type: " + type +
                     "\r\nContent-Length: " + std::to_string(body.size()) +
                     "\r\nCache-Control: " + cache + "\r\nConnection: close\r\n" + extra + "\r\n" + (head ? "" : body));
  }

  static void reply_json(int fd, int code, const Json& j, const std::string& extra = "") {
    reply(fd, code, "application/json; charset=utf-8", j.dump(), extra);
  }

  static Json error_json(const std::string& e) {
    Json j = Json::object();
    j.set("ok", false);
    j.set("error", e);
    return j;
  }

  static Json ok_json() {
    Json j = Json::object();
    j.set("ok", true);
    return j;
  }

  // `head`: a HEAD request, answered with the same headers and no body (link checkers use it).
  void serve_file(int fd, const std::string& path, bool head = false) {
    std::string p = path.substr(0, path.find('?'));
    if (p == "/admin") return reply(fd, 301, "text/plain", "", "Location: /admin/\r\n", "no-store", head);
    if (!p.empty() && p.back() == '/') p += "index.html";
    // The panel: /admin/requests, /admin/request/12... are all the same page (whatever is not a file).
    if (starts_with(p, "/admin/") && p.find('.', p.rfind('/')) == std::string::npos) p = "/admin/index.html";
    if (p.find("..") != std::string::npos) return reply(fd, 404, "text/plain", "not found", "", "no-store", head);
    std::string data;
    if (!read_file(o.pub + p, data, 8u << 20)) return reply(fd, 404, "text/plain", "not found", "", "no-store", head);
    auto ends = [&](const char* e) { return ends_with_icase(p, e); };
    std::string type = ends(".html") ? "text/html; charset=utf-8" : ends(".css") ? "text/css" : ends(".js")
                       ? "text/javascript" : ends(".png") ? "image/png" : ends(".svg") ? "image/svg+xml" : ends(".ico")
                       ? "image/x-icon" : ends(".webp") ? "image/webp" : ends(".json") ? "application/json" : ends(".webmanifest") ? "application/manifest+json"
                       : ends(".woff2") ? "font/woff2" : ends(".jpg") || ends(".jpeg") ? "image/jpeg" : ends(".txt") ? "text/plain; charset=utf-8" : ends(".xml") ? "application/xml" : "application/octet-stream";
    // The browser keeps what does not change: the build's files, fonts included, for good (their names carry a
    // hash), the images for a day. The pages, sw.js and the manifest are asked for again every time.
    const char* cache = starts_with(p, "/assets/") || starts_with(p, "/admin/assets/")
                            ? "public, max-age=31536000, immutable"
                        : ends(".png") || ends(".webp") || ends(".jpg") || ends(".svg") || ends(".ico") ? "public, max-age=86400"
                                                                                        : "no-cache";
    reply(fd, 200, type, data, "", cache, head);
  }

  // One text/event-stream event: "data: {...}\n\n".
  static void send_event(int fd, const Json& j) { send_all(fd, "data: " + j.dump() + "\n\n"); }

  // The visitor: a hash of the IP that changes every day (nobody can be followed from one day to the next).
  std::string visitor_of(const Request& r) { return sha256_hex(secret + "|" + std::to_string(day()) + "|" + r.ip, 8); }

  // The page reports it was opened: {"ref": "referring site", "mobile": bool, "app": bool}.
  void hi(int fd, const Request& r) {
    Json in;
    Json::parse(r.body, in);
    std::string ref = in["ref"].is_string() ? in["ref"].str() : "";
    if (ref.size() > 100) ref.resize(100);
    if (!o.admin_secret.empty() && gate_open(r)) return reply(fd, 200, "text/plain", "ok");  // the owner does not count
    {
      std::lock_guard<std::mutex> l(mu);
      std::string v = visitor_of(r);
      long long now = (long long)std::time(nullptr);
      Stmt n(log, "SELECT count(*) FROM visits WHERE visitor = ?1 AND at >= ?2");
      n.bind(1, v).bind(2, (now / 86400) * 86400);
      if (n.row() && n.i(0) < 50)  // someone reloading nonstop inflates nothing
        Stmt(log, "INSERT INTO visits(at, visitor, ref, mobile, app) VALUES(?1, ?2, ?3, ?4, ?5)")
            .bind(1, now).bind(2, v).bind(3, ref).bind(4, in["mobile"].boolean() ? 1 : 0)
            .bind(5, in["app"].boolean() ? 1 : 0).run();
    }
    reply(fd, 200, "text/plain", "ok");
  }

  // A ready-made example tapped on the page. Up to 50 per visitor per day, like visits.
  void example(int fd, const Request& r) {
    Json in;
    Json::parse(r.body, in);
    std::string q = in["q"].is_string() ? in["q"].str() : "";
    if (q.size() > 100) q.resize(100);
    if (!o.admin_secret.empty() && gate_open(r)) return reply(fd, 200, "text/plain", "ok");  // the owner does not count
    {
      std::lock_guard<std::mutex> l(mu);
      std::string v = visitor_of(r);
      long long now = (long long)std::time(nullptr);
      Stmt n(log, "SELECT count(*) FROM examples WHERE visitor = ?1 AND at >= ?2");
      n.bind(1, v).bind(2, (now / 86400) * 86400);
      if (n.row() && n.i(0) < 50)
        Stmt(log, "INSERT INTO examples(at, visitor, q) VALUES(?1, ?2, ?3)").bind(1, now).bind(2, v).bind(3, q).run();
    }
    reply(fd, 200, "text/plain", "ok");
  }

  // A request bounced before reaching the LLM (limit, overload, off, out of money): saved for the panel and
  // answered. With mu held. Up to 50 per visitor per day, so someone insisting does not fill the log.
  void bounce_locked(int fd, const Request& r, const std::string& q, int code, const char* reason) {
    if (log) {
      std::string v = visitor_of(r);
      long long now = (long long)std::time(nullptr);
      Stmt n(log, "SELECT count(*) FROM bounces WHERE visitor = ?1 AND at >= ?2");
      n.bind(1, v).bind(2, (now / 86400) * 86400);
      if (n.row() && n.i(0) < 50)
        Stmt(log, "INSERT INTO bounces(at, visitor, q, reason) VALUES(?1, ?2, ?3, ?4)")
            .bind(1, now).bind(2, v).bind(3, q).bind(4, std::string(reason)).run();
    }
    reply_json(fd, code, error_json(reason));
  }

  void ask(int fd, const Request& r) {
    Json in;
    if (!Json::parse(r.body, in) || !in["q"].is_string()) return reply_json(fd, 400, error_json("bad request"));
    std::string q = in["q"].str();
    if (trim(q).empty() || q.size() > 500) return reply_json(fd, 400, error_json("bad request"));
    LlmConfig c;
    std::string visitor;
    bool owner = !o.admin_secret.empty() && gate_open(r);
    std::string iph = sha256_hex(secret + "|ip|" + r.ip, 8);
    // When done (well or badly) it is no longer in flight; if a playlist came out, it counts toward the limit.
    auto done = [&](bool listed) {
      if (owner) return;
      std::lock_guard<std::mutex> l(mu);
      if (--asking[iph] <= 0) asking.erase(iph);
      if (!listed) return;
      long long now = (long long)std::time(nullptr);
      Stmt(log, "INSERT INTO ip_lists(ip, at) VALUES(?1, ?2)").bind(1, iph).bind(2, now).run();
      Stmt(log, "DELETE FROM ip_lists WHERE at < ?1").bind(1, now - 2 * 86400).run();
      Stmt(log, "DELETE FROM ip_blocks WHERE until < ?1").bind(1, now).run();
    };
    {
      std::lock_guard<std::mutex> l(mu);
      if (!set.online) return bounce_locked(fd, r, q, 503, "offline");
      today = day();
      if (spent_since((long long)today * 86400) >= set.cap_usd) return bounce_locked(fd, r, q, 429, "budget");
      // set.per_ip playlists every 24 h; the next request blocks the IP for 24 h. Not the owner (cookie from ?secret=).
      if (!owner) {
        long long now = (long long)std::time(nullptr);
        Stmt b(log, "SELECT until FROM ip_blocks WHERE ip = ?1");
        b.bind(1, iph);
        if (b.row() && b.i(0) > now) return bounce_locked(fd, r, q, 429, "limit");
        Stmt n(log, "SELECT count(*) FROM ip_lists WHERE ip = ?1 AND at > ?2");
        n.bind(1, iph).bind(2, now - 86400);
        int made = (n.row() ? (int)n.i(0) : 0) + asking[iph];
        if (made >= set.per_ip) {
          Stmt(log, "INSERT OR REPLACE INTO ip_blocks(ip, until) VALUES(?1, ?2)").bind(1, iph).bind(2, now + 86400).run();
          return bounce_locked(fd, r, q, 429, "limit");
        }
        asking[iph]++;
      }
      c = llm;  // each request with its own copy
      visitor = visitor_of(r);
    }
    if (running.fetch_add(1) >= o.busy) {
      running.fetch_sub(1);
      done(false);
      std::lock_guard<std::mutex> l(mu);
      return bounce_locked(fd, r, q, 503, "busy");
    }
    // With streaming, progress reaches the page as it happens ({"step": "..."}), and the answer at the end.
    // No Content-Length: the response ends when the connection closes.
    WebStep step;
    if (r.stream) {
      send_all(fd, "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream; charset=utf-8\r\nCache-Control: no-store\r\n"
                   "X-Accel-Buffering: no\r\nConnection: close\r\n\r\n");
      step = [fd](const std::string& note) {
        Json j = Json::object();
        j.set("step", note);
        send_event(fd, j);
      };
    }
    // The language the visitor picked on the page: a short code only ("en", "pt-BR"), anything else is ignored.
    std::string page_lang = in["lang"].is_string() ? in["lang"].str() : "";
    if (page_lang.size() > 8 || page_lang.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-") != std::string::npos)
      page_lang.clear();
    WebAnswer a = web_ask(c, o.db, q, nullptr, step, page_lang);
    running.fetch_sub(1);
    done(a.ok && !a.tracks.empty());
    write_log(q, a, visitor);
    if (r.stream) send_event(fd, answer_json(a));
    else reply_json(fd, a.ok ? 200 : 500, answer_json(a));
  }

  // --- The panel (/admin) ---

  static std::string cookie_value(const Request& r, const std::string& name) {
    for (const std::string& part : split(r.cookie, ';')) {
      std::string p = trim(part);
      if (starts_with(p, name + "=")) return p.substr(name.size() + 1);
    }
    return "";
  }

  // With --admin-secret, /admin does not exist (404) except once with ?secret=...: a cookie is set and it
  // redirects to the address without the secret. That way nobody even finds the login.
  bool gate_open(const Request& r) {
    return o.admin_secret.empty() || cookie_value(r, "bicho_gate") == sha256_hex("gate|" + o.admin_secret);
  }

  // true if it already replied.
  bool gate(int fd, const Request& r) {
    if (o.admin_secret.empty()) return false;
    auto it = r.query.find("secret");
    if (it != r.query.end() && sha256_hex(it->second) == sha256_hex(o.admin_secret)) {
      reply(fd, 302, "text/plain", "",
            "Location: " + r.path + "\r\nSet-Cookie: bicho_gate=" + sha256_hex("gate|" + o.admin_secret) +
                "; Path=/; Max-Age=" + std::to_string(365 * 86400) + "; HttpOnly; SameSite=Strict" +
                (r.https ? "; Secure" : "") + "\r\n");
      return true;
    }
    if (gate_open(r)) return false;
    reply(fd, 404, "text/plain", "not found");
    return true;
  }

  bool authed(const Request& r) {
    std::string tok;
    for (const std::string& part : split(r.cookie, ';')) {
      std::string p = trim(part);
      if (starts_with(p, "bicho_admin=")) tok = p.substr(12);
    }
    if (tok.empty()) return false;
    std::lock_guard<std::mutex> l(mu);
    auto it = sessions.find(tok);
    if (it == sessions.end()) return false;
    if (it->second < std::time(nullptr)) {
      sessions.erase(it);
      return false;
    }
    return true;
  }

  std::string cookie(const Request& r, const std::string& value, int max_age) {
    return "Set-Cookie: bicho_admin=" + value + "; Path=/api/admin; Max-Age=" + std::to_string(max_age) +
           "; HttpOnly; SameSite=Strict" + (r.https ? "; Secure" : "") + "\r\n";
  }

  void login(int fd, const Request& r) {
    Json in;
    Json::parse(r.body, in);
    std::string pass = in["password"].str();
    // Fixed-length comparison: both hashed.
    if (pass.empty() || sha256_hex(pass) != sha256_hex(o.admin_pass)) {
      std::this_thread::sleep_for(std::chrono::seconds(1));  // one per second, for whoever is guessing
      return reply_json(fd, 401, error_json("wrong password"));
    }
    std::string tok = random_hex(24);
    {
      std::lock_guard<std::mutex> l(mu);
      sessions[tok] = std::time(nullptr) + 30 * 86400;
    }
    reply_json(fd, 200, ok_json(), cookie(r, tok, 30 * 86400));
  }

  Json settings_json() {
    Json s = Json::object();
    s.set("model", set.model);
    s.set("per_ip", set.per_ip);
    s.set("cap_usd", set.cap_usd);
    s.set("online", set.online);
    s.set("price_in", set.price_in);
    s.set("price_out", set.price_out);
    return s;
  }

  Json overview() {
    std::lock_guard<std::mutex> l(mu);
    long long now = std::time(nullptr), d0 = (now / 86400) * 86400;
    Json j = Json::object();
    Json t = Json::object();
    {
      Stmt q(log, "SELECT count(*), coalesce(sum(ok), 0), coalesce(sum(cost), 0), count(DISTINCT visitor), "
                  "coalesce(max(ms), 0), coalesce(sum(tokens_in), 0), coalesce(sum(tokens_out), 0) "
                  "FROM asks WHERE at >= ?1");
      q.bind(1, d0);
      if (q.row()) {
        t.set("requests", (double)q.i(0));
        t.set("ok", (double)q.i(1));
        t.set("cost", q.d(2));
        t.set("visitors", (double)q.i(3));
        t.set("slowest_ms", (double)q.i(4));
        t.set("tokens_in", (double)q.i(5));
        t.set("tokens_out", (double)q.i(6));
      }
    }
    {
      std::vector<long long> ms;
      Stmt q(log, "SELECT ms FROM asks WHERE at >= ?1 AND ok = 1 ORDER BY ms");
      q.bind(1, d0);
      while (q.row()) ms.push_back(q.i(0));
      t.set("median_ms", ms.empty() ? 0.0 : (double)ms[ms.size() / 2]);
    }
    {
      Stmt q(log, "SELECT count(*), count(DISTINCT visitor) FROM visits WHERE at >= ?1");
      q.bind(1, d0);
      if (q.row()) {
        t.set("visits", (double)q.i(0));
        t.set("page_visitors", (double)q.i(1));
      }
      Stmt l(log, "SELECT count(DISTINCT visitor) FROM asks WHERE at >= ?1 AND ok = 1");
      l.bind(1, d0);
      t.set("listed_visitors", l.row() ? (double)l.i(0) : 0.0);
      Stmt b(log, "SELECT count(*) FROM bounces WHERE at >= ?1");
      b.bind(1, d0);
      t.set("blocked", b.row() ? (double)b.i(0) : 0.0);
    }
    j.set("today", t);
    // Visits in the last 30 days: the funnel (visitor-day: opened -> asked -> got a playlist),
    // where they come from and on what.
    {
      long long from = d0 - 29 * 86400;
      Json tr = Json::object();
      auto one = [&](const char* sql) {
        Stmt q(log, sql);
        q.bind(1, from);
        return q.row() ? (double)q.i(0) : 0.0;
      };
      tr.set("visits", one("SELECT count(*) FROM visits WHERE at >= ?1"));
      tr.set("visitors", one("SELECT count(*) FROM (SELECT DISTINCT at / 86400, visitor FROM visits WHERE at >= ?1)"));
      tr.set("asked", one("SELECT count(*) FROM (SELECT DISTINCT at / 86400, visitor FROM asks WHERE at >= ?1 AND visitor IS NOT NULL AND (at / 86400) || visitor IN (SELECT (at / 86400) || visitor FROM visits WHERE at >= ?1))"));
      tr.set("listed", one("SELECT count(*) FROM (SELECT DISTINCT at / 86400, visitor FROM asks WHERE at >= ?1 AND ok = 1 AND visitor IS NOT NULL AND (at / 86400) || visitor IN (SELECT (at / 86400) || visitor FROM visits WHERE at >= ?1))"));
      tr.set("mobile", one("SELECT count(*) FROM (SELECT DISTINCT at / 86400, visitor FROM visits WHERE at >= ?1 AND mobile = 1)"));
      tr.set("app", one("SELECT count(*) FROM (SELECT DISTINCT at / 86400, visitor FROM visits WHERE at >= ?1 AND app = 1)"));
      Json refs = Json::array();
      Stmt q(log, "SELECT ref, count(DISTINCT (at / 86400) || visitor) AS n FROM visits WHERE at >= ?1 "
                  "GROUP BY ref ORDER BY n DESC LIMIT 8");
      q.bind(1, from);
      while (q.row()) {
        Json x = Json::object();
        x.set("ref", q.s(0));
        x.set("visitors", (double)q.i(1));
        refs.push(x);
      }
      tr.set("refs", refs);
      j.set("traffic", tr);
    }
    // The last 30 days, including the empty ones.
    std::map<long long, std::pair<long long, double>> by;
    std::map<long long, long long> failed;
    {
      Stmt q(log, "SELECT at / 86400, count(*), sum(ok = 0), coalesce(sum(cost), 0) FROM asks WHERE at >= ?1 GROUP BY 1");
      q.bind(1, d0 - 29 * 86400);
      while (q.row()) {
        by[q.i(0)] = {q.i(1), q.d(3)};
        failed[q.i(0)] = q.i(2);
      }
    }
    std::map<long long, long long> seen;
    {
      Stmt q(log, "SELECT at / 86400, count(DISTINCT visitor) FROM visits WHERE at >= ?1 GROUP BY 1");
      q.bind(1, d0 - 29 * 86400);
      while (q.row()) seen[q.i(0)] = q.i(1);
    }
    Json days = Json::array();
    for (long long d = d0 / 86400 - 29; d <= d0 / 86400; ++d) {
      Json x = Json::object();
      x.set("day", (double)d * 86400);
      x.set("visitors", (double)seen[d]);
      x.set("requests", (double)by[d].first);
      x.set("failed", (double)failed[d]);
      x.set("cost", by[d].second);
      days.push(x);
    }
    j.set("days", days);
    {
      Stmt q(log, "SELECT avg(cost) FROM asks WHERE at >= ?1 AND model = ?2");
      q.bind(1, d0 - 29 * 86400).bind(2, set.model);
      j.set("avg_cost", q.row() ? q.d(0) : 0.0);
    }
    j.set("settings", settings_json());
    Json h = Json::object();
    h.set("up_s", (double)(now - started));
    h.set("running", running.load());
    h.set("busy", o.busy);
    FileInfo fi = file_info(o.db);
    h.set("db_bytes", (double)fi.size);
    h.set("db_built", (double)fi.mtime);
    j.set("health", h);
    return j;
  }

  Json ask_row(Stmt& q, bool full) {
    // Columns: rowid, at, q, ok, n, ms, cost, rating, error, model, visitor, try [, title, text, rounds, tokens_in,
    // tokens_out, tracks, calls, trace]
    Json x = Json::object();
    x.set("id", (double)q.i(0));
    x.set("at", (double)q.i(1));
    x.set("q", q.s(2));
    x.set("ok", q.i(3) != 0);
    x.set("n", (int)q.i(4));
    x.set("ms", (int)q.i(5));
    x.set("cost", q.d(6));
    x.set("rating", (int)q.i(7));
    x.set("error", q.s(8));
    x.set("model", q.s(9));
    x.set("visitor", q.s(10).substr(0, 4));  // just enough to tell apart people on the same day
    x.set("try", (int)q.i(11));
    if (full) {
      x.set("title", q.s(12));
      x.set("text", q.s(13));
      x.set("rounds", (int)q.i(14));
      x.set("tokens_in", (int)q.i(15));
      x.set("tokens_out", (int)q.i(16));
      Json tr, cs;
      Json::parse(q.s(17).empty() ? "[]" : q.s(17), tr);
      Json::parse(q.s(18).empty() ? "[]" : q.s(18), cs);
      x.set("tracks", tr);
      x.set("calls", cs);
      x.set("trace", q.s(19));
    }
    return x;
  }

  // try: which attempt this is for that visitor with that same request (counting the bounced ones).
  static constexpr const char* kRowCols =
      "rowid, at, q, ok, n, ms, coalesce(cost, 0), coalesce(rating, 0), error, model, coalesce(visitor, ''), "
      "(SELECT count(*) FROM asks b WHERE b.visitor = asks.visitor AND b.q = asks.q AND b.rowid <= asks.rowid) + "
      "(SELECT count(*) FROM bounces x WHERE x.visitor = asks.visitor AND x.q = asks.q AND x.at <= asks.at)";

  Json requests(const Request& r) {
    std::string f = r.query.count("filter") ? r.query.at("filter") : "all";
    std::string text = r.query.count("q") ? r.query.at("q") : "";
    long long before = r.query.count("before") ? std::atoll(r.query.at("before").c_str()) : 0;
    if (f == "blocked") return bounced(text, before);
    std::string w = "1";
    if (f == "ok") w += " AND ok = 1";
    else if (f == "failed") w += " AND ok = 0";
    else if (f == "good") w += " AND rating = 1";
    else if (f == "bad") w += " AND rating = -1";
    else if (f == "unrated") w += " AND coalesce(rating, 0) = 0";
    if (!text.empty()) w += " AND (instr(lower(q), lower(?1)) > 0 OR instr(lower(title), lower(?1)) > 0)";
    if (before) w += " AND rowid < ?2";
    std::lock_guard<std::mutex> l(mu);
    Stmt q(log, std::string("SELECT ") + kRowCols + " FROM asks WHERE " + w + " ORDER BY rowid DESC LIMIT 51");
    if (!text.empty()) q.bind(1, text);
    if (before) q.bind(2, before);
    Json rows = Json::array();
    bool more = false;
    while (q.row()) {
      if (rows.size() == 50) {
        more = true;
        break;
      }
      rows.push(ask_row(q, false));
    }
    Json j = Json::object();
    j.set("rows", rows);
    j.set("more", more);
    j.set("counts", counts_locked());
    return j;
  }

  Json counts_locked() {
    Json counts = Json::object();
    Stmt c(log, "SELECT count(*), coalesce(sum(ok = 0), 0), coalesce(sum(rating = 1), 0), coalesce(sum(rating = -1), 0) FROM asks");
    if (c.row()) {
      counts.set("all", (double)c.i(0));
      counts.set("failed", (double)c.i(1));
      counts.set("good", (double)c.i(2));
      counts.set("bad", (double)c.i(3));
    }
    Stmt b(log, "SELECT count(*) FROM bounces");
    counts.set("blocked", b.row() ? (double)b.i(0) : 0.0);
    return counts;
  }

  // The bounced ones: they never reached the LLM, so they have no detail. Negative id so they are not mixed up with requests.
  Json bounced(const std::string& text, long long before) {
    std::string w = "1";
    if (!text.empty()) w += " AND instr(lower(q), lower(?1)) > 0";
    if (before) w += " AND rowid < ?2";
    std::lock_guard<std::mutex> l(mu);
    Stmt q(log, "SELECT rowid, at, q, reason, visitor, "
                "(SELECT count(*) FROM bounces y WHERE y.visitor = bounces.visitor AND y.q = bounces.q AND y.rowid <= bounces.rowid) + "
                "(SELECT count(*) FROM asks a WHERE a.visitor = bounces.visitor AND a.q = bounces.q AND a.at <= bounces.at) "
                "FROM bounces WHERE " + w + " ORDER BY rowid DESC LIMIT 51");
    if (!text.empty()) q.bind(1, text);
    if (before) q.bind(2, before);
    Json rows = Json::array();
    bool more = false;
    while (q.row()) {
      if (rows.size() == 50) {
        more = true;
        break;
      }
      Json x = Json::object();
      x.set("id", (double)q.i(0));
      x.set("at", (double)q.i(1));
      x.set("q", q.s(2));
      x.set("reason", q.s(3));
      x.set("visitor", q.s(4).substr(0, 4));
      x.set("try", (int)q.i(5));
      x.set("blocked", true);
      rows.push(x);
    }
    Json j = Json::object();
    j.set("rows", rows);
    j.set("more", more);
    j.set("counts", counts_locked());
    return j;
  }

  bool request_detail(long long id, Json& out) {
    std::lock_guard<std::mutex> l(mu);
    Stmt q(log, std::string("SELECT ") + kRowCols +
                    ", title, text, rounds, tokens_in, tokens_out, tracks, calls, trace FROM asks WHERE rowid = ?1");
    q.bind(1, id);
    if (!q.row()) return false;
    out = ask_row(q, true);
    Stmt t(log, "SELECT 1 FROM tests WHERE from_ask = ?1");
    t.bind(1, id);
    out.set("in_tests", t.row());
    return true;
  }

  // thumbs up / thumbs down / nothing. Thumbs down sends the request to the fixed test; removing it takes it out.
  Json rate(const Json& in) {
    long long id = (long long)in["id"].num();
    int rating = std::max(-1, std::min(1, in["rating"].integer()));
    std::lock_guard<std::mutex> l(mu);
    Stmt(log, "UPDATE asks SET rating = ?1, rated_at = ?2 WHERE rowid = ?3")
        .bind(1, rating).bind(2, (long long)std::time(nullptr)).bind(3, id).run();
    if (rating == -1) {
      Stmt q(log, "SELECT q FROM asks WHERE rowid = ?1");
      q.bind(1, id);
      if (q.row())
        Stmt(log, "INSERT OR IGNORE INTO tests VALUES(?1, ?2, ?3)").bind(1, q.s(0)).bind(2, (long long)std::time(nullptr)).bind(3, id).run();
    } else {
      Stmt(log, "DELETE FROM tests WHERE from_ask = ?1").bind(1, id).run();
    }
    Json j = ok_json();
    j.set("rating", rating);
    j.set("in_tests", rating == -1);
    return j;
  }

  Json run_json(Stmt& q) {
    // id, at, model, total, ok, median_ms, tokens, cost, done
    Json x = Json::object();
    x.set("id", (double)q.i(0));
    x.set("at", (double)q.i(1));
    x.set("model", q.s(2));
    x.set("total", (int)q.i(3));
    x.set("ok", (int)q.i(4));
    x.set("median_ms", (int)q.i(5));
    x.set("tokens", (double)q.i(6));
    x.set("cost", q.d(7));
    x.set("done", q.i(8) != 0);
    return x;
  }

  Json settings_page() {
    std::lock_guard<std::mutex> l(mu);
    Json j = Json::object();
    j.set("settings", settings_json());
    j.set("spent_today", spent_since((long long)day() * 86400));
    Json models = Json::array();
    for (const char* m : kModels) models.push(m);
    j.set("models", models);
    // The last two runs, and how each request did in each.
    Json runs = Json::array();
    std::vector<long long> ids;
    {
      Stmt q(log, "SELECT id, at, model, total, ok, median_ms, tokens, cost, done FROM test_runs ORDER BY id DESC LIMIT 2");
      while (q.row()) {
        ids.push_back(q.i(0));
        runs.push(run_json(q));
      }
    }
    j.set("runs", runs);
    Json tests = Json::array();
    Stmt q(log, "SELECT q, added, from_ask FROM tests ORDER BY added, rowid");
    while (q.row()) {
      Json x = Json::object();
      x.set("q", q.s(0));
      x.set("added", (double)q.i(1));
      x.set("from_ask", (double)q.i(2));
      for (size_t k = 0; k < ids.size(); ++k) {
        Stmt r(log, "SELECT ok, n, ms, error, title, artists FROM test_results WHERE run = ?1 AND q = ?2");
        r.bind(1, ids[k]).bind(2, q.s(0));
        if (!r.row()) continue;
        Json y = Json::object();
        y.set("ok", r.i(0) != 0);
        y.set("n", (int)r.i(1));
        y.set("ms", (int)r.i(2));
        y.set("error", r.s(3));
        y.set("title", r.s(4));
        y.set("artists", (int)r.i(5));
        x.set(k == 0 ? "last" : "prev", y);
      }
      tests.push(x);
    }
    j.set("tests", tests);
    Json t = Json::object();
    t.set("running", testing);
    t.set("done", test_done);
    t.set("total", test_total);
    j.set("testing", t);
    return j;
  }

  Json save_settings(const Json& in, int* code) {
    Settings s;
    LlmConfig c;
    {
      std::lock_guard<std::mutex> l(mu);
      s = set;
    }
    if (in.has("model")) s.model = trim(in["model"].str());
    if (in.has("per_ip")) s.per_ip = std::max(0, in["per_ip"].integer());
    if (in.has("cap_usd")) s.cap_usd = std::max(0.0, in["cap_usd"].num());
    if (in.has("online")) s.online = in["online"].boolean();
    if (in.has("price_in")) s.price_in = std::max(0.0, in["price_in"].num());
    if (in.has("price_out")) s.price_out = std::max(0.0, in["price_out"].num());
    // A provider that does not exist makes llm_config pick another one: it has to be the one asked for.
    c = llm_config(cfg, s.model);
    if (c.kind == LlmKind::None || !starts_with(s.model, std::string(llm_kind_id(c.kind)) + ":") ||
        s.model.size() <= std::strlen(llm_kind_id(c.kind)) + 1) {
      *code = 400;
      return error_json("unknown model or no key");
    }
    c.timeout_ms = 60000;
    std::lock_guard<std::mutex> l(mu);
    set = s;
    llm = c;
    put_setting("model", s.model);
    put_setting("per_ip", std::to_string(s.per_ip));
    put_setting("cap_usd", std::to_string(s.cap_usd));
    put_setting("online", s.online ? "1" : "0");
    put_setting("price_in", std::to_string(s.price_in));
    put_setting("price_out", std::to_string(s.price_out));
    *code = 200;
    Json j = ok_json();
    j.set("settings", settings_json());
    return j;
  }

  // The fixed test, 4 at a time, in its own thread. It costs money: the cost goes in the run.
  bool start_tests() {
    std::vector<std::string> qs;
    LlmConfig c;
    long long run_id;
    std::string model;
    {
      std::lock_guard<std::mutex> l(mu);
      if (testing) return false;
      Stmt q(log, "SELECT q FROM tests ORDER BY added, rowid");
      while (q.row()) qs.push_back(q.s(0));
      if (qs.empty()) return false;
      testing = true;
      test_done = 0;
      test_total = (int)qs.size();
      c = llm;
      model = set.model;
      Stmt(log, "INSERT INTO test_runs(at, model, total, ok, median_ms, tokens, cost) VALUES(?1, ?2, ?3, 0, 0, 0, 0)")
          .bind(1, (long long)std::time(nullptr)).bind(2, model).bind(3, (int)qs.size()).run();
      run_id = sqlite3_last_insert_rowid(log);
    }
    std::thread([this, qs, c, run_id] {
      std::atomic<size_t> next{0};
      std::mutex rmu;
      int ok = 0;
      long long tokens = 0;
      double cost = 0;
      std::vector<int> times;
      std::vector<std::thread> pool;
      for (int j = 0; j < 4; ++j)
        pool.emplace_back([&]() {
          for (size_t i; (i = next.fetch_add(1)) < qs.size();) {
            LlmConfig cc = c;
            WebAnswer a = web_ask(cc, o.db, qs[i]);
            std::set<std::string> artists;
            for (const WebTrack& t : a.tracks) artists.insert(t.artist);
            std::lock_guard<std::mutex> l(mu);
            double ct = cost_of(a.tokens_in, a.tokens_out);
            Stmt(log, "INSERT INTO test_results VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9)")
                .bind(1, run_id).bind(2, qs[i]).bind(3, a.ok ? 1 : 0).bind(4, (int)a.tracks.size())
                .bind(5, (int)artists.size()).bind(6, a.ms).bind(7, ct).bind(8, a.error).bind(9, a.title).run();
            ++test_done;
            std::lock_guard<std::mutex> rl(rmu);
            ok += a.ok;
            tokens += a.tokens_in + a.tokens_out;
            cost += ct;
            times.push_back(a.ms);
          }
        });
      for (std::thread& t : pool) t.join();
      std::sort(times.begin(), times.end());
      std::lock_guard<std::mutex> l(mu);
      Stmt(log, "UPDATE test_runs SET ok = ?1, median_ms = ?2, tokens = ?3, cost = ?4, done = 1 WHERE id = ?5")
          .bind(1, ok).bind(2, times.empty() ? 0 : times[times.size() / 2]).bind(3, tokens).bind(4, cost)
          .bind(5, run_id).run();
      testing = false;
    }).detach();
    return true;
  }

  void admin(int fd, const Request& r) {
    if (o.admin_pass.empty()) return reply(fd, 404, "text/plain", "not found");
    const std::string& p = r.path;
    if (r.method == "POST" && p == "/api/admin/login") return login(fd, r);
    if (!authed(r)) return reply_json(fd, 401, error_json("login"));
    Json in = Json::object();
    if (r.method == "POST" && !trim(r.body).empty() && !Json::parse(r.body, in)) return reply_json(fd, 400, error_json("bad request"));
    if (r.method == "POST" && p == "/api/admin/logout") {
      std::string tok;
      for (const std::string& part : split(r.cookie, ';'))
        if (starts_with(trim(part), "bicho_admin=")) tok = trim(part).substr(12);
      {
        std::lock_guard<std::mutex> l(mu);
        sessions.erase(tok);
      }
      return reply_json(fd, 200, ok_json(), cookie(r, "", 0));
    }
    if (r.method == "GET" && p == "/api/admin/me") return reply_json(fd, 200, ok_json());
    if (r.method == "GET" && p == "/api/admin/overview") return reply_json(fd, 200, overview());
    if (r.method == "GET" && p == "/api/admin/requests") return reply_json(fd, 200, requests(r));
    if (r.method == "GET" && p == "/api/admin/request") {
      Json d;
      long long id = r.query.count("id") ? std::atoll(r.query.at("id").c_str()) : 0;
      return request_detail(id, d) ? reply_json(fd, 200, d) : reply_json(fd, 404, error_json("not found"));
    }
    if (r.method == "POST" && p == "/api/admin/rate") return reply_json(fd, 200, rate(in));
    if (r.method == "GET" && p == "/api/admin/settings") return reply_json(fd, 200, settings_page());
    if (r.method == "POST" && p == "/api/admin/settings") {
      int code = 200;
      Json j = save_settings(in, &code);
      return reply_json(fd, code, j);
    }
    if (r.method == "POST" && p == "/api/admin/tests/run")
      return start_tests() ? reply_json(fd, 200, ok_json()) : reply_json(fd, 409, error_json("running"));
    if (r.method == "POST" && (p == "/api/admin/tests/add" || p == "/api/admin/tests/remove")) {
      std::string q = trim(in["q"].str());
      if (q.empty() || q.size() > 500) return reply_json(fd, 400, error_json("bad request"));
      std::lock_guard<std::mutex> l(mu);
      if (p == "/api/admin/tests/add")
        Stmt(log, "INSERT OR IGNORE INTO tests VALUES(?1, ?2, 0)").bind(1, q).bind(2, (long long)std::time(nullptr)).run();
      else
        Stmt(log, "DELETE FROM tests WHERE q = ?1").bind(1, q).run();
      return reply_json(fd, 200, ok_json());
    }
    reply_json(fd, 404, error_json("not found"));
  }

  void handle(int fd, std::string peer) {
    timeval tv{15, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    std::string req;
    char buf[8192];
    size_t head_end = std::string::npos;
    while (head_end == std::string::npos && req.size() < 16384) {
      ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
      if (n <= 0) break;
      req.append(buf, (size_t)n);
      head_end = req.find("\r\n\r\n");
    }
    if (head_end == std::string::npos) {
      ::close(fd);
      return;
    }
    Request r;
    std::string head = req.substr(0, head_end);
    std::vector<std::string> lines = split(head, '\n');
    std::vector<std::string> first = split(trim(lines[0]), ' ');
    r.method = first.size() > 0 ? first[0] : "";
    std::string target = first.size() > 1 ? first[1] : "/";
    r.path = target.substr(0, target.find('?'));
    if (target.find('?') != std::string::npos)
      for (const std::string& kv : split(target.substr(target.find('?') + 1), '&')) {
        size_t eq = kv.find('=');
        if (eq != std::string::npos) r.query[url_decode(kv.substr(0, eq))] = url_decode(kv.substr(eq + 1));
      }
    size_t length = 0;
    std::string fwd;
    for (size_t i = 1; i < lines.size(); ++i) {
      std::string l = trim(lines[i]);
      size_t colon = l.find(':');
      if (colon == std::string::npos) continue;
      std::string k = lower_ascii(trim(l.substr(0, colon))), v = trim(l.substr(colon + 1));
      if (k == "content-length") length = (size_t)std::atoll(v.c_str());
      else if (k == "x-forwarded-for") fwd = trim(v.substr(0, v.find(',')));
      else if (k == "x-forwarded-proto") r.https = v == "https";
      else if (k == "accept") r.stream = v.find("text/event-stream") != std::string::npos;
      else if (k == "cookie") r.cookie = v;
    }
    // Behind Caddy everything comes from 127.0.0.1: X-Forwarded-For has the real IP.
    r.ip = (peer == "127.0.0.1" || peer == "::1") && !fwd.empty() ? fwd : peer;
    r.body = req.substr(head_end + 4);
    if (length > 4096) {
      reply(fd, 400, "text/plain", "too big");
      ::close(fd);
      return;
    }
    while (r.body.size() < length) {
      ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
      if (n <= 0) break;
      r.body.append(buf, (size_t)n);
    }
    if (r.method == "POST" && r.path == "/api/ask") ask(fd, r);
    else if (r.method == "POST" && r.path == "/api/hi") hi(fd, r);
    else if (r.method == "POST" && r.path == "/api/example") example(fd, r);
    else if ((r.path == "/admin" || starts_with(r.path, "/admin/") || starts_with(r.path, "/api/admin/")) && gate(fd, r)) {
    } else if (starts_with(r.path, "/api/admin/")) admin(fd, r);
    else if (r.method == "GET" && r.path == "/api/health") reply(fd, 200, "text/plain", "ok");
    else if (r.method == "GET" && r.path == "/api/status") {
      Json j = Json::object();
      {
        std::lock_guard<std::mutex> l(mu);
        j.set("online", set.online);
      }
      reply_json(fd, 200, j);
    } else if (r.method == "GET" || r.method == "HEAD") serve_file(fd, r.path, r.method == "HEAD");
    else reply(fd, 404, "text/plain", "not found");
    ::close(fd);
  }

  int run() {
    signal(SIGPIPE, SIG_IGN);
    if (!o.ini.empty()) cfg.load(o.ini);
    keys_from_env(cfg);
    if (!file_info(o.db).exists) {
      std::fprintf(stderr, "no database %s (bicho-web build ...)\n", o.db.c_str());
      return 2;
    }
    open_log();
    if (!log) return 1;
    llm = llm_config(cfg, set.model);
    llm.timeout_ms = 60000;
    if (llm.kind == LlmKind::None) {
      std::fprintf(stderr, "no LLM for %s: give --ini or a key variable\n", set.model.c_str());
      return 2;
    }
    if (o.admin_pass.empty()) std::fprintf(stderr, "no admin password (--admin-pass or BICHO_ADMIN_PASS): /admin is off\n");
    int s = ::socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)o.port);
    if (inet_pton(AF_INET, o.host.c_str(), &addr.sin_addr) != 1 || ::bind(s, (sockaddr*)&addr, sizeof(addr)) != 0 ||
        ::listen(s, 64) != 0) {
      std::fprintf(stderr, "can't listen on %s:%d\n", o.host.c_str(), o.port);
      return 1;
    }
    std::fprintf(stderr, "bicho-web on http://%s:%d  (db %s, model %s, public %s)\n", o.host.c_str(), o.port,
                 o.db.c_str(), set.model.c_str(), o.pub.c_str());
    for (;;) {
      sockaddr_in peer{};
      socklen_t len = sizeof(peer);
      int fd = ::accept(s, (sockaddr*)&peer, &len);
      if (fd < 0) continue;
      char ip[64] = "";
      inet_ntop(AF_INET, &peer.sin_addr, ip, sizeof(ip));
      std::thread([this, fd, p = std::string(ip)] { handle(fd, p); }).detach();
    }
  }
};

}  // namespace

int main(int argc, char** argv) {
  i18n_init("", "en");
  if (argc < 2) {
    std::fprintf(stderr,
                 "bicho-web build discogs_*_masters.xml.gz [discogs_*_releases.xml.gz] [discogs_*_artists.xml.gz] web.db\n"
                 "bicho-web ask [--db web.db] [--ini bicho.ini] [--model p:m] [--lang en] \"request\"\n"
                 "bicho-web eval [--db web.db] [--ini bicho.ini] [--model p:m] [--jobs 4] [--out eval-out.txt] requests.txt\n"
                 "bicho-web serve [--db web.db] [--ini bicho.ini] [--model p:m] [--port 8080] [--host 127.0.0.1]\n"
                 "                [--public dir] [--log web-log.db] [--per-ip 3] [--cap-usd 5] [--busy 8]\n"
                 "                [--admin-pass x | env BICHO_ADMIN_PASS] [--admin-secret y | env BICHO_ADMIN_SECRET] [--tests eval.txt]\n");
    return 2;
  }
  std::string cmd = argv[1];
  Opts o = parse(argc, argv, 2);
  if (cmd == "build") return cmd_build(o);
  if (cmd == "ask") return cmd_ask(o);
  if (cmd == "eval") return cmd_eval(o);
  if (cmd == "repeats") return cmd_repeats(o);
  if (cmd == "serve") {
    Server s;
    s.o = o;
    return s.run();
  }
  std::fprintf(stderr, "unknown command: %s\n", cmd.c_str());
  return 2;
}
