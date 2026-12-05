// SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <string_view>

namespace files {
inline std::string format_hex(std::string_view bytes) {
  constexpr char digits[] = "0123456789ABCDEF";
  std::string text;
  text.reserve(bytes.size() * 3);
  for (size_t i = 0; i < bytes.size(); ++i) {
    if (i)
      text += i % 8 ? ' ' : '\n';
    unsigned char value = bytes[i];
    text += digits[value >> 4];
    text += digits[value & 15];
  }
  return text;
}

inline bool append_hex(std::string_view text, std::string &bytes) {
  int high = -1;
  for (char c : text) {
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
      if (high >= 0)
        return false;
      continue;
    }
    int digit;
    if (c >= '0' && c <= '9')
      digit = c - '0';
    else if (c >= 'a' && c <= 'f')
      digit = c - 'a' + 10;
    else if (c >= 'A' && c <= 'F')
      digit = c - 'A' + 10;
    else
      return false;
    if (high < 0)
      high = digit;
    else {
      bytes += char(high * 16 + digit);
      high = -1;
    }
  }
  return high < 0;
}
} // namespace files
