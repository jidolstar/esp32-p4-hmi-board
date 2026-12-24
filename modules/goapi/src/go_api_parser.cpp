#include "hmi/goapi/go_api_parser.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

#include "hmi/goapi/go_api_time.hpp"
#include "hmi/goapi/history_aggregator.hpp"
#include "hmi/json/json_reader.hpp"

namespace hmi::goapi {
namespace {

using hmi::json::Reader;
using hmi::json::Token;

bool is_container(Token token) noexcept {
  return token == Token::begin_object || token == Token::begin_array;
}

// key 다음 값을 건너뛴다. 오류면 false다.
bool skip_value(Reader& reader) noexcept {
  const Token token = reader.next();
  if (token == Token::error || token == Token::end) {
    return false;
  }
  return reader.skip();
}

/**
 * key 다음 값이 문자열이면 UTF-8로 복사하고, 숫자면 원문을 복사한다. null이나 그 밖의 값은
 * 빈 문자열이다. 다 담지 못하면 `truncated`를 세운다. JSON 오류면 false다.
 */
bool read_text(Reader& reader, char* output, std::size_t capacity, bool& truncated) noexcept {
  output[0] = '\0';
  truncated = false;
  const Token token = reader.next();
  if (token == Token::string) {
    truncated = !reader.copy_string(output, capacity);
    return true;
  }
  if (token == Token::number) {
    const std::string_view raw = reader.raw();
    if (raw.size() + 1U > capacity) {
      truncated = true;
      return true;
    }
    std::memcpy(output, raw.data(), raw.size());
    output[raw.size()] = '\0';
    return true;
  }
  if (token == Token::error || token == Token::end) {
    return false;
  }
  return reader.skip();
}

/**
 * 공통 응답 틀 `{"success":..,"data":{..},"meta":{..}}`을 읽는다. `data`·`meta` 객체는 각 handler가
 * `begin_object` 다음부터 짝 `end_object`까지 읽는다. 객체가 아니면 건너뛴다.
 */
template <typename DataHandler, typename MetaHandler>
ParseStatus read_envelope(std::string_view body, DataHandler&& data_handler,
                          MetaHandler&& meta_handler) noexcept {
  Reader reader(body);
  if (reader.next() != Token::begin_object) {
    return ParseStatus::malformed;
  }
  bool success_seen = false;
  bool success = false;
  bool data_seen = false;
  while (reader.next() == Token::key) {
    if (reader.string_equals("success")) {
      const Token token = reader.next();
      success_seen = token == Token::literal_true || token == Token::literal_false;
      success = token == Token::literal_true;
      if (!reader.skip()) {
        return ParseStatus::malformed;
      }
    } else if (reader.string_equals("data") || reader.string_equals("meta")) {
      const bool data = reader.string_equals("data");
      const Token token = reader.next();
      if (token == Token::begin_object) {
        if (!(data ? data_handler(reader) : meta_handler(reader))) {
          return ParseStatus::malformed;
        }
        data_seen = data_seen || data;
      } else if (!reader.skip()) {
        return ParseStatus::malformed;
      }
    } else if (!skip_value(reader)) {
      return ParseStatus::malformed;
    }
  }
  if (reader.token() != Token::end_object || reader.next() != Token::end) {
    return ParseStatus::malformed;
  }
  if (success_seen && !success) {
    return ParseStatus::api_error;
  }
  return success_seen && data_seen ? ParseStatus::ok : ParseStatus::malformed;
}

// 객체 안을 끝까지 읽으며 key마다 `handler(reader)`를 부른다. handler가 값을 소비해야 한다.
template <typename KeyHandler>
bool read_object(Reader& reader, KeyHandler&& handler) noexcept {
  while (reader.next() == Token::key) {
    if (!handler(reader)) {
      return false;
    }
  }
  return reader.token() == Token::end_object;
}

PointKind parse_kind(const char* text) noexcept {
  if (std::strcmp(text, "cumulative") == 0) {
    return PointKind::cumulative;
  }
  if (std::strcmp(text, "instant") == 0) {
    return PointKind::instant;
  }
  // 2026-11-18 확인: 음수밸브처럼 0·1 값을 보내는 포인트는 `state`이고 단위가 null이다.
  if (std::strcmp(text, "state") == 0) {
    return PointKind::state;
  }
  return PointKind::unknown;
}

bool parse_point(Reader& reader, Catalog& catalog, bool keep, std::uint8_t site_index) noexcept {
  Point point{};
  point.site = site_index;
  bool id_valid = false;
  const bool ok = read_object(reader, [&](Reader& item) noexcept {
    bool truncated = false;
    if (item.string_equals("id")) {
      if (!read_text(item, point.id, sizeof(point.id), truncated)) {
        return false;
      }
      id_valid = !truncated && point.id[0] != '\0';
      return true;
    }
    if (item.string_equals("name")) {
      return read_text(item, point.name, sizeof(point.name), truncated);
    }
    if (item.string_equals("unit")) {
      return read_text(item, point.unit, sizeof(point.unit), truncated);
    }
    if (item.string_equals("source_field")) {
      return read_text(item, point.source_field, sizeof(point.source_field), truncated);
    }
    if (item.string_equals("device_sn")) {
      return read_text(item, point.device_sn, sizeof(point.device_sn), truncated);
    }
    if (item.string_equals("kind")) {
      char kind[16]{};
      if (!read_text(item, kind, sizeof(kind), truncated)) {
        return false;
      }
      point.kind = parse_kind(kind);
      return true;
    }
    if (item.string_equals("scale_factor")) {
      const Token token = item.next();
      double scale = 0.0;
      // 배율은 문자열(`"1.0000000000"`)로 온다. 0 이하나 읽을 수 없으면 1로 둔다.
      if ((token == Token::string || token == Token::number) && item.number(scale) && scale > 0.0) {
        point.scale = scale;
      }
      return item.skip();
    }
    return skip_value(item);
  });
  if (!ok) {
    return false;
  }
  if (!keep) {
    return true;
  }
  if (!id_valid || catalog.point_count >= kMaxPoints) {
    catalog.truncated = true;
    return true;
  }
  catalog.points[catalog.point_count++] = point;
  return true;
}

bool parse_site(Reader& reader, Catalog& catalog) noexcept {
  const bool keep = catalog.site_count < kMaxSites;
  const std::uint8_t site_index = static_cast<std::uint8_t>(catalog.site_count);
  Site site{};
  site.first_point = catalog.point_count;
  bool id_valid = false;
  const bool ok = read_object(reader, [&](Reader& item) noexcept {
    bool truncated = false;
    if (item.string_equals("id")) {
      if (!read_text(item, site.id, sizeof(site.id), truncated)) {
        return false;
      }
      id_valid = !truncated && site.id[0] != '\0';
      return true;
    }
    if (item.string_equals("name")) {
      return read_text(item, site.name, sizeof(site.name), truncated);
    }
    if (item.string_equals("point_list")) {
      const Token token = item.next();
      if (token != Token::begin_array) {
        return token != Token::error && item.skip();
      }
      while (item.next() == Token::begin_object) {
        if (!parse_point(item, catalog, keep, site_index)) {
          return false;
        }
      }
      return item.token() == Token::end_array;
    }
    return skip_value(item);
  });
  if (!ok) {
    return false;
  }
  if (!keep || !id_valid) {
    // 버린 사이트의 포인트도 함께 버린다.
    catalog.point_count = site.first_point;
    catalog.truncated = true;
    return true;
  }
  site.point_count = static_cast<std::uint16_t>(catalog.point_count - site.first_point);
  catalog.sites[catalog.site_count++] = site;
  return true;
}

/** latest·history 행 배열에서 칸 위치다. 응답 `fields`가 있으면 그 순서를 따른다. */
struct FieldMap {
  std::size_t time = 1U;
  std::size_t value = 2U;
  std::size_t status = 3U;
};

bool read_fields(Reader& reader, FieldMap& map) noexcept {
  const Token token = reader.next();
  if (token != Token::begin_array) {
    return token != Token::error && reader.skip();
  }
  std::size_t index = 0U;
  while (true) {
    const Token item = reader.next();
    if (item == Token::end_array) {
      return true;
    }
    if (item == Token::error || item == Token::end) {
      return false;
    }
    if (item == Token::string) {
      if (reader.string_equals("received_at")) {
        map.time = index;
      } else if (reader.string_equals("value")) {
        map.value = index;
      } else if (reader.string_equals("value_status")) {
        map.status = index;
      }
    } else if (!reader.skip()) {
      return false;
    }
    ++index;
  }
}

struct RowValues {
  bool has_time = false;
  bool has_value = false;
  bool available = false;
  KstSeconds time = 0;
  double value = 0.0;
};

// reader는 행 배열의 `begin_array` 위에 있다.
bool read_row(Reader& reader, const FieldMap& map, RowValues& row) noexcept {
  row = {};
  std::size_t index = 0U;
  while (true) {
    const Token token = reader.next();
    if (token == Token::end_array) {
      return true;
    }
    if (token == Token::error || token == Token::end) {
      return false;
    }
    if (index == map.time && token == Token::string) {
      row.has_time = parse_kst(reader.raw(), row.time);
    } else if (index == map.value) {
      row.has_value = reader.number(row.value);
    } else if (index == map.status && token == Token::string) {
      row.available = reader.string_equals("available");
    }
    if (is_container(token) && !reader.skip()) {
      return false;
    }
    ++index;
  }
}

/**
 * `point_list` 배열을 읽는다. 항목마다 `point_id`와 행들을 `on_row(point_id, row, first)`에 넘긴다.
 * `point_id`가 `data_list`보다 뒤에 오면 id 없이(빈 문자열) 넘긴다.
 */
template <typename RowHandler>
bool read_point_list(Reader& reader, const FieldMap& map, RowHandler&& on_row) noexcept {
  const Token token = reader.next();
  if (token != Token::begin_array) {
    return token != Token::error && reader.skip();
  }
  while (reader.next() == Token::begin_object) {
    char point_id[kIdCapacity]{};
    bool first_row = true;
    const bool ok = read_object(reader, [&](Reader& item) noexcept {
      bool truncated = false;
      if (item.string_equals("point_id")) {
        return read_text(item, point_id, sizeof(point_id), truncated);
      }
      if (!item.string_equals("data_list")) {
        return skip_value(item);
      }
      const Token list = item.next();
      if (list != Token::begin_array) {
        return list != Token::error && item.skip();
      }
      while (true) {
        const Token row_token = item.next();
        if (row_token == Token::end_array) {
          return true;
        }
        if (row_token != Token::begin_array) {
          if (row_token == Token::error || row_token == Token::end || !item.skip()) {
            return false;
          }
          continue;
        }
        RowValues row;
        if (!read_row(item, map, row)) {
          return false;
        }
        on_row(point_id, row, first_row);
        first_row = false;
      }
    });
    if (!ok) {
      return false;
    }
  }
  return reader.token() == Token::end_array;
}

/** JSON 문자열을 escape해 붙이는 고정 buffer writer다. 넘치면 `ok`가 false가 된다. */
class BodyWriter {
 public:
  BodyWriter(char* output, std::size_t capacity) noexcept
      : output_(output), capacity_(capacity), ok_(output != nullptr && capacity != 0U) {
    if (ok_) {
      output_[0] = '\0';
    }
  }

