#pragma once

namespace ota {
using Report = void (*)(const char *id, const char *status, const char *latest,
                        const char *error, int progress);
void submit(const char *payload, unsigned length, Report report);
}  // namespace ota
