#include <algorithm>
#include <array>
#include <cassert>

#include "hmi/storage/wav_stream.hpp"

namespace {

void write_le(std::FILE *file, std::uint32_t value, unsigned bytes) {
  for (unsigned i = 0; i < bytes; ++i) {
    assert(std::fputc(static_cast<int>(value & 0xff), file) != EOF);
    value >>= 8U;
  }
}

/** 알려진 진폭의 8-bit mono WAV를 넣어 재샘플링과 마지막 프레임을 검증한다. */
std::FILE *make_wav(std::uint32_t rate, std::uint32_t samples) {
  auto *file = std::tmpfile();
  assert(file);
  const auto tag = [file](const char *value) { assert(std::fwrite(value, 1, 4, file) == 4); };
  tag("RIFF");
  write_le(file, 36 + samples, 4);
  tag("WAVE");
  tag("fmt ");
  write_le(file, 16, 4);
  write_le(file, 1, 2);
  write_le(file, 1, 2);
  write_le(file, rate, 4);
  write_le(file, rate, 4);
  write_le(file, 1, 2);
  write_le(file, 8, 2);
  tag("data");
  write_le(file, samples, 4);
  std::array<std::uint8_t, 256> samples_block{};
  samples_block.fill(160);
  while (samples) {
    const auto n = std::min<std::size_t>(samples, samples_block.size());
    assert(std::fwrite(samples_block.data(), 1, n, file) == n);
    samples -= n;
  }
  return file;
}

void verify_stream(unsigned rate) {
  hmi::storage::WavStream reader;
  reader.reset();
  reader.open(make_wav(rate, rate * 2));
  while (reader.status() == hmi::storage::WavStatus::loading) {
    assert(reader.reading());
    reader.fill();
  }
  auto stream = reader.stream();
  assert(stream.valid() && stream.frames == 32000);
  std::array<std::int16_t, 300> samples{};
  std::size_t total = 0;
  while (total < stream.frames) {
    reader.fill();
    const auto n = stream.peek(stream.context, samples.data(), samples.size());
    assert(n != 0 && n <= stream.frames - total);
    assert(std::all_of(samples.begin(), samples.begin() + n, [](auto sample) { return sample == 8192; }));
    // 작업 버퍼를 일부만 소비한 경우 나머지가 다음 읽기에 남아 있어야 한다.
    const auto consumed = std::min<std::size_t>(n, 243);
    stream.consume(stream.context, consumed);
    total += consumed;
  }
  assert(!reader.reading());
  assert(stream.peek(stream.context, samples.data(), samples.size()) == 0);
}

}  // namespace

int main() {
  for (const auto rate : {8000U, 16000U, 22050U, 32000U, 44100U, 48000U}) {
    verify_stream(rate);
  }
  hmi::storage::WavStream reader;
  reader.reset();
  reader.open(make_wav(24000, 24000));
  assert(!reader.reading() && reader.status() == hmi::storage::WavStatus::unsupported);
}
