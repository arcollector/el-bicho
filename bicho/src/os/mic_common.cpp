#include "os/mic.h"

namespace {
void put32(std::string& s, uint32_t v) {
  for (int i = 0; i < 4; ++i) s += (char)((v >> (8 * i)) & 0xFF);
}
void put16(std::string& s, uint16_t v) {
  s += (char)(v & 0xFF);
  s += (char)(v >> 8);
}
}  // namespace

std::string wav_bytes(const std::vector<int16_t>& pcm, int rate) {
  uint32_t data = (uint32_t)(pcm.size() * 2);
  std::string s = "RIFF";
  put32(s, 36 + data);
  s += "WAVEfmt ";
  put32(s, 16);
  put16(s, 1);  // PCM
  put16(s, 1);  // mono
  put32(s, (uint32_t)rate);
  put32(s, (uint32_t)rate * 2);
  put16(s, 2);
  put16(s, 16);
  s += "data";
  put32(s, data);
  for (int16_t v : pcm) put16(s, (uint16_t)v);
  return s;
}
