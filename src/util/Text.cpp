#include "util/Text.h"

#include <chrono>
#include <cstdint>
#include <ctime>
#include <random>

namespace dw::text {

namespace {

bool nextCodepoint(std::string_view s, std::size_t& i, char32_t& cp) {
  const auto c = static_cast<unsigned char>(s[i]);
  auto cont = [&](std::size_t k) -> int {
    if (i + k >= s.size()) return -1;
    const auto b = static_cast<unsigned char>(s[i + k]);
    return (b & 0xC0) == 0x80 ? (b & 0x3F) : -1;
  };
  if (c < 0x80) {
    cp = c;
    i += 1;
    return true;
  }
  if ((c & 0xE0) == 0xC0) {
    const int a = cont(1);
    if (a >= 0) {
      cp = ((c & 0x1Fu) << 6) | static_cast<char32_t>(a);
      i += 2;
      return true;
    }
  } else if ((c & 0xF0) == 0xE0) {
    const int a = cont(1), b = cont(2);
    if (a >= 0 && b >= 0) {
      cp = ((c & 0x0Fu) << 12) | (static_cast<char32_t>(a) << 6) | static_cast<char32_t>(b);
      i += 3;
      return true;
    }
  } else if ((c & 0xF8) == 0xF0) {
    const int a = cont(1), b = cont(2), d = cont(3);
    if (a >= 0 && b >= 0 && d >= 0) {
      cp = ((c & 0x07u) << 18) | (static_cast<char32_t>(a) << 12) | (static_cast<char32_t>(b) << 6) |
           static_cast<char32_t>(d);
      i += 4;
      return true;
    }
  }
  cp = 0xFFFD;  // byte inválido: se conserva tal cual
  i += 1;
  return false;
}

void appendUtf8(std::string& out, char32_t cp) {
  if (cp < 0x80) {
    out += static_cast<char>(cp);
  } else if (cp < 0x800) {
    out += static_cast<char>(0xC0 | (cp >> 6));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    out += static_cast<char>(0xE0 | (cp >> 12));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else {
    out += static_cast<char>(0xF0 | (cp >> 18));
    out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  }
}

// U+00C0..U+00DE (y su par minúsculo U+00E0..U+00FE), índice = (cp - 0xC0) & 0x1F
const char* const kLatin1[31] = {"a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e",
                                 "e", "i", "i", "i", "i", "d",  "n",  "o", "o", "o", "o",
                                 "o", " ", "o", "u", "u", "u",  "u",  "y", "th"};

// U+0100..U+017F
constexpr std::string_view kExtA =
    "aaaaaa" "cccccccc" "dddd" "eeeeeeeeee" "gggggggg" "hhhh" "iiiiiiiiii" "ii" "jj" "kkk" "llllllllll"
    "nnnnnnnnn" "oooooo" "oo" "rrrrrr" "ssssssss" "tttttt" "uuuuuuuuuuuu" "ww" "yyy" "zzzzzz" "s";
static_assert(kExtA.size() == 128, "tabla Latin Extendido-A incompleta");

bool isWordByte(unsigned char c) {
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0x80;
}

}  // namespace

std::string foldAscii(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  std::size_t i = 0;
  while (i < s.size()) {
    char32_t cp = 0;
    const std::size_t start = i;
    const bool valid = nextCodepoint(s, i, cp);
    if (!valid) {
      out.append(s.substr(start, i - start));
    } else if (cp < 0x80) {
      char c = static_cast<char>(cp);
      if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
      out += c;
    } else if (cp >= 0x300 && cp <= 0x36F) {
      // diacrítico combinante: se descarta
    } else if (cp >= 0xC0 && cp <= 0xFF) {
      if (cp == 0xDF) out += "ss";
      else if (cp == 0xFF) out += 'y';
      else out += kLatin1[(cp - 0xC0) & 0x1F];
    } else if (cp >= 0x100 && cp <= 0x17F) {
      out += kExtA[cp - 0x100];
    } else {
      appendUtf8(out, cp);
    }
  }
  return out;
}

std::string slugify(std::string_view utf8) {
  const std::string folded = foldAscii(utf8);
  std::string out;
  for (const char c : folded) {
    const bool alnum = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    if (alnum) out += c;
    else if (!out.empty() && out.back() != '-') out += '-';
    if (out.size() >= 60) break;
  }
  while (!out.empty() && out.back() == '-') out.pop_back();
  return out.empty() ? "sin-nombre" : out;
}

std::string randomHex(std::size_t digits) {
  static thread_local std::mt19937_64 rng{std::random_device{}()};
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  out.reserve(digits);
  for (std::size_t i = 0; i < digits; ++i) out += kHex[rng() & 0xF];
  return out;
}

std::string timestampCompact() {
  const std::time_t t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
  std::tm tm{};
#ifdef _WIN32
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  char buf[32];
  std::strftime(buf, sizeof buf, "%Y%m%d-%H%M%S", &tm);
  return buf;
}

std::string_view trim(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n'))
    s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n'))
    s.remove_suffix(1);
  return s;
}

bool startsWith(std::string_view s, std::string_view prefix) {
  return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

std::vector<std::string> tokenize(std::string_view folded) {
  std::vector<std::string> out;
  std::size_t i = 0;
  while (i < folded.size()) {
    while (i < folded.size() && !isWordByte(static_cast<unsigned char>(folded[i]))) ++i;
    const std::size_t start = i;
    while (i < folded.size() && isWordByte(static_cast<unsigned char>(folded[i]))) ++i;
    if (i > start) out.emplace_back(folded.substr(start, i - start));
  }
  return out;
}

}  // namespace dw::text
