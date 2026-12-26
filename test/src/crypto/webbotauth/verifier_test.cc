// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Ported from mod_pagespeed
// test/pagespeed/kernel/webbotauth/verifier_test.cc @ 8e15a19ce (2026-07-02).
// Keep logic in sync manually; the RFC 9421/8941 core is standards-frozen.
// The 1.15 CacheEntryCodecTest is not ported (the CacheInterface TTL codec is
// not ported to 2.0; see src/crypto/webbotauth/key_directory.h).
//
// Hermetic, offline unit test for the Web-Bot-Auth (RFC 9421) verifier core.
// Mints its own Ed25519 keypair with @ed25519 (ed25519_create_keypair /
// ed25519_sign), builds a canonical signature base with the SAME serializer
// the library uses, and injects a FAKE key-directory provider -- so it touches
// NO network and NO server runtime.

#include "src/crypto/webbotauth/verifier.h"

#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "absl/strings/str_cat.h"
#include "absl/strings/str_replace.h"
#include "ed25519.h"  // NOLINT(build/include_subdir)
#include "gtest/gtest.h"
#include "src/crypto/webbotauth/base64.h"
#include "src/crypto/webbotauth/classifier.h"
#include "src/crypto/webbotauth/header_parser.h"
#include "src/crypto/webbotauth/jwks.h"
#include "src/crypto/webbotauth/key_directory.h"
#include "src/crypto/webbotauth/signature_base.h"
#include "src/crypto/webbotauth/static_key_directory.h"

namespace pagespeed {
namespace webbotauth {
namespace {

const char kTestKeyId[] = "test-key-1";
const char kTestHost[] = "directory.example";  // operator-mapped dir host
const char kAuthority[] = "example.com";

// Encode raw bytes as standard base64 (with padding), for building a Signature
// header value. Implemented locally so the test does not depend on the library
// encoder (the library only provides a decoder).
std::string Base64Encode(std::string_view in) {
  static const char kAlphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  size_t i = 0;
  while (i + 3 <= in.size()) {
    unsigned v = (static_cast<unsigned char>(in[i]) << 16) |
                 (static_cast<unsigned char>(in[i + 1]) << 8) |
                 static_cast<unsigned char>(in[i + 2]);
    out.push_back(kAlphabet[(v >> 18) & 0x3F]);
    out.push_back(kAlphabet[(v >> 12) & 0x3F]);
    out.push_back(kAlphabet[(v >> 6) & 0x3F]);
    out.push_back(kAlphabet[v & 0x3F]);
    i += 3;
  }
  size_t rem = in.size() - i;
  if (rem == 1) {
    unsigned v = static_cast<unsigned char>(in[i]) << 16;
    out.push_back(kAlphabet[(v >> 18) & 0x3F]);
    out.push_back(kAlphabet[(v >> 12) & 0x3F]);
    out.push_back('=');
    out.push_back('=');
  } else if (rem == 2) {
    unsigned v = (static_cast<unsigned char>(in[i]) << 16) |
                 (static_cast<unsigned char>(in[i + 1]) << 8);
    out.push_back(kAlphabet[(v >> 18) & 0x3F]);
    out.push_back(kAlphabet[(v >> 12) & 0x3F]);
    out.push_back(kAlphabet[(v >> 6) & 0x3F]);
    out.push_back('=');
  }
  return out;
}

std::string Base64UrlEncodeNoPad(std::string_view in) {
  std::string std_b64 = Base64Encode(in);
  std::string out;
  for (char c : std_b64) {
    if (c == '+')
      out.push_back('-');
    else if (c == '/')
      out.push_back('_');
    else if (c == '=')
      continue;  // strip padding
    else
      out.push_back(c);
  }
  return out;
}

// A fake key-directory provider that records the (host, keyid) it was asked
// for and returns the test key only for the matching host. Any other host
// yields kError, modeling an off-allowlist / SSRF-refused lookup WITHOUT a
// network.
class FakeKeyDirectoryProvider : public KeyDirectoryProvider {
 public:
  FakeKeyDirectoryProvider(std::string_view host, std::string_view keyid,
                           std::string_view raw_key_32)
      : host_(host), keyid_(keyid), raw_key_(raw_key_32) {}

  KeyLookupResult GetKey(std::string_view host, std::string_view keyid,
                         int64_t /*now*/) override {
    ++call_count_;
    last_host_ = std::string(host);
    last_keyid_ = std::string(keyid);
    if (host_ != host) {
      // Off-allowlist host: refuse, return no key material.
      return KeyLookupResult::Error();
    }
    if (keyid_ != keyid) {
      return KeyLookupResult::NotFound();
    }
    return KeyLookupResult::Found(raw_key_);
  }

  int call_count() const { return call_count_; }
  const std::string& last_host() const { return last_host_; }

 private:
  std::string host_;
  std::string keyid_;
  std::string raw_key_;
  int call_count_ = 0;
  std::string last_host_;
  std::string last_keyid_;
};

// Test fixture: mints a keypair once.
class VerifierTest : public ::testing::Test {
 protected:
  void SetUp() override {
    unsigned char seed[32] = {0};
    // A non-zero, deterministic seed.
    for (int i = 0; i < 32; ++i) seed[i] = static_cast<unsigned char>(i + 1);
    ed25519_create_keypair(public_key_, private_key_, seed);
    pub_.assign(reinterpret_cast<const char*>(public_key_), 32);
    now_ = 1700000000;  // fixed wall clock for the test
  }

  // Common signature params: created (optional), keyid, alg, tag (optional).
  static void AppendParams(SfvInnerList* list, int64_t created,
                           bool with_created, std::string_view tag) {
    if (with_created) {
      SfvParam created_p;
      created_p.name = "created";
      created_p.type = SfvParam::kInteger;
      created_p.int_value = created;
      list->params.push_back(created_p);
    }
    SfvParam keyid_p;
    keyid_p.name = "keyid";
    keyid_p.type = SfvParam::kString;
    keyid_p.str_value = kTestKeyId;
    list->params.push_back(keyid_p);
    SfvParam alg_p;
    alg_p.name = "alg";
    alg_p.type = SfvParam::kString;
    alg_p.str_value = "ed25519";
    list->params.push_back(alg_p);
    if (!tag.empty()) {
      SfvParam tag_p;
      tag_p.name = "tag";
      tag_p.type = SfvParam::kString;
      tag_p.str_value = std::string(tag);
      list->params.push_back(tag_p);
    }
  }

  // Sign `base` and fill the request's signature headers under `label`.
  void SignInto(std::string_view base, std::string_view label,
                std::string_view params, RequestView* req,
                std::string* sig_input_storage, std::string* sig_storage) {
    unsigned char sig[64];
    ed25519_sign(sig, reinterpret_cast<const unsigned char*>(base.data()),
                 base.size(), public_key_, private_key_);
    std::string sig_bytes(reinterpret_cast<const char*>(sig), 64);
    *sig_input_storage = absl::StrCat(label, "=", params);
    *sig_storage = absl::StrCat(label, "=:", Base64Encode(sig_bytes), ":");
    req->signature_input = *sig_input_storage;
    req->signature = *sig_storage;
  }

  // Build a well-formed web-bot-auth-tagged signed request over
  // (@method @authority @path). `created` is the signature timestamp; pass
  // now_ for fresh. `tag` defaults to the required web-bot-auth tag; pass ""
  // to omit it or another value for non-web-bot-auth material.
  void BuildSignedRequest(int64_t created, RequestView* req,
                          std::string* sig_input_storage,
                          std::string* sig_storage,
                          std::string_view tag = kWebBotAuthTag) {
    // Build the @signature-params serialization that BOTH the header and the
    // signature base must agree on, using the library serializer.
    SfvInnerList list;
    list.components = {"@method", "@authority", "@path"};
    AppendParams(&list, created, /*with_created=*/true, tag);

    std::string params = SerializeSignatureParams(list);

    // Signature base.
    BaseRequestView brv;
    brv.method = "GET";
    brv.authority = kAuthority;
    brv.path = "/";
    std::string base;
    ASSERT_TRUE(BuildSignatureBase(brv, list.components, params, &base));

    req->method = "GET";
    req->authority = kAuthority;
    req->path = "/";
    req->user_agent = "Mozilla/5.0";
    req->directory_host = kTestHost;
    SignInto(base, "sig1", params, req, sig_input_storage, sig_storage);
  }

  // Build a signed request whose @signature-params carries NEITHER created NOR
  // expires (only keyid + alg). Such a signature has no bounded lifetime. The
  // crypto is genuinely valid over the no-timestamp params, so only the
  // freshness gate can keep it from being trusted.
  void BuildSignedRequestNoTimestamps(RequestView* req,
                                      std::string* sig_input_storage,
                                      std::string* sig_storage) {
    SfvInnerList list;
    list.components = {"@method", "@authority", "@path"};
    AppendParams(&list, 0, /*with_created=*/false, kWebBotAuthTag);

    std::string params = SerializeSignatureParams(list);
    BaseRequestView brv;
    brv.method = "GET";
    brv.authority = kAuthority;
    brv.path = "/";
    std::string base;
    ASSERT_TRUE(BuildSignatureBase(brv, list.components, params, &base));
    req->method = "GET";
    req->authority = kAuthority;
    req->path = "/";
    req->user_agent = "Mozilla/5.0";
    req->directory_host = kTestHost;
    SignInto(base, "sig1", params, req, sig_input_storage, sig_storage);
  }

  // Build a scanner-probe-shaped signed request: covered components
  // ("@authority" "signature-agent"), params created/expires/keyid/alg/
  // nonce/tag="web-bot-auth", plus the Signature-Agent request field carrying
  // an sf-string key-directory URL — the exact shape
  // agent-readability-scanner's signedAgentVerification probe sends.
  void BuildScannerShapedRequest(int64_t now, RequestView* req,
                                 std::string* sig_input_storage,
                                 std::string* sig_storage) {
    SfvInnerList list;
    list.components = {"@authority", "signature-agent"};
    SfvParam created_p;
    created_p.name = "created";
    created_p.type = SfvParam::kInteger;
    created_p.int_value = now;
    list.params.push_back(created_p);
    SfvParam expires_p;
    expires_p.name = "expires";
    expires_p.type = SfvParam::kInteger;
    expires_p.int_value = now + 300;
    list.params.push_back(expires_p);
    SfvParam keyid_p;
    keyid_p.name = "keyid";
    keyid_p.type = SfvParam::kString;
    keyid_p.str_value = kTestKeyId;
    list.params.push_back(keyid_p);
    SfvParam alg_p;
    alg_p.name = "alg";
    alg_p.type = SfvParam::kString;
    alg_p.str_value = "ed25519";
    list.params.push_back(alg_p);
    SfvParam nonce_p;
    nonce_p.name = "nonce";
    nonce_p.type = SfvParam::kString;
    nonce_p.str_value = "abc123nonce";
    list.params.push_back(nonce_p);
    SfvParam tag_p;
    tag_p.name = "tag";
    tag_p.type = SfvParam::kString;
    tag_p.str_value = std::string(kWebBotAuthTag);
    list.params.push_back(tag_p);

    std::string params = SerializeSignatureParams(list);

    BaseRequestView brv;
    brv.authority = kAuthority;
    brv.fields.push_back({"signature-agent", kSignatureAgentValue});
    std::string base;
    ASSERT_TRUE(BuildSignatureBase(brv, list.components, params, &base));

    req->method = "GET";
    req->authority = kAuthority;
    req->path = "/";
    req->user_agent = "RenderPeek-SignedAgentProbe/1.0";
    req->directory_host = kTestHost;
    req->fields.push_back({"Signature-Agent", kSignatureAgentValue});
    SignInto(base, "sig1", params, req, sig_input_storage, sig_storage);
  }

