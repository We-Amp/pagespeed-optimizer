// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Hermetic scenario tests for Web Bot Auth with more than one configured key
// directory: which key a keyid resolves to, and when a verified-bot map entry
// names the key that verified. Every case runs the whole path a request
// takes (warmed store -> MultiHostWarmedKeyDirectoryProvider ->
// VerifyAndClassify) with real Ed25519 signatures. No network, no server
// runtime.

#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "absl/strings/escaping.h"
#include "absl/strings/str_cat.h"
#include "ed25519.h"  // NOLINT(build/include_subdir)
#include "gtest/gtest.h"
#include "src/crypto/webbotauth/base64.h"
#include "src/crypto/webbotauth/classifier.h"
#include "src/crypto/webbotauth/header_parser.h"
#include "src/crypto/webbotauth/jwks.h"
#include "src/crypto/webbotauth/key_directory.h"
#include "src/crypto/webbotauth/sfv.h"
#include "src/crypto/webbotauth/signature_base.h"
#include "src/crypto/webbotauth/verifier.h"

namespace pagespeed {
namespace webbotauth {
namespace {

const char kHostA[] = "a.example";
const char kHostB[] = "b.example";
const char kSharedKid[] = "shared-kid";
const char kAuthority[] = "example.com";
const int64_t kNow = 1700000000;

// The registry is told how many key sources are configured.
void SetKeySourceCount(VerifiedBotRegistry* registry, size_t n) {
  registry->set_key_source_count(n);
}

struct Keypair {
  unsigned char pub[32];
  unsigned char priv[64];
  std::string raw;         // the 32 public-key bytes
  std::string x;           // base64url, unpadded
  std::string thumbprint;  // RFC 7638
};

Keypair MintKeypair(int salt) {
  Keypair k;
  unsigned char seed[32];
  for (int i = 0; i < 32; ++i) {
    seed[i] = static_cast<unsigned char>(i + 1 + salt);
  }
  ed25519_create_keypair(k.pub, k.priv, seed);
  k.raw.assign(reinterpret_cast<const char*>(k.pub), 32);
  k.x = Base64UrlEncodeUnpadded(k.raw);
  k.thumbprint = Ed25519JwkThumbprint(k.x);
  return k;
}

// A one-key JWKS; an empty kid leaves the member out.
std::string Jwks(const Keypair& key, std::string_view kid) {
  return absl::StrCat("{\"keys\":[{\"kty\":\"OKP\",\"crv\":\"Ed25519\",",
                      kid.empty() ? "" : absl::StrCat("\"kid\":\"", kid, "\","),
                      "\"x\":\"", key.x, "\"}]}");
}

std::string AgentValue(std::string_view host) {
  return absl::StrCat("\"https://", host,
                      "/.well-known/http-message-signatures-directory\"");
}

// A signed request and the storage its views point into.
struct SignedRequest {
  std::string signature_input;
  std::string signature;
  std::string agent;
  RequestView view;
};

// Sign GET https://example.com/ with `key` under `keyid`. With a non-empty
// `agent_host` the request carries (and covers) a Signature-Agent field that
// names that host. As in the server binding, directory_host stays empty.
void Sign(const Keypair& key, std::string_view keyid,
          std::string_view agent_host, SignedRequest* out) {
  SfvInnerList list;
  BaseRequestView brv;
  brv.method = "GET";
  brv.authority = kAuthority;
  brv.path = "/";
  if (agent_host.empty()) {
    list.components = {"@method", "@authority", "@path"};
  } else {
    list.components = {"@authority", "signature-agent"};
    out->agent = AgentValue(agent_host);
    brv.fields.push_back({"signature-agent", out->agent});
    out->view.fields.push_back({"Signature-Agent", out->agent});
  }
  SfvParam created;
  created.name = "created";
  created.type = SfvParam::kInteger;
  created.int_value = kNow;
  SfvParam keyid_p;
  keyid_p.name = "keyid";
  keyid_p.type = SfvParam::kString;
  keyid_p.str_value = std::string(keyid);
  SfvParam alg;
  alg.name = "alg";
  alg.type = SfvParam::kString;
  alg.str_value = "ed25519";
  SfvParam tag;
  tag.name = "tag";
  tag.type = SfvParam::kString;
  tag.str_value = std::string(kWebBotAuthTag);
  list.params = {created, keyid_p, alg, tag};

  const std::string params = SerializeSignatureParams(list);
  std::string base;
  ASSERT_TRUE(BuildSignatureBase(brv, list.components, params, &base));
  unsigned char sig[64];
  ed25519_sign(sig, reinterpret_cast<const unsigned char*>(base.data()),
               base.size(), key.pub, key.priv);
  out->signature_input = absl::StrCat("sig1=", params);
  out->signature = absl::StrCat("sig1=:",
                                absl::Base64Escape(std::string_view(
                                    reinterpret_cast<const char*>(sig), 64)),
                                ":");
  out->view.method = "GET";
  out->view.authority = kAuthority;
  out->view.path = "/";
  out->view.signature_input = out->signature_input;
  out->view.signature = out->signature;
}

class KeySourceTest : public ::testing::Test {
 protected:
  void SetUp() override {
    bot_ = MintKeypair(0);
    other_ = MintKeypair(100);
  }

