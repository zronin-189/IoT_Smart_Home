#include <cassert>
#include <string>
#include "ota_manifest.h"

int main() {
  const std::string json = R"manifest({
  "schema_version": 1,
  "device_type": "smart_switch",
  "hardware_id": "esp32s3-n16r8",
  "version": "1.1.0",
  "size_bytes": 842944,
  "sha256": "3738167e8f6e99041409ab3fb7ad89120745045e1141deef69e48b08797ed25a",
  "changelog": "Telemetry every two seconds.",
  "firmware_url": "https://github.com/zronin-189/IoT_Smart_Home/releases/download/v1.1.0/firmware-esp32s3-n16r8-1.1.0.bin"
})manifest";
  ota::Manifest manifest;
  const auto parse = [&](const std::string &text, size_t slot = 0x140000) {
    return ota::parseManifest(text.data(), text.size(), slot, manifest);
  };
  assert(parse(json));
  assert(manifest.size == 842944);
  assert(strcmp(manifest.versionText, "1.1.0") == 0);
  assert(!parse(json, manifest.size - 1));
  const auto reject = [&](const char *from, const char *to) {
    std::string bad = json;
    const auto at = bad.find(from);
    assert(at != std::string::npos);
    bad.replace(at, strlen(from), to);
    assert(!parse(bad));
  };
  reject("\"schema_version\": 1", "\"schema_version\": 2");
  reject("\"smart_switch\"", "\"other_device\"");
  reject("\"esp32s3-n16r8\"", "\"esp32s3-other\"");
  reject("\"1.1.0\"", "\"01.1.0\"");
  reject("\"1.1.0\"", "\"1.1.0\\u0000invalid\"");
  reject("842944", "842944.5");
  reject("3738167", "X738167");
  reject("https://github.com/", "https://github.com.bad.example/");
  reject("https://github.com/", "http://github.com/");
  reject("download/v1.1.0/", "download/v1.2.0/");
  assert(!parse(json + "garbage"));
  ota::Version current, target;
  assert(ota::parseVersion("1.2.0", current));
  assert(ota::parseVersion("1.10.0", target));
  assert(ota::compare(current, target) < 0);
  assert(ota::compare(target, current) > 0);
  assert(ota::compare(current, current) == 0);
  for (const char *invalid : {"", "1.0", "1.0.0-beta", "1.0.65536", "1.0.0.0"}) {
    assert(!ota::parseVersion(invalid, target));
  }
  const unsigned char sha256Empty[32] = {
      0xe3, 0xb0, 0xc4, 0x42, 0x98, 0xfc, 0x1c, 0x14,
      0x9a, 0xfb, 0xf4, 0xc8, 0x99, 0x6f, 0xb9, 0x24,
      0x27, 0xae, 0x41, 0xe4, 0x64, 0x9b, 0x93, 0x4c,
      0xa4, 0x95, 0x99, 0x1b, 0x78, 0x52, 0xb8, 0x55};
  assert(ota::verifyDigest(sha256Empty, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
  assert(!ota::verifyDigest(sha256Empty, manifest.sha256));
  assert(!ota::verifyDigest(sha256Empty, "e3b0"));
  assert(ota::allowedAssetRedirect("https://release-assets.githubusercontent.com/example?a=1"));
  for (const char *invalid : {
           "http://release-assets.githubusercontent.com/example",
           "https://release-assets.githubusercontent.com.evil/example",
           "https://release-assets.githubusercontent.com@evil/example",
           "https://release-assets.githubusercontent.com/",
           "https://release-assets.githubusercontent.com/a#b"}) {
    assert(!ota::allowedAssetRedirect(invalid));
  }
}
