#pragma once

#include <Arduino.h>

// Remote diagnostics (docs/OTA.md, "Remote diagnostics"). Every serial line
// is also kept in a small RAM ring, prefixed with the time it was written, so
// the device can send its recent lines to the function. The prefix is the epoch
// (seconds, local clock synchronized by NTP) or, before the first
// synchronization, the uptime in seconds; the function tells them apart by
// size. Periodic status lines (heartbeat, memory, service status) are not kept:
// their figures travel with every maintenance check anyway, and they would push
// the events out. [WARN] and [ERROR] lines also go to a second, smaller ring so
// a busy bell session cannot push them out before they are sent.
//
// The firmware keeps writing `Serial.print(...)`: below, `Serial` is redirected
// to this tee, which forwards everything to the real UART.
class LogCapture : public Print {
 public:
  static LogCapture& instance();

  // The subset of HardwareSerial used by the firmware.
  void begin(unsigned long baud);
  void setDebugOutput(bool enabled);
  int available();
  int read();
  void flush() override;
  size_t write(uint8_t value) override;
  size_t write(const uint8_t* buffer, size_t size) override;

  // Seconds since boot (64-bit, does not wrap with millis()).
  uint32_t uptimeSeconds();
  uint32_t warnings() const { return warnings_; }
  uint32_t errors() const { return errors_; }
  // A [WARN] or [ERROR] line arrived since the last successful export.
  bool problemsSinceExport() const { return problemsSinceExport_; }
  // Appends the kept lines (or only the [WARN]/[ERROR] ones), oldest first,
  // escaped for a JSON string.
  void appendJsonEscaped(String& out) const { recent_.appendJsonEscaped(out); }
  void appendProblemsJsonEscaped(String& out) const {
    problems_.appendJsonEscaped(out);
  }
  bool hasProblemLines() const { return !problems_.empty(); }
  void markExported() { problemsSinceExport_ = false; }
  // Prints the kept lines to the UART only (not captured again).
  void dump();

  static constexpr size_t kRingBytes = 1280;
  static constexpr size_t kProblemRingBytes = 256;
  static constexpr size_t kLineBytes = 200;

 private:
  // Lines kept in a circular buffer; once full, the oldest are overwritten.
  template <size_t Bytes>
  class LineRing {
   public:
    void push(char value) {
      data_[head_] = value;
      head_ = (head_ + 1U) % Bytes;
      if (used_ < Bytes) {
        ++used_;
      }
    }
    bool empty() const { return used_ == 0U; }
    // Calls write(char) for every kept character, oldest first. Once the ring
    // has wrapped, the oldest line is cut: it starts at the next one.
    template <typename Write>
    void forEach(Write write) const {
      size_t index = (head_ + Bytes - used_) % Bytes;
      size_t remaining = used_;
      if (used_ == Bytes) {
        while (remaining > 0U && data_[index] != '\n') {
          index = (index + 1U) % Bytes;
          --remaining;
        }
        if (remaining > 0U) {
          index = (index + 1U) % Bytes;
          --remaining;
        }
      }
      for (; remaining > 0U; --remaining) {
        write(data_[index]);
        index = (index + 1U) % Bytes;
      }
    }
    void appendJsonEscaped(String& out) const {
      forEach([&out](char value) {
        if (value == '\n') {
          out += F("\\n");
        } else if (value == '"' || value == '\\') {
          out += '\\';
          out += value;
        } else {
          out += value;
        }
      });
    }

   private:
    char data_[Bytes]{};
    size_t head_ = 0;
    size_t used_ = 0;
  };

  LogCapture() = default;
  void capture(char value);
  void commitLine();
  bool keepLine() const;
  template <size_t Bytes>
  void storeLine(LineRing<Bytes>& ring, const char* prefix, int prefixLength);

  LineRing<kRingBytes> recent_{};
  LineRing<kProblemRingBytes> problems_{};
  char line_[kLineBytes]{};
  size_t lineLength_ = 0;
  bool lineTruncated_ = false;
  uint32_t warnings_ = 0;
  uint32_t errors_ = 0;
  bool problemsSinceExport_ = false;
  uint32_t lastMillis_ = 0;
  uint32_t millisWraps_ = 0;
};

#ifndef TIMBRE_LOG_CAPTURE_IMPLEMENTATION
#define Serial (LogCapture::instance())
#endif
