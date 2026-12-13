#include "core/ini.h"

#include <cstdlib>

#include "core/strutil.h"

void Ini::parse(const std::string& text0) {
  lines_.clear();
  std::string text = text0;
  if (starts_with(text, "\xEF\xBB\xBF")) text.erase(0, 3);  // BOM del Bloc de notas
  std::string section;
  for (std::string& l : split(text, '\n')) {
    if (!l.empty() && l.back() == '\r') l.pop_back();
    Line ln;
    ln.raw = l;
    std::string t = trim(l);
    if (!t.empty() && t[0] == '[' && t.back() == ']') {
      section = lower_ascii(trim(t.substr(1, t.size() - 2)));
      ln.section = section;
    } else if (!t.empty() && t[0] != ';' && t[0] != '#' && t.find('=') != std::string::npos) {
      size_t eq = t.find('=');
      ln.section = section;
      ln.key = lower_ascii(trim(t.substr(0, eq)));
      ln.value = trim(t.substr(eq + 1));
    } else {
      ln.section = section;
    }
    lines_.push_back(std::move(ln));
  }
  while (!lines_.empty() && lines_.back().key.empty() && trim(lines_.back().raw).empty()) lines_.pop_back();
}

std::string Ini::serialize() const {
  std::string out;
  for (const Line& l : lines_) {
    if (!l.key.empty()) out += l.key + " = " + l.value;
    else out += l.raw;
    out += "\r\n";  // el Bloc de notas de XP no entiende \n solo
  }
  return out;
}

std::string Ini::get(const std::string& section, const std::string& key, const std::string& def) const {
  for (const Line& l : lines_)
    if (l.section == section && l.key == key) return l.value;
  return def;
}

int Ini::get_int(const std::string& section, const std::string& key, int def) const {
  std::string v = get(section, key);
  if (v.empty()) return def;
  char* end = nullptr;
  long n = std::strtol(v.c_str(), &end, 10);
  return end && *end == 0 ? (int)n : def;
}

bool Ini::has(const std::string& section, const std::string& key) const {
  for (const Line& l : lines_)
    if (l.section == section && l.key == key) return true;
  return false;
}

void Ini::remove(const std::string& section, const std::string& key) {
  for (size_t i = 0; i < lines_.size(); ++i)
    if (lines_[i].section == section && lines_[i].key == key) {
      lines_.erase(lines_.begin() + i);
      return;
    }
}

void Ini::set(const std::string& section, const std::string& key, const std::string& value) {
  int last_in_section = -1;
  bool header = false;
  for (size_t i = 0; i < lines_.size(); ++i) {
    Line& l = lines_[i];
    if (l.section != section) continue;
    if (l.key == key) {
      l.value = value;
      return;
    }
    if (l.key.empty() && trim(l.raw).empty()) continue;  // no después de una línea en blanco
    last_in_section = (int)i;
    header = true;
  }
  Line ln;
  ln.section = section;
  ln.key = key;
  ln.value = value;
  if (!header) {
    if (!lines_.empty()) {
      Line blank;
      blank.section = lines_.back().section;
      lines_.push_back(blank);
    }
    Line h;
    h.section = section;
    h.raw = "[" + section + "]";
    lines_.push_back(h);
    lines_.push_back(ln);
    return;
  }
  lines_.insert(lines_.begin() + last_in_section + 1, ln);
}

void Ini::remove_section(const std::string& section) {
  std::vector<Line> keep;
  for (Line& l : lines_)
    if (l.section != section) keep.push_back(std::move(l));
  lines_ = std::move(keep);
}