  // The Signature-Agent field value as sent on the wire: an sf-string, i.e.
  // INCLUDING the quotes (the signature base covers the raw serialization).
  static constexpr std::string_view kSignatureAgentValue =
      "\"https://directory.example/.well-known/"
      "http-message-signatures-directory\"";

  // Typed-param factories for ad-hoc signature profiles.
  static SfvParam IntParam(std::string_view name, int64_t v) {
    SfvParam p;
    p.name = std::string(name);
    p.type = SfvParam::kInteger;
    p.int_value = v;
    return p;
  }
  static SfvParam StrParam(std::string_view name, std::string_view v) {
    SfvParam p;
    p.name = std::string(name);
    p.type = SfvParam::kString;
    p.str_value = std::string(v);
    return p;
  }

  // Sign an arbitrary components+params profile over the fixture request
  // (GET example.com /). Uses any fields already present on *req for base
  // construction, so callers can cover field components.
  void BuildCustomSignedRequest(const std::vector<std::string>& components,
                                const std::vector<SfvParam>& params,
                                RequestView* req,
                                std::string* sig_input_storage,
                                std::string* sig_storage) {
    SfvInnerList list;
    list.components = components;
    list.params = params;
    std::string p = SerializeSignatureParams(list);
    BaseRequestView brv;
    brv.method = "GET";
    brv.authority = kAuthority;
    brv.path = "/";
    brv.fields = req->fields;
    std::string base;
    ASSERT_TRUE(BuildSignatureBase(brv, components, p, &base));
    req->method = "GET";
    req->authority = kAuthority;
    req->path = "/";
    req->directory_host = kTestHost;
    SignInto(base, "sig1", p, req, sig_input_storage, sig_storage);
  }

  unsigned char public_key_[32];
  unsigned char private_key_[64];
  std::string pub_;
  int64_t now_;
};

// (a) Valid signed request, key from fake dir -> signed-agent.
TEST_F(VerifierTest, ValidSignedRequestIsSignedAgent) {
  RequestView req;
  std::string si, s;
  BuildSignedRequest(now_, &req, &si, &s);

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;  // empty: not a verified bot

  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kSignedAgent, r.verdict) << "reason=" << r.reason;
  EXPECT_EQ(kTestKeyId, r.keyid);
}

// (a') Same request but keyid registered in the operator map -> verified-bot.
TEST_F(VerifierTest, RegisteredKeyIdIsVerifiedBot) {
  RequestView req;
  std::string si, s;
  BuildSignedRequest(now_, &req, &si, &s);

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  registry.Register(kTestKeyId, "ExampleBot");

  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kVerifiedBot, r.verdict) << "reason=" << r.reason;
  EXPECT_EQ("ExampleBot", r.bot_name);
}

// (b) Spoofed UA, NO signature headers -> NOT a trusted tier (human here).
TEST_F(VerifierTest, SpoofedUaNoSignatureEarnsNoTrust) {
  RequestView req;
  req.method = "GET";
  req.authority = kAuthority;
  req.path = "/";
  req.user_agent = "GPTBot/1.0";  // spoofed bot UA
  req.signature_input = "";
  req.signature = "";
  req.directory_host = kTestHost;

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  registry.Register(kTestKeyId, "ExampleBot");  // even if registered...

  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  // A spoofed UA with no signature gains no trust.
  EXPECT_NE(Verdict::kSignedAgent, r.verdict);
  EXPECT_NE(Verdict::kVerifiedBot, r.verdict);
  EXPECT_EQ(Verdict::kHuman, r.verdict) << "reason=" << r.reason;
  // The provider must not have been consulted.
  EXPECT_EQ(0, provider.call_count());
}

// (b') Spoofed UA WITH a present-but-garbage Signature-Input -> strict unknown.
TEST_F(VerifierTest, SpoofedUaGarbageSignatureIsUnknown) {
  RequestView req;
  req.method = "GET";
  req.authority = kAuthority;
  req.path = "/";
  req.user_agent = "GPTBot/1.0";
  req.signature_input = "this is not a valid structured field !!!";
  req.signature = "sig1=:AAAA:";
  req.directory_host = kTestHost;

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;

  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
}

// (c) Tampered signature (flip one byte) -> unknown.
TEST_F(VerifierTest, TamperedSignatureIsUnknown) {
  RequestView req;
  std::string si, s;
  BuildSignedRequest(now_, &req, &si, &s);

  // Decode the signature, flip a byte, re-encode.
  // s looks like  sig1=:BASE64:
  size_t colon1 = s.find(':');
  size_t colon2 = s.rfind(':');
  ASSERT_NE(colon1, std::string::npos);
  ASSERT_NE(colon2, colon1);
  std::string b64 = s.substr(colon1 + 1, colon2 - colon1 - 1);
  std::string raw;
  ASSERT_TRUE(Base64Decode(b64, &raw));
  ASSERT_EQ(64u, raw.size());
  raw[10] = static_cast<char>(raw[10] ^ 0x01);  // flip 1 bit
  std::string tampered = absl::StrCat("sig1=:", Base64Encode(raw), ":");
  req.signature = tampered;

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;

  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
}

// (d) Off-allowlist directory host -> unknown, and no key returned.
TEST_F(VerifierTest, OffAllowlistHostIsUnknownNoKey) {
  RequestView req;
  std::string si, s;
  BuildSignedRequest(now_, &req, &si, &s);
  // Point the operator-mapped directory host at a host the provider refuses.
  req.directory_host = "evil.example";  // not the fake provider's host

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;

  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
  // The provider was asked, but refused (off-allowlist) and returned no key.
  EXPECT_EQ(1, provider.call_count());
  EXPECT_EQ("evil.example", provider.last_host());
}

// --- Robustness cases (cheap, high value) ---

// Unsupported covered component (@query) -> unknown.
TEST_F(VerifierTest, UnsupportedComponentIsUnknown) {
  RequestView req;
  req.method = "GET";
  req.authority = kAuthority;
  req.path = "/";
  req.directory_host = kTestHost;
  // RequestView fields are non-owning string_views, so back the header value
  // with storage that outlives the VerifyAndClassify call (assigning a StrCat
  // temporary directly would leave signature_input dangling).
  std::string sig_input =
      absl::StrCat("sig1=(\"@method\" \"@query\");created=", now_, ";keyid=\"",
                   kTestKeyId, "\";alg=\"ed25519\";tag=\"web-bot-auth\"");
  req.signature_input = sig_input;
  // Any non-empty signature; parse fails before crypto.
  req.signature = "sig1=:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=:";

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
}

// alg != ed25519 -> unknown.
TEST_F(VerifierTest, NonEd25519AlgIsUnknown) {
  RequestView req;
  req.method = "GET";
  req.authority = kAuthority;
  req.path = "/";
  req.directory_host = kTestHost;
  // Non-owning string_view field: keep the value alive past the verify call.
  std::string sig_input = absl::StrCat(
      "sig1=(\"@method\" \"@authority\" \"@path\");created=", now_, ";keyid=\"",
      kTestKeyId, "\";alg=\"rsa-pss-sha512\";tag=\"web-bot-auth\"");
  req.signature_input = sig_input;
  req.signature = "sig1=:AAAA:";

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
}

// A token-typed alg (`alg=ed25519`, no quotes) is not the sf-string RFC 9421
// defines: refused, although the signature itself is genuine.
TEST_F(VerifierTest, TokenTypedAlgIsUnknown) {
  RequestView req;
  std::string si, s;
  SfvParam token_alg = StrParam("alg", "ed25519");
  token_alg.type = SfvParam::kToken;
  BuildCustomSignedRequest(
      {"@method", "@authority", "@path"},
      {IntParam("created", now_), StrParam("keyid", kTestKeyId), token_alg,
       StrParam("tag", "web-bot-auth")},
      &req, &si, &s);
  ASSERT_NE(std::string::npos, si.find(";alg=ed25519;")) << si;

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
  EXPECT_EQ("alg-not-string", r.reason);
  EXPECT_EQ(0, provider.call_count());
}

// A present alg must name Ed25519, whatever else is right: a genuine
// signature that states another algorithm, or an empty one, is refused
// before any key lookup.
TEST_F(VerifierTest, GenuineSignatureWithOtherAlgIsUnknown) {
  for (const char* alg : {"rsa-pss-sha512", "", "Ed25519", "ed25519 "}) {
    RequestView req;
    std::string si, s;
    BuildCustomSignedRequest(
        {"@method", "@authority", "@path"},
        {IntParam("created", now_), StrParam("keyid", kTestKeyId),
         StrParam("alg", alg), StrParam("tag", "web-bot-auth")},
        &req, &si, &s);

    FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
    VerifiedBotRegistry registry;
    VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kUnknown, r.verdict) << "alg=" << alg;
    EXPECT_EQ("alg-not-ed25519", r.reason) << "alg=" << alg;
    EXPECT_EQ(0, provider.call_count()) << "alg=" << alg;
  }
}

// A repeated alg parameter resolves to its last occurrence (structured
// fields: the last one wins), like tag. `alg="x";alg="ed25519"` states
// Ed25519, and is accepted only if everything else verifies;
// `alg="ed25519";alg="x"` states x and is refused.
TEST_F(VerifierTest, DuplicateAlgLastOneDecides) {
  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  {
    RequestView req;
    std::string si, s;
    BuildCustomSignedRequest(
        {"@method", "@authority", "@path"},
        {IntParam("created", now_), StrParam("keyid", kTestKeyId),
         StrParam("alg", "x"), StrParam("alg", "ed25519"),
         StrParam("tag", "web-bot-auth")},
        &req, &si, &s);
    ASSERT_NE(std::string::npos, si.find(";alg=\"x\";alg=\"ed25519\";")) << si;
    VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kSignedAgent, r.verdict) << "reason=" << r.reason;

    // The same headers on another path: the signature does not verify.
    req.path = "/other";
    r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kUnknown, r.verdict);
    EXPECT_EQ("signature-verify-failed", r.reason);
  }
  {
    RequestView req;
    std::string si, s;
    BuildCustomSignedRequest(
        {"@method", "@authority", "@path"},
        {IntParam("created", now_), StrParam("keyid", kTestKeyId),
         StrParam("alg", "ed25519"), StrParam("alg", "x"),
         StrParam("tag", "web-bot-auth")},
        &req, &si, &s);
    VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kUnknown, r.verdict);
    EXPECT_EQ("alg-not-ed25519", r.reason);
  }
}

// The parser leaves no alg behind when the signature has none.
TEST(HeaderParserTest, AbsentAlgLeavesTheFieldEmpty) {
  SignatureRequest sig;
  sig.alg = "left-over";
  std::string reason;
  EXPECT_EQ(ParseStatus::kOk,
            ParseSignatureHeaders(
                "sig1=(\"@authority\");created=1;keyid=\"k\""
                ";tag=\"web-bot-auth\"",
                absl::StrCat("sig1=:", Base64Encode(std::string(64, 'x')), ":"),
                &sig, &reason))
      << reason;
  EXPECT_TRUE(sig.alg.empty());
}

// --- A signature without the alg parameter ---
//
// RFC 9421 section 2.3 does not require alg, and section 3.2 step 6 lets the
// verifier take the algorithm from the key material. Every key this verifier
// holds is an Ed25519 key, so a signature that does not state its algorithm
// is verified as Ed25519. Everything else is checked as before.

// The profile of the tests below: fresh, tagged, no alg.
#define NO_ALG_PARAMS(created)                                    \
  {IntParam("created", (created)), StrParam("keyid", kTestKeyId), \
   StrParam("tag", "web-bot-auth")}

TEST_F(VerifierTest, MissingAlgVerifies) {
  RequestView req;
  std::string si, s;
  BuildCustomSignedRequest({"@method", "@authority", "@path"},
                           NO_ALG_PARAMS(now_), &req, &si, &s);
  ASSERT_EQ(std::string::npos, si.find("alg")) << si;

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kSignedAgent, r.verdict) << "reason=" << r.reason;
  EXPECT_EQ("verified", r.reason);

  // And with the key registered under a name: a verified bot.
  registry.Register(kTestKeyId, "ExampleBot");
  r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kVerifiedBot, r.verdict) << "reason=" << r.reason;
}

