#pragma once

#include <pgmspace.h>

// Public half of the RSA-2048 key that signs OTA images (the private half never
// enters the repository; see docs/OTA.md). Kept in flash and copied to RAM only
// while an update is being verified.
static const char kOtaPublicKeyPem[] PROGMEM = R"KEY(-----BEGIN PUBLIC KEY-----
MIIBIjANBgkqhkiG9w0BAQEFAAOCAQ8AMIIBCgKCAQEA7bG6STmoet/iJRWU+Q1F
OiQVCKZVSpK08u9wVLZV4BhaiMbkn27VBK0AB4QYCefAx8WhQGFINnjjtxdhMS9M
CXHNnd1ZW8B4EG9YPDPzYpeGr38gQa8YNbCPTrcsHTqKsZTRjniUDaBNX/Wue4I1
7za+Tctk6BkXvi1RPvwqxrK7UJY+QqBy/qTzv7LX2Drw8GrXVQuKkjmwj3Kpq6Ei
17ylWciQiVKaRLWHWg7fYwXm2CjEeiQJqrdp1DnaO4K3FN5DjEtIfVPL05IbCRYH
fzK48RW1xVerKRqpY+fleCrdOphFoNvhtECQdq/+CLsRXfE+0m5UtnU38S5mjLGA
NwIDAQAB
-----END PUBLIC KEY-----
)KEY";
