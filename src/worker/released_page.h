// Copyright (c) 2026 We-Amp B.V.
// SPDX-License-Identifier: Apache-2.0

// May what the cache holds for a page be read by anyone but the server that
// confirms it with the origin first?  A page can be stored only to be
// confirmed on each request; until then it is not released, and nothing else
// may show it or anything made from it.

#ifndef SRC_WORKER_RELEASED_PAGE_H_
#define SRC_WORKER_RELEASED_PAGE_H_

#include <optional>
#include <string>
#include <string_view>

#include "lib/cache/cache.h"
#include "lib/classify/alternate_id.h"
#include "lib/classify/alternate_metadata.h"

namespace pagespeed {

// True when the page has a lifetime above zero, stated by the origin or, when
// the origin stated nothing, given by the server's configuration and noted in
// the entry (AlternateMetadata::OperatorLifetime), and the origin did not
// forbid sharing or reuse.
[[nodiscard]] bool PageReleased(const AlternateMetadata& page);

// The same question for the page recorded for a URL.  No recorded page: no.
[[nodiscard]] bool RecordedPageReleased(PageSpeedCache& cache,
                                        std::string_view url,
                                        std::string_view hostname,
                                        std::string_view scheme,
                                        std::string_view site);

// The same question for one stored entry of a URL.  Files are not pages: yes.
// What was made from a page (the Markdown copy, hints) follows the page
// recorded for the URL, and is refused when no recorded page is found.
[[nodiscard]] bool StoredContentReleased(PageSpeedCache& cache,
                                         std::string_view url,
                                         std::string_view hostname,
                                         std::string_view scheme,
                                         std::string_view site, AlternateId id,
                                         const AlternateMetadata& entry);

// The Markdown copy of a released page, or nothing.
[[nodiscard]] std::optional<std::string> ReadReleasedMarkdown(
    PageSpeedCache& cache, std::string_view url, std::string_view hostname,
    std::string_view scheme, std::string_view site);

}  // namespace pagespeed

#endif  // SRC_WORKER_RELEASED_PAGE_H_
