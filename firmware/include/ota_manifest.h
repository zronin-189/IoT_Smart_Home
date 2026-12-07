#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <cJSON.h>

namespace ota {
constexpr char kManifestUrl[] =
    "https://raw.githubusercontent.com/zronin-189/IoT_Smart_Home/main/ota/version.json";
constexpr size_t kManifestLimit = 2048;
constexpr size_t kUrlLimit = 2048;
constexpr char kHardware[] = "esp32s3-n16r8";

struct Version {
  uint16_t parts[3] = {};
};

inline bool parseVersion(const char *text, Version &out) {
  if (!text) return false;
  Version parsed;
  for (size_t i = 0; i < 3; ++i) {
    if (*text < '0' || *text > '9') return false;
    if (*text == '0' && text[1] >= '0' && text[1] <= '9') return false;
    uint32_t part = 0;
    while (*text >= '0' && *text <= '9') {
      part = part * 10 + (*text++ - '0');
      if (part > UINT16_MAX) return false;
    }
    parsed.parts[i] = static_cast<uint16_t>(part);
    if (i < 2 && *text++ != '.') return false;
  }
  if (*text) return false;
  out = parsed;
  return true;
}

inline int compare(const Version &a, const Version &b) {
  for (size_t i = 0; i < 3; ++i) {
    if (a.parts[i] != b.parts[i]) return a.parts[i] < b.parts[i] ? -1 : 1;
  }
  return 0;
}

inline bool allowedAssetRedirect(const char *url) {
  constexpr char prefix[] = "https://release-assets.githubusercontent.com/";
  if (!url || strncmp(url, prefix, sizeof(prefix) - 1) != 0) return false;
  const char *path = url + sizeof(prefix) - 1;
  if (!*path) return false;
  for (size_t i = 0; i < kUrlLimit - sizeof(prefix) + 1; ++i) {
    const unsigned char c = path[i];
    if (!c) return true;
    if (c <= 32 || c >= 127 || c == '\\' || c == '#') return false;
  }
  return false;
}

inline bool verifyDigest(const unsigned char (&digest)[32], const char *hash) {
  constexpr char hex[] = "0123456789abcdef";
  if (!hash || strlen(hash) != 64) return false;
  for (size_t i = 0; i < 32; ++i) {
    if (hash[2 * i] != hex[digest[i] >> 4] || hash[2 * i + 1] != hex[digest[i] & 0xf]) return false;
  }
  return true;
}

struct Manifest {
  Version version;
  char versionText[18] = {};
  char firmwareUrl[256] = {};
  char sha256[65] = {};
  size_t size = 0;
};

inline const char *stringField(const cJSON *root, const char *name) {
  const auto *field = cJSON_GetObjectItemCaseSensitive(root, name);
  return cJSON_IsString(field) ? field->valuestring : nullptr;
}

inline bool equals(const char *actual, const char *expected) {
  return actual && strcmp(actual, expected) == 0;
}

inline bool parseManifest(const char *json, size_t length, size_t slotSize, Manifest &out) {
  if (!json || !length || length > kManifestLimit || memchr(json, '\0', length)) return false;
  // cJSON exposes C strings, so reject escaped NUL before parsing.
  for (size_t i = 0; i + 5 < length; ++i) {
    if (memcmp(json + i, "\\u0000", 6) == 0) return false;
  }
  const char *end = nullptr;
  const std::unique_ptr<cJSON, decltype(&cJSON_Delete)> parsed(
      cJSON_ParseWithLengthOpts(json, length, &end, false), cJSON_Delete);
  const auto *root = parsed.get();
  if (!cJSON_IsObject(root)) return false;
  while (end < json + length && (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n')) ++end;
  if (end != json + length) return false;
  const auto *schema = cJSON_GetObjectItemCaseSensitive(root, "schema_version");
  const auto *size = cJSON_GetObjectItemCaseSensitive(root, "size_bytes");
  const char *version = stringField(root, "version");
  const char *hash = stringField(root, "sha256");
  const char *url = stringField(root, "firmware_url");
  Manifest result;
  if (!cJSON_IsNumber(schema) || schema->valuedouble != 1 ||
      !equals(stringField(root, "device_type"), "smart_switch") ||
      !equals(stringField(root, "hardware_id"), kHardware) ||
      !parseVersion(version, result.version) ||
      !cJSON_IsNumber(size) || size->valueint <= 0 ||
      size->valuedouble != size->valueint || static_cast<size_t>(size->valueint) > slotSize ||
      !hash || strlen(hash) != 64 || strspn(hash, "0123456789abcdef") != 64) return false;
  const int urlLength = snprintf(result.firmwareUrl, sizeof(result.firmwareUrl),
      "https://github.com/zronin-189/IoT_Smart_Home/releases/download/v%s/firmware-%s-%s.bin",
      version, kHardware, version);
  if (urlLength < 0 || static_cast<size_t>(urlLength) >= sizeof(result.firmwareUrl) ||
      !equals(url, result.firmwareUrl)) return false;
  strcpy(result.versionText, version);
  strcpy(result.sha256, hash);
  result.size = static_cast<size_t>(size->valueint);
  out = result;
  return true;
}
}  // namespace ota
