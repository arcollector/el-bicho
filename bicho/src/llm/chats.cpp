#include "llm/chats.h"

#include <sqlite3.h>

#include <algorithm>
#include <ctime>

#include "core/json.h"
#include "core/strutil.h"

namespace {

const char* kSchema = R"SQL(
CREATE TABLE IF NOT EXISTS chats(
  id INTEGER PRIMARY KEY,
  title TEXT NOT NULL,
  created_at INTEGER NOT NULL,
  updated_at INTEGER NOT NULL,
  pinned INTEGER NOT NULL DEFAULT 0   -- fijado arriba de la lista
);
CREATE TABLE IF NOT EXISTS messages(
  id INTEGER PRIMARY KEY,
  chat_id INTEGER NOT NULL REFERENCES chats(id) ON DELETE CASCADE,
  role TEXT NOT NULL,            -- 'user' | 'bicho' | 'lista'
  text TEXT,
  tracks_json TEXT,              -- 'lista': {"lines":[...],"play":[{"p":..,"t":..,"d":..}],"mode":0,"own":true}
  created_at INTEGER NOT NULL,
  meta TEXT,                     -- con qué se contestó: "ollama · qwen3 4B", "búsqueda directa"
  tokens INTEGER,                -- tokens que generó el LLM para esta respuesta (sumando todos los pasos)
  gen_ms REAL,                   -- cuánto tardó en generarlos (para los tok/s)
  steps TEXT,                    -- 'bicho': las herramientas que usó el LLM y lo que devolvieron (JSON)
  total_ms REAL                  -- cuánto tardó la respuesta entera
);
CREATE INDEX IF NOT EXISTS messages_chat ON messages(chat_id, id);
)SQL";

struct Q {
  sqlite3_stmt* s = nullptr;
  Q(sqlite3* db, const char* sql) { sqlite3_prepare_v2(db, sql, -1, &s, nullptr); }
  ~Q() {
    if (s) sqlite3_finalize(s);
  }
  explicit operator bool() const { return s != nullptr; }
  void text(int i, const std::string& v) { sqlite3_bind_text(s, i, v.data(), (int)v.size(), SQLITE_TRANSIENT); }
  void i64(int i, int64_t v) { sqlite3_bind_int64(s, i, v); }
  bool step_row() { return sqlite3_step(s) == SQLITE_ROW; }
  bool run() { return sqlite3_step(s) == SQLITE_DONE; }
  std::string col_text(int i) {
    const unsigned char* t = sqlite3_column_text(s, i);
    return t ? std::string((const char*)t, (size_t)sqlite3_column_bytes(s, i)) : std::string();
  }
  int64_t col_i64(int i) { return sqlite3_column_int64(s, i); }
};

int64_t now_s() { return (int64_t)std::time(nullptr); }

std::string tracks_to_json(const Message& m) {
  Json j = Json::object();
  Json lines = Json::array();
  for (const std::string& l : m.tracks) lines.push(l);
  Json play = Json::array();
  for (const MsgTrack& t : m.play) {
    Json o = Json::object();
    o.set("p", t.path);
    o.set("t", t.title);
    o.set("d", t.duration_s);
    play.push(o);
  }
  j.set("lines", lines);
  j.set("play", play);
  j.set("mode", m.mode);
  if (m.own) j.set("own", true);
  return j.dump();
}

// Los botones de una respuesta: [{"k":"play","l":"poné Syfilis","a":"","play":[{p,t,d}...]}].
std::string actions_to_json(const Message& m) {
  Json arr = Json::array();
  for (const QuickAction& q : m.actions) {
    Json o = Json::object();
    o.set("k", q.kind == QuickAction::Play ? "play" : q.kind == QuickAction::Queue ? "queue" : "band");
    o.set("l", q.label);
    if (!q.artist.empty()) o.set("a", q.artist);
    Json play = Json::array();
    for (const MsgTrack& t : q.tracks) {
      Json p = Json::object();
      p.set("p", t.path);
      p.set("t", t.title);
      p.set("d", t.duration_s);
      play.push(p);
    }
    if (!q.tracks.empty()) o.set("play", play);
    arr.push(o);
  }
  return arr.dump();
}

