// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// The response-header sidecar as a STORED entry class: what reaches the
// volume, what comes back, and what never gets there at all.
//
// The gate's own decisions are tested next door, without a cache
// (headers_sidecar_test.cc). What is only testable here:
//
//   1. the block survives a real store/read round trip byte for byte;
//   2. ONE entry per URL — a re-store replaces, nothing accumulates, and the
//      process-local RAM tier does not keep answering with the old block;
//   3. a refused response leaves NOTHING behind, and is counted;
//   4. the entry is never selectable — a block of headers is not a
//      representation and no request can be served it by scoring;
//   5. a blob at this id that is not this class reads as a MISS;
//   6. every block the writer stores, in every format, passes the read-side
//      line check the read applies, and a block that fails it is a MISS.

#include <array>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <ios>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "lib/base/message_handler.h"
#include "lib/cache/cache.h"
#include "lib/cache/headers_sidecar.h"
#include "lib/classify/alternate_id.h"
#include "lib/classify/alternate_metadata.h"
#include "lib/classify/capability_mask.h"
#include "test/test_util/cache_test_peer.h"
#include "test/test_util/temp_dir.h"

namespace pagespeed {
namespace {

constexpr AlternateId kSidecarId =
    static_cast<AlternateId>(SentinelId::kHeadersSidecar);
constexpr std::string_view kUrl = "https://example.com/style.css";
constexpr std::string_view kHost = "example.com";
constexpr std::string_view kScheme = "https";

class HeadersSidecarStoreTest : public ::testing::Test {
 protected:
  void SetUp() override {
    temp_dir_ = pagespeed::test::MakeTempDir();
    cache_path_ = temp_dir_ + "/cache.vol";
    CreateCache();
  }

  void TearDown() override {
    cache_.reset();
    std::filesystem::remove_all(temp_dir_);
  }

  void CreateCache() {
    PageSpeedCacheConfig config;
    config.volume_path = cache_path_;
    config.volume_size = static_cast<uint64_t>(10 * 1024 * 1024);
    auto result = PageSpeedCache::Create(config);
    ASSERT_TRUE(result.has_value()) << "Failed to create cache";
    cache_ = std::move(*result);
  }

  // The headers read back out of the stored block, as strings.
  std::vector<std::pair<std::string, std::string>> ReadBlock() {
    std::vector<std::pair<std::string, std::string>> out;
    auto read = cache_->ReadHeadersSidecar(kUrl, kHost, kScheme);
    if (!read.has_value()) return out;
    auto parsed =
        ParseHeadersSidecar(PageSpeedCache::HeadersSidecarPayload(*read));
    if (!parsed.has_value()) return out;
    for (const HeaderField& field : *parsed) {
      out.emplace_back(std::string(field.name), std::string(field.value));
    }
    return out;
  }

  // How many alternates the URL's chain carries under this class's id.
  size_t CountSidecarAlternates() {
    auto alternates = cache_->ListAlternates(kUrl, kHost, kScheme);
    if (!alternates.has_value()) return 0;
    size_t count = 0;
    for (const auto& alt : *alternates) {
      if (static_cast<AlternateId>(alt.id) == kSidecarId) ++count;
    }
    return count;
  }

  // Plant a node under this class's id at the SUBSTRATE, bypassing the
  // cache's writers, so no unlink happens and the node is prepended.  Two of
  // these reproduce, deterministically and without a race, the chain a
  // concurrent-writer interleaving leaves behind.  (Planted through the raw
  // handle rather than WriteSentinel for exactly that reason: since #1312 the
  // sentinel writer unlinks too, so a second WriteSentinel would REPLACE the
  // first plant instead of piling onto it.)
  void PlantSidecarNode(std::string_view payload) {
    auto& raw = PageSpeedCacheTestPeer::Cyclone(*cache_);
    // The same key the writer composes for (kUrl, kHost, kScheme) — the
    // fixture's hostname is already normalized.
    auto key = PageSpeedCache::ComposeKeyPreNormalized(kUrl, kHost, kScheme);
    auto wh = raw.write_alternate_sync(
        key, static_cast<cyclone::AlternateId>(kSidecarId), payload.size());
    ASSERT_TRUE(wh.has_value());
    ASSERT_TRUE(wh->write_sync(std::as_bytes(std::span(payload))).has_value());
    ASSERT_TRUE(wh->close_sync().has_value());
    // Drop this process's RAM copy, which a raw substrate write does not.
    // The tier is write-around — reads populate it, writes do not evict — so
    // without this a later read can be answered from RAM with the node this
    // plant just superseded, and the test would be measuring the RAM tier
    // rather than the chain.
    raw.evict_from_ram_cache(key,
                             static_cast<cyclone::AlternateId>(kSidecarId));
  }

