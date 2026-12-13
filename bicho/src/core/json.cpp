#include "core/json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "core/strutil.h"

namespace {
const Json kNull;
}

std::string Json::str(const std::string& def) const {
  if (type_ == String) return s_;
  if (type_ == Number) {
    char b[64];
    if (n_ == std::floor(n_) && std::fabs(n_) < 1e15) std::snprintf(b, sizeof b, "%.0f", n_);
    else std::snprintf(b, sizeof b, "%g", n_);
    return b;
  }
  return def;
}

double Json::num(double def) const {
  if (type_ == Number) return n_;
  if (type_ == String && !s_.empty()) {
    char* end = nullptr;
    double v = std::strtod(s_.c_str(), &end);
    if (end && *end == 0) return v;
  }
  return def;
}

bool Json::boolean(bool def) const {
  if (type_ == Bool) return b_;
  if (type_ == String) {
    if (s_ == "true") return true;
    if (s_ == "false") return false;
  }
  return def;
}

const Json& Json::operator[](size_t i) const { return type_ == Array && i < arr_.size() ? arr_[i] : kNull; }

const Json& Json::operator[](const std::string& key) const {
  if (type_ == Object)
    for (const auto& p : obj_)
      if (p.first == key) return p.second;
  return kNull;
}

bool Json::has(const std::string& key) const {
  if (type_ == Object)
    for (const auto& p : obj_)
      if (p.first == key) return true;
  return false;
}

Json& Json::push(Json v) {
  if (type_ != Array) {
    *this = array();
  }
  arr_.push_back(std::move(v));
  return *this;
}

Json& Json::set(const std::string& key, Json v) {
  if (type_ != Object) *this = object();
  for (auto& p : obj_)
    if (p.first == key) {
      p.second = std::move(v);
      return *this;
    }
  obj_.push_back({key, std::move(v)});
  return *this;
}

std::string json_escape(const std::string& s) {
  std::string o = "\"";
  for (unsigned char c : s) {
    switch (c) {
      case '"': o += "\\\""; break;
      case '\\': o += "\\\\"; break;
      case '\n': o += "\\n"; break;
      case '\r': o += "\\r"; break;
      case '\t': o += "\\t"; break;
      default:
        if (c < 0x20) {
          char b[8];
          std::snprintf(b, sizeof b, "\\u%04x", c);
          o += b;
        } else {
          o += (char)c;
        }
    }
  }
  return o + "\"";
}

std::string Json::dump() const {
  switch (type_) {
    case Null: return "null";
    case Bool: return b_ ? "true" : "false";
    case Number: return str();
    case String: return json_escape(s_);
    case Array: {
      std::string o = "[";
      for (size_t i = 0; i < arr_.size(); ++i) o += (i ? "," : "") + arr_[i].dump();
      return o + "]";
    }
    case Object: {
      std::string o = "{";
      for (size_t i = 0; i < obj_.size(); ++i) o += (i ? "," : "") + json_escape(obj_[i].first) + ":" + obj_[i].second.dump();
      return o + "}";
    }
  }
  return "null";
}

struct JsonParser {
  const std::string& t;
  size_t i = 0;
  std::string err;
  int depth = 0;

  explicit JsonParser(const std::string& text) : t(text) {}

  void ws() {
    while (i < t.size() && (t[i] == ' ' || t[i] == '\t' || t[i] == '\n' || t[i] == '\r')) ++i;
  }
  bool fail(const char* what) {
    if (err.empty()) err = std::string(what) + " at position " + std::to_string(i);
    return false;
  }

