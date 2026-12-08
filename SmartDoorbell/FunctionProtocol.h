#pragma once

// Pure helpers for the protocol with the hogarapp "timbre-foto" function
// (photos, maintenance checks, OTA). They have no Arduino dependency so the host
// tests can exercise them (tests/host/FunctionProtocolTests.cpp).

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace FunctionProtocol {

// Parses an unsigned decimal value of up to 9 digits. Returns the position after
// the digits, or nullptr when there is no number.
inline const char* parseUnsigned(const char* text, uint32_t& value) {
  if (text == nullptr || *text < '0' || *text > '9') {
    return nullptr;
  }
  uint32_t result = 0;
  uint8_t digits = 0;
  while (*text >= '0' && *text <= '9') {
    if (++digits > 9U) {
      return nullptr;
    }
    result = result * 10U + static_cast<uint32_t>(*text - '0');
    ++text;
  }
  value = result;
  return text;
}

enum class FieldResult : uint8_t { Missing, Invalid, Found };

// Copies the string field "name":"value" of a flat JSON reply. The function
// never sends escapes in these fields (signed Storage URLs, states, commands),
// so a backslash, an empty value or one that does not fit is Invalid.
inline FieldResult stringField(const char* json,
                               const char* name,
                               char* out,
                               size_t outSize) {
  if (json == nullptr || name == nullptr || out == nullptr || outSize == 0U) {
    return FieldResult::Invalid;
  }
  out[0] = '\0';
  const size_t nameLength = std::strlen(name);
  const char* cursor = json;
  while ((cursor = std::strchr(cursor, '"')) != nullptr) {
    if (std::strncmp(cursor + 1, name, nameLength) == 0 &&
        std::strncmp(cursor + 1 + nameLength, "\":\"", 3) == 0) {
      const char* start = cursor + nameLength + 4;
      const char* end = std::strchr(start, '"');
      if (end == nullptr) {
        return FieldResult::Invalid;
      }
      const size_t length = static_cast<size_t>(end - start);
      if (length == 0U || length >= outSize ||
          std::memchr(start, '\\', length) != nullptr) {
        return FieldResult::Invalid;
      }
      std::memcpy(out, start, length);
      out[length] = '\0';
      return FieldResult::Found;
    }
    ++cursor;
  }
  return FieldResult::Missing;
}

// Reads the reply of the maintenance check ("firmware" action):
// {"version":N,"url":"https://..."} when N is newer than the device build, or
// just {"version":N} otherwise (url is then left empty). A "comando" field is
// read separately with parseCommand.
inline bool parseLatest(const char* json,
                        uint32_t& version,
                        char* url,
                        size_t urlSize) {
  if (json == nullptr || url == nullptr || urlSize == 0U) {
    return false;
  }
  url[0] = '\0';
  const char* versionField = std::strstr(json, "\"version\":");
  if (versionField == nullptr ||
      parseUnsigned(versionField + 10, version) == nullptr) {
    return false;
  }
  return stringField(json, "url", url, urlSize) != FieldResult::Invalid;
}

// Remote commands the device accepts (the function keeps the same list).
enum class Command : uint8_t { None, Logs, Test, Ota, Restart, Unknown };

inline Command parseCommand(const char* json) {
  char text[16];
  const FieldResult result = stringField(json, "comando", text, sizeof(text));
  if (result == FieldResult::Missing) {
    return Command::None;
  }
  if (result == FieldResult::Invalid) {
    return Command::Unknown;
  }
  if (std::strcmp(text, "logs") == 0) {
    return Command::Logs;
  }
  if (std::strcmp(text, "prueba") == 0) {
    return Command::Test;
  }
  if (std::strcmp(text, "ota") == 0) {
    return Command::Ota;
  }
  if (std::strcmp(text, "reiniciar") == 0) {
    return Command::Restart;
  }
  return Command::Unknown;
}

// State of a photo, from the "pedir"/"consultar" reply.
enum class PhotoState : uint8_t { Pending, Ready, Failed };

// Ready only with a URL; Pending while the function is still taking it
// ("pendiente", "pedida", "existente"); anything else means no photo for this
// notification ("fallida", "limitada", "desconocida", an unknown reply).
inline PhotoState parsePhotoReply(const char* json, char* url, size_t urlSize) {
  char state[16];
  if (stringField(json, "estado", state, sizeof(state)) != FieldResult::Found) {
    return PhotoState::Failed;
  }
  if (std::strcmp(state, "lista") == 0) {
    return stringField(json, "url", url, urlSize) == FieldResult::Found
               ? PhotoState::Ready
               : PhotoState::Failed;
  }
  if (std::strcmp(state, "pendiente") == 0 ||
      std::strcmp(state, "pedida") == 0 ||
      std::strcmp(state, "existente") == 0) {
    return PhotoState::Pending;
  }
  return PhotoState::Failed;
}

// The image must come from the same HTTPS host as the function that announced
// it. The signature already protects integrity; this only keeps the device from
// being pointed at arbitrary servers.
inline bool sameHttpsHost(const char* url, const char* referenceUrl) {
  static const char kScheme[] = "https://";
  const size_t schemeLength = sizeof(kScheme) - 1U;
  if (url == nullptr || referenceUrl == nullptr ||
      std::strncmp(url, kScheme, schemeLength) != 0 ||
      std::strncmp(referenceUrl, kScheme, schemeLength) != 0) {
    return false;
  }
  const char* host = url + schemeLength;
  const char* referenceHost = referenceUrl + schemeLength;
  const size_t hostLength = std::strcspn(host, "/:?#");
  const size_t referenceLength = std::strcspn(referenceHost, "/:?#");
  return hostLength > 0U && hostLength == referenceLength &&
         std::strncmp(host, referenceHost, hostLength) == 0 &&
         host[hostLength] == '/';
}

// Parses "bytes <start>-<end>/<total>" (Content-Range of a 206 response).
inline bool parseContentRange(const char* header,
                              uint32_t& start,
                              uint32_t& end,
                              uint32_t& total) {
  static const char kPrefix[] = "bytes ";
  if (header == nullptr ||
      std::strncmp(header, kPrefix, sizeof(kPrefix) - 1U) != 0) {
    return false;
  }
  const char* cursor = parseUnsigned(header + sizeof(kPrefix) - 1U, start);
  if (cursor == nullptr || *cursor != '-') {
    return false;
  }
  cursor = parseUnsigned(cursor + 1, end);
  if (cursor == nullptr || *cursor != '/') {
    return false;
  }
  cursor = parseUnsigned(cursor + 1, total);
  return cursor != nullptr && *cursor == '\0' && start <= end && end < total;
}

// Streaming search for a short marker (KMP), so a match split across two
// download chunks is still found.
class MarkerScanner {
 public:
  explicit MarkerScanner(const char* needle) {
    length_ = 0;
    while (needle != nullptr && needle[length_] != '\0' &&
           length_ < kCapacity) {
      needle_[length_] = needle[length_];
      ++length_;
    }
    failure_[0] = 0;
    uint8_t k = 0;
    for (uint8_t i = 1; i < length_; ++i) {
      while (k > 0 && needle_[i] != needle_[k]) {
        k = failure_[k - 1];
      }
      if (needle_[i] == needle_[k]) {
        ++k;
      }
      failure_[i] = k;
    }
  }

  void feed(const uint8_t* data, size_t size) {
    if (found_ || length_ == 0U) {
      return;
    }
    for (size_t i = 0; i < size; ++i) {
      const char c = static_cast<char>(data[i]);
      while (matched_ > 0 && c != needle_[matched_]) {
        matched_ = failure_[matched_ - 1];
      }
      if (c == needle_[matched_]) {
        ++matched_;
      }
      if (matched_ == length_) {
        found_ = true;
        return;
      }
    }
  }

  bool found() const { return found_; }

 private:
  static constexpr uint8_t kCapacity = 32;
  char needle_[kCapacity]{};
  uint8_t failure_[kCapacity]{};
  uint8_t length_ = 0;
  uint8_t matched_ = 0;
  bool found_ = false;
};

}  // namespace FunctionProtocol
