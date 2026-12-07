#include "ota_update.h"

#ifdef ENABLE_OTA
#include "ota_manifest.h"

#include <Arduino.h>
#include <atomic>
#include <esp_http_client.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <mbedtls/sha256.h>
#include <strings.h>
#include <time.h>

#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "1.0.0"
#endif

// Arduino ships a same-named wrapper header; use the stock ESP-IDF bundle symbol.
extern "C" esp_err_t esp_crt_bundle_attach(void *conf);

namespace ota {
namespace {
constexpr uint32_t kReadDeadlineMs = 90000;
constexpr size_t kRequestLimit = 512;

struct Request {
  char id[65] = {};
  char target[18] = {};
  Report report = nullptr;
};

Request pending;
std::atomic<bool> busy{false};
char lastId[65] = {};

struct Http {
  esp_http_client_handle_t client = nullptr;
  int length = 0;
  int status = 0;
  char location[kUrlLimit + 1] = {};

  ~Http() { if (client) esp_http_client_cleanup(client); }

  static esp_err_t onEvent(esp_http_client_event_t *event) {
    if (event->event_id != HTTP_EVENT_ON_HEADER || !event->header_key ||
        strcasecmp(event->header_key, "Location") != 0 || !event->header_value) return ESP_OK;
    auto &http = *static_cast<Http *>(event->user_data);
    const size_t length = strnlen(event->header_value, sizeof(http.location));
    if (length < sizeof(http.location)) memcpy(http.location, event->header_value, length + 1);
    return ESP_OK;
  }

  bool open(const char *url) {
    esp_http_client_config_t config{};
    config.url = url;
    config.timeout_ms = 4000;
    config.disable_auto_redirect = true;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.event_handler = onEvent;
    config.user_data = this;
    client = esp_http_client_init(&config);
    if (!client || esp_http_client_open(client, 0) != ESP_OK) return false;
    length = esp_http_client_fetch_headers(client);
    status = esp_http_client_get_status_code(client);
    return length >= 0 && status > 0;
  }

  int read(char *data, size_t length) { return esp_http_client_read(client, data, length); }
  bool complete() const { return esp_http_client_is_complete_data_received(client); }
};

struct FlashWrite {
  esp_ota_handle_t handle = 0;
  bool active = false;

  ~FlashWrite() { if (active) esp_ota_abort(handle); }

