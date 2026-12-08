// This file talks to the real UART, so it must not see the Serial redirection.
#define TIMBRE_LOG_CAPTURE_IMPLEMENTATION
#include "LogCapture.h"

#include <cstring>
#include <time.h>

namespace {

// Periodic lines that are not kept in the ring.
const char* const kSkippedPrefixes[] = {
    "[INFO] HEARTBEAT",
    "[INFO] SERVICE_STATUS",
    "[INFO] MEMORY",
    "[INFO] DETECTOR_STATUS",
};

bool startsWith(const char* text, size_t length, const char* prefix) {
  const size_t prefixLength = std::strlen(prefix);
  return length >= prefixLength && std::memcmp(text, prefix, prefixLength) == 0;
}

}  // namespace

LogCapture& LogCapture::instance() {
  static LogCapture capture;
  return capture;
}

void LogCapture::begin(unsigned long baud) {
  Serial.begin(baud);
}

void LogCapture::setDebugOutput(bool enabled) {
  Serial.setDebugOutput(enabled);
}

int LogCapture::available() {
  return Serial.available();
}

int LogCapture::read() {
  return Serial.read();
}

void LogCapture::flush() {
  Serial.flush();
}

size_t LogCapture::write(uint8_t value) {
  capture(static_cast<char>(value));
  return Serial.write(value);
}

size_t LogCapture::write(const uint8_t* buffer, size_t size) {
  for (size_t i = 0; i < size; ++i) {
    capture(static_cast<char>(buffer[i]));
  }
  return Serial.write(buffer, size);
}

uint32_t LogCapture::uptimeSeconds() {
  const uint32_t now = millis();
  if (now < lastMillis_) {
    ++millisWraps_;
  }
  lastMillis_ = now;
  const uint64_t totalMs =
      (static_cast<uint64_t>(millisWraps_) << 32U) | static_cast<uint64_t>(now);
  return static_cast<uint32_t>(totalMs / 1000U);
}

void LogCapture::capture(char value) {
  if (value == '\r') {
    return;
  }
  if (value == '\n') {
    commitLine();
    return;
  }
  if (lineLength_ < kLineBytes) {
    // The function accepts printable ASCII only.
    line_[lineLength_++] = (value >= 0x20 && value <= 0x7e) ? value : '?';
  } else {
    lineTruncated_ = true;
  }
}

bool LogCapture::keepLine() const {
  if (lineLength_ == 0U) {
    return false;
  }
  for (const char* prefix : kSkippedPrefixes) {
    if (startsWith(line_, lineLength_, prefix)) {
      return false;
    }
  }
  return true;
}

void LogCapture::commitLine() {
  bool problem = false;
  if (startsWith(line_, lineLength_, "[WARN]")) {
    ++warnings_;
    problem = true;
  } else if (startsWith(line_, lineLength_, "[ERROR]")) {
    ++errors_;
    problem = true;
  }
  if (problem) {
    problemsSinceExport_ = true;
  }

  if (problem || keepLine()) {
    // Epoch once NTP has set the clock (2020 onwards); uptime before that.
    const time_t epoch = time(nullptr);
    char prefix[16];
    const int prefixLength =
        epoch >= 1577836800
            ? snprintf(prefix, sizeof(prefix), "%lu ",
                       static_cast<unsigned long>(epoch))
            : snprintf(prefix, sizeof(prefix), "%lu ",
                       static_cast<unsigned long>(uptimeSeconds()));
    if (keepLine()) {
      storeLine(recent_, prefix, prefixLength);
    }
    if (problem) {
      storeLine(problems_, prefix, prefixLength);
    }
  }
  lineLength_ = 0;
  lineTruncated_ = false;
}

template <size_t Bytes>
void LogCapture::storeLine(LineRing<Bytes>& ring,
                           const char* prefix,
                           int prefixLength) {
  for (int i = 0; i < prefixLength; ++i) {
    ring.push(prefix[i]);
  }
  for (size_t i = 0; i < lineLength_; ++i) {
    ring.push(line_[i]);
  }
  if (lineTruncated_) {
    ring.push('~');
  }
  ring.push('\n');
}

void LogCapture::dump() {
  Serial.println(F("[INFO] REGISTRO | begin"));
  recent_.forEach([](char value) { Serial.write(static_cast<uint8_t>(value)); });
  Serial.println(F("[INFO] REGISTRO | problems"));
  problems_.forEach(
      [](char value) { Serial.write(static_cast<uint8_t>(value)); });
  Serial.println(F("[INFO] REGISTRO | end"));
}
