#include <cassert>
#include <cstring>
#include <iostream>
#include <string>

#include "VisitLog.h"

namespace {

VisitRecord visit(const char* sequence, uint16_t presses) {
  VisitRecord record{};
  assert(VisitRecord::copySequence(record.sequence, sequence));
  record.presses = presses;
  return record;
}

void ringTest() {
  VisitLog log;
  assert(log.empty());
  log.push(VisitRecord{});  // without sequence: ignored
  assert(log.empty());

  for (uint16_t i = 1; i <= 6; ++i) {
    std::string sequence = "db-1-2-3-" + std::to_string(i) + "-f";
    log.push(visit(sequence.c_str(), i));
  }
  // Capacity 3: the three oldest were dropped and counted.
  assert(log.count() == VisitLog::kCapacity);
  assert(log.dropped() == 3U);
  assert(log.at(0).presses == 4U && log.at(2).presses == 6U);

  // Sent 2 and the 3 dropped ones; the rest stays.
  log.acknowledge(2, 3);
  assert(log.count() == 1U && log.dropped() == 0U);
  assert(log.at(0).presses == 6U);
  log.push(visit("db-x-f", 7));
  assert(log.count() == 2U && log.at(1).presses == 7U);
  log.acknowledge(9, 9);
  assert(log.empty() && log.dropped() == 0U);
}

void sequenceTest() {
  VisitRecord record{};
  // The longest sequence the firmware generates (40 characters) fits.
  const char* longest = "db-ffffff-ffffffff-ffffffff-4294967295-i";
  assert(std::strlen(longest) == 40U);
  assert(VisitRecord::copySequence(record.insistence, longest));
  assert(std::strcmp(record.insistence, longest) == 0);
  assert(!VisitRecord::copySequence(
      record.sequence, "db-ffffffffff-ffffffffff-ffffffffff-4294967295-f"));
  assert(record.sequence[0] == '\0');
  assert(VisitRecord::copySequence(record.insistence, nullptr));
  assert(record.insistence[0] == '\0');
  assert(visitCount(70000U) == 65535U && visitCount(12U) == 12U);
}

void jsonTest() {
  VisitRecord record = visit("db-1-2-3-4-f", 7);
  assert(VisitRecord::copySequence(record.insistence, "db-1-2-3-5-i"));
  record.firstEpoch = 1765139000U;
  record.lastEpoch = 1765139100U;
  record.firstPresses = 3;
  char out[VisitLog::kJsonCapacity];
  assert(VisitLog::formatJson(record, out, sizeof(out)) > 0U);
  assert(std::strcmp(out,
                     "{\"secuencia\":\"db-1-2-3-4-f\",\"insistencia\":"
                     "\"db-1-2-3-5-i\",\"primero\":1765139000,\"ultimo\":"
                     "1765139100,\"toques\":7,\"primer_minuto\":3,"
                     "\"ocasiones\":0}") == 0);

  // Worst case fits the declared capacity.
  VisitRecord worst{};
  std::memset(worst.sequence, 'a', sizeof(worst.sequence) - 1U);
  std::memset(worst.insistence, 'b', sizeof(worst.insistence) - 1U);
  worst.firstEpoch = worst.lastEpoch = 4294967295U;
  worst.presses = worst.firstPresses = worst.occasions = 65535U;
  assert(VisitLog::formatJson(worst, out, sizeof(out)) > 0U);

  char tiny[16];
  assert(VisitLog::formatJson(record, tiny, sizeof(tiny)) == 0U);
  assert(tiny[0] == '\0');
}

}  // namespace

int main() {
  ringTest();
  sequenceTest();
  jsonTest();
  std::cout << "Visit log tests passed\n";
  return 0;
}
