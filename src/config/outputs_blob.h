#pragma once
#include <cstddef>
#include <cstdint>

#include "config/site_model.h"

namespace cfg {

// Format: [count u8] then per output [address u8][dimmable u8][nameLen u8][name].
// Returns bytes written, or 0 if `cap` is too small.
size_t encodeOutputs(const SiteInfo& site, uint8_t* buf, size_t cap);
// Fills out.outputs/out.count only (key untouched). False if malformed.
bool decodeOutputs(const uint8_t* buf, size_t len, SiteInfo& out);

}  // namespace cfg