TEST_F(VerifierTest, MissingAlgAlteredRequestIsUnknown) {
  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  registry.Register(kTestKeyId, "ExampleBot");
  {
    // Another path than the one signed.
    RequestView req;
    std::string si, s;
    BuildCustomSignedRequest({"@method", "@authority", "@path"},
                             NO_ALG_PARAMS(now_), &req, &si, &s);
    req.path = "/other";
    VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kUnknown, r.verdict);
    EXPECT_EQ("signature-verify-failed", r.reason);
  }
  {
    // Another method than the one signed.
    RequestView req;
    std::string si, s;
    BuildCustomSignedRequest({"@method", "@authority", "@path"},
                             NO_ALG_PARAMS(now_), &req, &si, &s);
    req.method = "POST";
    VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kUnknown, r.verdict);
    EXPECT_EQ("signature-verify-failed", r.reason);
  }
  {
    // A covered field whose value changed after signing.
    RequestView req;
    req.fields.push_back({"signature-agent", kSignatureAgentValue});
    std::string si, s;
    BuildCustomSignedRequest({"@authority", "signature-agent"},
                             NO_ALG_PARAMS(now_), &req, &si, &s);
    req.fields[0].value = "\"https://other.example/\"";
    VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kUnknown, r.verdict);
    EXPECT_EQ("signature-verify-failed", r.reason);
  }
  {
    // The signature parameters changed after signing (a later `created`).
    RequestView req;
    std::string si, s;
    BuildCustomSignedRequest({"@method", "@authority", "@path"},
                             NO_ALG_PARAMS(now_ - 10), &req, &si, &s);
    std::string altered = absl::StrReplaceAll(
        si, {{std::to_string(now_ - 10), std::to_string(now_)}});
    ASSERT_NE(si, altered);
    req.signature_input = altered;
    VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kUnknown, r.verdict);
    EXPECT_EQ("signature-verify-failed", r.reason);
  }
  {
    // One bit of the signature flipped.
    RequestView req;
    std::string si, s;
    BuildCustomSignedRequest({"@method", "@authority", "@path"},
                             NO_ALG_PARAMS(now_), &req, &si, &s);
    const size_t colon1 = s.find(':');
    const size_t colon2 = s.rfind(':');
    std::string raw;
    ASSERT_TRUE(Base64Decode(s.substr(colon1 + 1, colon2 - colon1 - 1), &raw));
    raw[10] = static_cast<char>(raw[10] ^ 0x01);
    std::string tampered = absl::StrCat("sig1=:", Base64Encode(raw), ":");
    req.signature = tampered;
    VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kUnknown, r.verdict);
    EXPECT_EQ("signature-verify-failed", r.reason);
  }
}

TEST_F(VerifierTest, MissingAlgExpiredSignatureIsUnknown) {
  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  {
    // Created ten hours ago, no expires: past the accepted age.
    RequestView req;
    std::string si, s;
    BuildCustomSignedRequest({"@method", "@authority", "@path"},
                             NO_ALG_PARAMS(now_ - 36000), &req, &si, &s);
    VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kUnknown, r.verdict);
    EXPECT_EQ("stale-or-future-signature", r.reason);
  }
  {
    // An explicit expires in the past.
    RequestView req;
    std::string si, s;
    BuildCustomSignedRequest(
        {"@method", "@authority", "@path"},
        {IntParam("created", now_ - 7200), IntParam("expires", now_ - 3600),
         StrParam("keyid", kTestKeyId), StrParam("tag", "web-bot-auth")},
        &req, &si, &s);
    VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kUnknown, r.verdict);
    EXPECT_EQ("stale-or-future-signature", r.reason);
  }
  {
    // Created in the future.
    RequestView req;
    std::string si, s;
    BuildCustomSignedRequest({"@method", "@authority", "@path"},
                             NO_ALG_PARAMS(now_ + 36000), &req, &si, &s);
    VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kUnknown, r.verdict);
    EXPECT_EQ("stale-or-future-signature", r.reason);
  }
  {
    // Neither created nor expires.
    RequestView req;
    std::string si, s;
    BuildCustomSignedRequest(
        {"@method", "@authority", "@path"},
        {StrParam("keyid", kTestKeyId), StrParam("tag", "web-bot-auth")}, &req,
        &si, &s);
    VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kUnknown, r.verdict);
    EXPECT_EQ("stale-or-future-signature", r.reason);
  }
}

TEST_F(VerifierTest, MissingAlgWrongKeyIsUnknown) {
  RequestView req;
  std::string si, s;
  BuildCustomSignedRequest({"@method", "@authority", "@path"},
                           NO_ALG_PARAMS(now_), &req, &si, &s);
  VerifiedBotRegistry registry;
  {
    // The keyid names another signer's key: the signature was not made with
    // it.
    unsigned char other_seed[32];
    for (int i = 0; i < 32; ++i) {
      other_seed[i] = static_cast<unsigned char>(0x80 + i);
    }
    unsigned char other_public[32];
    unsigned char other_private[64];
    ed25519_create_keypair(other_public, other_private, other_seed);
    std::string other_pub(reinterpret_cast<const char*>(other_public), 32);
    ASSERT_NE(pub_, other_pub);
    FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, other_pub);
    VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kUnknown, r.verdict);
    EXPECT_EQ("signature-verify-failed", r.reason);
  }
  {
    // The directory does not hold the keyid.
    FakeKeyDirectoryProvider provider(kTestHost, "some-other-key", pub_);
    VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kUnknown, r.verdict);
    EXPECT_EQ("key-not-found", r.reason);
  }
  {
    // No keyid at all.
    RequestView no_keyid;
    std::string si2, s2;
    BuildCustomSignedRequest(
        {"@method", "@authority", "@path"},
        {IntParam("created", now_), StrParam("tag", "web-bot-auth")}, &no_keyid,
        &si2, &s2);
    FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
    VerifyResult r = VerifyAndClassify(no_keyid, &provider, registry, now_);
    EXPECT_EQ(Verdict::kUnknown, r.verdict);
    EXPECT_EQ("missing-keyid", r.reason);
    EXPECT_EQ(0, provider.call_count());
  }
}

TEST_F(VerifierTest, MissingAlgWrongTagIsNotSelected) {
  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  registry.Register(kTestKeyId, "ExampleBot");
  {
    // Another scheme's tag.
    RequestView req;
    std::string si, s;
    BuildCustomSignedRequest(
        {"@method", "@authority", "@path"},
        {IntParam("created", now_), StrParam("keyid", kTestKeyId),
         StrParam("tag", "some-other-protocol")},
        &req, &si, &s);
    VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kHuman, r.verdict) << "reason=" << r.reason;
  }
  {
    // No tag.
    RequestView req;
    std::string si, s;
    BuildCustomSignedRequest(
        {"@method", "@authority", "@path"},
        {IntParam("created", now_), StrParam("keyid", kTestKeyId)}, &req, &si,
        &s);
    VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kHuman, r.verdict) << "reason=" << r.reason;
  }
  EXPECT_EQ(0, provider.call_count());
}

TEST_F(VerifierTest, MissingAlgWrongAuthorityIsUnknown) {
  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  registry.Register(kTestKeyId, "ExampleBot");
  {
    // Signed for example.com, sent to another host.
    RequestView req;
    std::string si, s;
    BuildCustomSignedRequest({"@method", "@authority", "@path"},
                             NO_ALG_PARAMS(now_), &req, &si, &s);
    req.authority = "other.example";
    VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kUnknown, r.verdict);
    EXPECT_EQ("signature-verify-failed", r.reason);
  }
  {
    // "@authority" not covered at all.
    RequestView req;
    std::string si, s;
    BuildCustomSignedRequest({"@method", "@path"}, NO_ALG_PARAMS(now_), &req,
                             &si, &s);
    VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kUnknown, r.verdict);
    EXPECT_EQ("authority-not-covered", r.reason);
  }
  {
    // A Signature-Agent header that the signature does not cover.
    RequestView req;
    std::string si, s;
    BuildCustomSignedRequest({"@authority"}, NO_ALG_PARAMS(now_), &req, &si,
                             &s);
    req.fields.push_back({"Signature-Agent", kSignatureAgentValue});
    VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
    EXPECT_EQ(Verdict::kUnknown, r.verdict);
    EXPECT_EQ("signature-agent-not-covered", r.reason);
  }
}

#undef NO_ALG_PARAMS

// Signature not 64 bytes -> unknown.
TEST_F(VerifierTest, ShortSignatureIsUnknown) {
  RequestView req;
  std::string si, s;
  BuildSignedRequest(now_, &req, &si, &s);
  // Replace with a 10-byte signature. Reuse the persistent `s` storage so the
  // non-owning req.signature string_view does not dangle on a StrCat
  // temporary.
  std::string shortsig(10, '\x01');
  s = absl::StrCat("sig1=:", Base64Encode(shortsig), ":");
  req.signature = s;

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
}

// Expired (created far in the past, no expires) -> unknown.
TEST_F(VerifierTest, ExpiredSignatureIsUnknown) {
  RequestView req;
  std::string si, s;
  // created 10 hours ago; default max age is 1 hour.
  BuildSignedRequest(now_ - 36000, &req, &si, &s);

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
}

// Future-dated (created far in the future) -> unknown.
TEST_F(VerifierTest, FutureDatedSignatureIsUnknown) {
  RequestView req;
  std::string si, s;
  BuildSignedRequest(now_ + 36000, &req, &si, &s);

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
}

// A signature carrying NEITHER created NOR expires has an unbounded lifetime
// and is replayable forever. The fake provider holds the key AND the keyid is
// registered as a verified bot, so the freshness gate is the ONLY thing that
// can keep it from being trusted -- even ten years after signing. (bug 274-h2)
TEST_F(VerifierTest, NoTimestampSignatureIsUnknown) {
  RequestView req;
  std::string si, s;
  BuildSignedRequestNoTimestamps(&req, &si, &s);

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  registry.Register(kTestKeyId, "ExampleBot");

  VerifyResult r =
      VerifyAndClassify(req, &provider, registry, now_ + 315360000);  // +10y
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
}

// Malformed structured field -> unknown, no throw/crash.
TEST_F(VerifierTest, MalformedSignatureInputIsUnknownNoThrow) {
  RequestView req;
  req.method = "GET";
  req.authority = kAuthority;
  req.path = "/";
  req.directory_host = kTestHost;
  req.signature_input = "sig1=((((";  // garbage
  req.signature = "sig1=:!!!!:";

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
}