  std::string temp_dir_;
  std::string cache_path_;
  std::unique_ptr<PageSpeedCache> cache_;
};

TEST_F(HeadersSidecarStoreTest, StoredBlockRoundTripsThroughTheVolume) {
  const std::vector<HeaderField> headers = {
      {"Cache-Control", "max-age=600"},
      {"Content-Type", "text/css"},
      {"Content-Security-Policy", "default-src 'self';  img-src *"},
      {"X-Content-Type-Options", "nosniff"},
      {"Access-Control-Allow-Origin", "*"},
      {"Referrer-Policy", ""},
      {"Vary", "Accept-Encoding,  ACCEPT-ENCODING "},
  };
  auto write = cache_->WriteHeadersSidecar(kUrl, kHost, kScheme, headers);
  ASSERT_TRUE(write.has_value());
  EXPECT_EQ(write->verdict, SidecarVerdict::kSwapEligible);
  EXPECT_TRUE(write->stored);
  EXPECT_EQ(write->fields, 5u);  // the two metadata-reproduced ones are not

  const auto block = ReadBlock();
  ASSERT_EQ(block.size(), 5u);
  EXPECT_EQ(block[0].first, "Content-Security-Policy");
  EXPECT_EQ(block[0].second, "default-src 'self';  img-src *");
  EXPECT_EQ(block[1].first, "X-Content-Type-Options");
  EXPECT_EQ(block[2].first, "Access-Control-Allow-Origin");
  EXPECT_EQ(block[3].first, "Referrer-Policy");
  EXPECT_EQ(block[3].second, "");
  // F4's point: the origin's ACTUAL Vary string, spacing and case included.
  EXPECT_EQ(block[4].first, "Vary");
  EXPECT_EQ(block[4].second, "Accept-Encoding,  ACCEPT-ENCODING ");
}

TEST_F(HeadersSidecarStoreTest, OneEntryPerUrlAndAReStoreReplaces) {
  const std::vector<HeaderField> first = {
      {"Referrer-Policy", "no-referrer"},
      {"X-Content-Type-Options", "nosniff"}};
  const std::vector<HeaderField> second = {
      {"Referrer-Policy", "strict-origin-when-cross-origin"}};

  ASSERT_TRUE(
      cache_->WriteHeadersSidecar(kUrl, kHost, kScheme, first).has_value());
  ASSERT_EQ(ReadBlock().size(), 2u);

  ASSERT_TRUE(
      cache_->WriteHeadersSidecar(kUrl, kHost, kScheme, second).has_value());
  const auto block = ReadBlock();
  ASSERT_EQ(block.size(), 1u) << "the blocks accumulated instead of replacing";
  EXPECT_EQ(block[0].second, "strict-origin-when-cross-origin");

  // And exactly one entry carries the class, not one per store.
  //
  // This is the half that does not hold for free. At the pinned storage layer
  // a write to an existing id LINKS ANOTHER alternate under it — reads find
  // the newest, so a read-only check passes while the chain grows by one
  // superseded entry per store, against a budget that is not unlimited. For a
  // block re-offered on every origin response for its URL that is the whole
  // ballgame, so the writer unlinks first. Counting the chain is how that
  // stays true.
  EXPECT_EQ(CountSidecarAlternates(), 1u);

  // Ten more stores, same URL: still one.
  for (int i = 0; i < 10; ++i) {
    ASSERT_TRUE(
        cache_->WriteHeadersSidecar(kUrl, kHost, kScheme, second).has_value());
  }
  EXPECT_EQ(CountSidecarAlternates(), 1u);
  EXPECT_EQ(ReadBlock().size(), 1u);
}

TEST_F(HeadersSidecarStoreTest, ASupersededNodeIsNoLongerLeftOnTheChain) {
  // This used to reproduce the fixed point without a race: plant two nodes
  // under the id (each raw substrate write prepended), then store once. The
  // writer unlinked ONE and wrote ONE, so the chain ended at two again —
  // exactly what a concurrent-writer interleaving left behind, and exactly
  // why the depth did not come back down on its own.
  //
  // The storage layer now unlinks the superseded same-id node on the write
  // itself, so the plants no longer stack up and the chain holds one node
  // throughout.
  PlantSidecarNode("x");
  PlantSidecarNode("y");
  ASSERT_EQ(CountSidecarAlternates(), 1u);

  const std::vector<HeaderField> headers = {{"Referrer-Policy", "no-referrer"}};
  ASSERT_TRUE(
      cache_->WriteHeadersSidecar(kUrl, kHost, kScheme, headers).has_value());

  EXPECT_EQ(CountSidecarAlternates(), 1u);
  // The writer finds no superseded node to observe, so the counter that kept
  // the limitation visible in the field reads zero.
  EXPECT_EQ(cache_->HeadersSidecarSupersededObserved(), 0u);
  // And the property callers actually depend on survives it — the read still
  // serves the newest block, not the superseded one.
  const auto block = ReadBlock();
  ASSERT_EQ(block.size(), 1u);
  EXPECT_EQ(block[0].first, "Referrer-Policy");
}

TEST_F(HeadersSidecarStoreTest, ANonceBearingCspStoresNothingAtAll) {
  const std::vector<HeaderField> headers = {
      {"X-Content-Type-Options", "nosniff"},
      {"Content-Security-Policy", "script-src 'nonce-r4nd0m'"}};
  auto write = cache_->WriteHeadersSidecar(kUrl, kHost, kScheme, headers);
  ASSERT_TRUE(write.has_value());
  EXPECT_EQ(write->verdict, SidecarVerdict::kNeverOptimized);
  EXPECT_FALSE(write->stored);

  EXPECT_FALSE(cache_->AlternateExists(kUrl, kHost, kScheme, kSidecarId));
  EXPECT_FALSE(cache_->ReadHeadersSidecar(kUrl, kHost, kScheme).has_value());
  // The two counters are DISJOINT: this response is in the permanent class,
  // so it must NOT also appear in the class that later work can close.
  EXPECT_EQ(cache_->HeadersSidecarNeverOptimized(), 1u);
  EXPECT_EQ(cache_->HeadersSidecarFallThrough(), 0u);
}

TEST_F(HeadersSidecarStoreTest, TheRefusalCountersPartitionTheRefusals) {
  // One of each, offered in both orders, and neither counter sees the other's
  // response. Anything reporting "how large the closable class is" from the
  // fall-through counter has to be able to trust that.
  const std::vector<HeaderField> nonce = {
      {"Content-Security-Policy", "script-src 'nonce-a'"}};
  const std::vector<HeaderField> custom = {{"X-Custom", "1"}};
  ASSERT_TRUE(
      cache_->WriteHeadersSidecar(kUrl, kHost, kScheme, nonce).has_value());
  ASSERT_TRUE(
      cache_->WriteHeadersSidecar(kUrl, kHost, kScheme, custom).has_value());
  ASSERT_TRUE(
      cache_->WriteHeadersSidecar(kUrl, kHost, kScheme, custom).has_value());

  EXPECT_EQ(cache_->HeadersSidecarNeverOptimized(), 1u);
  EXPECT_EQ(cache_->HeadersSidecarFallThrough(), 2u);
}

TEST_F(HeadersSidecarStoreTest, ANonceWithALineTerminatorIsStillPermanent) {
  // A CSP carrying both a nonce and something that makes the field
  // unstorable: refused either way, but the nonce is the decisive fact, so it
  // belongs in the permanent bucket rather than the one later work closes.
  const std::vector<HeaderField> both = {
      {"Content-Security-Policy", "script-src 'nonce-a'\r\nX-Injected: 1"}};
  auto write = cache_->WriteHeadersSidecar(kUrl, kHost, kScheme, both);
  ASSERT_TRUE(write.has_value());
  EXPECT_EQ(write->verdict, SidecarVerdict::kNeverOptimized);
  EXPECT_FALSE(write->stored);
  EXPECT_EQ(cache_->HeadersSidecarNeverOptimized(), 1u);
  EXPECT_EQ(cache_->HeadersSidecarFallThrough(), 0u);
  EXPECT_FALSE(cache_->AlternateExists(kUrl, kHost, kScheme, kSidecarId));
}

TEST_F(HeadersSidecarStoreTest, StillLinkedIsExactlyTheNonNotFoundErrors) {
  // The unlink's failure modes need opposite handling and only two of them
  // are benign, so the classification is a predicate over the error rather
  // than a branch at the call site.
  //
  // The list below is every code this call plausibly returns, not every
  // enumerator the storage layer defines — there are 25, and enumerating the
  // ones that cannot reach this path would age badly for no gain. What makes
  // the omission safe is not the list: it is the `default:` arm, proven by
  // the unknown-code probe at the end, which is also what a future storage
  // version's new enumerator will land on.
  for (auto gone : {cyclone::CacheError::NotFound,
                    cyclone::CacheError::AlternateNotFound}) {
    EXPECT_FALSE(UnlinkLeftEntryLinked(gone))
        << "error " << static_cast<int>(gone);
  }
  // Every other code means the node may still be there — including the three
  // a middle-of-chain node, a corrupt chain and a multi-process deployment
  // reach in normal operation.
  for (auto linked :
       {cyclone::CacheError::Busy, cyclone::CacheError::ChainCorrupted,
        cyclone::CacheError::NotOwned, cyclone::CacheError::IoError,
        cyclone::CacheError::Corrupted, cyclone::CacheError::NotInitialized,
        cyclone::CacheError::InvalidKey, cyclone::CacheError::InvalidArgument,
        cyclone::CacheError::Closed, cyclone::CacheError::Timeout,
        cyclone::CacheError::TooManyAlternates,
        cyclone::CacheError::InternalError}) {
    EXPECT_TRUE(UnlinkLeftEntryLinked(linked))
        << "error " << static_cast<int>(linked);
  }
  // And the default arm is what makes that list a floor rather than a
  // snapshot: a code this build has never seen reads as still-linked.
  EXPECT_TRUE(UnlinkLeftEntryLinked(static_cast<cyclone::CacheError>(250)));
}

TEST_F(HeadersSidecarStoreTest, TheSingleWriterPathObservesNoSupersededNodes) {
  // The counter is the instrument for the limitation this class cannot close
  // from here, so its quiet case has to be pinned too: repeated stores from
  // ONE writer must never trip it. A counter that fires on the normal path
  // would be indistinguishable from noise exactly when it mattered.
  const std::vector<HeaderField> headers = {{"Referrer-Policy", "no-referrer"}};
  for (int i = 0; i < 5; ++i) {
    ASSERT_TRUE(
        cache_->WriteHeadersSidecar(kUrl, kHost, kScheme, headers).has_value());
  }
  EXPECT_EQ(CountSidecarAlternates(), 1u);
  EXPECT_EQ(cache_->HeadersSidecarSupersededObserved(), 0u);
  EXPECT_EQ(cache_->HeadersSidecarUnlinkFailed(), 0u);
}

TEST_F(HeadersSidecarStoreTest, ANonceNeverOverwritesAnExistingBlock) {
  // The dangerous shape is not the first store, it is the SECOND: a URL whose
  // origin starts sending a nonce must not end up with a stored nonce, and
  // must not end up half-updated either.
  const std::vector<HeaderField> clean = {{"Referrer-Policy", "no-referrer"}};
  ASSERT_TRUE(
      cache_->WriteHeadersSidecar(kUrl, kHost, kScheme, clean).has_value());
  ASSERT_EQ(ReadBlock().size(), 1u);

  const std::vector<HeaderField> with_nonce = {
      {"Referrer-Policy", "no-referrer"},
      {"Content-Security-Policy", "script-src 'nonce-x'"}};
  auto write = cache_->WriteHeadersSidecar(kUrl, kHost, kScheme, with_nonce);
  ASSERT_TRUE(write.has_value());
  EXPECT_FALSE(write->stored);

  const auto block = ReadBlock();
  ASSERT_EQ(block.size(), 1u);
  EXPECT_EQ(block[0].first, "Referrer-Policy");
  for (const auto& [name, value] : block) {
    EXPECT_EQ(value.find("nonce-"), std::string::npos);
  }
}

TEST_F(HeadersSidecarStoreTest, AFallThroughResponseStoresNothingAndIsCounted) {
  const std::vector<HeaderField> headers = {{"Cache-Control", "max-age=600"},
                                            {"Set-Cookie", "session=abc"}};
  auto write = cache_->WriteHeadersSidecar(kUrl, kHost, kScheme, headers);
  ASSERT_TRUE(write.has_value());
  EXPECT_EQ(write->verdict, SidecarVerdict::kFallThrough);
  EXPECT_FALSE(write->stored);
  EXPECT_FALSE(cache_->AlternateExists(kUrl, kHost, kScheme, kSidecarId));
  EXPECT_EQ(cache_->HeadersSidecarFallThrough(), 1u);
  // Not the never-optimized class: this one is a gap, not a permanent one.
  EXPECT_EQ(cache_->HeadersSidecarNeverOptimized(), 0u);
}

TEST_F(HeadersSidecarStoreTest, NothingToCarryIsNotAFallThrough) {
  // Every header reproduced by the entry metadata: swap-eligible, no entry,
  // and NOT counted as fall-through — counting it would make the instrument
  // report the ordinary case as the exposed class.
  const std::vector<HeaderField> headers = {
      {"Cache-Control", "max-age=600"},
      {"Content-Type", "text/css"},
      {"Date", "Mon, 10 Aug 2026 00:00:00 GMT"}};
  auto write = cache_->WriteHeadersSidecar(kUrl, kHost, kScheme, headers);
  ASSERT_TRUE(write.has_value());
  EXPECT_EQ(write->verdict, SidecarVerdict::kSwapEligible);
  EXPECT_FALSE(write->stored);
  EXPECT_FALSE(cache_->AlternateExists(kUrl, kHost, kScheme, kSidecarId));
  EXPECT_EQ(cache_->HeadersSidecarFallThrough(), 0u);
}

TEST_F(HeadersSidecarStoreTest, TheBlockIsNeverSelectable) {
  const std::vector<HeaderField> headers = {{"Referrer-Policy", "no-referrer"}};
  ASSERT_TRUE(
      cache_->WriteHeadersSidecar(kUrl, kHost, kScheme, headers).has_value());

  // With ONLY the sidecar present, EVERY client capability misses: a block of
  // headers is not a representation and must never be handed to a client as
  // one. The whole axis product is walked, not a sample, because "selectable"
  // is a property of the scoring function and one mask proves nothing.
  using CM = CapabilityMask;
  for (auto format : {CM::ImageFormat::kOriginal, CM::ImageFormat::kWebP,
                      CM::ImageFormat::kAvif, CM::ImageFormat::kSvg}) {
    for (auto viewport : {CM::Viewport::kMobile, CM::Viewport::kTablet,
                          CM::Viewport::kDesktop}) {
      for (auto density : {CM::PixelDensity::k1x, CM::PixelDensity::k2xPlus}) {
        for (auto save_data : {CM::SaveData::kOff, CM::SaveData::kOn}) {
          for (auto encoding :
               {CM::TransferEncoding::kIdentity, CM::TransferEncoding::kGzip,
                CM::TransferEncoding::kBrotli}) {
            CapabilityMask mask(format, viewport, density, save_data, encoding);
            auto best = cache_->ReadBestAlternate(kUrl, kHost, kScheme, mask);
            EXPECT_FALSE(best.has_value())
                << "selected at mask 0x" << std::hex << mask.Encode();
          }
        }
      }
    }
  }

  // And with a real variant present, that variant is what selection returns.
  AlternateMetadata meta;
  CapabilityMask content_mask;
  meta.full_mask = content_mask.Encode();
  meta.content_type = ContentType::kCss;
  const std::string body = "body{}";
  auto wh = cache_->WriteAlternate(
      kUrl, kHost, kScheme, static_cast<AlternateId>(meta.full_mask & 0xFF),
      body.size(), meta);
  ASSERT_TRUE(wh.has_value());
  ASSERT_TRUE(wh->write_sync(std::as_bytes(std::span(body))).has_value());
  ASSERT_TRUE(wh->close_sync().has_value());

  auto best = cache_->ReadBestAlternate(kUrl, kHost, kScheme, content_mask);
  ASSERT_TRUE(best.has_value());
  auto content = best->content();
  EXPECT_EQ(std::string_view(reinterpret_cast<const char*>(content.data()),
                             content.size()),
            body);
}

TEST_F(HeadersSidecarStoreTest, AForeignBlobAtThisIdReadsAsAMiss) {
  // A peer build, or an in-tree path that did not go through the writer, can
  // leave bytes at this id. They are not this class: the read stops rather
  // than handing back somebody else's payload as a header block.
  const std::string foreign = "not a sidecar payload";
  auto wh = cache_->WriteSentinel(kUrl, kHost, kScheme,
                                  SentinelId::kHeadersSidecar, foreign.size());
  ASSERT_TRUE(wh.has_value());
  ASSERT_TRUE(wh->write_sync(std::as_bytes(std::span(foreign))).has_value());
  ASSERT_TRUE(wh->close_sync().has_value());

  EXPECT_TRUE(cache_->AlternateExists(kUrl, kHost, kScheme, kSidecarId));
  EXPECT_FALSE(cache_->ReadHeadersSidecar(kUrl, kHost, kScheme).has_value());
}

TEST_F(HeadersSidecarStoreTest, APayloadFromAFutureVersionReadsAsAMiss) {
  std::string payload =
      ClassifyForHeadersSidecar(
          std::vector<HeaderField>{{"Referrer-Policy", "no-referrer"}})
          .payload;
  ASSERT_FALSE(payload.empty());
  payload[0] = static_cast<char>(kHeadersSidecarPairedFormatVersion + 1);
  auto wh = cache_->WriteSentinel(kUrl, kHost, kScheme,
                                  SentinelId::kHeadersSidecar, payload.size());
  ASSERT_TRUE(wh.has_value());
  ASSERT_TRUE(wh->write_sync(std::as_bytes(std::span(payload))).has_value());
  ASSERT_TRUE(wh->close_sync().has_value());

  EXPECT_FALSE(cache_->ReadHeadersSidecar(kUrl, kHost, kScheme).has_value());
}

TEST_F(HeadersSidecarStoreTest, AMissingBlockIsAMissNotAnError) {
  EXPECT_FALSE(cache_->ReadHeadersSidecar(kUrl, kHost, kScheme).has_value());
  EXPECT_EQ(cache_->HeadersSidecarFallThrough(), 0u);
}

TEST_F(HeadersSidecarStoreTest, ThePurgeDropsTheBlockWithTheVariants) {
  // Pinned as behaviour rather than asserted as policy: the block belongs to
  // the origin response that a refresh has just replaced, and the purge's
  // default is to drop everything it is not asked to keep. Whether asking to
  // keep it should be REFUSED outright — as it is for the durable original —
  // is not decided here.
  //
  // THE DECISION MUST NOT OUTLIVE THE SERVE LANE. It is safe to leave open
  // only while nothing reads the block: a caller CAN preserve this id across
  // an origin refresh that dropped every variant, and the moment a serve path
  // exists that reads the block, that is the previous origin's headers beside
  // the next origin's bytes.
  const std::vector<HeaderField> headers = {{"Referrer-Policy", "no-referrer"}};
  ASSERT_TRUE(
      cache_->WriteHeadersSidecar(kUrl, kHost, kScheme, headers).has_value());
  ASSERT_TRUE(cache_->AlternateExists(kUrl, kHost, kScheme, kSidecarId));

  const AlternateId preserve[] = {static_cast<AlternateId>(0x08)};
  auto removed = cache_->RemoveAlternatesExcept(kUrl, kHost, kScheme, preserve);
  ASSERT_TRUE(removed.has_value());
  EXPECT_FALSE(cache_->AlternateExists(kUrl, kHost, kScheme, kSidecarId));
}

// ---- The read-side line check (HeadersSidecarBlockReplayable) ----
//
// The read applies the same line checks the writer applies, so a block the
// writer stored must always read back: a check stricter than the writer would
// turn every hit into a miss and re-record every page.  These tests write
// through the real writer in each payload format and read back through the
// checked read, then plant blocks the writer would never produce and expect a
// miss.

constexpr std::array<std::byte, kHeadersSidecarPairingHashBytes> kPairing = [] {
  std::array<std::byte, kHeadersSidecarPairingHashBytes> h{};
  for (size_t i = 0; i < h.size(); ++i) h[i] = static_cast<std::byte>(i + 1);
  return h;
}();

// Every name the writer carries (in the case given and upper-cased), every
// name it reproduces from entry metadata or leaves to the serving stack, and
// values at the edges of what it stores: empty, padded, 8-bit.
std::vector<std::string> WideOriginNames() {
  std::vector<std::string> names;
  for (std::string_view name : HeadersSidecarAllowlist()) {
    names.emplace_back(name);
    std::string upper(name);
    for (char& c : upper) {
      if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    names.push_back(upper);
  }
  for (std::string_view name : HeadersReproducedByEntryMetadata()) {
    names.emplace_back(name);
  }
  for (std::string_view name : HeadersStampedPerResponse()) {
    names.emplace_back(name);
  }
  return names;
}

std::string ValueFor(std::string_view name, size_t i) {
  // A Vary the cache cannot key on stores nothing.
  if (name == "vary" || name == "VARY") return "Accept-Encoding";
  switch (i % 4) {
    case 0:
      return "";
    case 1:
      return "  padded \t value  ";
    case 2:
      return "obs-text \x80\xff";
    default:
      return "plain";
  }
}

// Writes `headers` in the given format and reads it back through the checked
// read.  Returns the stored field count, or nullopt when nothing was stored.
std::optional<size_t> WriteInFormat(PageSpeedCache& cache, int format,
                                    std::span<const HeaderField> headers) {
  std::span<const std::byte> pairing;
  std::optional<uint64_t> stamp;
  if (format >= 2) pairing = kPairing;
  if (format == 3) stamp = 0x0102030405060708ULL;
  auto write = cache.WriteHeadersSidecar(kUrl, kHost, kScheme, headers, {},
                                         pairing, stamp);
  if (!write.has_value() || !write->stored) return std::nullopt;
  return write->fields;
}

TEST_F(HeadersSidecarStoreTest, EveryFormatTheWriterStoresPassesTheReadCheck) {
  const std::vector<std::string> names = WideOriginNames();
  std::vector<std::string> values;
  values.reserve(names.size());
  for (size_t i = 0; i < names.size(); ++i) {
    values.push_back(ValueFor(names[i], i));
  }
  std::vector<HeaderField> headers;
  headers.reserve(names.size() + 2);
  for (size_t i = 0; i < names.size(); ++i) {
    headers.push_back({names[i], values[i]});
  }
  // Repeated lines stay separate entries.
  headers.push_back({"Content-Security-Policy", "img-src *"});
  headers.push_back({"Content-Security-Policy", "img-src *"});

  for (int format = 1; format <= 3; ++format) {
    SCOPED_TRACE(format);
    auto fields = WriteInFormat(*cache_, format, headers);
    ASSERT_TRUE(fields.has_value());
    auto read = cache_->ReadHeadersSidecar(kUrl, kHost, kScheme);
    ASSERT_TRUE(read.has_value()) << "a stored block must read back";
    auto block =
        ParseHeadersSidecarBlock(PageSpeedCache::HeadersSidecarPayload(*read));
    ASSERT_TRUE(block.has_value());
    EXPECT_EQ(block->fields.size(), *fields);
    EXPECT_TRUE(HeadersSidecarBlockReplayable(*block));
    EXPECT_EQ(block->pairing_hash.has_value(), format >= 2);
    EXPECT_EQ(block->policy_stamp.has_value(), format == 3);
    // 2 x the allowlist + the two repeated CSP lines, plus Cache-Control and
    // Expires in format 3.
    const size_t carried = 2 * HeadersSidecarAllowlist().size() + 2;
    EXPECT_EQ(*fields, format == 3 ? carried + 2 : carried);
  }

  // A paired block with nothing to carry (formats 2 and 3) reads back too.
  const std::vector<HeaderField> bare = {{"Cache-Control", "max-age=60"},
                                         {"Expires", "0"},
                                         {"Content-Type", "text/html"}};
  for (int format = 2; format <= 3; ++format) {
    SCOPED_TRACE(format);
    auto fields = WriteInFormat(*cache_, format, bare);
    ASSERT_TRUE(fields.has_value());
    EXPECT_EQ(*fields, format == 3 ? 2u : 0u);
    EXPECT_TRUE(cache_->ReadHeadersSidecar(kUrl, kHost, kScheme).has_value());
  }
}

TEST_F(HeadersSidecarStoreTest, AnyHeaderSetTheWriterStoresReadsBack) {
  // Generated header sets, mixing names and values the writer carries,
  // reproduces, refuses or cannot encode.  Whatever the writer decides to
  // store, in any format, the checked read must hand back.
  std::vector<std::string> names = WideOriginNames();
  for (std::string_view extra :
       {"Set-Cookie", "Set-Cookie2", "Content-Encoding", "Content-Range",
        "X-Request-Id", "Server-Timing", "Bad Name", "a:b", "x\x80",
        "Cache-Control", "EXPIRES", "Vary"}) {
    names.emplace_back(extra);
  }
  const std::string_view values[] = {
      "",
      "v",
      " spaced\tvalue ",
      "\x80\xfe",
      "default-src 'self'",
      "</x.js>; rel=preload; as=script",
      "Accept-Encoding",
      "max-age=60, must-revalidate",
      std::string_view("a\0b", 3),
      "a\r\nb",
      "a\nb",
      "'nonce-abc'",
  };
  uint64_t state = 0x9E3779B97F4A7C15ULL;
  auto next = [&state](size_t bound) {
    state = state * 6364136223846793005ULL + 1442695040888963407ULL;
    return static_cast<size_t>((state >> 33) % bound);
  };
  size_t stored[4] = {0, 0, 0, 0};
  for (int round = 0; round < 300; ++round) {
    std::vector<HeaderField> headers;
    const size_t count = 1 + next(8);
    headers.reserve(count);
    for (size_t i = 0; i < count; ++i) {
      headers.push_back({names[next(names.size())],
                         values[next(sizeof(values) / sizeof(values[0]))]});
    }
    const int format = 1 + static_cast<int>(round % 3);
    SCOPED_TRACE(::testing::Message() << "round " << round);
    if (!WriteInFormat(*cache_, format, headers).has_value()) continue;
    ++stored[format];
    EXPECT_TRUE(cache_->ReadHeadersSidecar(kUrl, kHost, kScheme).has_value())
        << "format " << format << ": a block the writer stored reads as absent";
  }
  // Not vacuous: each format stored some of the generated sets.
  EXPECT_GT(stored[1], 10u);
  EXPECT_GT(stored[2], 10u);
  EXPECT_GT(stored[3], 10u);
}

// A block in the stored layout, built without the writer's checks.
std::string CraftBlock(int format, const std::vector<HeaderField>& fields) {
  std::string out;
  if (format == 1) {
    out.push_back(static_cast<char>(kHeadersSidecarFormatVersion));
  } else {
    out.push_back(static_cast<char>(format == 2
                                        ? kHeadersSidecarPairedFormatVersion
                                        : kHeadersSidecarPolicyFormatVersion));
    for (std::byte b : kPairing) out.push_back(static_cast<char>(b));
    if (format == 3) out.append(kHeadersSidecarPolicyStampBytes, '\x01');
  }
  out.push_back(static_cast<char>((fields.size() >> 8) & 0xFF));
  out.push_back(static_cast<char>(fields.size() & 0xFF));
  for (const HeaderField& f : fields) {
    out.push_back(static_cast<char>(f.name.size()));
    out.push_back(static_cast<char>((f.value.size() >> 8) & 0xFF));
    out.push_back(static_cast<char>(f.value.size() & 0xFF));
    out.append(f.name);
    out.append(f.value);
  }
  return out;
}

TEST_F(HeadersSidecarStoreTest, ABlockTheWriterNeverStoresReadsAsAMiss) {
  struct Case {
    const char* label;
    int format;
    HeaderField bad;
  };
  const Case cases[] = {
      {"set-cookie", 1, {"Set-Cookie", "id=1"}},
      {"content-encoding", 2, {"Content-Encoding", "gzip"}},
      {"content-type", 3, {"content-type", "text/html"}},
      {"date", 1, {"Date", "Mon, 01 Jan 2024 00:00:00 GMT"}},
      {"CR in value", 1, {"Referrer-Policy", "a\rb"}},
      {"LF in value", 3, {"Referrer-Policy", "a\nb"}},
      {"NUL in value", 2, {"Referrer-Policy", std::string_view("a\0b", 3)}},
      {"non-token name", 1, {"X Bad", "v"}},
      {"cache-control, format 1", 1, {"Cache-Control", "max-age=60"}},
      {"expires, format 2", 2, {"Expires", "0"}},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.label);
    const std::string block =
        CraftBlock(c.format, {{"Referrer-Policy", "no-referrer"}, c.bad});
    // It parses: only the line check refuses it.
    ASSERT_TRUE(ParseHeadersSidecarBlock(block).has_value());
    auto wh = cache_->WriteSentinel(kUrl, kHost, kScheme,
                                    SentinelId::kHeadersSidecar, block.size());
    ASSERT_TRUE(wh.has_value());
    ASSERT_TRUE(wh->write_sync(std::as_bytes(std::span(block))).has_value());
    ASSERT_TRUE(wh->close_sync().has_value());
    EXPECT_TRUE(cache_->AlternateExists(kUrl, kHost, kScheme, kSidecarId));
    EXPECT_FALSE(cache_->ReadHeadersSidecar(kUrl, kHost, kScheme).has_value());
  }

  // The format-3 freshness lines are the store's own: they read back.
  const std::string policy =
      CraftBlock(3, {{"Cache-Control", "max-age=60"},
                     {"Expires", "0"},
                     {"Referrer-Policy", "no-referrer"}});
  auto wh = cache_->WriteSentinel(kUrl, kHost, kScheme,
                                  SentinelId::kHeadersSidecar, policy.size());
  ASSERT_TRUE(wh.has_value());
  ASSERT_TRUE(wh->write_sync(std::as_bytes(std::span(policy))).has_value());
  ASSERT_TRUE(wh->close_sync().has_value());
  EXPECT_TRUE(cache_->ReadHeadersSidecar(kUrl, kHost, kScheme).has_value());
}

// ---- Blocks written by an earlier build ----
//
// The bytes below are spelled out by hand in the stored layout, as a build
// from before the read check wrote them; they must keep reading back.  Names
// in mixed case, an empty value and 8-bit values are all things the writer
// has always stored verbatim.

void PlantRaw(PageSpeedCache& cache, std::string_view payload) {
  auto wh = cache.WriteSentinel(kUrl, kHost, kScheme,
                                SentinelId::kHeadersSidecar, payload.size());
  ASSERT_TRUE(wh.has_value());
  ASSERT_TRUE(wh->write_sync(std::as_bytes(std::span(payload))).has_value());
  ASSERT_TRUE(wh->close_sync().has_value());
}

TEST_F(HeadersSidecarStoreTest, AFormat1BlockFromAnEarlierBuildReadsBack) {
  // clang-format off
  const std::string golden(
      "\x01"                                 // format 1
      "\x00\x03"                             // 3 fields
      "\x17" "\x00\x12"                      // 23-byte name, 18-byte value
      "Content-Security-Policy"
      "default-src 'self'"
      "\x0f" "\x00\x00"                      // 15-byte name, empty value
      "X-Frame-OPTIONS"
      "\x0c" "\x00\x09"                      // 12-byte name, 9-byte value
      "x-ROBOTS-tag"
      "noindex \xff",
      1 + 2 + (3 + 23 + 18) + (3 + 15 + 0) + (3 + 12 + 9));
  // clang-format on
  ASSERT_NO_FATAL_FAILURE(PlantRaw(*cache_, golden));
  bool refused = true;
  auto read = cache_->ReadHeadersSidecar(kUrl, kHost, kScheme, {}, &refused);
  ASSERT_TRUE(read.has_value());
  EXPECT_FALSE(refused);
  EXPECT_EQ(PageSpeedCache::HeadersSidecarPayload(*read), golden);
  const auto block = ReadBlock();
  ASSERT_EQ(block.size(), 3u);
  EXPECT_EQ(block[0].first, "Content-Security-Policy");
  EXPECT_EQ(block[0].second, "default-src 'self'");
  EXPECT_EQ(block[1].first, "X-Frame-OPTIONS");
  EXPECT_EQ(block[1].second, "");
  EXPECT_EQ(block[2].first, "x-ROBOTS-tag");
  EXPECT_EQ(block[2].second, "noindex \xff");

  // And today's writer still produces exactly these bytes for that response.
  const std::vector<HeaderField> origin = {
      {"Content-Security-Policy", "default-src 'self'"},
      {"X-Frame-OPTIONS", ""},
      {"x-ROBOTS-tag", "noindex \xff"},
  };
  EXPECT_EQ(ClassifyForHeadersSidecar(origin).payload, golden);
}

TEST_F(HeadersSidecarStoreTest, AFormat3BlockFromAnEarlierBuildReadsBack) {
  // clang-format off
  const std::string golden(
      "\x00"                                 // format 3 (policy)
      "\x11\x11\x11\x11\x11\x11\x11\x11"     // 32-byte pairing hash
      "\x11\x11\x11\x11\x11\x11\x11\x11"
      "\x11\x11\x11\x11\x11\x11\x11\x11"
      "\x11\x11\x11\x11\x11\x11\x11\x11"
      "\x00\x00\x00\x00\x00\x00\x00\x2a"     // policy stamp 42
      "\x00\x04"                             // 4 fields
      "\x0d" "\x00\x0a"                      // 13-byte name, 10-byte value
      "cache-CONTROL"
      "max-age=60"
      "\x0f" "\x00\x00"                      // 15-byte name, empty value
      "referrer-POLICY"
      "\x07" "\x00\x1d"                      // 7-byte name, 29-byte value
      "EXPIRES"
      "Thu, 01 Jan 1970 00:00:00 GMT"
      "\x0c" "\x00\x05"                      // 12-byte name, 5-byte value
      "X-Powered-By"
      "\xe9t\xe9 \x80",
      1 + 32 + 8 + 2 + (3 + 13 + 10) + (3 + 15 + 0) + (3 + 7 + 29) +
          (3 + 12 + 5));
  // clang-format on
  ASSERT_NO_FATAL_FAILURE(PlantRaw(*cache_, golden));
  bool refused = true;
  auto read = cache_->ReadHeadersSidecar(kUrl, kHost, kScheme, {}, &refused);
  ASSERT_TRUE(read.has_value());
  EXPECT_FALSE(refused);
  auto block =
      ParseHeadersSidecarBlock(PageSpeedCache::HeadersSidecarPayload(*read));
  ASSERT_TRUE(block.has_value());
  ASSERT_TRUE(block->policy_stamp.has_value());
  EXPECT_EQ(*block->policy_stamp, 42u);
  ASSERT_EQ(block->fields.size(), 4u);
  EXPECT_EQ(block->fields[0].name, "cache-CONTROL");
  EXPECT_EQ(block->fields[1].value, "");
  EXPECT_EQ(block->fields[2].name, "EXPIRES");
  EXPECT_EQ(block->fields[3].value, "\xe9t\xe9 \x80");
}

// ---- Refused, not just absent ----

class CapturingHandler : public MessageHandler {
 public:
  void Message(MessageType type, const char* format, ...) override {
    va_list args;
    va_start(args, format);
    MessageV(type, format, args);
    va_end(args);
  }
  std::vector<std::string> warnings;

