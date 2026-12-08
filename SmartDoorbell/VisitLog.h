#pragma once

// Visit history for the hogarapp app (docs/ARCHITECTURE.md, "Visit history").
// Every finished bell session (and every offline summary once delivered) is
// kept here until the next maintenance check carries it to the "timbre-foto"
// function. Pure C++ so the host tests can exercise it
// (tests/host/VisitLogTests.cpp). RAM only: a restart before the check loses
// the pending visits (the app still shows the photo request, without counts).

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

// Format strings live in flash on the ESP8266 (string literals would take RAM).
#ifdef ARDUINO
#include <pgmspace.h>
#define TIMBRE_VISIT_SNPRINTF(out, size, format, ...) \
  snprintf_P(out, size, PSTR(format), __VA_ARGS__)
#else
#define TIMBRE_VISIT_SNPRINTF(out, size, format, ...) \
  std::snprintf(out, size, format, __VA_ARGS__)
#endif

struct VisitRecord {
  // Sequence of the first notification (…-f) or of the offline summary (…-r).
  char sequence[44]{};
  // Sequence of the insistence notification (…-i), empty without insistence.
  char insistence[44]{};
  // Epoch seconds, 0 when unknown.
  uint32_t firstEpoch = 0;
  uint32_t lastEpoch = 0;
  uint16_t presses = 0;
  // Presses before the insistence started (0 = unknown, e.g. after a restart).
  uint16_t firstPresses = 0;
  // Offline summaries: separate occasions (sessions) while offline.
  uint16_t occasions = 0;

  bool valid() const { return sequence[0] != '\0'; }
  void clear() { *this = VisitRecord{}; }

  // Copies a sequence id; false when it does not fit (the visit is skipped).
  static bool copySequence(char (&out)[44], const char* sequenceId) {
    out[0] = '\0';
    if (sequenceId == nullptr) {
      return true;
    }
    const size_t length = std::strlen(sequenceId);
    if (length >= sizeof(out)) {
      return false;
    }
    std::memcpy(out, sequenceId, length + 1U);
    return true;
  }
};

class VisitLog {
 public:
  // Sessions end after 2 minutes of silence and are reported a minute later:
  // more than three waiting means the function has been unreachable.
  static constexpr uint8_t kCapacity = 3;

  // Adds a finished visit; when full, the oldest one is dropped (counted).
  void push(const VisitRecord& visit) {
    if (!visit.valid()) {
      return;
    }
    if (count_ == kCapacity) {
      dropOldest(1U);
      ++dropped_;
    }
    items_[(head_ + count_) % kCapacity] = visit;
    ++count_;
  }

  uint8_t count() const { return count_; }
  bool empty() const { return count_ == 0U; }
  // Visits lost because the log was full (reported, then reset).
  uint16_t dropped() const { return dropped_; }
  const VisitRecord& at(uint8_t index) const {
    return items_[(head_ + index) % kCapacity];
  }

  // The function stored the first `sent` visits.
  void acknowledge(uint8_t sent, uint16_t droppedSent) {
    dropOldest(sent);
    dropped_ = dropped_ >= droppedSent ? dropped_ - droppedSent : 0U;
  }

  // One visit as a JSON object (no allocation). Returns the length written, or
  // 0 when it does not fit.
  static size_t formatJson(const VisitRecord& visit, char* out, size_t size) {
    if (out == nullptr || size == 0U) {
      return 0;
    }
    const int written = TIMBRE_VISIT_SNPRINTF(
        out, size,
        "{\"secuencia\":\"%s\",\"insistencia\":\"%s\",\"primero\":%lu,"
        "\"ultimo\":%lu,\"toques\":%u,\"primer_minuto\":%u,\"ocasiones\":%u}",
        visit.sequence, visit.insistence,
        static_cast<unsigned long>(visit.firstEpoch),
        static_cast<unsigned long>(visit.lastEpoch),
        static_cast<unsigned>(visit.presses),
        static_cast<unsigned>(visit.firstPresses),
        static_cast<unsigned>(visit.occasions));
    if (written <= 0 || static_cast<size_t>(written) >= size) {
      out[0] = '\0';
      return 0;
    }
    return static_cast<size_t>(written);
  }

  // Worst case of formatJson (two 43-character sequences, 10-digit numbers).
  static constexpr size_t kJsonCapacity = 240;

 private:
  void dropOldest(uint8_t n) {
    if (n > count_) {
      n = count_;
    }
    head_ = static_cast<uint8_t>((head_ + n) % kCapacity);
    count_ = static_cast<uint8_t>(count_ - n);
  }

  VisitRecord items_[kCapacity]{};
  uint8_t head_ = 0;
  uint8_t count_ = 0;
  uint16_t dropped_ = 0;
};

// Clamps a press counter to the 16-bit fields of VisitRecord.
inline uint16_t visitCount(uint32_t value) {
  return value > 65535U ? 65535U : static_cast<uint16_t>(value);
}