// Key not found in the (allowlisted) directory -> unknown.
TEST_F(VerifierTest, KeyNotFoundIsUnknown) {
  RequestView req;
  std::string si, s;
  BuildSignedRequest(now_, &req, &si, &s);

  // Provider has a DIFFERENT keyid registered, so the lookup is kNotFound.
  FakeKeyDirectoryProvider provider(kTestHost, "some-other-key", pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
}

// A directory with two keys and no `kid` members: a request signed by either
// key with keyid = that key's RFC 7638 thumbprint verifies, from the
// operator-local file and from the warmed store alike, and the thumbprint
// works as a verified-bot registry key. A keyid that matches no thumbprint
// and no kid stays unknown.
TEST_F(VerifierTest, KidlessDirectoryKeysVerifyByThumbprint) {
  unsigned char seed2[32];
  for (int i = 0; i < 32; ++i) seed2[i] = static_cast<unsigned char>(200 - i);
  unsigned char pub2[32];
  unsigned char priv2[64];
  ed25519_create_keypair(pub2, priv2, seed2);

  const std::string x1 = Base64UrlEncodeNoPad(pub_);
  const std::string x2 = Base64UrlEncodeNoPad(
      std::string_view(reinterpret_cast<const char*>(pub2), 32));
  const std::string doc = absl::StrCat(
      "{\"keys\":[{\"kty\":\"OKP\",\"crv\":\"Ed25519\",\"x\":\"", x1,
      "\"},{\"kty\":\"OKP\",\"crv\":\"Ed25519\",\"x\":\"", x2, "\"}]}");
  StaticKeyDirectory file_dir(doc);
  WarmedKeyStore store;
  ASSERT_GT(WarmKeyDirectoryCache(&store, "wba", kTestHost, doc, now_, 3600),
            0);
  WarmedKeyDirectoryProvider warmed(&store, "wba");

  const std::string tp1 = Ed25519JwkThumbprint(x1);
  const std::string tp2 = Ed25519JwkThumbprint(x2);
  VerifiedBotRegistry registry;
  registry.Register(tp2, "MappedBot");

  struct Signer {
    const unsigned char* pub;
    const unsigned char* priv;
    std::string keyid;
    Verdict expected;
  };
  unsigned char saved_pub[32];
  unsigned char saved_priv[64];
  memcpy(saved_pub, public_key_, 32);
  memcpy(saved_priv, private_key_, 64);
  const Signer signers[] = {
      {saved_pub, saved_priv, tp1, Verdict::kSignedAgent},
      {pub2, priv2, tp2, Verdict::kVerifiedBot},
      {saved_pub, saved_priv, "not-a-thumbprint", Verdict::kUnknown},
  };
  for (const Signer& signer : signers) {
    memcpy(public_key_, signer.pub, 32);
    memcpy(private_key_, signer.priv, 64);
    for (KeyDirectoryProvider* provider :
         {static_cast<KeyDirectoryProvider*>(&file_dir),
          static_cast<KeyDirectoryProvider*>(&warmed)}) {
      RequestView req;
      std::string si, s;
      BuildCustomSignedRequest(
          {"@method", "@authority", "@path"},
          {IntParam("created", now_), StrParam("keyid", signer.keyid),
           StrParam("alg", "ed25519"), StrParam("tag", kWebBotAuthTag)},
          &req, &si, &s);
      VerifyResult r = VerifyAndClassify(req, provider, registry, now_);
      EXPECT_EQ(signer.expected, r.verdict)
          << "keyid=" << signer.keyid << " reason=" << r.reason;
    }
    memcpy(public_key_, saved_pub, 32);
    memcpy(private_key_, saved_priv, 64);
  }
}

// A key whose kid is another key's thumbprint is not matched by that kid: a
// keyid in thumbprint form resolves only to the key it is the thumbprint of.
TEST_F(VerifierTest, ThumbprintKeyidMatchesOnlyItsOwnKey) {
  unsigned char seed2[32];
  for (int i = 0; i < 32; ++i) seed2[i] = static_cast<unsigned char>(100 + i);
  unsigned char pub2[32];
  unsigned char priv2[64];
  ed25519_create_keypair(pub2, priv2, seed2);
  const std::string x1 = Base64UrlEncodeNoPad(pub_);
  const std::string x2 = Base64UrlEncodeNoPad(
      std::string_view(reinterpret_cast<const char*>(pub2), 32));
  const std::string tp2 = Ed25519JwkThumbprint(x2);

  // This key's kid is another key's thumbprint.
  WarmedKeyStore store;
  WarmKeyDirectoryCache(
      &store, "wba", "a.example",
      absl::StrCat("{\"keys\":[{\"kty\":\"OKP\",\"crv\":\"Ed25519\",\"kid\":\"",
                   tp2, "\",\"x\":\"", x1, "\"}]}"),
      now_, 3600);
  WarmKeyDirectoryCache(
      &store, "wba", "b.example",
      absl::StrCat("{\"keys\":[{\"kty\":\"OKP\",\"crv\":\"Ed25519\",\"x\":\"",
                   x2, "\"}]}"),
      now_, 3600);
  const std::vector<std::string> hosts = {"a.example", "b.example"};
  MultiHostWarmedKeyDirectoryProvider provider(&store, "wba", hosts);
  VerifiedBotRegistry registry;
  registry.Register(tp2, "MappedBot");

  auto verify = [&](std::string_view keyid) {
    RequestView req;
    std::string si, s;
    BuildCustomSignedRequest(
        {"@method", "@authority", "@path"},
        {IntParam("created", now_), StrParam("keyid", keyid),
         StrParam("alg", "ed25519"), StrParam("tag", kWebBotAuthTag)},
        &req, &si, &s);
    return VerifyAndClassify(req, &provider, registry, now_);
  };

  // Signed by the key whose kid is the other key's thumbprint, with that
  // thumbprint as keyid.
  VerifyResult r1 = verify(tp2);
  EXPECT_EQ(Verdict::kUnknown, r1.verdict) << "reason=" << r1.reason;
  EXPECT_NE("MappedBot", r1.bot_name);

  // Signed by the key the thumbprint belongs to.
  unsigned char saved_pub[32];
  unsigned char saved_priv[64];
  memcpy(saved_pub, public_key_, 32);
  memcpy(saved_priv, private_key_, 64);
  memcpy(public_key_, pub2, 32);
  memcpy(private_key_, priv2, 64);
  VerifyResult r2 = verify(tp2);
  memcpy(public_key_, saved_pub, 32);
  memcpy(private_key_, saved_priv, 64);
  EXPECT_EQ(Verdict::kVerifiedBot, r2.verdict) << "reason=" << r2.reason;
  EXPECT_EQ("MappedBot", r2.bot_name);
}

// --- Covered-components / tag-filtering follow-up ---

// The scanner probe shape — ("@authority" "signature-agent"), created/
// expires/keyid/alg/nonce/tag="web-bot-auth", quoted sf-string
// Signature-Agent — verifies. The request field is provided with the
// original wire-case name ("Signature-Agent") to prove field-name matching
// is ASCII-case-insensitive.
TEST_F(VerifierTest, ScannerShapedProbeVerifies) {
  RequestView req;
  std::string si, s;
  BuildScannerShapedRequest(now_, &req, &si, &s);

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kSignedAgent, r.verdict) << "reason=" << r.reason;

  // With the keyid registered, the same probe is a verified bot.
  registry.Register(kTestKeyId, "RenderPeek");
  VerifyResult r2 = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kVerifiedBot, r2.verdict) << "reason=" << r2.reason;
  EXPECT_EQ("RenderPeek", r2.bot_name);
}

// A covered field component with no matching request field fails closed.
TEST_F(VerifierTest, MissingCoveredFieldIsUnknown) {
  RequestView req;
  std::string si, s;
  BuildScannerShapedRequest(now_, &req, &si, &s);
  req.fields.clear();  // the Signature-Agent field never arrived

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
  EXPECT_EQ("missing-covered-field", r.reason);
}

// A signature with NO tag param is not web-bot-auth material: classified as
// if unsigned (kHuman), never invalid, and no key lookup happens.
TEST_F(VerifierTest, UntaggedSignatureClassifiedAsUnsigned) {
  RequestView req;
  std::string si, s;
  BuildSignedRequest(now_, &req, &si, &s, /*tag=*/"");

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kHuman, r.verdict) << "reason=" << r.reason;
  EXPECT_EQ(0, provider.call_count());
}

// Same for a signature tagged with some OTHER scheme's tag.
TEST_F(VerifierTest, WrongTagClassifiedAsUnsigned) {
  RequestView req;
  std::string si, s;
  BuildSignedRequest(now_, &req, &si, &s, /*tag=*/"some-other-protocol");

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kHuman, r.verdict) << "reason=" << r.reason;
  EXPECT_EQ(0, provider.call_count());
}

// The tag must be an sf-string: a bare token `tag=web-bot-auth` is not a
// match (fail toward "not web-bot-auth material").
TEST_F(VerifierTest, TokenTypedTagClassifiedAsUnsigned) {
  RequestView req;
  req.method = "GET";
  req.authority = kAuthority;
  req.path = "/";
  req.directory_host = kTestHost;
  std::string sig_input =
      absl::StrCat("sig1=(\"@method\");created=", now_, ";keyid=\"", kTestKeyId,
                   "\";alg=\"ed25519\";tag=web-bot-auth");
  req.signature_input = sig_input;
  req.signature = "sig1=:AAAA:";

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kHuman, r.verdict) << "reason=" << r.reason;
}

// A multi-signature request (CDN signature + web-bot-auth signature): the
// tagged member is selected and verified even when it is not first, and an
// unselected member's component params cannot poison the parse.
TEST_F(VerifierTest, MultiSignatureSelectsTaggedMember) {
  RequestView req;
  std::string si, s;
  BuildSignedRequest(now_, &req, &si, &s);

  // Prepend an untagged CDN-style member (with component params) to BOTH
  // headers; the storage strings must outlive the verify call.
  std::string multi_si = absl::StrCat(
      "cdn=(\"@method\" \"@query-param\";name=\"x\");created=1;"
      "keyid=\"cdn-key\";alg=\"rsa-v1_5-sha256\", ",
      si);
  std::string multi_s = absl::StrCat("cdn=:QUJD:, ", s);
  req.signature_input = multi_si;
  req.signature = multi_s;

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kSignedAgent, r.verdict) << "reason=" << r.reason;
  EXPECT_EQ(kTestKeyId, r.keyid);
  // Exactly one key lookup: at most one signature is ever verified.
  EXPECT_EQ(1, provider.call_count());
}

// Deterministic selection: the FIRST web-bot-auth-tagged member wins. When
// it fails validation, the verdict is kUnknown — we never "try the next
// tagged signature" (that would multiply verify work under hostile input).
TEST_F(VerifierTest, FirstTaggedMemberWinsAndFailsClosed) {
  RequestView req;
  std::string si, s;
  BuildSignedRequest(now_, &req, &si, &s);

  // A tagged-but-garbage member BEFORE the valid one.
  std::string multi_si = absl::StrCat(
      "siga=(\"@method\");created=", now_,
      ";keyid=\"other\";alg=\"ed25519\";tag=\"web-bot-auth\", ", si);
  std::string multi_s = absl::StrCat("siga=:AAAA:, ", s);
  req.signature_input = multi_si;
  req.signature = multi_s;

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
  // The valid second signature was never verified.
  EXPECT_EQ(0, provider.call_count());
}

// Duplicate dictionary labels are ambiguous signature material: fail closed.
TEST_F(VerifierTest, DuplicateLabelsAreUnknown) {
  RequestView req;
  std::string si, s;
  BuildSignedRequest(now_, &req, &si, &s);
  std::string dup_si = absl::StrCat(si, ", ", si);
  req.signature_input = dup_si;

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
}

// Hostile input: more dictionary members than the bound -> kUnknown.
TEST_F(VerifierTest, TooManySignatureInputMembersIsUnknown) {
  RequestView req;
  std::string si, s;
  BuildSignedRequest(now_, &req, &si, &s);
  std::string many;
  for (int i = 0; i < 9; ++i) {
    if (i != 0) many += ", ";
    absl::StrAppend(&many, "m", i, "=(\"@method\");created=1");
  }
  req.signature_input = many;

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
}

// Hostile input: a huge covered-components list -> kUnknown (bounded).
TEST_F(VerifierTest, TooManyCoveredComponentsIsUnknown) {
  RequestView req;
  req.method = "GET";
  req.authority = kAuthority;
  req.path = "/";
  req.directory_host = kTestHost;
  std::string comps;
  for (int i = 0; i < 17; ++i) {
    if (i != 0) comps += " ";
    absl::StrAppend(&comps, "\"x-hdr-", i, "\"");
  }
  std::string sig_input =
      absl::StrCat("sig1=(", comps, ");created=", now_, ";keyid=\"", kTestKeyId,
                   "\";alg=\"ed25519\";tag=\"web-bot-auth\"");
  req.signature_input = sig_input;
  req.signature = "sig1=:AAAA:";

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
}

