// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// How many image variants a background derive of N stored pages evicts from
// a fixed volume.  Not a test; `manual` keeps it out of `//...`:
//
//   bazel build -c opt //test/src/worker:markdown_warm_eviction_bench
//   markdown_warm_eviction_bench --mode on|off [--pages 2000]
//       [--volume-mib 256] page1.html page2.html ...
//
// One run, in one process, with the real worker and a real volume:
//   1. Fill the volume with image variants (WebP and AVIF variants of
//      distinct images, 20-120 KB each, sizes from a fixed seed) until it has
//      wrapped, i.e. steady state: every new byte evicts an old one.
//   2. Count the image variants still readable.
//   3. Store N pages as the module's HTML store writes them (the corpus
//      pages in turn, each made unique) and send the store frame for each,
//      as the module does.  The worker records the content hash and, with
//      --mode on, derives and writes the Markdown copy in the background.
//   4. Wait until every frame is handled and the warm queue is empty, then
//      count the image variants still readable.
// Run once with --mode off and once with --mode on: the difference in image
// variants lost is what the background derive costs.  The volume is written
// in order and reused from its start once full, so every byte written evicts
// the oldest byte.  Keep the pages' HTML well under the volume size:
// otherwise the stores alone evict every image variant in both runs and the
// difference reads as zero.

#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <random>
#include <span>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "lib/base/message_handler.h"
#include "lib/cache/cache.h"
#include "lib/classify/alternate_id.h"
#include "lib/classify/alternate_metadata.h"
#include "lib/classify/capability_mask.h"
#include "lib/classify/content_type.h"
#include "sha256.hpp"
#include "src/proto/worker_ipc.h"
#include "src/worker/markdown_warm.h"
#include "src/worker/worker.h"
#include "test/test_util/pipe_client.h"

namespace pagespeed {
namespace {

constexpr char kHost[] = "example.com";
constexpr char kScheme[] = "https";

std::array<std::byte, 32> Sha256Of(std::string_view s) {
  return cyclone::crypto::SHA256::hash(std::span<const std::byte>(
      reinterpret_cast<const std::byte*>(s.data()), s.size()));
}

struct ImageKey {
  std::string url;
  AlternateId id;
  size_t bytes = 0;
};

AlternateId VariantId(CapabilityMask::ImageFormat format) {
  CapabilityMask mask;
  mask.set_image_format(format);
  return MaskToAlternateId(static_cast<uint8_t>(mask.Encode() & 0xFF));
}

bool WriteBytes(PageSpeedCache* cache, const std::string& url, AlternateId id,
                const AlternateMetadata& meta, const std::string& body,
                const std::string& site) {
  auto wh =
      cache->WriteAlternate(url, kHost, kScheme, id, body.size(), meta, site);
  if (!wh.has_value()) return false;
  if (!wh->write_sync(std::as_bytes(std::span(body))).has_value()) {
    return false;
  }
  return wh->close_sync().has_value();
}

// Which of `keys` are readable now.
std::vector<bool> Resident(PageSpeedCache* cache,
                           const std::vector<ImageKey>& keys,
                           const std::string& site) {
  std::vector<bool> out(keys.size());
  for (size_t i = 0; i < keys.size(); ++i) {
    const ImageKey& k = keys[i];
    cache->EvictAlternateFromRamCache(k.url, kHost, kScheme, k.id, site);
    out[i] =
        cache->ReadAlternate(k.url, kHost, kScheme, k.id, site).has_value();
  }
  return out;
}

int Main(int argc, char** argv) {
  std::string mode_name = "off";
  uint64_t seed = 1052;
  bool fast = false;
  int pages = 2000;
  uint64_t volume_mib = 256;
  std::vector<std::string> corpus;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--mode" && i + 1 < argc) {
      mode_name = argv[++i];
    } else if (a == "--pages" && i + 1 < argc) {
      pages = std::atoi(argv[++i]);
    } else if (a == "--seed" && i + 1 < argc) {
      seed = std::strtoull(argv[++i], nullptr, 10);
    } else if (a == "--fast") {
      fast = true;
    } else if (a == "--volume-mib" && i + 1 < argc) {
      volume_mib = std::strtoull(argv[++i], nullptr, 10);
    } else {
      std::ifstream f(a, std::ios::binary);
      std::stringstream ss;
      ss << f.rdbuf();
      if (!ss.str().empty()) corpus.push_back(ss.str());
    }
  }
  const auto mode = ParseMarkdownWarmMode(mode_name);
  if (!mode.has_value() || corpus.empty()) {
    std::fprintf(stderr, "usage: --mode on|off [--pages N] pages...\n");
    return 2;
  }