 protected:
  void MessageV(MessageType type, const char* format, va_list args) override {
    if (type == MessageType::kWarning) {
      warnings.push_back(FormatMessage(format, args));
    }
  }
};

TEST_F(HeadersSidecarStoreTest, ARefusedBlockIsToldApartFromAnAbsentOne) {
  CapturingHandler handler;
  cache_->set_handler(&handler);

  // Absent: not refused, nothing logged.
  bool refused = true;
  EXPECT_FALSE(cache_->ReadHeadersSidecar(kUrl, kHost, kScheme, {}, &refused)
                   .has_value());
  EXPECT_FALSE(refused);
  // A block the writer stored: not refused.
  const std::vector<HeaderField> good = {{"Referrer-Policy", "no-referrer"}};
  ASSERT_TRUE(
      cache_->WriteHeadersSidecar(kUrl, kHost, kScheme, good).has_value());
  refused = true;
  EXPECT_TRUE(cache_->ReadHeadersSidecar(kUrl, kHost, kScheme, {}, &refused)
                  .has_value());
  EXPECT_FALSE(refused);
  // A block that does not parse: absent, not refused.
  ASSERT_NO_FATAL_FAILURE(PlantRaw(*cache_, "not a sidecar payload"));
  refused = true;
  EXPECT_FALSE(cache_->ReadHeadersSidecar(kUrl, kHost, kScheme, {}, &refused)
                   .has_value());
  EXPECT_FALSE(refused);
  EXPECT_TRUE(handler.warnings.empty());

  // A block that parses but holds a line the writer never stores: refused,
  // through either read, and logged once with the URL.
  ASSERT_NO_FATAL_FAILURE(PlantRaw(
      *cache_, CraftBlock(1, {{"Referrer-Policy", "a"}, {"Set-Cookie", "b"}})));
  refused = false;
  auto read = cache_->ReadHeadersSidecar(kUrl, kHost, kScheme, {}, &refused);
  EXPECT_FALSE(read.has_value());
  EXPECT_EQ(read.error(), cyclone::CacheError::NotFound);
  EXPECT_TRUE(refused);
  refused = false;
  EXPECT_FALSE(
      cache_
          ->ReadHeadersSidecarByKey(
              PageSpeedCache::ComposeKeyPreNormalized(kUrl, kHost, kScheme),
              &refused)
          .has_value());
  EXPECT_TRUE(refused);
  ASSERT_EQ(handler.warnings.size(), 1u);
  EXPECT_NE(handler.warnings[0].find(kUrl), std::string::npos)
      << handler.warnings[0];
  // Rate-limited: more refusals within the minute log nothing more.
  for (int i = 0; i < 5; ++i) {
    (void)cache_->ReadHeadersSidecar(kUrl, kHost, kScheme);
  }
  EXPECT_EQ(handler.warnings.size(), 1u);
  cache_->set_handler(nullptr);
}

}  // namespace
}  // namespace pagespeed