void actions_from_json(const std::string& s, Message& m) {
  Json j;
  if (s.empty() || !Json::parse(s, j)) return;
  for (size_t i = 0; i < j.size(); ++i) {
    const Json& o = j[i];
    QuickAction q;
    std::string k = o["k"].str();
    q.kind = k == "queue" ? QuickAction::Queue : k == "band" ? QuickAction::Band : QuickAction::Play;
    q.label = o["l"].str();
    q.artist = o["a"].str();
    for (size_t t = 0; t < o["play"].size(); ++t) {
      const Json& p = o["play"][t];
      q.tracks.push_back({p["p"].str(), p["t"].str(), p["d"].integer()});
    }
    m.actions.push_back(std::move(q));
  }
}

void tracks_from_json(const std::string& s, Message& m) {
  Json j;
  if (!Json::parse(s, j)) return;
  for (size_t i = 0; i < j["lines"].size(); ++i) m.tracks.push_back(j["lines"][i].str());
  for (size_t i = 0; i < j["play"].size(); ++i) {
    const Json& o = j["play"][i];
    m.play.push_back({o["p"].str(), o["t"].str(), o["d"].integer()});
  }
  m.mode = j["mode"].integer();
  m.own = j["own"].boolean();
}

}  // namespace

bool ChatStore::open(const std::string& db_path, std::string* err) {
  if (!db_.open(db_path, err)) return false;
  if (!db_.exec(kSchema)) {
    if (err) *err = db_.error();
    return false;
  }
  // Bases viejas: agregar las columnas que no tienen.
  std::vector<std::string> cols;
  {
    Q q(db_.raw(), "PRAGMA table_info(messages)");
    while (q && q.step_row()) cols.push_back(q.col_text(1));
  }
  const char* add[][2] = {{"meta", "TEXT"}, {"tokens", "INTEGER"}, {"gen_ms", "REAL"}, {"steps", "TEXT"}, {"total_ms", "REAL"},
                          {"tokens_in", "INTEGER"}, {"actions", "TEXT"}};
  for (const auto& c : add) {
    if (std::find(cols.begin(), cols.end(), c[0]) != cols.end()) continue;
    std::string sql = std::string("ALTER TABLE messages ADD COLUMN ") + c[0] + " " + c[1];
    if (!db_.exec(sql.c_str())) {
      if (err) *err = db_.error();
      return false;
    }
  }
  bool has_pinned = false;
  {
    Q q(db_.raw(), "PRAGMA table_info(chats)");
    while (q && q.step_row()) has_pinned = has_pinned || q.col_text(1) == "pinned";
  }
  if (!has_pinned && !db_.exec("ALTER TABLE chats ADD COLUMN pinned INTEGER NOT NULL DEFAULT 0")) {
    if (err) *err = db_.error();
    return false;
  }
  return true;
}

std::vector<ChatRow> ChatStore::list() {
  std::vector<ChatRow> out;
  if (!db_.is_open()) return out;
  Q q(db_.raw(), "SELECT id, title, updated_at, pinned FROM chats ORDER BY pinned DESC, updated_at DESC, id DESC");
  while (q && q.step_row()) out.push_back({q.col_i64(0), q.col_text(1), q.col_i64(2), q.col_i64(3) != 0});
  return out;
}

bool ChatStore::set_pinned(int64_t chat, bool pinned) {
  if (!db_.is_open()) return false;
  Q q(db_.raw(), "UPDATE chats SET pinned = ? WHERE id = ?");
  if (!q) return false;
  q.i64(1, pinned ? 1 : 0);
  q.i64(2, chat);
  return q.run();
}

int64_t ChatStore::create(const std::string& title) {
  if (!db_.is_open()) return 0;
  Q q(db_.raw(), "INSERT INTO chats(title, created_at, updated_at) VALUES(?, ?, ?)");
  if (!q) return 0;
  q.text(1, title);
  q.i64(2, now_s());
  q.i64(3, now_s());
  if (!q.run()) return 0;
  return sqlite3_last_insert_rowid(db_.raw());
}

bool ChatStore::rename(int64_t chat, const std::string& title) {
  Q q(db_.raw(), "UPDATE chats SET title = ? WHERE id = ?");
  if (!q) return false;
  q.text(1, title);
  q.i64(2, chat);
  return q.run();
}