  const std::filesystem::path dir =
      std::filesystem::temp_directory_path() /
      ("md-warm-evict-" + std::to_string(::getpid()));
  std::filesystem::create_directories(dir);
  WorkerConfig config;
  config.socket_path = (dir / "notify.sock").string();
  config.cache_path = (dir / "cache").string();
  config.cache_size_bytes = volume_mib * 1024 * 1024;
  config.html_mode = HtmlMode::kMarkdownStatic;
  config.browser_analysis.sandbox_mode = BrowserSandboxMode::kOff;
  config.browser_analysis.enabled = true;
  config.browser_analysis.chrome_binary = "/nonexistent/chrome";
  config.browser_analysis.agent_optimize = true;
  config.markdown_warm_on_store = *mode;
  // The rate and the duty cycle stay as shipped (--fast lifts the rate for
  // a quick run); the queue holds every page, so what limits the writes is
  // the byte budget.
  if (fast) config.markdown_warm_max_per_second = 100;
  config.markdown_warm_queue_limit = 65536;

  NullMessageHandler handler;
  Worker worker(config, &handler);
  if (!worker.Initialize()) {
    std::fprintf(stderr, "worker did not initialize\n");
    return 1;
  }
  // An injected clock.  The worker starts with its budget window spent; the
  // clock moves past that window before the pages are stored, and every
  // store lands inside the next window.
  std::atomic<int64_t> now_s{1'700'000'000};
  worker.test_hook_markdown_warm_now_ = [&now_s] { return now_s.load(); };
  std::thread run([&worker] { worker.Run(); });
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  PageSpeedCache* cache = worker.cache();
  const std::string site(kSiteIdChars, 'c');

  // 1. Fill with image variants until the volume has wrapped twice over.
  std::mt19937_64 rng(seed);
  std::uniform_int_distribution<int> size_dist(20 * 1024, 120 * 1024);
  const AlternateId kWebP = VariantId(CapabilityMask::ImageFormat::kWebP);
  const AlternateId kAvif = VariantId(CapabilityMask::ImageFormat::kAvif);
  std::vector<ImageKey> images;
  uint64_t image_bytes = 0;
  std::string blob(130 * 1024, '\0');
  for (char& c : blob) c = static_cast<char>(rng());
  for (int i = 0; image_bytes < 2 * config.cache_size_bytes; ++i) {
    const std::string url = "/img/" + std::to_string(i) + ".jpg";
    for (AlternateId id : {kWebP, kAvif}) {
      AlternateMetadata meta;
      meta.full_mask = static_cast<uint32_t>(id);
      meta.content_type = ContentType::kImage;
      meta.origin_content_type = id == kWebP ? "image/webp" : "image/avif";
      meta.flags = AlternateMetadata::kFlagWorkerProcessed;
      meta.cache_inserted_at = static_cast<uint32_t>(std::time(nullptr));
      const size_t n = static_cast<size_t>(size_dist(rng));
      const size_t off = static_cast<size_t>(rng() % (blob.size() - n));
      if (!WriteBytes(cache, url, id, meta, blob.substr(off, n), site)) {
        std::fprintf(stderr, "image write failed at %d\n", i);
        return 1;
      }
      images.push_back({url, id, n});
      image_bytes += n;
    }
  }
  const std::vector<bool> before_set = Resident(cache, images, site);
  const size_t before = static_cast<size_t>(
      std::count(before_set.begin(), before_set.end(), true));
  now_s += kMarkdownWarmBudgetWindowS + 600;
  const cyclone::CacheStats stats_before = cache->Stats();

  // 2. Store the pages and send a store frame for each.
  uint64_t html_bytes = 0;
  for (int p = 0; p < pages; ++p) {
    const std::string path = "/page/" + std::to_string(p) + ".html";
    std::string body = corpus[static_cast<size_t>(p) % corpus.size()];
    const std::string marker = "<!-- page " + std::to_string(p) + " -->";
    if (auto at = body.find("</body>"); at != std::string::npos) {
      body.insert(at, "<p>Page " + std::to_string(p) + ".</p>" + marker);
    } else {
      body += marker;
    }
    AlternateMetadata meta;
    meta.full_mask = static_cast<uint32_t>(SentinelId::kOriginalContent);
    meta.content_type = ContentType::kHtml;
    meta.origin_content_type = "text/html; charset=utf-8";
    meta.flags = AlternateMetadata::kFlagHeadersClassified |
                 AlternateMetadata::kFlagHtmlStoreV2 |
                 AlternateMetadata::kFlagAnonymousRecorded;
    meta.origin_cc_flags =
        static_cast<uint16_t>(AlternateMetadata::kCCOriginHeaderPresent |
                              AlternateMetadata::kCCOriginPublic);
    meta.origin_max_age = 3600;
    meta.cache_inserted_at = static_cast<uint32_t>(std::time(nullptr));
    meta.origin_html_hash = Sha256Of(body);
    auto wh = cache->WriteOriginalAlternate(path, kHost, kScheme, body.size(),
                                            meta, site);
    if (!wh.has_value() ||
        !wh->write_sync(std::as_bytes(std::span(body))).has_value() ||
        !wh->close_sync().has_value()) {
      std::fprintf(stderr, "page write failed at %d\n", p);
      return 1;
    }
    html_bytes += body.size();

    CacheNotification n;
    n.url = std::string("http://") + kHost + path;
    n.hostname = kHost;
    n.scheme = kScheme;
    n.content_type = ContentType::kHtml;
    n.capability_mask = CapabilityMask().Encode();
    n.site = site;
    n.from_module = true;
    n.host_vouched = true;
    n.html_stored = true;
    const std::vector<char> data = n.Serialize();
    const intptr_t fd = test::ConnectPipe(config.socket_path);
    if (fd < 0) {
      std::fprintf(stderr, "connect failed\n");
      return 1;
    }
    test::PipeWrite(fd, data.data(), data.size());
    test::ClosePipe(fd);
    // Keep the pool from falling far behind: bounded in-flight frames.
    while (worker.stats().notifications_received.load() + 64 <
           static_cast<uint64_t>(p + 1)) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  }

  // 3. Wait until every frame was taken and the background work is done.
  const WorkerStats& s = worker.stats();
  auto progress = [&s] {
    return s.notifications_received.load() + s.alternate_writes.load() +
           s.markdown_warm_derived.load() + s.markdown_warm_queued.load() +
           s.notifications_rejected_module_render.load();
  };
  uint64_t last = progress();
  auto quiet_since = std::chrono::steady_clock::now();
  while (std::chrono::steady_clock::now() - quiet_since <
         std::chrono::seconds(5)) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    worker.WaitForMarkdownWarmIdle(std::chrono::seconds(60));
    if (const uint64_t now = progress(); now != last) {
      last = now;
      quiet_since = std::chrono::steady_clock::now();
    }
  }
  const cyclone::CacheStats stats_after = cache->Stats();
  const std::vector<bool> after_set = Resident(cache, images, site);
  size_t after = 0;
  uint64_t lost_bytes = 0;
  for (size_t i = 0; i < images.size(); ++i) {
    if (after_set[i]) ++after;
    if (before_set[i] && !after_set[i]) lost_bytes += images[i].bytes;
  }
  // The copies' payload, read back (the newest writes, so still resident).
  uint64_t copy_bytes = 0;
  size_t copies = 0;
  for (int p = 0; p < pages; ++p) {
    const std::string path = "/page/" + std::to_string(p) + ".html";
    const auto id = static_cast<AlternateId>(SentinelId::kAgentMarkdown);
    cache->EvictAlternateFromRamCache(path, kHost, kScheme, id, site);
    if (auto r = cache->ReadAlternate(path, kHost, kScheme, id, site);
        r.has_value()) {
      copy_bytes += r->content().size();
      ++copies;
    }
  }
  const auto delta = [&](uint64_t cyclone::CacheStats::* f) {
    return static_cast<unsigned long long>(stats_after.*f - stats_before.*f);
  };

