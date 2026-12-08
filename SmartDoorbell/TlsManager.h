#pragma once

#include <Arduino.h>
#include <CertStoreBearSSL.h>
#include <WiFiClientSecureBearSSL.h>

class TlsManager {
 public:
  bool begin(bool filesystemReady);
  bool configureNtfy(BearSSL::WiFiClientSecure& client,
                     bool timeValid,
                     time_t currentEpoch,
                     uint32_t timeoutMs);
  // Same validation as ntfy, with explicit buffer sizes (Supabase needs more).
  bool configureClient(BearSSL::WiFiClientSecure& client,
                       bool timeValid,
                       time_t currentEpoch,
                       uint32_t timeoutMs,
                       uint16_t receiveBufferBytes,
                       uint16_t transmitBufferBytes);

  // Supabase (function and Storage, one host): offers the session of the last
  // connection, so the next handshake can be abbreviated (measured 2.5 s ->
  // 0.1 s when the same Cloudflare server answers; otherwise a full handshake).
  // ntfy.sh does not resume sessions.
  bool configureSupabase(BearSSL::WiFiClientSecure& client,
                         time_t currentEpoch,
                         uint32_t timeoutMs);

  bool ready() const;
  int certificateCount() const;

 private:
  BearSSL::CertStore certificateStore_{};
  BearSSL::Session supabaseSession_{};
  bool ready_ = false;
  int certificateCount_ = 0;
};