  void raw(std::string_view text) noexcept {
    for (const char value : text) {
      put(value);
    }
  }

  void string(std::string_view text) noexcept {
    put('"');
    for (const char value : text) {
      const unsigned char code = static_cast<unsigned char>(value);
      if (value == '"' || value == '\\') {
        put('\\');
        put(value);
      } else if (code < 0x20U) {
        char escaped[8]{};
        std::snprintf(escaped, sizeof(escaped), "\\u%04x", static_cast<unsigned>(code));
        raw(escaped);
      } else {
        put(value);
      }
    }
    put('"');
  }

  [[nodiscard]] std::size_t finish() noexcept {
    if (!ok_) {
      if (output_ != nullptr && capacity_ != 0U) {
        output_[0] = '\0';
      }
      return 0U;
    }
    output_[used_] = '\0';
    return used_;
  }

 private:
  void put(char value) noexcept {
    if (!ok_ || used_ + 1U >= capacity_) {
      ok_ = false;
      return;
    }
    output_[used_++] = value;
  }

  char* output_ = nullptr;
  std::size_t capacity_ = 0U;
  std::size_t used_ = 0U;
  bool ok_ = false;
};

}  // namespace

bool valid_device_serial(std::string_view serial) noexcept {
  constexpr std::string_view prefix = "go-hmi-";
  if (serial.size() != kDeviceSerialCapacity - 1U || serial.substr(0U, prefix.size()) != prefix) return false;
  for (std::size_t i = prefix.size(); i < serial.size(); ++i) {
    if (i == prefix.size() + 6U ? serial[i] != '-' : serial[i] < '0' || serial[i] > '9') return false;
  }
  return true;
}

ParseStatus parse_device_registration(std::string_view body, char (&serial)[kDeviceSerialCapacity]) noexcept {
  char status[16]{}, candidate[kDeviceSerialCapacity]{};
  const auto parsed = read_envelope(body, [&](Reader& data) noexcept {
    return read_object(data, [&](Reader& field) noexcept {
      char* target = nullptr;
      std::size_t capacity = 0U;
      if (field.string_equals("status")) { target = status; capacity = sizeof(status); }
      else if (field.string_equals("serial")) { target = candidate; capacity = sizeof(candidate); }
      else return skip_value(field);
      return field.next() == Token::string && field.copy_string(target, capacity);
    });
  }, [](Reader& meta) noexcept { return meta.skip(); });
  if (parsed != ParseStatus::ok) return parsed;
  if (std::strcmp(status, "registered") == 0 && valid_device_serial(candidate)) {
    std::memcpy(serial, candidate, sizeof(candidate));
    return ParseStatus::ok;
  }
  if (std::strcmp(status, "unregistered") != 0 && std::strcmp(status, "excluded") != 0) return ParseStatus::malformed;
  serial[0] = '\0';
  return ParseStatus::ok;
}

namespace {

bool version_parts(std::string_view version, std::array<unsigned, 3>& parts) noexcept {
  for (std::size_t i = 0; i < parts.size(); ++i) {
    const auto dot = version.find('.');
    if ((dot == std::string_view::npos) != (i + 1 == parts.size())) return false;
    const auto digits = version.substr(0, dot);
    if (digits.empty() || digits.size() > 5 || (digits.size() > 1 && digits.front() == '0')) return false;
    for (char digit : digits) {
      if (digit < '0' || digit > '9') return false;
      parts[i] = parts[i] * 10U + static_cast<unsigned>(digit - '0');
    }
    if (dot != std::string_view::npos) version.remove_prefix(dot + 1);
  }
  return true;
}

bool ota_path_valid(std::string_view path) noexcept {
  constexpr std::string_view prefix = "/api/hmi/v1/releases/", suffix = "/ota";
  if (!path.starts_with(prefix) || !path.ends_with(suffix) ||
      path.size() <= prefix.size() + suffix.size()) return false;
  const auto id = path.substr(prefix.size(), path.size() - prefix.size() - suffix.size());
  if (id.front() == '0') return false;
  for (char c : id) if (c < '0' || c > '9') return false;
  return true;
}

bool read_ota(FirmwareReleaseCheck& candidate, Reader& ota) noexcept {
  bool sha_seen = false;
  const bool parsed = read_object(ota, [&](Reader& field) noexcept {
    if (field.string_equals("path"))
      return field.next() == Token::string && field.copy_string(candidate.path, sizeof(candidate.path));
    if (field.string_equals("size")) {
      if (field.next() != Token::number) return false;
      const auto text = field.raw();
      const auto parsed = std::from_chars(text.data(), text.data() + text.size(), candidate.size);
      return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size();
    }
    if (!field.string_equals("sha256")) return skip_value(field);
    char hex[kOtaSha256Bytes * 2 + 1]{};
    if (field.next() != Token::string || !field.copy_string(hex, sizeof(hex)) ||
        std::strlen(hex) != sizeof(hex) - 1) return false;
    const auto digit = [](char c) {
      if (c >= '0' && c <= '9') return c - '0';
      if (c >= 'a' && c <= 'f') return c - 'a' + 10;
      return -1;
    };
    for (std::size_t i = 0; i < candidate.sha256.size(); ++i) {
      const auto hi = digit(hex[i * 2]), lo = digit(hex[i * 2 + 1]);
      if (hi < 0 || lo < 0) return false;
      candidate.sha256[i] = static_cast<std::uint8_t>(hi * 16 + lo);
    }
    sha_seen = true;
    return true;
  });
  return parsed && sha_seen;
}

}  // namespace

bool valid_firmware_version(std::string_view version) noexcept {
  std::array<unsigned, 3> parts{};
  return version_parts(version, parts);
}

ParseStatus parse_firmware_release(std::string_view body, std::string_view board,
                                  std::string_view current, FirmwareReleaseCheck& result) noexcept {
  char status[24]{}, release_board[16]{};
  FirmwareReleaseCheck candidate{};
  bool ota_seen = false;
  const auto parsed = read_envelope(body, [&](Reader& data) noexcept {
    return read_object(data, [&](Reader& field) noexcept {
      if (field.string_equals("status"))
        return field.next() == Token::string && field.copy_string(status, sizeof(status));
      if (!field.string_equals("release")) return skip_value(field);
      if (field.next() != Token::begin_object) return false;
      return read_object(field, [&](Reader& release) noexcept {
        if (release.string_equals("board"))
          return release.next() == Token::string && release.copy_string(release_board, sizeof(release_board));
        if (release.string_equals("version"))
          return release.next() == Token::string && release.copy_string(candidate.version, sizeof(candidate.version));
        if (release.string_equals("ota")) {
          ota_seen = release.next() == Token::begin_object && read_ota(candidate, release);
          return ota_seen;
        }
        return skip_value(release);
      });
    });
  }, [](Reader& meta) noexcept { return meta.skip(); });
  if (parsed != ParseStatus::ok) return parsed;
  if (std::strcmp(status, "update_available") == 0) {
    std::array<unsigned, 3> installed{}, published{};
    if (board.empty() || board != release_board || !ota_seen || !candidate.size ||
        !ota_path_valid(candidate.path) || !version_parts(current, installed) ||
        !version_parts(candidate.version, published) || published <= installed) return ParseStatus::malformed;
    candidate.availability = FirmwareAvailability::update_available;
  } else {
    candidate.version[0] = '\0';
    if (std::strcmp(status, "unregistered") == 0) candidate.availability = FirmwareAvailability::unregistered;
    else if (std::strcmp(status, "excluded") == 0) candidate.availability = FirmwareAvailability::excluded;
    else if (std::strcmp(status, "up_to_date") != 0) return ParseStatus::malformed;
  }
  result = candidate;
  return ParseStatus::ok;
}

void Catalog::clear() noexcept {
  site_count = 0U;
  point_count = 0U;
  truncated = false;
  has_generated_at = false;
  generated_at = 0;
}

std::size_t Catalog::find_point(std::string_view id) const noexcept {
  for (std::size_t index = 0U; index < point_count; ++index) {
    if (id == points[index].id) {
      return index;
    }
  }
  return point_count;
}

std::size_t Catalog::find_site(std::string_view id) const noexcept {
  for (std::size_t index = 0U; index < site_count; ++index) {
    if (id == sites[index].id) {
      return index;
    }
  }
  return site_count;
}

ApiErrorBody parse_error_body(std::string_view body) noexcept {
  ApiErrorBody error;
  Reader reader(body);
  if (reader.next() != Token::begin_object) {
    return error;
  }
  bool failed = false;
  while (reader.next() == Token::key) {
    if (reader.string_equals("success")) {
      failed = reader.next() == Token::literal_false;
      reader.skip();
    } else if (reader.string_equals("code")) {
      bool truncated = false;
      if (!read_text(reader, error.code, sizeof(error.code), truncated)) {
        return {};
      }
    } else if (!skip_value(reader)) {
      return {};
    }
  }
  error.present = failed;
  if (!failed) {
    error.code[0] = '\0';
  }
  return error;
}

ParseStatus parse_sites(std::string_view body, Catalog& catalog) noexcept {
  catalog.clear();
  const ParseStatus status = read_envelope(
      body,
      [&](Reader& reader) noexcept {
        return read_object(reader, [&](Reader& item) noexcept {
          if (!item.string_equals("site_list")) {
            return skip_value(item);
          }
          const Token token = item.next();
          if (token != Token::begin_array) {
            return token != Token::error && item.skip();
          }
          while (item.next() == Token::begin_object) {
            if (!parse_site(item, catalog)) {
              return false;
            }
          }
          return item.token() == Token::end_array;
        });
      },
      [&](Reader& reader) noexcept {
        return read_object(reader, [&](Reader& item) noexcept {
          if (!item.string_equals("generated_at")) {
            return skip_value(item);
          }
          if (item.next() == Token::string) {
            catalog.has_generated_at = parse_kst(item.raw(), catalog.generated_at);
          }
          return item.skip();
        });
      });
  if (status != ParseStatus::ok) {
    catalog.clear();
  }
  return status;
}

ParseStatus parse_latest(std::string_view body, const Catalog& catalog, Readings& readings,
                         LatestResult& result) noexcept {
  result = {};
  FieldMap map;
  // 응답을 끝까지 검사한 뒤에만 반영하도록 먼저 읽고, 실패하면 이전 값을 그대로 둔다.
  const auto apply = [&](bool commit) noexcept {
    return read_envelope(
        body,
        [&](Reader& reader) noexcept {
          return read_object(reader, [&](Reader& item) noexcept {
            if (item.string_equals("fields")) {
              return read_fields(item, map);
            }
            if (!item.string_equals("point_list")) {
              return skip_value(item);
            }
            return read_point_list(item, map, [&](const char* id, const RowValues& row,
                                                  bool first) noexcept {
              if (!first || !commit) {
                return;
              }
              const std::size_t index = catalog.find_point(id);
              if (index >= catalog.point_count) {
                ++result.unknown;
                return;
              }
              Reading& reading = readings[index];
              reading.present = true;
              reading.valid = row.has_time && row.has_value && row.available;
              reading.received_at = row.has_time ? row.time : 0;
              reading.value = row.has_value ? row.value : 0.0;
              ++result.updated;
            });
          });
        },
        [](Reader& reader) noexcept {
          return read_object(reader, [](Reader& item) noexcept { return skip_value(item); });
        });
  };
  const ParseStatus status = apply(false);
  if (status != ParseStatus::ok) {
    return status;
  }
  map = FieldMap{};
  return apply(true);
}

ParseStatus parse_history_page(std::string_view body, std::string_view point_id,
                               HistoryRowSink sink, void* context, HistoryPage& page) noexcept {
  page = HistoryPage{};
  FieldMap map;
  return read_envelope(
      body,
      [&](Reader& reader) noexcept {
        return read_object(reader, [&](Reader& item) noexcept {
          if (item.string_equals("fields")) {
            return read_fields(item, map);
          }
          if (!item.string_equals("point_list")) {
            return skip_value(item);
          }
          return read_point_list(item, map, [&](const char* id, const RowValues& row,
                                                bool) noexcept {
            // 한 포인트만 요청하므로 id가 아직 없으면(뒤에 오는 경우) 요청 포인트로 본다.
            if (id[0] != '\0' && point_id != id) {
              return;
            }
            if (!row.has_time) {
              ++page.skipped;
              return;
            }
            ++page.rows;
            HistoryRow value;
            value.received_at = row.time;
            value.available = row.available && row.has_value;
            value.value = row.value;
            if (!value.available) {
              ++page.skipped;
            }
            if (sink != nullptr) {
              sink(context, value);
            }
          });
        });
      },
      [&](Reader& reader) noexcept {
        return read_object(reader, [&](Reader& item) noexcept {
          if (!item.string_equals("next_cursor")) {
            return skip_value(item);
          }
          bool truncated = false;
          if (!read_text(item, page.cursor, sizeof(page.cursor), truncated)) {
            return false;
          }
          page.cursor_truncated = truncated;
          page.has_cursor = !truncated && page.cursor[0] != '\0';
          if (!page.has_cursor) {
            page.cursor[0] = '\0';
          }
          return true;
        });
      });
}

std::size_t build_latest_body(const Catalog& catalog, char* output, std::size_t capacity) noexcept {
  BodyWriter writer(output, capacity);
  if (catalog.site_count == 0U) {
    static_cast<void>(writer.finish());
    return 0U;
  }
  writer.raw(R"({"mode":"latest","site_ids":[)");
  for (std::size_t index = 0U; index < catalog.site_count; ++index) {
    if (index != 0U) {
      writer.raw(",");
    }
    writer.string(catalog.sites[index].id);
  }
  writer.raw("]}");
  return writer.finish();
}

std::size_t build_history_body(std::string_view point_id, KstSeconds from, KstSeconds to,
                               std::uint16_t page_size, std::string_view cursor, char* output,
                               std::size_t capacity) noexcept {
  BodyWriter writer(output, capacity);
  char from_text[24]{};
  char to_text[24]{};
  if (point_id.empty() || from >= to || page_size == 0U ||
      format_kst(from, from_text, sizeof(from_text)) == 0U ||
      format_kst(to, to_text, sizeof(to_text)) == 0U) {
    static_cast<void>(writer.finish());
    return 0U;
  }
  char size_text[8]{};
  std::snprintf(size_text, sizeof(size_text), "%u", static_cast<unsigned>(page_size));
  writer.raw(R"({"mode":"history","point_ids":[)");
  writer.string(point_id);
  writer.raw(R"(],"from":)");
  writer.string(from_text);
  writer.raw(R"(,"to":)");
  writer.string(to_text);
  writer.raw(R"(,"page_size":)");
  writer.raw(size_text);
  if (!cursor.empty()) {
    writer.raw(R"(,"cursor":)");
    writer.string(cursor);
  }
  writer.raw("}");
  return writer.finish();
}

std::size_t build_instant_series_body(std::string_view point_id, const HistoryAggregator& history,
                                     char* output, std::size_t capacity) noexcept {
  BodyWriter writer(output, capacity);
  char from[24]{}, to[24]{}, width[16]{};
  if (point_id.empty() || !history.planned() ||
      !format_kst(history.from(), from, sizeof(from)) || !format_kst(history.to(), to, sizeof(to))) {
    return 0U;
  }
  std::snprintf(width, sizeof(width), "%u", static_cast<unsigned>(history.width()));
  writer.raw(R"({"point_id":)");
  writer.string(point_id);
  writer.raw(R"(,"from":)");
  writer.string(from);
  writer.raw(R"(,"to":)");
  writer.string(to);
  writer.raw(R"(,"bucket_seconds":)");
  writer.raw(width);
  writer.raw("}");
  return writer.finish();
}

// ---- 집계 API(`POST /data/value`) ----

namespace {

ValueQuality parse_quality(const char* text) noexcept {
  if (std::strcmp(text, "complete") == 0) {
    return ValueQuality::complete;
  }
  if (std::strcmp(text, "partial") == 0) {
    return ValueQuality::partial;
  }
  if (std::strcmp(text, "insufficient") == 0) {
    return ValueQuality::insufficient;
  }
  return ValueQuality::unknown;
}

// key 다음 값이 숫자나 숫자 문자열이면 읽는다. null·그 밖이면 `valid`가 false다. JSON 오류면 false다.
bool read_number_value(Reader& reader, double& value, bool& valid) noexcept {
  valid = false;
  const Token token = reader.next();
  if (token == Token::error || token == Token::end) {
    return false;
  }
  double parsed = 0.0;
  if ((token == Token::number || token == Token::string) && reader.number(parsed) &&
      std::isfinite(parsed)) {
    value = parsed;
    valid = true;
    return true;
  }
  return reader.skip();
}

bool read_count_value(Reader& reader, std::uint32_t& count) noexcept {
  double value = 0.0;
  bool valid = false;
  if (!read_number_value(reader, value, valid)) {
    return false;
  }
  count = valid && value > 0.0
              ? (value >= 4294967295.0 ? 0xFFFFFFFFU : static_cast<std::uint32_t>(value))
              : 0U;
  return true;
}

// `YYYY-MM-DD HH:mm:ss` 값을 읽는다. 읽을 수 없으면 0이다.
bool read_time_value(Reader& reader, KstSeconds& time) noexcept {
  char text[24]{};
  bool truncated = false;
  if (!read_text(reader, text, sizeof(text), truncated)) {
    return false;
  }
  if (truncated || !parse_kst(text, time)) {
    time = 0;
  }
  return true;
}

// `YYYY-MM-DD` 값을 그날 00:00:00으로 읽는다. 읽을 수 없으면 `valid`가 false다.
bool read_date_value(Reader& reader, KstSeconds& date, bool& valid) noexcept {
  char text[16]{};
  bool truncated = false;
  valid = false;
  if (!read_text(reader, text, sizeof(text), truncated)) {
    return false;
  }
  if (!truncated && std::strlen(text) == 10U) {
    char full[24]{};
    std::snprintf(full, sizeof(full), "%s 00:00:00", text);
    valid = parse_kst(full, date);
  }
  return true;
}

bool read_quality_value(Reader& reader, ValueQuality& quality) noexcept {
  char text[16]{};
  bool truncated = false;
  if (!read_text(reader, text, sizeof(text), truncated)) {
    return false;
  }
  quality = truncated ? ValueQuality::unknown : parse_quality(text);
  return true;
}

bool read_id_value(Reader& reader, char* id, std::size_t capacity) noexcept {
  bool truncated = false;
  if (!read_text(reader, id, capacity, truncated)) {
    return false;
  }
  if (truncated) {
    // 잘린 id로는 포인트를 찾을 수 없으므로 비운다.
    id[0] = '\0';
  }
  return true;
}

bool read_series_buckets(Reader& reader, HistoryAggregator& history) noexcept {
  if (reader.next() != Token::begin_array) return false;
  for (std::size_t i = 0; i < history.bucket_count(); ++i) {
    const auto token = reader.next();
    if (token == Token::literal_null) continue;
    if (token != Token::begin_array) return false;
    double count = 0, minimum = 0, maximum = 0, average = 0;
    bool valid = false;
    if (!read_number_value(reader, count, valid) || !valid || count < 1 ||
        count > std::numeric_limits<std::uint32_t>::max() || std::floor(count) != count ||
        !read_number_value(reader, minimum, valid) || !valid ||
        !read_number_value(reader, maximum, valid) || !valid ||
        !read_number_value(reader, average, valid) || !valid || reader.next() != Token::end_array ||
        !history.add_instant_summary(i, static_cast<std::uint32_t>(count), minimum, maximum, average)) return false;
  }
  return reader.next() == Token::end_array;
}

/**
 * key 다음 값이 객체 배열이면 원소마다 `Item`을 만들어 `on_key(reader, item)`로 key를 읽히고 객체가
 * 끝나면 `commit(item)`을 부른다. null이나 다른 값은 건너뛴다. JSON 오류면 false다.
 */
template <typename Item, typename KeyHandler, typename Commit>
bool read_items(Reader& reader, KeyHandler&& on_key, Commit&& commit) noexcept {
  Token token = reader.next();
  if (token == Token::error || token == Token::end) {
    return false;
  }
  if (token != Token::begin_array) {
    return reader.skip();
  }
  while (true) {
    token = reader.next();
    if (token == Token::end_array) {
      return true;
    }
    if (token == Token::error || token == Token::end) {
      return false;
    }
    if (token != Token::begin_object) {
      if (!reader.skip()) {
        return false;
      }
      continue;
    }
    Item item{};
    if (!read_object(reader, [&](Reader& entry) noexcept { return on_key(entry, item); })) {
      return false;
    }
    commit(item);
  }
}

// `today`·`yesterday` 객체다. null이면 값 없음이다.
bool read_usage_value(Reader& reader, UsageValue& usage) noexcept {
  usage = UsageValue{};
  const Token token = reader.next();
  if (token == Token::error || token == Token::end) {
    return false;
  }
  if (token != Token::begin_object) {
    return reader.skip();
  }
  return read_object(reader, [&](Reader& item) noexcept {
    if (item.string_equals("value")) {
      return read_number_value(item, usage.value, usage.valid);
    }
    if (item.string_equals("quality")) {
      return read_quality_value(item, usage.quality);
    }
    if (item.string_equals("received_at")) {
      return read_time_value(item, usage.received_at);
    }
    if (item.string_equals("sample_count")) {
      return read_count_value(item, usage.samples);
    }
    return skip_value(item);
  });
}

struct UsageItem {
  char id[kIdCapacity]{};
  UsageValue today{};
  UsageValue yesterday{};
};

struct ExtremaItem {
  char id[kIdCapacity]{};
  double min = 0.0;
  double max = 0.0;
  bool min_valid = false;
  bool max_valid = false;
  KstSeconds received_at = 0;
  std::uint32_t samples = 0U;
  ValueQuality quality = ValueQuality::unknown;
};

/**
 * `data.items` 배열을 `Item`으로 읽어 `commit`에 넘기는 공통 틀이다. 깨진 응답에서 일부만 반영되지
 * 않게 먼저 끝까지 검사하고(`commit` 없이) 성공하면 다시 읽으며 반영한다.
 */
template <typename Item, typename KeyHandler, typename Commit>
ParseStatus parse_value_items(std::string_view body, KeyHandler&& on_key,
                              Commit&& commit) noexcept {
  const auto apply = [&](bool apply_items) noexcept {
    return read_envelope(
        body,
        [&](Reader& reader) noexcept {
          return read_object(reader, [&](Reader& item) noexcept {
            if (!item.string_equals("items")) {
              return skip_value(item);
            }
            return read_items<Item>(item, on_key, [&](const Item& value) noexcept {
              if (apply_items) {
                commit(value);
              }
            });
          });
        },
        [](Reader& reader) noexcept {
          return read_object(reader, [](Reader& item) noexcept { return skip_value(item); });
        });
  };
  const ParseStatus status = apply(false);
  return status == ParseStatus::ok ? apply(true) : status;
}

}  // namespace

ParseStatus parse_instant_series(std::string_view body, std::string_view point_id,
                                 HistoryAggregator& history) noexcept {
  char id[kIdCapacity]{};
  KstSeconds from = 0, to = 0, origin = 0;
  double width = 0;
  bool has_buckets = false;
  const auto status = read_envelope(body, [&](Reader& reader) noexcept {
    return read_object(reader, [&](Reader& item) noexcept {
      if (item.string_equals("point_id")) return read_id_value(item, id, sizeof(id));
      if (item.string_equals("from")) return read_time_value(item, from);
      if (item.string_equals("to")) return read_time_value(item, to);
      if (item.string_equals("origin")) return read_time_value(item, origin);
      if (item.string_equals("bucket_seconds")) {
        bool valid = false;
        return read_number_value(item, width, valid) && valid;
      }
      if (item.string_equals("buckets")) {
        if (has_buckets) return false;
        has_buckets = read_series_buckets(item, history);
        return has_buckets;
      }
      return skip_value(item);
    });
  }, [](Reader& reader) noexcept {
    return read_object(reader, [](Reader& item) noexcept { return skip_value(item); });
  });
  if (status != ParseStatus::ok) return status;
  return history.planned() && has_buckets && point_id == id && from == history.from() &&
         to == history.to() && origin == history.origin() && width == history.width()
      ? ParseStatus::ok : ParseStatus::malformed;
}

ParseStatus parse_usage(std::string_view body, const Catalog& catalog, DailyValueTable& values,
                        ValueResult& result) noexcept {
  result = {};
  return parse_value_items<UsageItem>(
      body,
      [](Reader& reader, UsageItem& item) noexcept {
        if (reader.string_equals("point_id")) {
          return read_id_value(reader, item.id, sizeof(item.id));
        }
        if (reader.string_equals("today")) {
          return read_usage_value(reader, item.today);
        }
        if (reader.string_equals("yesterday")) {
          return read_usage_value(reader, item.yesterday);
        }
        return skip_value(reader);
      },
      [&](const UsageItem& item) noexcept {
        const std::size_t index = item.id[0] == '\0' ? catalog.point_count
                                                     : catalog.find_point(item.id);
        if (index >= catalog.point_count) {
          ++result.unknown;
          return;
        }
        DailyValues& value = values[index];
        value.today = item.today;
        value.yesterday = item.yesterday;
        value.has_usage = true;
        ++result.updated;
      });
}

ParseStatus parse_extrema(std::string_view body, const Catalog& catalog, DailyValueTable& values,
                          ValueResult& result) noexcept {
  result = {};
  return parse_value_items<ExtremaItem>(
      body,
      [](Reader& reader, ExtremaItem& item) noexcept {
        if (reader.string_equals("point_id")) {
          return read_id_value(reader, item.id, sizeof(item.id));
        }
        if (reader.string_equals("min")) {
          return read_number_value(reader, item.min, item.min_valid);
        }
        if (reader.string_equals("max")) {
          return read_number_value(reader, item.max, item.max_valid);
        }
        if (reader.string_equals("sample_count")) {
          return read_count_value(reader, item.samples);
        }
        if (reader.string_equals("received_at")) {
          return read_time_value(reader, item.received_at);
        }
        if (reader.string_equals("quality")) {
          return read_quality_value(reader, item.quality);
        }
        return skip_value(reader);
      },
      [&](const ExtremaItem& item) noexcept {
        const std::size_t index = item.id[0] == '\0' ? catalog.point_count
                                                     : catalog.find_point(item.id);
        if (index >= catalog.point_count) {
          ++result.unknown;
          return;
        }
        DailyValues& value = values[index];
        value.min = item.min_valid ? item.min : 0.0;
        value.max = item.max_valid ? item.max : 0.0;
        value.extrema_valid = item.min_valid && item.max_valid;
        value.extrema_received_at = item.received_at;
        value.extrema_samples = item.samples;
        value.extrema_quality = item.quality;
        value.has_extrema = true;
        ++result.updated;
      });
}

namespace {

// 날짜 오름차순을 유지하며 넣는다. 같은 날짜는 바꾼다. 가득 차면 가장 오래된 날을 버린다.
void insert_day(DailySeries& series, const DailyDay& day) noexcept {
  for (std::size_t index = 0U; index < series.count; ++index) {
    if (series.days[index].date == day.date) {
      series.days[index] = day;
      return;
    }
  }
  if (series.count == series.days.size()) {
    if (day.date < series.days[0].date) {
      series.truncated = true;
      return;
    }
    for (std::size_t index = 1U; index < series.count; ++index) {
      series.days[index - 1U] = series.days[index];
    }
    --series.count;
    series.truncated = true;
  }
  std::size_t position = series.count;
  while (position > 0U && series.days[position - 1U].date > day.date) {
    series.days[position] = series.days[position - 1U];
    --position;
  }
  series.days[position] = day;
  ++series.count;
}

struct DayValueItem {
  char id[kIdCapacity]{};
  double value = 0.0;
  bool valid = false;
  ValueQuality quality = ValueQuality::unknown;
};

struct DayItem {
  DailyDay day{};
  bool has_date = false;
  bool found = false;
};

struct SiteItem {};

}  // namespace

ParseStatus parse_daily_water(std::string_view body, std::string_view point_id,
                              DailySeries& series) noexcept {
  DailySeries parsed;
  const ParseStatus status = read_envelope(
      body,
      [&](Reader& reader) noexcept {
        return read_object(reader, [&](Reader& data) noexcept {
          if (!data.string_equals("items")) {
            return skip_value(data);
          }
          // items[] = 사이트, 사이트.days[] = 날짜, 날짜.values[] = 포인트 값
          return read_items<SiteItem>(
              data,
              [&](Reader& site, SiteItem&) noexcept {
                if (!site.string_equals("days")) {
                  return skip_value(site);
                }
                return read_items<DayItem>(
                    site,
                    [&](Reader& entry, DayItem& day) noexcept {
                      if (entry.string_equals("date")) {
                        return read_date_value(entry, day.day.date, day.has_date);
                      }
                      if (entry.string_equals("in_progress")) {
                        const Token token = entry.next();
                        day.day.in_progress = token == Token::literal_true;
                        return token != Token::error && token != Token::end && entry.skip();
                      }
                      if (!entry.string_equals("values")) {
                        return skip_value(entry);
                      }
                      return read_items<DayValueItem>(
                          entry,
                          [](Reader& item, DayValueItem& value) noexcept {
                            if (item.string_equals("point_id")) {
                              return read_id_value(item, value.id, sizeof(value.id));
                            }
                            if (item.string_equals("value")) {
                              return read_number_value(item, value.value, value.valid);
                            }
                            if (item.string_equals("quality")) {
                              return read_quality_value(item, value.quality);
                            }
                            return skip_value(item);
                          },
                          [&](const DayValueItem& value) noexcept {
                            if (point_id != value.id) {
                              return;
                            }
                            day.found = true;
                            day.day.value = value.value;
                            day.day.valid = value.valid;
                            day.day.quality = value.quality;
                          });
                    },
                    [&](const DayItem& day) noexcept {
                      if (day.has_date && day.found) {
                        insert_day(parsed, day.day);
                      }
                    });
              },
              [](const SiteItem&) noexcept {});
        });
      },
      [](Reader& reader) noexcept {
        return read_object(reader, [](Reader& item) noexcept { return skip_value(item); });
      });
  if (status == ParseStatus::ok) {
    series = parsed;
  }
  return status;
}

std::size_t build_value_body(std::string_view type, const Catalog& catalog,
                             const std::uint16_t* points, std::size_t count, char* output,
                             std::size_t capacity) noexcept {
  BodyWriter writer(output, capacity);
  if (type.empty() || points == nullptr || count == 0U || count > kMaxValuePoints) {
    static_cast<void>(writer.finish());
    return 0U;
  }
  writer.raw(R"({"type":)");
  writer.string(type);
  writer.raw(R"(,"point_ids":[)");
  std::size_t written = 0U;
  for (std::size_t index = 0U; index < count; ++index) {
    if (points[index] >= catalog.point_count) {
      continue;
    }
    if (written != 0U) {
      writer.raw(",");
    }
    writer.string(catalog.points[points[index]].id);
    ++written;
  }
  writer.raw("]}");
  const std::size_t length = writer.finish();
  return written == 0U ? 0U : length;
}

std::size_t build_daily_body(std::string_view point_id, KstSeconds start_date,
                             KstSeconds end_date, char* output, std::size_t capacity) noexcept {
  BodyWriter writer(output, capacity);
  const CivilTime start = civil_from_seconds(start_date);
  const CivilTime end = civil_from_seconds(end_date);
  if (point_id.empty() || start_date > end_date) {
    static_cast<void>(writer.finish());
    return 0U;
  }
  char start_text[16]{};
  char end_text[16]{};
  std::snprintf(start_text, sizeof(start_text), "%04d-%02u-%02u", static_cast<int>(start.year),
                static_cast<unsigned>(start.month), static_cast<unsigned>(start.day));
  std::snprintf(end_text, sizeof(end_text), "%04d-%02u-%02u", static_cast<int>(end.year),
                static_cast<unsigned>(end.month), static_cast<unsigned>(end.day));
  writer.raw(R"({"type":"daily_water","point_ids":[)");
  writer.string(point_id);
  writer.raw(R"(],"start_date":)");
  writer.string(start_text);
  writer.raw(R"(,"end_date":)");
  writer.string(end_text);
  writer.raw("}");
  return writer.finish();
}

}  // namespace hmi::goapi