  VerifyResult Verify(const Keypair& key, std::string_view keyid,
                      std::string_view agent_host,
                      const std::vector<std::string>& hosts,
                      const VerifiedBotRegistry& registry) {
    SignedRequest req;
    Sign(key, keyid, agent_host, &req);
    MultiHostWarmedKeyDirectoryProvider provider(&store_, "wba", hosts);
    return VerifyAndClassify(req.view, &provider, registry, kNow);
  }

  // Both orders the two directories can be configured in.
  static std::vector<std::vector<std::string>> BothOrders() {
    return {{kHostA, kHostB}, {kHostB, kHostA}};
  }

  WarmedKeyStore store_;
  Keypair bot_;    // the key the operator's map entry is about
  Keypair other_;  // another directory's key
};

// Two configured directories publish different keys under one kid, and the
// map has an unqualified entry for that kid. In either configuration order
// the entry is applied to neither key: without a Signature-Agent the keyid
// is ambiguous, and with one that selects a directory the request is a
// signed agent.
TEST_F(KeySourceTest, UnqualifiedEntryIsNotAppliedWithTwoDirectories) {
  WarmKeyDirectoryCache(&store_, "wba", kHostA, Jwks(other_, kSharedKid), kNow,
                        3600);
  WarmKeyDirectoryCache(&store_, "wba", kHostB, Jwks(bot_, kSharedKid), kNow,
                        3600);
  VerifiedBotRegistry registry;
  registry.Register(kSharedKid, "ExampleBot");
  SetKeySourceCount(&registry, 2);

  for (const std::vector<std::string>& hosts : BothOrders()) {
    SCOPED_TRACE(absl::StrCat("first directory: ", hosts[0]));
    for (const Keypair* key : {&other_, &bot_}) {
      VerifyResult r = Verify(*key, kSharedKid, "", hosts, registry);
      EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
      EXPECT_EQ("ambiguous-keyid", r.reason);
      EXPECT_TRUE(r.bot_name.empty());
    }
    VerifyResult from_a = Verify(other_, kSharedKid, kHostA, hosts, registry);
    EXPECT_EQ(Verdict::kSignedAgent, from_a.verdict)
        << "reason=" << from_a.reason;
    EXPECT_TRUE(from_a.bot_name.empty());
    VerifyResult from_b = Verify(bot_, kSharedKid, kHostB, hosts, registry);
    EXPECT_EQ(Verdict::kSignedAgent, from_b.verdict)
        << "reason=" << from_b.reason;
    EXPECT_TRUE(from_b.bot_name.empty());
  }
}

// One configured directory's entry for the kid has expired and another
// configured directory publishes the kid. A request verifies with that
// directory's key as a signed agent; the unqualified entry is not applied.
TEST_F(KeySourceTest, UnqualifiedEntryIsNotAppliedAfterADirectoryEntryExpired) {
  WarmKeyDirectoryCache(&store_, "wba", kHostA, Jwks(other_, kSharedKid), kNow,
                        3600);
  store_.Put(WarmedKeyStore::StoreKey("wba", kHostB, kSharedKid), bot_.raw,
             kNow - 1);  // expired
  VerifiedBotRegistry registry;
  registry.Register(kSharedKid, "ExampleBot");
  SetKeySourceCount(&registry, 2);

  for (const std::vector<std::string>& hosts : BothOrders()) {
    SCOPED_TRACE(absl::StrCat("first directory: ", hosts[0]));
    VerifyResult r = Verify(other_, kSharedKid, "", hosts, registry);
    EXPECT_EQ(Verdict::kSignedAgent, r.verdict) << "reason=" << r.reason;
    EXPECT_TRUE(r.bot_name.empty());
    // The expired key no longer verifies.
    VerifyResult expired = Verify(bot_, kSharedKid, "", hosts, registry);
    EXPECT_EQ(Verdict::kUnknown, expired.verdict)
        << "reason=" << expired.reason;
  }
}

// One key published by two configured directories under the same kid is not
// ambiguous: it verifies. An entry that names it by kid still needs a source
// or the thumbprint, since two directories are configured.
TEST_F(KeySourceTest, SameKeyInTwoDirectoriesVerifies) {
  WarmKeyDirectoryCache(&store_, "wba", kHostA, Jwks(bot_, kSharedKid), kNow,
                        3600);
  WarmKeyDirectoryCache(&store_, "wba", kHostB, Jwks(bot_, kSharedKid), kNow,
                        3600);
  VerifiedBotRegistry registry;
  registry.Register(kSharedKid, "ExampleBot");
  SetKeySourceCount(&registry, 2);

  for (const std::vector<std::string>& hosts : BothOrders()) {
    SCOPED_TRACE(absl::StrCat("first directory: ", hosts[0]));
    VerifyResult r = Verify(bot_, kSharedKid, "", hosts, registry);
    EXPECT_EQ(Verdict::kSignedAgent, r.verdict) << "reason=" << r.reason;
    EXPECT_TRUE(r.bot_name.empty());
  }
}

// An entry keyed by the key's RFC 7638 thumbprint names that key with any
// number of directories, in either order, wherever the key is published and
// whether the directory gives it a kid or not.
TEST_F(KeySourceTest, ThumbprintEntryNamesItsKeyWithSeveralDirectories) {
  WarmKeyDirectoryCache(&store_, "wba", kHostA, Jwks(other_, kSharedKid), kNow,
                        3600);
  WarmKeyDirectoryCache(&store_, "wba", kHostB, Jwks(bot_, ""), kNow, 3600);
  VerifiedBotRegistry registry;
  registry.Register(bot_.thumbprint, "ExampleBot");
  SetKeySourceCount(&registry, 2);

  for (const std::vector<std::string>& hosts : BothOrders()) {
    SCOPED_TRACE(absl::StrCat("first directory: ", hosts[0]));
    for (std::string_view agent :
         {std::string_view(), std::string_view(kHostB)}) {
      VerifyResult r = Verify(bot_, bot_.thumbprint, agent, hosts, registry);
      EXPECT_EQ(Verdict::kVerifiedBot, r.verdict) << "reason=" << r.reason;
      EXPECT_EQ("ExampleBot", r.bot_name);
    }
    // The other directory's key is a signed agent under its own identifiers.
    VerifyResult by_kid = Verify(other_, kSharedKid, "", hosts, registry);
    EXPECT_EQ(Verdict::kSignedAgent, by_kid.verdict)
        << "reason=" << by_kid.reason;
    VerifyResult by_tp = Verify(other_, other_.thumbprint, "", hosts, registry);
    EXPECT_EQ(Verdict::kSignedAgent, by_tp.verdict)
        << "reason=" << by_tp.reason;
    // A keyid in thumbprint form matches only its own key.
    VerifyResult mismatched =
        Verify(other_, bot_.thumbprint, "", hosts, registry);
    EXPECT_EQ(Verdict::kUnknown, mismatched.verdict)
        << "reason=" << mismatched.reason;
  }
}

// With one configured directory an entry that names a key by kid keeps
// working as before.
TEST_F(KeySourceTest, SingleDirectoryKeepsKidEntries) {
  WarmKeyDirectoryCache(&store_, "wba", kHostA, Jwks(bot_, kSharedKid), kNow,
                        3600);
  VerifiedBotRegistry registry;
  registry.Register(kSharedKid, "ExampleBot");
  SetKeySourceCount(&registry, 1);
  const std::vector<std::string> hosts = {kHostA};

  for (std::string_view agent : {std::string_view(), std::string_view(kHostA),
                                 std::string_view("elsewhere.example")}) {
    VerifyResult r = Verify(bot_, kSharedKid, agent, hosts, registry);
    EXPECT_EQ(Verdict::kVerifiedBot, r.verdict) << "reason=" << r.reason;
    EXPECT_EQ("ExampleBot", r.bot_name);
  }
}

// A Signature-Agent host only ever selects among the configured directories.
TEST_F(KeySourceTest, SignatureAgentSelectsOnlyAmongConfiguredDirectories) {
  WarmKeyDirectoryCache(&store_, "wba", kHostA, Jwks(other_, kSharedKid), kNow,
                        3600);
  WarmKeyDirectoryCache(&store_, "wba", kHostB, Jwks(bot_, kSharedKid), kNow,
                        3600);
  WarmKeyDirectoryCache(&store_, "wba", kHostB, Jwks(bot_, "only-in-b"), kNow,
                        3600);
  // Keys that are in the store under a host the operator did not configure.
  WarmKeyDirectoryCache(&store_, "wba", "c.example", Jwks(other_, "only-in-c"),
                        kNow, 3600);
  VerifiedBotRegistry registry;
  SetKeySourceCount(&registry, 2);

  for (const std::vector<std::string>& hosts : BothOrders()) {
    SCOPED_TRACE(absl::StrCat("first directory: ", hosts[0]));
    // It selects the directory whose key the shared kid resolves to...
    EXPECT_EQ(Verdict::kSignedAgent,
              Verify(other_, kSharedKid, kHostA, hosts, registry).verdict);
    EXPECT_EQ(Verdict::kSignedAgent,
              Verify(bot_, kSharedKid, kHostB, hosts, registry).verdict);
    // ... (the host is matched without regard to case) ...
    EXPECT_EQ(Verdict::kSignedAgent,
              Verify(bot_, kSharedKid, "B.Example", hosts, registry).verdict);
    // ... so a key from the other directory does not verify under it.
    VerifyResult wrong = Verify(bot_, kSharedKid, kHostA, hosts, registry);
    EXPECT_EQ(Verdict::kUnknown, wrong.verdict);
    EXPECT_EQ("signature-verify-failed", wrong.reason);
    // The selected directory is the only one read.
    VerifyResult absent = Verify(bot_, "only-in-b", kHostA, hosts, registry);
    EXPECT_EQ(Verdict::kUnknown, absent.verdict);
    EXPECT_EQ("key-not-found", absent.reason);
    // A host that is not configured selects nothing and is never read: the
    // lookup is the same as without the field.
    VerifyResult unconfigured =
        Verify(other_, "only-in-c", "c.example", hosts, registry);
    EXPECT_EQ(Verdict::kUnknown, unconfigured.verdict);
    EXPECT_EQ("key-not-found", unconfigured.reason);
    EXPECT_EQ(Verdict::kSignedAgent,
              Verify(bot_, "only-in-b", "c.example", hosts, registry).verdict);
    VerifyResult still_ambiguous =
        Verify(bot_, kSharedKid, "c.example", hosts, registry);
    EXPECT_EQ(Verdict::kUnknown, still_ambiguous.verdict);
    EXPECT_EQ("ambiguous-keyid", still_ambiguous.reason);
  }
}

// Two key-directory URLs on ONE host are read into that host's one store
// namespace: for a kid that both publish, the store holds whichever was read
// last. The host name does not say which directory a key came from, so
// neither an entry that names the kid nor one qualified with the host names
// a key, whichever directory was read last. An entry keyed by the key's
// thumbprint still does.
TEST_F(KeySourceTest, TwoDirectoriesOnOneHostNeedTheThumbprint) {
  KeySources sources;
  sources.names = {kHostA};
  sources.shared_names = {kHostA};
  VerifiedBotRegistry registry;
  VerifiedBotsMapDiagnostics diagnostics;
  ParseVerifiedBotsMap(
      absl::StrCat(kSharedKid, "=ExampleBot,pinned-kid@", kHostA, "=PinnedBot,",
                   bot_.thumbprint, "=ThumbBot"),
      sources, &registry, &diagnostics);
  EXPECT_EQ(std::vector<std::string>{kSharedKid}, diagnostics.needs_source);
  EXPECT_EQ(std::vector<std::string>{absl::StrCat("pinned-kid@", kHostA)},
            diagnostics.shared_source);

  const std::vector<std::string> hosts = {kHostA};
  for (const Keypair* read_last : {&other_, &bot_}) {
    SCOPED_TRACE(read_last == &bot_ ? "bot's directory read last"
                                    : "other directory read last");
    store_ = WarmedKeyStore();
    const Keypair* read_first = read_last == &bot_ ? &other_ : &bot_;
    for (const Keypair* key : {read_first, read_last}) {
      WarmKeyDirectoryCache(&store_, "wba", kHostA, Jwks(*key, kSharedKid),
                            kNow, 3600);
      WarmKeyDirectoryCache(&store_, "wba", kHostA, Jwks(*key, "pinned-kid"),
                            kNow, 3600);
    }
    // The key that is in the store verifies, as a signed agent.
    for (const char* kid : {kSharedKid, "pinned-kid"}) {
      for (std::string_view agent :
           {std::string_view(), std::string_view(kHostA)}) {
        VerifyResult r = Verify(*read_last, kid, agent, hosts, registry);
        EXPECT_EQ(Verdict::kSignedAgent, r.verdict)
            << kid << " reason=" << r.reason;
        EXPECT_TRUE(r.bot_name.empty()) << kid;
      }
    }
    // The thumbprint entry names the bot's key in both cases (each key is
    // also stored under its thumbprint).
    VerifyResult by_thumbprint =
        Verify(bot_, bot_.thumbprint, "", hosts, registry);
    EXPECT_EQ(Verdict::kVerifiedBot, by_thumbprint.verdict)
        << "reason=" << by_thumbprint.reason;
    EXPECT_EQ("ThumbBot", by_thumbprint.bot_name);
  }
}

}  // namespace
}  // namespace webbotauth
}  // namespace pagespeed
