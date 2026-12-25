// Copyright (c) 2026 We-Amp B.V.
// SPDX-License-Identifier: Apache-2.0

#include "src/worker/released_page.h"

#include <cstdint>
#include <utility>

#include "lib/cache/cache_control_header.h"
#include "lib/classify/capability_mask.h"
#include "lib/classify/content_type.h"

namespace pagespeed {

bool PageReleased(const AlternateMetadata& page) {
  using AM = AlternateMetadata;
  const uint16_t cc = page.origin_cc_flags;
  if ((cc & (AM::kCCOriginNoStore | AM::kCCOriginPrivate)) != 0) return false;
  if (NoCacheIsBlanket(cc)) return false;
  if ((cc & AM::kCCOriginHeaderPresent) == 0) {
    return page.OperatorLifetime() > 0;
  }
  const uint32_t lifetime = (cc & AM::kCCOriginSMaxagePresent) != 0
                                ? page.origin_s_maxage
                                : page.origin_max_age;
  return lifetime > 0;
}

namespace {

std::optional<ReadResult> ReadRecordedPage(PageSpeedCache& cache,
                                           std::string_view url,
                                           std::string_view hostname,
                                           std::string_view scheme,
                                           std::string_view site) {
  const AlternateId recorded_id =
      MaskToAlternateId(static_cast<uint8_t>(CapabilityMask().Encode() & 0xFF));
  auto recorded = cache.ReadAlternate(url, hostname, scheme, recorded_id, site);
  if (!recorded.has_value()) {
    recorded = cache.ReadOriginalAlternate(url, hostname, scheme, site);
  }
  if (!recorded.has_value()) return std::nullopt;
  return std::optional<ReadResult>(std::move(*recorded));
}

}  // namespace

bool RecordedPageReleased(PageSpeedCache& cache, std::string_view url,
                          std::string_view hostname, std::string_view scheme,
                          std::string_view site) {
  const auto recorded = ReadRecordedPage(cache, url, hostname, scheme, site);
  return recorded.has_value() && PageReleased(recorded->metadata);
}

bool StoredContentReleased(PageSpeedCache& cache, std::string_view url,
                           std::string_view hostname, std::string_view scheme,
                           std::string_view site, AlternateId id,
                           const AlternateMetadata& entry) {
  if (id == static_cast<AlternateId>(SentinelId::kLlmsTxt) ||
      id == static_cast<AlternateId>(SentinelId::kLlmsTxtMeta)) {
    return true;  // The site index: public by design.
  }
  if (!IsSentinel(id)) {
    return entry.content_type != ContentType::kHtml || PageReleased(entry);
  }
  const auto recorded = ReadRecordedPage(cache, url, hostname, scheme, site);
  if (!recorded.has_value()) return false;
  return recorded->metadata.content_type != ContentType::kHtml ||
         PageReleased(recorded->metadata);
}

std::optional<std::string> ReadReleasedMarkdown(PageSpeedCache& cache,
                                                std::string_view url,
                                                std::string_view hostname,
                                                std::string_view scheme,
                                                std::string_view site) {
  constexpr auto kId = static_cast<AlternateId>(SentinelId::kAgentMarkdown);
  auto md = cache.ReadAlternate(url, hostname, scheme, kId, site);
  if (!md.has_value() || !StoredContentReleased(cache, url, hostname, scheme,
                                                site, kId, md->metadata)) {
    return std::nullopt;
  }
  auto c = md->content();
  return std::string(reinterpret_cast<const char*>(c.data()), c.size());
}

}  // namespace pagespeed
