#pragma once

#include <Arduino.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecureBearSSL.h>

#include "FunctionProtocol.h"
#include "TlsManager.h"

// Asks the hogarapp "timbre-foto" function for the door camera photo of a
// notification (docs/ARCHITECTURE.md, "Door camera photo"). The function takes
// the photo, stores it in a private bucket and returns a signed link that the
// notification attaches; the phones download it from Supabase.
class PhotoClient {
 public:
  struct Result {
    FunctionProtocol::PhotoState state = FunctionProtocol::PhotoState::Failed;
    // No usable reply (network, TLS, timeout or HTTP 5xx): worth asking again.
    bool transportError = false;
    int httpCode = 0;
    uint32_t elapsedMs = 0;
  };

  explicit PhotoClient(TlsManager& tlsManager) : tls_(tlsManager) {}

  // Same configuration as OTA: the function URL and key from Secrets.h.
  static bool configured();

  // action: "pedir" takes the photo (once per sequence), "consultar" only
  // looks. Waits up to waitSeconds for the photo; url receives the signed link
  // when the state is Ready. With keepOpen the connection stays open for the
  // next request (about 9 KB of heap): call close() when done. It fits
  // together with an open ntfy connection (measured 12.7 KB left).
  // sessionId: for the insistence photo, the sequence of the first
  // notification, so the app joins both photos in the same visit. presses:
  // presses of the session so far (0 = not sent), shown in the app at once.
  Result request(const char* action,
                 const char* sequenceId,
                 uint8_t waitSeconds,
                 time_t currentEpoch,
                 String& url,
                 bool keepOpen = false,
                 const char* sessionId = nullptr,
                 uint32_t presses = 0);
  void close();

 private:
  TlsManager& tls_;
  BearSSL::WiFiClientSecure client_{};
  HTTPClient http_{};
  bool open_ = false;
};