  static int hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  }
  bool u4(unsigned& v) {
    if (i + 4 > t.size()) return false;
    v = 0;
    for (int k = 0; k < 4; ++k) {
      int h = hex(t[i + k]);
      if (h < 0) return false;
      v = v * 16 + (unsigned)h;
    }
    i += 4;
    return true;
  }

  bool string(std::string& out) {
    if (i >= t.size() || t[i] != '"') return fail("expected \"");
    ++i;
    while (i < t.size()) {
      char c = t[i++];
      if (c == '"') return true;
      if (c != '\\') {
        out += c;
        continue;
      }
      if (i >= t.size()) break;
      char e = t[i++];
      switch (e) {
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case '/': out += '/'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'u': {
          unsigned cp;
          if (!u4(cp)) return fail("invalid \\u escape");
          if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < t.size() && t[i] == '\\' && t[i + 1] == 'u') {
            size_t save = i;
            i += 2;
            unsigned lo;
            if (u4(lo) && lo >= 0xDC00 && lo < 0xE000) cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
            else i = save;
          }
          utf8_put(out, cp);
          break;
        }
        default: return fail("invalid escape");
      }
    }
    return fail("unterminated string");
  }

  bool value(Json& v) {
    if (++depth > 200) return fail("nested too deep");
    ws();
    if (i >= t.size()) return fail("unexpected end of text");
    char c = t[i];
    bool ok = true;
    if (c == '{') {
      v = Json::object();
      ++i;
      ws();
      if (i < t.size() && t[i] == '}') {
        ++i;
      } else {
        for (;;) {
          ws();
          std::string k;
          if (!string(k)) { ok = false; break; }
          ws();
          if (i >= t.size() || t[i] != ':') { ok = fail("expected :"); break; }
          ++i;
          Json item;
          if (!value(item)) { ok = false; break; }
          v.obj_.push_back({k, std::move(item)});
          ws();
          if (i < t.size() && t[i] == ',') { ++i; continue; }
          if (i < t.size() && t[i] == '}') { ++i; break; }
          ok = fail("expected , or }");
          break;
        }
      }
    } else if (c == '[') {
      v = Json::array();
      ++i;
      ws();
      if (i < t.size() && t[i] == ']') {
        ++i;
      } else {
        for (;;) {
          Json item;
          if (!value(item)) { ok = false; break; }
          v.arr_.push_back(std::move(item));
          ws();
          if (i < t.size() && t[i] == ',') { ++i; continue; }
          if (i < t.size() && t[i] == ']') { ++i; break; }
          ok = fail("expected , or ]");
          break;
        }
      }
    } else if (c == '"') {
      std::string s;
      ok = string(s);
      v = Json(s);
    } else if (t.compare(i, 4, "true") == 0) {
      v = Json(true);
      i += 4;
    } else if (t.compare(i, 5, "false") == 0) {
      v = Json(false);
      i += 5;
    } else if (t.compare(i, 4, "null") == 0) {
      v = Json();
      i += 4;
    } else if (c == '-' || (c >= '0' && c <= '9')) {
      const char* start = t.c_str() + i;
      char* end = nullptr;
      double d = std::strtod(start, &end);
      if (end == start) ok = fail("invalid number");
      i += (size_t)(end - start);
      v = Json(d);
    } else {
      ok = fail("unexpected value");
    }
    --depth;
    return ok;
  }
};

bool Json::parse(const std::string& text, Json& out, std::string* err) {
  JsonParser p(text);
  Json v;
  bool ok = p.value(v);
  if (ok) {
    p.ws();
    if (p.i != text.size()) ok = p.fail("trailing text");
  }
  if (!ok) {
    if (err) *err = p.err;
    return false;
  }
  out = std::move(v);
  return true;
}

bool Json::parse_loose(const std::string& text, Json& out) {
  if (parse(text, out) && out.is_object()) return true;
  // Probar cada '{' como comienzo de un objeto balanceado (respetando strings).
  for (size_t start = text.find('{'); start != std::string::npos; start = text.find('{', start + 1)) {
    int depth = 0;
    bool in_str = false, esc = false;
    for (size_t k = start; k < text.size(); ++k) {
      char c = text[k];
      if (in_str) {
        if (esc) esc = false;
        else if (c == '\\') esc = true;
        else if (c == '"') in_str = false;
        continue;
      }
      if (c == '"') in_str = true;
      else if (c == '{') ++depth;
      else if (c == '}' && --depth == 0) {
        std::string cand = text.substr(start, k - start + 1);
        if (parse(cand, out) && out.is_object()) return true;
        // Error común de modelos chicos: coma antes de } o ].
        std::string fixed;
        for (size_t m = 0; m < cand.size(); ++m) {
          if (cand[m] == ',') {
            size_t n = m + 1;
            while (n < cand.size() && (cand[n] == ' ' || cand[n] == '\n' || cand[n] == '\r' || cand[n] == '\t')) ++n;
            if (n < cand.size() && (cand[n] == '}' || cand[n] == ']')) continue;
          }
          fixed += cand[m];
        }
        if (parse(fixed, out) && out.is_object()) return true;
        break;
      }
    }
  }
  return false;
}