// RFC 9421: the same component identifier must not appear twice.
TEST_F(VerifierTest, DuplicateCoveredComponentIsUnknown) {
  RequestView req;
  req.method = "GET";
  req.authority = kAuthority;
  req.path = "/";
  req.directory_host = kTestHost;
  std::string sig_input =
      absl::StrCat("sig1=(\"@method\" \"@method\");created=", now_, ";keyid=\"",
                   kTestKeyId, "\";alg=\"ed25519\";tag=\"web-bot-auth\"");
  req.signature_input = sig_input;
  req.signature = "sig1=:AAAA:";

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
}

// RFC 9421 component identifiers are lowercase: an uppercase field-name
// component is unsupported.
TEST_F(VerifierTest, UppercaseFieldComponentIsUnknown) {
  RequestView req;
  req.method = "GET";
  req.authority = kAuthority;
  req.path = "/";
  req.directory_host = kTestHost;
  std::string sig_input = absl::StrCat(
      "sig1=(\"@authority\" \"Signature-Agent\");created=", now_, ";keyid=\"",
      kTestKeyId, "\";alg=\"ed25519\";tag=\"web-bot-auth\"");
  req.signature_input = sig_input;
  req.signature = "sig1=:AAAA:";

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
}

// Component parameters on the SELECTED member are unsupported profile.
TEST_F(VerifierTest, ComponentParamsOnSelectedMemberIsUnknown) {
  RequestView req;
  req.method = "GET";
  req.authority = kAuthority;
  req.path = "/";
  req.directory_host = kTestHost;
  std::string sig_input =
      absl::StrCat("sig1=(\"@method\";req);created=", now_, ";keyid=\"",
                   kTestKeyId, "\";alg=\"ed25519\";tag=\"web-bot-auth\"");
  req.signature_input = sig_input;
  req.signature = "sig1=:AAAA:";

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
}

// --- Signature-base field canonicalization (RFC 9421 section 2.1) ---

TEST(SignatureBaseTest, FieldValueOwsTrimmedPerLine) {
  BaseRequestView req;
  req.fields.push_back({"signature-agent", "  \t\"https://d.example\" \t "});
  std::string base;
  ASSERT_TRUE(BuildSignatureBase(req, {"signature-agent"}, "(x)", &base));
  EXPECT_EQ(
      "\"signature-agent\": \"https://d.example\"\n"
      "\"@signature-params\": (x)",
      base);
}

TEST(SignatureBaseTest, RepeatedFieldLinesJoinedWithCommaSpace) {
  BaseRequestView req;
  req.fields.push_back({"x-multi", " a "});
  req.fields.push_back({"x-other", "zzz"});
  req.fields.push_back({"X-Multi", "b"});  // wire-case name still matches
  std::string base;
  ASSERT_TRUE(BuildSignatureBase(req, {"x-multi"}, "(x)", &base));
  EXPECT_EQ("\"x-multi\": a, b\n\"@signature-params\": (x)", base);
}

TEST(SignatureBaseTest, EmptyFieldValueIsEmptyComponentValue) {
  BaseRequestView req;
  req.fields.push_back({"x-empty", ""});
  std::string base;
  ASSERT_TRUE(BuildSignatureBase(req, {"x-empty"}, "(x)", &base));
  EXPECT_EQ("\"x-empty\": \n\"@signature-params\": (x)", base);
}

TEST(SignatureBaseTest, MissingCoveredFieldFailsBaseConstruction) {
  BaseRequestView req;
  req.method = "GET";
  std::string base;
  EXPECT_FALSE(BuildSignatureBase(req, {"@method", "x-absent"}, "(x)", &base));
}

TEST(SignatureBaseTest, UnknownDerivedComponentFailsBaseConstruction) {
  BaseRequestView req;
  req.method = "GET";
  std::string base;
  EXPECT_FALSE(BuildSignatureBase(req, {"@query"}, "(x)", &base));
}

// --- Header-parser tag selection unit coverage ---

TEST(HeaderParserTest, SupportedComponentGrammar) {
  EXPECT_TRUE(IsSupportedComponent("@method"));
  EXPECT_TRUE(IsSupportedComponent("@authority"));
  EXPECT_TRUE(IsSupportedComponent("@path"));
  EXPECT_TRUE(IsSupportedComponent("signature-agent"));
  EXPECT_TRUE(IsSupportedComponent("user-agent"));
  EXPECT_FALSE(IsSupportedComponent("@query"));
  EXPECT_FALSE(IsSupportedComponent(""));
  EXPECT_FALSE(IsSupportedComponent("Signature-Agent"));     // uppercase
  EXPECT_FALSE(IsSupportedComponent("bad header"));          // space
  EXPECT_FALSE(IsSupportedComponent("hdr\"quote"));          // dquote
  EXPECT_FALSE(IsSupportedComponent(std::string(65, 'a')));  // too long
}

TEST(HeaderParserTest, NoTagYieldsNoWebBotAuthSignature) {
  SignatureRequest out;
  std::string reason;
  EXPECT_EQ(ParseStatus::kNoWebBotAuthSignature,
            ParseSignatureHeaders(
                "sig1=(\"@method\");created=1;keyid=\"k\";alg=\"ed25519\"",
                "sig1=:AAAA:", &out, &reason));
  EXPECT_EQ("no-web-bot-auth-tag", reason);
}

TEST(HeaderParserTest, MalformedInputYieldsMalformed) {
  SignatureRequest out;
  std::string reason;
  EXPECT_EQ(ParseStatus::kMalformed,
            ParseSignatureHeaders("sig1=((((", "sig1=:AAAA:", &out, &reason));
}

// --- Required covered components (draft section 4.2) ---

// "@authority" is mandatory: a signature covering only "signature-agent"
// carries no request identity and would replay against any host. Rejected.
TEST_F(VerifierTest, CoveredWithoutAuthorityIsUnknown) {
  RequestView req;
  req.fields.push_back({"signature-agent", kSignatureAgentValue});
  std::string si, s;
  BuildCustomSignedRequest(
      {"signature-agent"},
      {IntParam("created", now_), StrParam("keyid", kTestKeyId),
       StrParam("alg", "ed25519"), StrParam("tag", "web-bot-auth")},
      &req, &si, &s);

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
  EXPECT_EQ(0, provider.call_count());  // rejected before any key lookup
}

// "@authority" alone is a valid minimal profile (no Signature-Agent header
// sent, so nothing else is mandatory).
TEST_F(VerifierTest, AuthorityOnlyCoveredVerifies) {
  RequestView req;
  std::string si, s;
  BuildCustomSignedRequest(
      {"@authority"},
      {IntParam("created", now_), StrParam("keyid", kTestKeyId),
       StrParam("alg", "ed25519"), StrParam("tag", "web-bot-auth")},
      &req, &si, &s);

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kSignedAgent, r.verdict) << "reason=" << r.reason;
}

// Draft section 4.2: a Signature-Agent header, when sent, MUST be covered.
// A valid @authority-only signature on a request that DOES carry
// Signature-Agent fails closed.
TEST_F(VerifierTest, SignatureAgentHeaderNotCoveredIsUnknown) {
  RequestView req;
  std::string si, s;
  BuildCustomSignedRequest(
      {"@authority"},
      {IntParam("created", now_), StrParam("keyid", kTestKeyId),
       StrParam("alg", "ed25519"), StrParam("tag", "web-bot-auth")},
      &req, &si, &s);
  // The header arrives on the wire but the signature does not cover it.
  req.fields.push_back({"Signature-Agent", kSignatureAgentValue});

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
  EXPECT_EQ("signature-agent-not-covered", r.reason);
}

// A signature with expires but no created is acceptable (bounded lifetime).
TEST_F(VerifierTest, ExpiresOnlySignatureVerifies) {
  RequestView req;
  std::string si, s;
  BuildCustomSignedRequest(
      {"@authority"},
      {IntParam("expires", now_ + 300), StrParam("keyid", kTestKeyId),
       StrParam("alg", "ed25519"), StrParam("tag", "web-bot-auth")},
      &req, &si, &s);

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kSignedAgent, r.verdict) << "reason=" << r.reason;
}

// --- Tag last-wins semantics (RFC 8941) ---

// tag="x";tag="web-bot-auth": the LAST tag wins -> selected (and then fails
// on the garbage signature, i.e. kUnknown — proving selection happened).
TEST_F(VerifierTest, DuplicateTagLastIsWebBotAuthSelects) {
  RequestView req;
  req.method = "GET";
  req.authority = kAuthority;
  req.path = "/";
  req.directory_host = kTestHost;
  std::string sig_input = absl::StrCat(
      "sig1=(\"@authority\");created=", now_, ";keyid=\"", kTestKeyId,
      "\";alg=\"ed25519\";tag=\"x\";tag=\"web-bot-auth\"");
  req.signature_input = sig_input;
  req.signature = "sig1=:AAAA:";

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
}

// tag="web-bot-auth";tag="x": effective tag is "x" -> NOT selected, treated
// as non-web-bot-auth material.
TEST_F(VerifierTest, DuplicateTagLastIsOtherNotSelected) {
  RequestView req;
  req.method = "GET";
  req.authority = kAuthority;
  req.path = "/";
  req.directory_host = kTestHost;
  std::string sig_input = absl::StrCat(
      "sig1=(\"@authority\");created=", now_, ";keyid=\"", kTestKeyId,
      "\";alg=\"ed25519\";tag=\"web-bot-auth\";tag=\"x\"");
  req.signature_input = sig_input;
  req.signature = "sig1=:AAAA:";

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kHuman, r.verdict) << "reason=" << r.reason;
  EXPECT_EQ(0, provider.call_count());
}

// An escaped quote inside the tag sf-string is part of the VALUE:
// tag="web-bot-auth\" x" is the string `web-bot-auth" x` -> not selected.
TEST_F(VerifierTest, EscapedTagValueNotSelected) {
  RequestView req;
  req.method = "GET";
  req.authority = kAuthority;
  req.path = "/";
  req.directory_host = kTestHost;
  std::string sig_input =
      absl::StrCat("sig1=(\"@authority\");created=", now_, ";keyid=\"",
                   kTestKeyId, "\";alg=\"ed25519\";tag=\"web-bot-auth\\\" x\"");
  req.signature_input = sig_input;
  req.signature = "sig1=:AAAA:";

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kHuman, r.verdict) << "reason=" << r.reason;
}

// RFC 8941 integers cap at 15 digits: a 16-digit created is malformed.
TEST_F(VerifierTest, SixteenDigitCreatedIsUnknown) {
  RequestView req;
  req.method = "GET";
  req.authority = kAuthority;
  req.path = "/";
  req.directory_host = kTestHost;
  std::string sig_input =
      absl::StrCat("sig1=(\"@authority\");created=1234567890123456;keyid=\"",
                   kTestKeyId, "\";alg=\"ed25519\";tag=\"web-bot-auth\"");
  req.signature_input = sig_input;
  req.signature = "sig1=:AAAA:";

  FakeKeyDirectoryProvider provider(kTestHost, kTestKeyId, pub_);
  VerifiedBotRegistry registry;
  VerifyResult r = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, r.verdict) << "reason=" << r.reason;
}

// --- Cross-implementation wire-compat fixture (production probe signer) ---