  bool finish() {
    active = false;
    return esp_ota_end(handle) == ESP_OK;
  }
};

bool prepareClock() {
  constexpr time_t kEarliestTime = 1735689600;  // 2025-01-01 UTC.
  if (time(nullptr) >= kEarliestTime) return true;
  configTime(0, 0, "pool.ntp.org", "time.google.com");
  const uint32_t start = millis();
  while (millis() - start < 12000) {
    if (time(nullptr) >= kEarliestTime) return true;
    delay(200);
  }
  return false;
}

bool fetchManifest(size_t slotSize, Manifest &manifest) {
  Http http;
  if (!http.open(kManifestUrl) || http.status != 200 || http.length > kManifestLimit) return false;
  char data[kManifestLimit + 1];
  size_t size = 0;
  const uint32_t start = millis();
  while (!http.complete() && size < sizeof(data) && millis() - start < 12000) {
    const int count = http.read(data + size, sizeof(data) - size);
    if (count <= 0) break;
    size += count;
  }
  return http.complete() && parseManifest(data, size, slotSize, manifest);
}

const char *writeImage(Http &http, const esp_partition_t *partition,
                       const Manifest &manifest, const Request &request) {
  if (http.status != 200 || http.length < 0 ||
      static_cast<size_t>(http.length) != manifest.size) return "image_length";
  FlashWrite flash;
  flash.active = esp_ota_begin(partition, manifest.size, &flash.handle) == ESP_OK;
  if (!flash.active) return "flash_begin";

  mbedtls_sha256_context hash;
  mbedtls_sha256_init(&hash);
  if (mbedtls_sha256_starts_ret(&hash, 0) != 0) {
    mbedtls_sha256_free(&hash);
    return "hash_init";
  }
  const char *error = nullptr;
  const uint32_t start = millis();
  size_t received = 0;
  int lastProgress = 0;
  char chunk[2048];
  request.report(request.id, "downloading", manifest.versionText, nullptr, 0);
  while (received < manifest.size && millis() - start < kReadDeadlineMs) {
    const int count = http.read(chunk, min(sizeof(chunk), manifest.size - received));
    if (count <= 0) {
      error = "download_interrupted";
      break;
    }
    if (mbedtls_sha256_update_ret(&hash, reinterpret_cast<const unsigned char *>(chunk), count) ||
        esp_ota_write(flash.handle, chunk, count) != ESP_OK) {
      error = "flash_write";
      break;
    }
    received += count;
    const int progress = static_cast<int>(received * 100 / manifest.size);
    if (progress >= lastProgress + 10 && progress < 100) {
      lastProgress = progress;
      request.report(request.id, "downloading", manifest.versionText, nullptr, progress);
    }
    delay(1);
  }
  unsigned char digest[32];
  const bool digestReady = mbedtls_sha256_finish_ret(&hash, digest) == 0;
  mbedtls_sha256_free(&hash);
  if (error) return error;
  if (received != manifest.size || !http.complete()) return "image_length";
  request.report(request.id, "verifying", manifest.versionText, nullptr, 100);
  if (!digestReady || !verifyDigest(digest, manifest.sha256)) return "image_sha256";
  if (!flash.finish()) return "image_invalid";
  return esp_ota_set_boot_partition(partition) == ESP_OK ? nullptr : "boot_partition";
}

const char *download(const esp_partition_t *partition, const Manifest &manifest,
                     const Request &request) {
  Http first;
  if (!first.open(manifest.firmwareUrl)) return "https_asset";
  if (first.status == 200) return writeImage(first, partition, manifest, request);
  if (first.status != 301 && first.status != 302 && first.status != 303 &&
      first.status != 307 && first.status != 308) return "asset_status";
  if (!allowedAssetRedirect(first.location)) return "unsafe_redirect";
  esp_http_client_close(first.client);
  Http redirected;
  if (!redirected.open(first.location)) return "https_redirect";
  return writeImage(redirected, partition, manifest, request);
}

void execute(const Request &request) {
  request.report(request.id, "checking", nullptr, nullptr, -1);
  const auto *running = esp_ota_get_running_partition();
  const auto *target = esp_ota_get_next_update_partition(nullptr);
  const auto *boot = esp_ota_get_boot_partition();
  if (!running || !target || !boot || running->address == target->address ||
      boot->address != running->address) {
    request.report(request.id, "failed", nullptr, "no_inactive_slot", -1);
    return;
  }
  if (!prepareClock()) {
    request.report(request.id, "failed", nullptr, "clock_timeout", -1);
    return;
  }
  Manifest manifest;
  Version current;
  if (!parseVersion(FIRMWARE_VERSION, current) || !fetchManifest(target->size, manifest)) {
    request.report(request.id, "failed", nullptr, "manifest_invalid_or_unavailable", -1);
    return;
  }
  const bool newer = compare(manifest.version, current) > 0;
  if (!request.target[0]) {
    request.report(request.id, newer ? "available" : "up_to_date", manifest.versionText, nullptr, -1);
    return;
  }
  if (!newer || !equals(manifest.versionText, request.target)) {
    request.report(request.id, "failed", manifest.versionText, "target_mismatch_or_not_newer", -1);
    return;
  }
  if (const char *error = download(target, manifest, request)) {
    request.report(request.id, "failed", manifest.versionText, error, -1);
    return;
  }
  request.report(request.id, "rebooting", manifest.versionText, nullptr, 100);
  delay(1500);
  esp_restart();
}

void worker(void *) {
  const Request request = pending;
  execute(request);
  busy.store(false);
  vTaskDelete(nullptr);
}
}  // namespace

void submit(const char *payload, unsigned length, Report report) {
  if (!length || length > kRequestLimit || memchr(payload, '\0', length)) return;
  char json[kRequestLimit + 1] = {};
  memcpy(json, payload, length);
  const std::unique_ptr<cJSON, decltype(&cJSON_Delete)> root(
      cJSON_ParseWithLengthOpts(json, length + 1, nullptr, true), cJSON_Delete);
  if (!cJSON_IsObject(root.get())) return;
  const char *id = stringField(root.get(), "request_id");
  constexpr char allowed[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-";
  if (!id || !*id || strlen(id) >= sizeof(lastId) || strspn(id, allowed) != strlen(id)) return;
  const char *action = stringField(root.get(), "action");
  const char *target = stringField(root.get(), "target_version");
  Version version;
  const bool install = equals(action, "install");
  if ((!install && !equals(action, "check")) || (install && !parseVersion(target, version))) {
    report(id, "failed", nullptr, "invalid_command", -1);
    return;
  }
  if (busy.exchange(true)) {
    if (!equals(id, lastId)) report(id, "failed", nullptr, "busy", -1);
    return;
  }
  if (equals(id, lastId)) {
    busy.store(false);
    report(id, "failed", nullptr, "duplicate_request", -1);
    return;
  }
  strcpy(lastId, id);
  pending = {};
  strcpy(pending.id, id);
  if (install) strcpy(pending.target, target);
  pending.report = report;
  if (xTaskCreate(worker, "ota", 16384, nullptr, 1, nullptr) != pdPASS) {
    busy.store(false);
    report(id, "failed", nullptr, "worker_unavailable", -1);
  }
}
}  // namespace ota
#endif