  std::printf(
      "mode=%s volume_mib=%llu pages=%d html_bytes=%llu image_variants=%zu "
      "image_bytes_written=%llu\n",
      mode_name.c_str(), static_cast<unsigned long long>(volume_mib), pages,
      static_cast<unsigned long long>(html_bytes), images.size(),
      static_cast<unsigned long long>(image_bytes));
  std::printf(
      "received=%llu refused=%llu warm_queued=%llu warm_derived=%llu "
      "warm_dropped=%llu demand_derived=%llu\n",
      static_cast<unsigned long long>(s.notifications_received.load()),
      static_cast<unsigned long long>(
          s.notifications_rejected_module_render.load()),
      static_cast<unsigned long long>(s.markdown_warm_queued.load()),
      static_cast<unsigned long long>(s.markdown_warm_derived.load()),
      static_cast<unsigned long long>(
          s.markdown_warm_dropped_queue_full.load()),
      static_cast<unsigned long long>(s.module_markdown_derived.load()));
  std::printf(
      "copies=%zu copy_payload_bytes=%llu carried=%llu carry_bytes=%llu "
      "carry_dropped=%llu wraps=%llu frontier_advances=%llu evictions=%llu "
      "wrap_refusals=%llu\n",
      copies, static_cast<unsigned long long>(copy_bytes),
      delta(&cyclone::CacheStats::alternates_carried_forward),
      delta(&cyclone::CacheStats::alternate_carry_bytes),
      delta(&cyclone::CacheStats::alternates_carry_dropped),
      delta(&cyclone::CacheStats::write_buffer_wraps),
      delta(&cyclone::CacheStats::frontier_advances),
      delta(&cyclone::CacheStats::evictions),
      delta(&cyclone::CacheStats::alternate_wrap_refusals));
  // Charged = the writes (copy, overhead, rewrite) plus the reserve: one
  // freeing step read from the volume, charged once per budget window.
  const auto view = worker.MarkdownWarmBudgetForTesting();
  const uint64_t writes = s.markdown_warm_bytes_written.load();
  const uint64_t reserves = view.reserve * view.reserves_charged;
  std::printf(
      "warm_bytes_charged=%llu (writes=%llu + reserve=%llu x%llu) "
      "dropped_budget=%llu skipped_too_large=%llu "
      "skipped_retained=%llu budget=%llu lost_variant_bytes=%llu\n",
      static_cast<unsigned long long>(writes + reserves),
      static_cast<unsigned long long>(writes),
      static_cast<unsigned long long>(view.reserve),
      static_cast<unsigned long long>(view.reserves_charged),
      static_cast<unsigned long long>(s.markdown_warm_dropped_budget.load()),
      static_cast<unsigned long long>(s.markdown_warm_skipped_too_large.load()),
      static_cast<unsigned long long>(s.markdown_warm_skipped_retained.load()),
      static_cast<unsigned long long>(view.budget),
      static_cast<unsigned long long>(lost_bytes));
  std::printf(
      "resident_before=%zu resident_after=%zu lost=%zu lost_pct_of_resident="
      "%.2f\n",
      before, after, before - std::min(before, after),
      before ? 100.0 * static_cast<double>(before - std::min(before, after)) /
                   static_cast<double>(before)
             : 0.0);

  worker.Shutdown();
  run.join();
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  return 0;
}

}  // namespace
}  // namespace pagespeed

int main(int argc, char** argv) { return pagespeed::Main(argc, argv); }