// The literals below were minted by the PRODUCTION scanner signer
// (agent-readability-scanner src/signedAgentVerification.mjs,
// buildSignedHeaders) with a throwaway deterministic test seed
// (sha256("mps2-crossimpl-fixture-v1") — never a real probe key), url
// https://example.com/, now=1700000000, nonce "fixture-nonce-abc123".
// This pins wire compatibility with the real probe signer across BOTH
// implementations.
// If this test breaks, wire compat broke: fix the code — do NOT re-mint the
// fixture to make it pass unless the scanner itself changed intentionally.
TEST(CrossImplementationTest, ScannerMintedFixtureVerifies) {
  constexpr std::string_view kFixtureKeyId =
      "QE4FtAHnaqPt9OILJOsHWmlAdLtJnlxq2C0woGWztrY";
  constexpr std::string_view kFixturePubB64Url =
      "Dq9hy_8pCLuBmokHy_M0jZ83pMR8_Clh3V6odzZ3V-E";
  constexpr int64_t kFixtureNow = 1700000000;
  constexpr std::string_view kFixtureSignatureAgent =
      "\"https://modpagespeed.com/.well-known/"
      "http-message-signatures-directory\"";
  constexpr std::string_view kFixtureSignatureInput =
      "sig1=(\"@authority\" \"signature-agent\");created=1700000000;"
      "expires=1700000300;"
      "keyid=\"QE4FtAHnaqPt9OILJOsHWmlAdLtJnlxq2C0woGWztrY\";"
      "alg=\"ed25519\";nonce=\"fixture-nonce-abc123\";tag=\"web-bot-auth\"";
  constexpr std::string_view kFixtureSignature =
      "sig1=:/lRBQFCArSw+RSPOYKE7w+McFV8yTSidOyr4gag+hvz793mLz9zKSMCUvUF5o/"
      "X2U+ClkALsy++qAkl+I/z2BQ==:";

  std::string raw_key;
  ASSERT_TRUE(Base64UrlDecode(kFixturePubB64Url, &raw_key));
  ASSERT_EQ(32u, raw_key.size());

  RequestView req;
  req.method = "GET";
  req.authority = "example.com";
  req.path = "/";
  req.signature_input = kFixtureSignatureInput;
  req.signature = kFixtureSignature;
  req.user_agent = "RenderPeek-SignedAgentProbe/1.0";
  req.directory_host = "directory.example";
  req.fields.push_back({"Signature-Agent", kFixtureSignatureAgent});

  FakeKeyDirectoryProvider provider("directory.example", kFixtureKeyId,
                                    raw_key);
  VerifiedBotRegistry registry;
  registry.Register(kFixtureKeyId, "RenderPeek");

  VerifyResult r = VerifyAndClassify(req, &provider, registry, kFixtureNow);
  EXPECT_EQ(Verdict::kVerifiedBot, r.verdict) << "reason=" << r.reason;
  EXPECT_EQ("RenderPeek", r.bot_name);
  EXPECT_EQ(kFixtureKeyId, r.keyid);
}

// --- Unit tests of internal helpers ---

TEST(Base64Test, RoundTripStandardAndUrl) {
  // Good input decodes; bad input is rejected.
  std::string good;
  ASSERT_TRUE(Base64Decode("QUJD", &good));  // "ABC"
  EXPECT_EQ("ABC", good);
  std::string urlgood;
  ASSERT_TRUE(Base64UrlDecode("QUJD", &urlgood));
  EXPECT_EQ("ABC", urlgood);
  // Unpadded base64url (JWK style) decodes too.
  std::string urlnopad;
  ASSERT_TRUE(Base64UrlDecode("QUJD", &urlnopad));
  EXPECT_EQ("ABC", urlnopad);
  // Bad char.
  std::string bad;
  EXPECT_FALSE(Base64Decode("@@@@", &bad));
  EXPECT_FALSE(Base64UrlDecode("ab+/", &bad));  // std chars invalid in url mode
}

TEST(JwksTest, ExtractsEd25519Key) {
  // Build a JWKS with a 32-byte key.
  std::string raw32(32, '\x07');
  std::string x = Base64UrlEncodeNoPad(raw32);
  std::string doc = absl::StrCat(
      "{\"keys\":[{\"kty\":\"OKP\",\"crv\":\"Ed25519\",\"kid\":\"k1\",\"x\":\"",
      x, "\"}]}");
  std::string out;
  ASSERT_TRUE(ExtractEd25519Key(doc, "k1", &out));
  EXPECT_EQ(raw32, out);
  // Wrong kid -> not found.
  std::string out2;
  EXPECT_FALSE(ExtractEd25519Key(doc, "nope", &out2));
}

// RFC 8037 Appendix A.3: the RFC 7638 JWK SHA-256 thumbprint of the
// Appendix A.2 Ed25519 public key.
TEST(JwksTest, Ed25519ThumbprintKnownAnswer) {
  EXPECT_EQ(
      "kPrK_qmxVWaYVA9wwBF6Iuo3vVzz7TxHCTwXBygrS4k",
      Ed25519JwkThumbprint("11qYAYKxCrfVS_7TyWQHOg7hcvPapiMlrwIaaPcHURo"));
}

TEST(Base64Test, UrlEncodeUnpaddedRoundTrips) {
  EXPECT_EQ("", Base64UrlEncodeUnpadded(""));
  EXPECT_EQ("QQ", Base64UrlEncodeUnpadded("A"));
  EXPECT_EQ("QUI", Base64UrlEncodeUnpadded("AB"));
  EXPECT_EQ("QUJD", Base64UrlEncodeUnpadded("ABC"));
  EXPECT_EQ("-_8", Base64UrlEncodeUnpadded("\xfb\xff"));
  std::string raw32(32, '\x07');
  std::string back;
  ASSERT_TRUE(Base64UrlDecode(Base64UrlEncodeUnpadded(raw32), &back));
  EXPECT_EQ(raw32, back);
}

// A key directory whose keys carry no `kid` (as several published directories
// do): the signature's keyid is the key's RFC 7638 thumbprint, and the key is
// found by it.
TEST(JwksTest, KidlessKeysResolveByThumbprint) {
  const char kRfcX[] = "11qYAYKxCrfVS_7TyWQHOg7hcvPapiMlrwIaaPcHURo";
  std::string raw2(32, '\x07');
  std::string x2 = Base64UrlEncodeNoPad(raw2);
  std::string doc = absl::StrCat(
      "{\"keys\":[{\"kty\":\"OKP\",\"crv\":\"Ed25519\",\"x\":\"", kRfcX,
      "\"},{\"kty\":\"OKP\",\"crv\":\"Ed25519\",\"x\":\"", x2, "\"}]}");
  std::string out;
  ASSERT_TRUE(ExtractEd25519Key(
      doc, "kPrK_qmxVWaYVA9wwBF6Iuo3vVzz7TxHCTwXBygrS4k", &out));
  std::string expected;
  ASSERT_TRUE(Base64UrlDecode(kRfcX, &expected));
  EXPECT_EQ(expected, out);
  ASSERT_TRUE(ExtractEd25519Key(doc, Ed25519JwkThumbprint(x2), &out));
  EXPECT_EQ(raw2, out);
  // A keyid that is neither a kid nor a thumbprint finds nothing.
  EXPECT_FALSE(ExtractEd25519Key(doc, "some-unknown-kid", &out));
}

// A key that has a kid is found by its thumbprint as well. A thumbprint takes
// precedence over a kid, and a kid in thumbprint form that is not the key's
// own thumbprint is ignored.
TEST(JwksTest, ThumbprintWinsOverKid) {
  std::string raw_a(32, '\x01');
  std::string raw_b(32, '\x02');
  std::string x_a = Base64UrlEncodeNoPad(raw_a);
  std::string x_b = Base64UrlEncodeNoPad(raw_b);
  const std::string tp_a = Ed25519JwkThumbprint(x_a);
  // Key B carries key A's thumbprint as its kid.
  std::string doc = absl::StrCat(
      "{\"keys\":[{\"kty\":\"OKP\",\"crv\":\"Ed25519\",\"kid\":\"a\",\"x\":\"",
      x_a, "\"},{\"kty\":\"OKP\",\"crv\":\"Ed25519\",\"kid\":\"", tp_a,
      "\",\"x\":\"", x_b, "\"}]}");
  std::string out;
  ASSERT_TRUE(ExtractEd25519Key(doc, "a", &out));
  EXPECT_EQ(raw_a, out);
  ASSERT_TRUE(ExtractEd25519Key(doc, tp_a, &out));
  EXPECT_EQ(raw_a, out);
  ASSERT_TRUE(ExtractEd25519Key(doc, Ed25519JwkThumbprint(x_b), &out));
  EXPECT_EQ(raw_b, out);
  // Same order when the thumbprint-form kid comes first in the document.
  std::string rev = absl::StrCat(
      "{\"keys\":[{\"kty\":\"OKP\",\"crv\":\"Ed25519\",\"kid\":\"", tp_a,
      "\",\"x\":\"", x_b, "\"},{\"kty\":\"OKP\",\"crv\":\"Ed25519\",\"x\":\"",
      x_a, "\"}]}");
  ASSERT_TRUE(ExtractEd25519Key(rev, tp_a, &out));
  EXPECT_EQ(raw_a, out);
}

// The thumbprint is computed over the canonical encoding of the decoded key:
// a padded `x`, or one whose unused trailing bits are set, yields the same
// thumbprint as the canonical `x`.
TEST(JwksTest, ThumbprintIsCanonical) {
  const char kCanon[] = "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";
  const char kPadded[] = "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=";
  const char kTrailingBits[] = "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAB";
  for (const char* x : {kCanon, kPadded, kTrailingBits}) {
    std::vector<DirectoryKey> keys;
    ASSERT_EQ(
        1u, ParseEd25519Keys(
                absl::StrCat("{\"kty\":\"OKP\",\"crv\":\"Ed25519\",\"x\":\"", x,
                             "\"}"),
                &keys))
        << x;
    EXPECT_EQ(Ed25519JwkThumbprint(kCanon), keys[0].thumbprint) << x;
  }
}

// A single JWK without a kid does not stand in for a keyid in thumbprint form
// other than its own thumbprint.
TEST(JwksTest, SingleKidlessJwkMatchesOnlyItsOwnThumbprintForm) {
  std::string raw(32, '\x03');
  std::string x = Base64UrlEncodeNoPad(raw);
  std::string doc =
      absl::StrCat("{\"kty\":\"OKP\",\"crv\":\"Ed25519\",\"x\":\"", x, "\"}");
  std::string out;
  EXPECT_TRUE(ExtractEd25519Key(doc, "any-label", &out));
  EXPECT_TRUE(ExtractEd25519Key(doc, Ed25519JwkThumbprint(x), &out));
  EXPECT_FALSE(ExtractEd25519Key(
      doc, Ed25519JwkThumbprint(Base64UrlEncodeNoPad(std::string(32, '\x04'))),
      &out));
  StaticKeyDirectory dir(doc);
  EXPECT_EQ(KeyLookupResult::kFound, dir.GetKey("h", "any-label", 0).status);
  EXPECT_EQ(KeyLookupResult::kNotFound,
            dir.GetKey("h",
                       Ed25519JwkThumbprint(
                           Base64UrlEncodeNoPad(std::string(32, '\x04'))),
                       0)
                .status);
}

// VerdictToken stability (used by the server variable surface).
TEST(ClassifierTest, VerdictTokens) {
  EXPECT_STREQ("human", VerdictToken(Verdict::kHuman));
  EXPECT_STREQ("signed-agent", VerdictToken(Verdict::kSignedAgent));
  EXPECT_STREQ("verified-bot", VerdictToken(Verdict::kVerifiedBot));
  EXPECT_STREQ("unknown", VerdictToken(Verdict::kUnknown));
}

// ---- Verified-bot map: entries, key sources, promotion ----------------------

// A 43-character base64url string: the form of an RFC 7638 thumbprint.
const char kThumbprintShaped[] = "poqkLGiymh_W0uP6PZFw-dvez3QJT5SolqXBCW38r0U";

