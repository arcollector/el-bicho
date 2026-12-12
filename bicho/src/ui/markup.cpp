#include "ui/markup.h"

#include <cstring>

namespace {

struct State {
  bool bold = false;
  InkRole role;
  int link = -1;
};

bool starts(std::string_view s, size_t i, const char* p) {
  size_t n = std::strlen(p);
  return s.size() - i >= n && s.compare(i, n, p) == 0;
}

bool allowed_url(std::string_view u) {
  return u.rfind("https://", 0) == 0 || u.rfind("http://", 0) == 0 || u.rfind("bicho:", 0) == 0;
}

bool role_named(std::string_view name, InkRole& r) {
  if (name == "acento") r = InkRole::Accent;
  else if (name == "gris") r = InkRole::Text2;
  else if (name == "error") r = InkRole::Error;
  else if (name == "texto") r = InkRole::Text;
  else return false;
  return true;
}

class Parser {
 public:
  Parser(RichText& out, const MarkupStyles& st) : out_(out), st_(st) {}

  void run(std::string_view s, State state) {
    size_t i = 0;
    std::string buf;
    auto flush = [&]() {
      if (buf.empty()) return;
      const TextStyle& ts = state.bold ? st_.bold : st_.normal;
      InkRole role = state.link >= 0 ? InkRole::Accent
                     : state.bold && st_.bold_accent && state.role == st_.role ? InkRole::Accent
                                                                           : state.role;
      out_.append(buf, ts, role, state.link);
      buf.clear();
    };
    while (i < s.size()) {
      char c = s[i];
      if (c == '\\' && i + 1 < s.size()) {
        buf += s[i + 1];
        i += 2;
        continue;
      }
      if (starts(s, i, "**")) {
        // Solo si hay un cierre más adelante; si no, son asteriscos literales.
        if (state.bold || s.find("**", i + 2) != std::string_view::npos) {
          flush();
          state.bold = !state.bold;
          i += 2;
          continue;
        }
      }
      if (c == '`') {
        size_t e = s.find('`', i + 1);
        if (e != std::string_view::npos && e > i + 1) {
          flush();
          out_.append(s.substr(i + 1, e - i - 1), st_.mono, state.link >= 0 ? InkRole::Accent : state.role,
                      state.link);
          i = e + 1;
          continue;
        }
      }
      if (c == '[' && state.link < 0) {
        size_t close = s.find("](", i + 1);
        size_t end = close == std::string_view::npos ? close : s.find(')', close + 2);
        if (end != std::string_view::npos) {
          std::string_view label = s.substr(i + 1, close - i - 1);
          std::string_view url = s.substr(close + 2, end - close - 2);
          if (!label.empty() && allowed_url(url) && url.find(' ') == std::string_view::npos) {
            flush();
            State inner = state;
            inner.link = out_.add_link(std::string(url));
            run(label, inner);
            i = end + 1;
            continue;
          }
        }
      }
      if (c == '{') {
        size_t bar = s.find('|', i + 1);
        size_t end = bar == std::string_view::npos ? bar : s.find('}', bar + 1);
        InkRole r;
        if (end != std::string_view::npos && role_named(s.substr(i + 1, bar - i - 1), r)) {
          flush();
          State inner = state;
          inner.role = r;
          run(s.substr(bar + 1, end - bar - 1), inner);
          i = end + 1;
          continue;
        }
      }
      if (state.link < 0 && (starts(s, i, "https://") || starts(s, i, "http://")) &&
          (i == 0 || s[i - 1] == ' ' || s[i - 1] == '\n' || s[i - 1] == '(')) {
        size_t e = i;
        while (e < s.size() && s[e] != ' ' && s[e] != '\n' && s[e] != '\t') ++e;
        while (e > i && std::strchr(".,;:!?)\"'", s[e - 1])) --e;  // puntuación final no es parte de la URL
        flush();
        std::string_view url = s.substr(i, e - i);
        int link = out_.add_link(std::string(url));
        out_.append(url, state.bold ? st_.bold : st_.normal, InkRole::Accent, link);
        i = e;
        continue;
      }
      buf += c;
      ++i;
    }
    flush();
  }

 private:
  RichText& out_;
  const MarkupStyles& st_;
};

}  // namespace

void markup_append(RichText& out, std::string_view src, const MarkupStyles& st) {
  State s;
  s.role = st.role;
  Parser(out, st).run(src, s);
}
