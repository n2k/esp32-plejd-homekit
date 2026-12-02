#include "config/outputs_blob.h"

#include <cstring>

namespace cfg {

size_t encodeOutputs(const SiteInfo& site, uint8_t* buf, size_t cap) {
  if (site.count > kMaxOutputs) return 0;
  size_t need = 1;
  for (uint8_t i = 0; i < site.count; i++) need += 3 + strnlen(site.outputs[i].name, kNameMax);
  if (!buf || cap < need) return 0;
  size_t p = 0;
  buf[p++] = site.count;
  for (uint8_t i = 0; i < site.count; i++) {
    const OutputInfo& o = site.outputs[i];
    size_t n = strnlen(o.name, kNameMax);
    buf[p++] = o.address;
    buf[p++] = o.dimmable ? 1 : 0;
    buf[p++] = (uint8_t)n;
    memcpy(buf + p, o.name, n);
    p += n;
  }
  return p;
}

bool decodeOutputs(const uint8_t* buf, size_t len, SiteInfo& out) {
  if (!buf || len < 1) return false;
  size_t count = buf[0];
  if (count > kMaxOutputs) return false;
  size_t p = 1;
  SiteInfo tmp;
  memset(&tmp, 0, sizeof(tmp));
  for (size_t i = 0; i < count; i++) {
    if (len - p < 3) return false;
    uint8_t addr = buf[p], dim = buf[p + 1], n = buf[p + 2];
    p += 3;
    if (dim > 1 || n > kNameMax || len - p < n) return false;
    tmp.outputs[i].address = addr;
    tmp.outputs[i].dimmable = dim == 1;
    memcpy(tmp.outputs[i].name, buf + p, n);
    tmp.outputs[i].name[n] = '\0';
    p += n;
  }
  if (p != len) return false;
  tmp.count = (uint8_t)count;
  memcpy(out.outputs, tmp.outputs, sizeof(out.outputs));
  out.count = tmp.count;
  return true;
}

}  // namespace cfg