bool ChatStore::remove(int64_t chat) {
  Q q(db_.raw(), "DELETE FROM chats WHERE id = ?");
  if (!q) return false;
  q.i64(1, chat);
  return q.run();
}

bool ChatStore::add(int64_t chat, Message& m) {
  if (!db_.is_open() || !chat) return false;
  Q q(db_.raw(),
      "INSERT INTO messages(chat_id, role, text, tracks_json, created_at, meta, tokens, gen_ms, steps, total_ms, tokens_in, "
      "actions) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
  if (!q) return false;
  if (!m.time) m.time = now_s();
  q.i64(1, chat);
  q.text(2, m.kind == Message::User ? "user" : m.kind == Message::Bicho ? "bicho" : "lista");
  q.text(3, m.kind == Message::Tracks ? "" : m.src);
  if (m.kind == Message::Tracks) q.text(4, tracks_to_json(m));
  q.i64(5, m.time);
  if (!m.meta.empty()) q.text(6, m.meta);
  if (m.tokens > 0) {
    q.i64(7, m.tokens);
    sqlite3_bind_double(q.s, 8, m.gen_ms);
  }
  if (!m.steps.empty()) q.text(9, m.steps);
  if (m.total_ms > 0) sqlite3_bind_double(q.s, 10, m.total_ms);
  if (m.tokens_in > 0) q.i64(11, m.tokens_in);
  if (!m.actions.empty()) q.text(12, actions_to_json(m));
  if (!q.run()) return false;
  m.db_id = sqlite3_last_insert_rowid(db_.raw());
  Q u(db_.raw(), "UPDATE chats SET updated_at = ? WHERE id = ?");
  if (u) {
    u.i64(1, now_s());
    u.i64(2, chat);
    u.run();
  }
  return true;
}

bool ChatStore::remove_messages(const std::vector<int64_t>& ids) {
  if (!db_.is_open()) return false;
  bool ok = true;
  for (int64_t id : ids) {
    if (!id) continue;
    Q q(db_.raw(), "DELETE FROM messages WHERE id = ?");
    if (!q) return false;
    q.i64(1, id);
    ok = q.run() && ok;
  }
  return ok;
}

bool ChatStore::set_mode(int64_t msg_id, int mode) {
  Q q(db_.raw(), "SELECT tracks_json FROM messages WHERE id = ?");
  if (!q) return false;
  q.i64(1, msg_id);
  if (!q.step_row()) return false;
  Json j;
  if (!Json::parse(q.col_text(0), j)) return false;
  j.set("mode", mode);
  Q u(db_.raw(), "UPDATE messages SET tracks_json = ? WHERE id = ?");
  if (!u) return false;
  u.text(1, j.dump());
  u.i64(2, msg_id);
  return u.run();
}

std::vector<Message> ChatStore::load(int64_t chat) {
  std::vector<Message> out;
  Q q(db_.raw(),
      "SELECT id, role, text, tracks_json, created_at, meta, tokens, gen_ms, steps, total_ms, tokens_in, actions "
      "FROM messages WHERE chat_id = ? ORDER BY id");
  if (!q) return out;
  q.i64(1, chat);
  while (q.step_row()) {
    Message m;
    m.db_id = q.col_i64(0);
    m.time = q.col_i64(4);
    m.meta = q.col_text(5);
    m.tokens = (int)q.col_i64(6);
    m.gen_ms = sqlite3_column_double(q.s, 7);
    m.steps = q.col_text(8);
    m.total_ms = sqlite3_column_double(q.s, 9);
    m.tokens_in = (int)q.col_i64(10);
    std::string role = q.col_text(1);
    if (role == "user") m.kind = Message::User;
    else if (role == "lista") m.kind = Message::Tracks;
    else m.kind = Message::Bicho;
    if (m.kind == Message::Tracks) tracks_from_json(q.col_text(3), m);
    else m.src = q.col_text(2);
    if (m.kind == Message::Bicho) actions_from_json(q.col_text(11), m);
    out.push_back(std::move(m));
  }
  return out;
}

std::string chat_title_from(const std::string& request) {
  // Lo que escribió el usuario, tal cual (la columna lo corta con "…" si no entra).
  return request.empty() ? "chat" : request;
}