TEST(VerifiedBotsMapTest, ParsesPlainAndSourceQualifiedEntries) {
  const std::vector<std::string> sources = {"crawler.example.com",
                                            "other.example.com"};
  VerifiedBotRegistry registry;
  VerifiedBotsMapDiagnostics diagnostics;
  ParseVerifiedBotsMap(
      absl::StrCat(" ", kThumbprintShaped, " = ThumbBot ,",
                   "examplebot-2026@Crawler.Example.Com=ExampleBot,",
                   "plain-kid=PlainBot,", "mail@elsewhere.example=MailBot,",
                   "a@other.example.com@other.example.com=AtBot,", ",  ,",
                   "=NoKeyid,", "nokid-name=,", "noequals,",
                   "@other.example.com=NoKeyidBeforeSource"),
      sources, &registry, &diagnostics);
  EXPECT_EQ(2u, registry.key_source_count());

  std::string name;
  std::string spec;
  // Unqualified entries: the whole key spec is the keyid.
  EXPECT_TRUE(registry.Lookup(kThumbprintShaped, &name));
  EXPECT_EQ("ThumbBot", name);
  EXPECT_TRUE(registry.Lookup("plain-kid", &name));
  EXPECT_EQ("PlainBot", name);
  // "elsewhere.example" is not a configured source, so the "@" is part of
  // the keyid.
  EXPECT_TRUE(registry.Lookup("mail@elsewhere.example", &name));
  EXPECT_EQ("MailBot", name);
  EXPECT_FALSE(registry.HasKeyid("mail"));

  // Qualified entries: the keyid is the text before the last "@".
  EXPECT_FALSE(registry.Lookup("examplebot-2026", &name));
  EXPECT_TRUE(registry.HasKeyid("examplebot-2026"));
  EXPECT_TRUE(registry.LookupForSource("examplebot-2026", "crawler.example.com",
                                       nullptr, &name, &spec));
  EXPECT_EQ("ExampleBot", name);
  EXPECT_EQ("examplebot-2026@Crawler.Example.Com", spec);  // as written
  EXPECT_FALSE(registry.LookupForSource("examplebot-2026", "other.example.com",
                                        nullptr, &name, &spec));
  EXPECT_FALSE(
      registry.LookupForSource("examplebot-2026", "", nullptr, &name, &spec));
  const std::vector<std::string> others = {"CRAWLER.example.com"};
  EXPECT_TRUE(registry.LookupForSource("examplebot-2026", "other.example.com",
                                       &others, &name, &spec));
  // A keyid that ends in "@<source>" is written with the source twice.
  EXPECT_TRUE(registry.LookupForSource(
      "a@other.example.com", "other.example.com", nullptr, &name, &spec));
  EXPECT_EQ("AtBot", name);
  EXPECT_TRUE(
      registry.IsQualifiedKeySpec("examplebot-2026@crawler.example.com"));
  EXPECT_FALSE(registry.IsQualifiedKeySpec("plain-kid"));
  EXPECT_FALSE(registry.IsQualifiedKeySpec("mail@elsewhere.example"));

  // What could not be used.
  const std::vector<std::string> malformed = {
      "=NoKeyid", "nokid-name=", "noequals",
      "@other.example.com=NoKeyidBeforeSource"};
  EXPECT_EQ(malformed, diagnostics.malformed);
  // With two sources, an unqualified entry that is not in thumbprint form
  // names no key; the thumbprint entry and the qualified ones are fine.
  const std::vector<std::string> needs_source = {"plain-kid",
                                                 "mail@elsewhere.example"};
  EXPECT_EQ(needs_source, diagnostics.needs_source);
  // The entries that were read as keyid@source, for the record.
  const std::vector<std::string> read_as_qualified = {
      "examplebot-2026@Crawler.Example.Com",
      "a@other.example.com@other.example.com"};
  EXPECT_EQ(read_as_qualified, diagnostics.read_as_qualified);
  EXPECT_TRUE(diagnostics.shared_source.empty());

  // ForEach yields each entry's key spec as written.
  std::vector<std::string> specs;
  registry.ForEach([&](std::string_view k, std::string_view /*name*/) {
    specs.emplace_back(k);
  });
  const std::vector<std::string> want_specs = {
      "a@other.example.com@other.example.com",
      "examplebot-2026@Crawler.Example.Com", "mail@elsewhere.example",
      "plain-kid", kThumbprintShaped};
  EXPECT_EQ(want_specs, specs);
}

TEST(VerifiedBotsMapTest, OneSourceNeedsNoQualifier) {
  VerifiedBotRegistry registry;
  VerifiedBotsMapDiagnostics diagnostics;
  ParseVerifiedBotsMap("kid1=a, kid1=b, kid2@keys.example.com=c",
                       {"keys.example.com"}, &registry, &diagnostics);
  EXPECT_EQ(1u, registry.key_source_count());
  EXPECT_TRUE(diagnostics.malformed.empty());
  EXPECT_TRUE(diagnostics.needs_source.empty());
  std::string name;
  EXPECT_TRUE(registry.Lookup("kid1", &name));
  EXPECT_EQ("b", name);  // the later entry replaces the earlier one
  EXPECT_TRUE(registry.LookupForSource("kid2", "keys.example.com", nullptr,
                                       &name, nullptr));
  // No sources at all: every "@" is part of the keyid.
  VerifiedBotRegistry none;
  ParseVerifiedBotsMap("kid2@keys.example.com=c", std::vector<std::string>(),
                       &none, nullptr);
  EXPECT_TRUE(none.Lookup("kid2@keys.example.com", &name));
}

// With exactly one key source, an entry whose keyid ends in "@<that source>"
// keeps naming that keyid: both readings are registered, and neither can
// name another source's key because there is none.
TEST(VerifiedBotsMapTest, OneSourceKeepsKeyidsThatEndInTheSourceName) {
  const std::vector<std::string> one = {"keys.example.com"};
  VerifiedBotRegistry registry;
  VerifiedBotsMapDiagnostics diagnostics;
  ParseVerifiedBotsMap("crawler@keys.example.com=CrawlerBot", one, &registry,
                       &diagnostics);
  EXPECT_TRUE(diagnostics.needs_source.empty());

  auto classify = [&](std::string_view keyid) {
    VerifiedKey k;
    k.keyid = keyid;
    k.source = "keys.example.com";
    return ClassifyVerified(k, registry);
  };
  // The keyid as it was written before source names existed.
  Classification literal = classify("crawler@keys.example.com");
  EXPECT_EQ(Verdict::kVerifiedBot, literal.verdict);
  EXPECT_EQ("CrawlerBot", literal.bot_name);
  EXPECT_EQ("crawler@keys.example.com", literal.counter_key);
  // The keyid with the source read off it.
  Classification qualified = classify("crawler");
  EXPECT_EQ(Verdict::kVerifiedBot, qualified.verdict);
  EXPECT_EQ("CrawlerBot", qualified.bot_name);
  EXPECT_EQ("crawler@keys.example.com", qualified.counter_key);
  EXPECT_EQ(Verdict::kSignedAgent, classify("someone-else").verdict);

  // With a second source the entry is the qualified one only: the whole
  // text is not a keyid any more (and would not be applied if it were).
  const std::vector<std::string> two = {"keys.example.com",
                                        "other.example.com"};
  VerifiedBotRegistry registry_two;
  ParseVerifiedBotsMap("crawler@keys.example.com=CrawlerBot", two,
                       &registry_two, nullptr);
  std::string name;
  EXPECT_FALSE(registry_two.Lookup("crawler@keys.example.com", &name));
  EXPECT_TRUE(registry_two.LookupForSource("crawler", "keys.example.com",
                                           nullptr, &name, nullptr));
}

// A source name that stands for several key directories cannot qualify an
// entry, and makes every plain-kid entry need the thumbprint.
TEST(VerifiedBotsMapTest, NameSharedBySeveralDirectoriesCannotQualify) {
  KeySources sources;
  sources.names = {"keys.example.com", "other.example.com"};
  sources.shared_names = {"Keys.Example.Com"};
  EXPECT_FALSE(sources.single());
  EXPECT_TRUE(sources.IsSharedName("keys.example.com"));
  EXPECT_FALSE(sources.IsSharedName("other.example.com"));

  VerifiedBotRegistry registry;
  VerifiedBotsMapDiagnostics diagnostics;
  ParseVerifiedBotsMap(
      absl::StrCat("a@keys.example.com=SharedHostBot,",
                   "b@other.example.com=OtherBot,plain=PlainBot,",
                   kThumbprintShaped, "=ThumbBot"),
      sources, &registry, &diagnostics);
  EXPECT_EQ(std::vector<std::string>{"a@keys.example.com"},
            diagnostics.shared_source);
  EXPECT_EQ(std::vector<std::string>{"plain"}, diagnostics.needs_source);
  EXPECT_EQ(std::vector<std::string>{"b@other.example.com"},
            diagnostics.read_as_qualified);
  // The entry qualified with the shared name is not registered in any form.
  EXPECT_FALSE(registry.HasKeyid("a"));
  EXPECT_FALSE(registry.HasKeyid("a@keys.example.com"));
  std::string name;
  EXPECT_TRUE(registry.LookupForSource("b", "other.example.com", nullptr, &name,
                                       nullptr));
  EXPECT_NE(1u, registry.key_source_count());

  // One host, two directories on it: still not a single source.
  KeySources one_host;
  one_host.names = {"keys.example.com"};
  one_host.shared_names = {"keys.example.com"};
  EXPECT_FALSE(one_host.single());
  VerifiedBotRegistry registry_one_host;
  VerifiedBotsMapDiagnostics diagnostics_one_host;
  ParseVerifiedBotsMap("plain=PlainBot,a@keys.example.com=SharedHostBot",
                       one_host, &registry_one_host, &diagnostics_one_host);
  EXPECT_EQ(std::vector<std::string>{"plain"},
            diagnostics_one_host.needs_source);
  EXPECT_EQ(std::vector<std::string>{"a@keys.example.com"},
            diagnostics_one_host.shared_source);
  VerifiedKey k;
  k.keyid = "plain";
  k.source = "keys.example.com";
  EXPECT_EQ(Verdict::kSignedAgent,
            ClassifyVerified(k, registry_one_host).verdict);
  k.keyid = "a";
  EXPECT_EQ(Verdict::kSignedAgent,
            ClassifyVerified(k, registry_one_host).verdict);
}

TEST(VerifiedBotsMapTest, TrimsSpaceTabCrAndLf) {
  EXPECT_EQ("a b", TrimMapWhitespace(" \t\r\na b\n\r\t "));
  EXPECT_EQ("", TrimMapWhitespace(" \n"));
  EXPECT_EQ("\va\f", TrimMapWhitespace("\va\f"));
  VerifiedBotRegistry registry;
  ParseVerifiedBotsMap("\n kid1 \t=\r Bot \n,", {"keys.example.com"}, &registry,
                       nullptr);
  std::string name;
  EXPECT_TRUE(registry.Lookup("kid1", &name));
  EXPECT_EQ("Bot", name);
}

// The thumbprint of the verifying key is only needed when it can decide.
TEST(ClassifierTest, ThumbprintIsNeededOnlyWhenItCanDecide) {
  const std::vector<std::string> one = {"a.example"};
  const std::vector<std::string> two = {"a.example", "b.example"};
  const std::string map = absl::StrCat(kThumbprintShaped, "=ThumbBot,kid=K");
  VerifiedBotRegistry single;
  ParseVerifiedBotsMap(map, one, &single, nullptr);
  VerifiedBotRegistry several;
  ParseVerifiedBotsMap(map, two, &several, nullptr);
  EXPECT_FALSE(NeedsKeyThumbprint(kThumbprintShaped, single));
  EXPECT_TRUE(NeedsKeyThumbprint(kThumbprintShaped, several));
  EXPECT_FALSE(NeedsKeyThumbprint("kid", several));
  EXPECT_FALSE(NeedsKeyThumbprint("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA",
                                  several));
}

