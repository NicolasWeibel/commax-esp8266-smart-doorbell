#include <cassert>
#include <cstring>
#include <iostream>

#include "FunctionProtocol.h"

namespace {

void parseLatestTest() {
  char url[128];
  uint32_t version = 99;

  assert(FunctionProtocol::parseLatest("{\"version\":0}", version, url,
                                  sizeof(url)));
  assert(version == 0U && url[0] == '\0');

  assert(FunctionProtocol::parseLatest(
      "{\"version\":111,\"url\":\"https://x.supabase.co/storage/v1/object/"
      "sign/timbre-firmware/timbre-111.bin?token=a.b-c_d\"}",
      version, url, sizeof(url)));
  assert(version == 111U);
  assert(std::strcmp(url,
                     "https://x.supabase.co/storage/v1/object/sign/"
                     "timbre-firmware/timbre-111.bin?token=a.b-c_d") == 0);

  // Missing pieces, escapes, oversized values or a URL that does not fit.
  assert(!FunctionProtocol::parseLatest("{}", version, url, sizeof(url)));
  // Up to date: the function sends the published build without a URL.
  assert(FunctionProtocol::parseLatest("{\"version\":5}", version, url,
                                  sizeof(url)));
  assert(version == 5U && url[0] == '\0');
  assert(!FunctionProtocol::parseLatest("{\"version\":5,\"url\":\"\"}", version,
                                   url, sizeof(url)));
  assert(!FunctionProtocol::parseLatest("{\"version\":5,\"url\":\"https:\\/\\/x\"}",
                                   version, url, sizeof(url)));
  assert(!FunctionProtocol::parseLatest("{\"version\":1234567890}", version, url,
                                   sizeof(url)));
  assert(!FunctionProtocol::parseLatest("{\"version\":-1}", version, url,
                                   sizeof(url)));
  char tiny[8];
  assert(!FunctionProtocol::parseLatest("{\"version\":5,\"url\":\"https://x/y\"}",
                                   version, tiny, sizeof(tiny)));
}

void sameHostTest() {
  const char* function =
      "https://ref.supabase.co/functions/v1/timbre-foto";
  assert(FunctionProtocol::sameHttpsHost(
      "https://ref.supabase.co/storage/v1/object/sign/a.bin?token=x",
      function));
  assert(!FunctionProtocol::sameHttpsHost("http://ref.supabase.co/a.bin",
                                     function));
  assert(!FunctionProtocol::sameHttpsHost("https://ref.supabase.co.evil.test/a",
                                     function));
  assert(!FunctionProtocol::sameHttpsHost("https://other.supabase.co/a.bin",
                                     function));
  assert(!FunctionProtocol::sameHttpsHost("https://ref.supabase.co:8443/a.bin",
                                     function));
  assert(!FunctionProtocol::sameHttpsHost("https://ref.supabase.co", function));
}

void contentRangeTest() {
  uint32_t start = 0;
  uint32_t end = 0;
  uint32_t total = 0;
  assert(FunctionProtocol::parseContentRange("bytes 0-2047/516234", start, end,
                                        total));
  assert(start == 0U && end == 2047U && total == 516234U);
  assert(FunctionProtocol::parseContentRange("bytes 514048-516233/516234", start,
                                        end, total));
  assert(end - start + 1U == 2186U);

  assert(!FunctionProtocol::parseContentRange("bytes */516234", start, end, total));
  assert(!FunctionProtocol::parseContentRange("bytes 10-5/100", start, end, total));
  assert(!FunctionProtocol::parseContentRange("bytes 0-100/100", start, end,
                                         total));
  assert(!FunctionProtocol::parseContentRange("bytes 0-99/100 ", start, end,
                                         total));
  assert(!FunctionProtocol::parseContentRange(nullptr, start, end, total));
}

void markerScannerTest() {
  const uint8_t image[] = "xxTIMBRE_BUILD=11TIMBRE_BUILD=111;yy";
  FunctionProtocol::MarkerScanner whole("TIMBRE_BUILD=111;");
  whole.feed(image, sizeof(image) - 1U);
  assert(whole.found());

  // Split at every position: a marker across two chunks is still found.
  for (size_t cut = 0; cut <= sizeof(image) - 1U; ++cut) {
    FunctionProtocol::MarkerScanner split("TIMBRE_BUILD=111;");
    split.feed(image, cut);
    split.feed(image + cut, sizeof(image) - 1U - cut);
    assert(split.found());
  }

  // Another build, or only a prefix of the marker, is not a match.
  FunctionProtocol::MarkerScanner other("TIMBRE_BUILD=110;");
  other.feed(image, sizeof(image) - 1U);
  assert(!other.found());
  const uint8_t prefixOnly[] = "TIMBRE_BUILD=%lu;";
  FunctionProtocol::MarkerScanner format("TIMBRE_BUILD=111;");
  format.feed(prefixOnly, sizeof(prefixOnly) - 1U);
  assert(!format.found());
}

void commandTest() {
  using FunctionProtocol::Command;
  using FunctionProtocol::parseCommand;
  assert(parseCommand("{\"version\":112}") == Command::None);
  assert(parseCommand("{\"version\":112,\"comando\":\"logs\"}") == Command::Logs);
  assert(parseCommand("{\"comando\":\"prueba\",\"version\":1}") == Command::Test);
  assert(parseCommand("{\"version\":1,\"comando\":\"ota\"}") == Command::Ota);
  assert(parseCommand("{\"version\":1,\"comando\":\"reiniciar\"}") ==
         Command::Restart);
  assert(parseCommand("{\"version\":1,\"comando\":\"borrar\"}") ==
         Command::Unknown);
  assert(parseCommand("{\"version\":1,\"comando\":\"\"}") == Command::Unknown);
  assert(parseCommand("{\"version\":1,\"comando\":\"muy_largo_de_mas_x\"}") ==
         Command::Unknown);
  // A value that looks like a field name is not a field.
  assert(parseCommand("{\"estado\":\"comando\"}") == Command::None);
  // With a URL as well (the reply of an update).
  assert(parseCommand("{\"version\":2,\"comando\":\"logs\",\"url\":"
                      "\"https://x/y\"}") == Command::Logs);
}

void photoReplyTest() {
  using FunctionProtocol::PhotoState;
  using FunctionProtocol::parsePhotoReply;
  char url[64];
  assert(parsePhotoReply("{\"estado\":\"lista\",\"url\":\"https://x/s/a.jpg"
                         "?token=t\"}",
                         url, sizeof(url)) == PhotoState::Ready);
  assert(std::strcmp(url, "https://x/s/a.jpg?token=t") == 0);
  assert(parsePhotoReply("{\"estado\":\"lista\"}", url, sizeof(url)) ==
         PhotoState::Failed);
  assert(parsePhotoReply("{\"estado\":\"pendiente\"}", url, sizeof(url)) ==
         PhotoState::Pending);
  assert(parsePhotoReply("{\"estado\":\"pedida\"}", url, sizeof(url)) ==
         PhotoState::Pending);
  assert(parsePhotoReply("{\"estado\":\"existente\"}", url, sizeof(url)) ==
         PhotoState::Pending);
  assert(parsePhotoReply("{\"estado\":\"fallida\"}", url, sizeof(url)) ==
         PhotoState::Failed);
  assert(parsePhotoReply("{\"estado\":\"limitada\"}", url, sizeof(url)) ==
         PhotoState::Failed);
  assert(parsePhotoReply("{\"error\":\"No autorizado\"}", url, sizeof(url)) ==
         PhotoState::Failed);
  assert(parsePhotoReply("", url, sizeof(url)) == PhotoState::Failed);
  char tiny[8];
  assert(parsePhotoReply("{\"estado\":\"lista\",\"url\":\"https://x/a.jpg\"}",
                         tiny, sizeof(tiny)) == PhotoState::Failed);
}

}  // namespace

int main() {
  markerScannerTest();
  parseLatestTest();
  sameHostTest();
  contentRangeTest();
  commandTest();
  photoReplyTest();
  std::cout << "Function protocol tests passed\n";
  return 0;
}