// The promotion rule, entry by entry.
TEST(ClassifierTest, EntryMustBeBoundToTheKeyThatVerified) {
  const std::vector<std::string> sources = {"a.example", "b.example"};
  const std::string thumbprint = kThumbprintShaped;
  const std::string other_thumbprint =
      "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";
  auto key = [&](std::string_view keyid, std::string_view source) {
    VerifiedKey k;
    k.keyid = keyid;
    k.thumbprint = thumbprint;
    k.source = source;
    return k;
  };

  VerifiedBotRegistry two;
  ParseVerifiedBotsMap(
      absl::StrCat("kid=KidBot,pinned@b.example=PinnedBot,", thumbprint,
                   "=ThumbBot,", other_thumbprint, "=OtherThumbBot,",
                   "both=Unqualified,both@a.example=FromA"),
      sources, &two, nullptr);

  // Unqualified kid entry, two sources: not applied, from either source.
  for (const char* source : {"a.example", "b.example", ""}) {
    Classification c = ClassifyVerified(key("kid", source), two);
    EXPECT_EQ(Verdict::kSignedAgent, c.verdict) << source;
    EXPECT_TRUE(c.bot_name.empty());
    // Counted apart from the entry it did not get.
    EXPECT_EQ(absl::StrCat(source, "\nkid"), c.counter_key);
  }
  // Qualified entry: only the key from that source.
  Classification pinned = ClassifyVerified(key("pinned", "B.Example"), two);
  EXPECT_EQ(Verdict::kVerifiedBot, pinned.verdict);
  EXPECT_EQ("PinnedBot", pinned.bot_name);
  EXPECT_EQ("pinned@b.example", pinned.counter_key);
  Classification not_pinned = ClassifyVerified(key("pinned", "a.example"), two);
  EXPECT_EQ(Verdict::kSignedAgent, not_pinned.verdict);
  EXPECT_TRUE(not_pinned.bot_name.empty());
  EXPECT_EQ("a.example\npinned", not_pinned.counter_key);
  // The same key bytes are also published by the pinned source.
  const std::vector<std::string> also_b = {"b.example"};
  VerifiedKey shared = key("pinned", "a.example");
  shared.other_sources = &also_b;
  EXPECT_EQ(Verdict::kVerifiedBot, ClassifyVerified(shared, two).verdict);
  // Thumbprint entry: the keyid must be the thumbprint of the key that
  // verified, from any source.
  Classification thumb = ClassifyVerified(key(thumbprint, "a.example"), two);
  EXPECT_EQ(Verdict::kVerifiedBot, thumb.verdict);
  EXPECT_EQ("ThumbBot", thumb.bot_name);
  EXPECT_EQ(thumbprint, thumb.counter_key);
  // A thumbprint-shaped keyid that is not this key's thumbprint is like any
  // other keyid: not applied with two sources.
  EXPECT_EQ(Verdict::kSignedAgent,
            ClassifyVerified(key(other_thumbprint, "a.example"), two).verdict);
  // A qualified entry is checked first; the unqualified one for the same
  // keyid stays subject to its own rule.
  Classification from_a = ClassifyVerified(key("both", "a.example"), two);
  EXPECT_EQ(Verdict::kVerifiedBot, from_a.verdict);
  EXPECT_EQ("FromA", from_a.bot_name);
  EXPECT_EQ(Verdict::kSignedAgent,
            ClassifyVerified(key("both", "b.example"), two).verdict);
  // A keyid that is not in the map is counted under the keyid, unless it
  // reads as the key spec of a qualified entry.
  Classification unlisted = ClassifyVerified(key("unlisted", "a.example"), two);
  EXPECT_EQ(Verdict::kSignedAgent, unlisted.verdict);
  EXPECT_EQ("unlisted", unlisted.counter_key);
  Classification spec_shaped =
      ClassifyVerified(key("pinned@b.example", "a.example"), two);
  EXPECT_EQ(Verdict::kSignedAgent, spec_shaped.verdict);
  EXPECT_EQ("a.example\npinned@b.example", spec_shaped.counter_key);

  // One source: an unqualified kid entry is applied, as before; a qualified
  // entry still only names a key from its source.
  VerifiedBotRegistry one;
  ParseVerifiedBotsMap("kid=KidBot,pinned@a.example=PinnedBot", {"a.example"},
                       &one, nullptr);
  Classification kid = ClassifyVerified(key("kid", "a.example"), one);
  EXPECT_EQ(Verdict::kVerifiedBot, kid.verdict);
  EXPECT_EQ("KidBot", kid.bot_name);
  EXPECT_EQ("kid", kid.counter_key);
  EXPECT_EQ(Verdict::kVerifiedBot,
            ClassifyVerified(key("pinned", "a.example"), one).verdict);
  EXPECT_EQ(Verdict::kSignedAgent,
            ClassifyVerified(key("pinned", ""), one).verdict);
}

// No per-signer counter key of a key that was not given a name equals the
// key spec of any map entry, so the counter documents never show a name next
// to a signer the map did not name.
TEST(ClassifierTest, CounterKeyNeverEqualsAnEntryThatDidNotNameTheKey) {
  const std::vector<std::string> sources = {"a.example", "b.example"};
  VerifiedBotRegistry registry;
  ParseVerifiedBotsMap("kid=KidBot,pinned@b.example=PinnedBot,x@y=Odd", sources,
                       &registry, nullptr);
  std::vector<std::string> specs;
  registry.ForEach([&](std::string_view k, std::string_view /*name*/) {
    specs.emplace_back(k);
  });
  ASSERT_EQ(3u, specs.size());
  for (const char* keyid :
       {"kid", "pinned", "pinned@b.example", "x@y", "x", "unlisted"}) {
    for (const char* source : {"a.example", "b.example"}) {
      VerifiedKey k;
      k.keyid = keyid;
      k.thumbprint = kThumbprintShaped;
      k.source = source;
      Classification c = ClassifyVerified(k, registry);
      if (c.verdict == Verdict::kVerifiedBot) continue;
      for (const std::string& spec : specs) {
        EXPECT_NE(spec, c.counter_key) << keyid << " from " << source;
      }
    }
  }
}

TEST(SignatureAgentHostTest, ReadsTheHostOfAnHttpsUrl) {
  auto host = [](std::string_view value) {
    return SignatureAgentHost({{"Signature-Agent", value}});
  };
  EXPECT_EQ("directory.example", host("\"https://directory.example/.well-known/"
                                      "http-message-signatures-directory\""));
  EXPECT_EQ("directory.example", host("\"https://Directory.Example\""));
  EXPECT_EQ("directory.example", host("\"HTTPS://directory.example:443/x\""));
  EXPECT_EQ("directory.example", host("\"https://directory.example?x=1\""));
  // The dictionary form.
  EXPECT_EQ("directory.example", host("agent1=\"https://directory.example\""));
  // Nothing usable.
  EXPECT_EQ("", host(""));
  EXPECT_EQ("", host("directory.example"));
  EXPECT_EQ("", host("\"directory.example\""));
  EXPECT_EQ("", host("\"http://directory.example\""));
  EXPECT_EQ("", host("\"https://\""));
  EXPECT_EQ("", host("\"https://user@directory.example\""));
  EXPECT_EQ("", host("\"https://[::1]/\""));
  EXPECT_EQ("", host("\"https://directory.example:port/\""));
  EXPECT_EQ("", host("\"https://directory.example\\\"\""));
  EXPECT_EQ("", host("\"https://directory.example"));
  EXPECT_EQ("", host("\"https://a.example\", \"https://b.example\""));
  EXPECT_EQ("a.example",
            host("\"https://a.example/1\", \"https://A.example/2\""));
  // Several field lines must agree; other fields are not read.
  EXPECT_EQ("",
            SignatureAgentHost({{"signature-agent", "\"https://a.example\""},
                                {"signature-agent", "\"https://b.example\""}}));
  EXPECT_EQ("a.example",
            SignatureAgentHost({{"user-agent", "\"https://b.example\""},
                                {"SIGNATURE-AGENT", "\"https://a.example\""}}));
  EXPECT_EQ("", SignatureAgentHost({}));
}

// The result of a verified request names the key source and the counter key.
TEST_F(VerifierTest, VerifiedResultCarriesKeySourceAndCounterKey) {
  WarmedKeyStore store;
  store.Put(WarmedKeyStore::StoreKey("wba", "a.example", kTestKeyId), pub_,
            now_ + 3600);
  const std::vector<std::string> hosts = {"a.example", "b.example"};
  MultiHostWarmedKeyDirectoryProvider provider(&store, "wba", hosts);

  RequestView req;
  std::string si, s;
  BuildSignedRequest(now_, &req, &si, &s);
  req.directory_host = {};

  VerifiedBotRegistry registry;
  ParseVerifiedBotsMap(absl::StrCat(kTestKeyId, "=ExampleBot"), hosts,
                       &registry, nullptr);
  VerifyResult plain = VerifyAndClassify(req, &provider, registry, now_);
  EXPECT_EQ(Verdict::kSignedAgent, plain.verdict) << "reason=" << plain.reason;
  EXPECT_EQ("a.example", plain.key_source);
  EXPECT_EQ(absl::StrCat("a.example\n", kTestKeyId), plain.counter_key);

  VerifiedBotRegistry qualified;
  ParseVerifiedBotsMap(absl::StrCat(kTestKeyId, "@a.example=ExampleBot"), hosts,
                       &qualified, nullptr);
  VerifyResult named = VerifyAndClassify(req, &provider, qualified, now_);
  EXPECT_EQ(Verdict::kVerifiedBot, named.verdict) << "reason=" << named.reason;
  EXPECT_EQ("ExampleBot", named.bot_name);
  EXPECT_EQ(absl::StrCat(kTestKeyId, "@a.example"), named.counter_key);

  VerifiedBotRegistry elsewhere;
  ParseVerifiedBotsMap(absl::StrCat(kTestKeyId, "@b.example=ExampleBot"), hosts,
                       &elsewhere, nullptr);
  VerifyResult unnamed = VerifyAndClassify(req, &provider, elsewhere, now_);
  EXPECT_EQ(Verdict::kSignedAgent, unnamed.verdict);
  EXPECT_TRUE(unnamed.bot_name.empty());

  // A request that does not verify carries neither.
  req.directory_host = {};
  const std::vector<std::string> none = {"c.example"};
  MultiHostWarmedKeyDirectoryProvider empty(&store, "wba", none);
  VerifyResult unknown = VerifyAndClassify(req, &empty, registry, now_);
  EXPECT_EQ(Verdict::kUnknown, unknown.verdict);
  EXPECT_TRUE(unknown.key_source.empty());
  EXPECT_TRUE(unknown.counter_key.empty());
}

// A `kid` written with JSON escapes names the same key as its literal form.
TEST(JwksTest, EscapedKidMatchesItsLiteralForm) {
  const char kX[] = "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";
  const std::string doc =
      absl::StrCat("{\"keys\":[{\"kty\":\"OKP\",\"crv\":\"Ed25519\",",
                   "\"kid\":\"\\u0062ot-\\u0031\",\"x\":\"", kX, "\"}]}");
  std::string raw;
  EXPECT_TRUE(ExtractEd25519Key(doc, "bot-1", &raw));
  EXPECT_EQ(32u, raw.size());
  // A key whose kid holds a control character is not loaded at all, not
  // even under its thumbprint.
  const std::string control =
      absl::StrCat("{\"keys\":[{\"kty\":\"OKP\",\"crv\":\"Ed25519\",",
                   "\"kid\":\"bot-1\\u0000\",\"x\":\"", kX, "\"}]}");
  EXPECT_FALSE(ExtractEd25519Key(control, "bot-1", &raw));
  EXPECT_FALSE(ExtractEd25519Key(control, Ed25519JwkThumbprint(kX), &raw));
  std::vector<std::pair<std::string, std::string>> all;
  EXPECT_EQ(0u, ExtractAllEd25519Keys(control, &all));
}

}  // namespace
}  // namespace webbotauth
}  // namespace pagespeed
