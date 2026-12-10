// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// In sync with mod_pagespeed pagespeed/kernel/webbotauth/verifier.cc @
// 626ddfa95 (2026-07-03). Keep logic in sync manually; the RFC 9421/8941 core
// is standards-frozen. Extends the original core (upstreamed to 1.15 in
// the 1.15 line): tag selection + HTTP field covered components
// (see verifier.h).

#include "src/crypto/webbotauth/verifier.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ed25519.h"  // NOLINT(build/include_subdir)
#include "src/crypto/webbotauth/base64.h"
#include "src/crypto/webbotauth/classifier.h"
#include "src/crypto/webbotauth/header_parser.h"
#include "src/crypto/webbotauth/jwks.h"
#include "src/crypto/webbotauth/key_directory.h"
#include "src/crypto/webbotauth/signature_base.h"

namespace pagespeed {
namespace webbotauth {

namespace {

VerifyResult Unknown(const char* reason) {
  VerifyResult r;
  r.verdict = Verdict::kUnknown;
  r.reason = reason;
  return r;
}

// RFC 9421 created/expires freshness check. Fails closed on anything stale or
// future-dated beyond allowed skew.
bool TimestampsFresh(const SignatureRequest& sig, int64_t now) {
  // A signature with neither created nor expires has no bounded lifetime and
  // is replayable forever; require at least one (RFC 9421 / Web Bot Auth
  // practice expect `created`). Fail closed.
  if (!sig.has_created && !sig.has_expires) return false;
  if (sig.has_created) {
    if (sig.created > now + kMaxClockSkewSec) return false;  // future-dated
    if (!sig.has_expires) {
      // No explicit expiry: bound the acceptable age.
      if (now - sig.created > kMaxSignatureAgeSec) return false;
    }
  }
  if (sig.has_expires) {
    if (now > sig.expires + kMaxClockSkewSec) return false;  // expired
  }
  return true;
}

// The host of an https URL (lower-cased, without port), or empty when `url`
// is not a plain https URL with a host.
std::string HttpsUrlHost(std::string_view url) {
  constexpr std::string_view kScheme = "https://";
  if (url.size() <= kScheme.size()) return {};
  for (size_t i = 0; i < kScheme.size(); ++i) {
    char c = url[i];
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (c != kScheme[i]) return {};
  }
  std::string_view authority = url.substr(kScheme.size());
  authority = authority.substr(0, authority.find_first_of("/?#"));
  // Userinfo and IP literals in brackets are not directory hosts we match.
  if (authority.find_first_of("@[]") != std::string_view::npos) return {};
  const size_t colon = authority.find(':');
  if (colon != std::string_view::npos) {
    const std::string_view port = authority.substr(colon + 1);
    for (char c : port) {
      if (c < '0' || c > '9') return {};
    }
    authority = authority.substr(0, colon);
  }
  std::string host;
  host.reserve(authority.size());
  for (char c : authority) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                    c == '-' || c == '.' || c == '_';
    if (c >= 'A' && c <= 'Z') {
      host.push_back(static_cast<char>(c - 'A' + 'a'));
    } else if (ok) {
      host.push_back(c);
    } else {
      return {};
    }
  }
  return host;
}

}  // namespace

std::string SignatureAgentHost(const std::vector<HeaderField>& fields) {
  std::string host;
  for (const HeaderField& field : fields) {
    if (!EqualsIgnoreAsciiCase(field.name, "signature-agent")) continue;
    // The value is an sf-string or a dictionary of sf-strings; read every
    // quoted string. An escape, an unterminated string, a string that is not
    // an https URL, or two different hosts leave no usable host.
    std::string_view v = field.value;
    size_t pos = 0;
    while ((pos = v.find('"', pos)) != std::string_view::npos) {
      const size_t end = v.find('"', pos + 1);
      if (end == std::string_view::npos) return {};
      const std::string_view quoted = v.substr(pos + 1, end - pos - 1);
      pos = end + 1;
      if (quoted.find('\\') != std::string_view::npos) return {};
      std::string h = HttpsUrlHost(quoted);
      if (h.empty()) return {};
      if (host.empty()) {
        host = std::move(h);
      } else if (host != h) {
        return {};
      }
    }
  }
  return host;
}

VerifyResult VerifyAndClassify(const RequestView& req,
                               KeyDirectoryProvider* provider,
                               const VerifiedBotRegistry& registry,
                               int64_t now_unix_sec) {
  // 1. No signature headers at all => a plain (human / non-signing) request.
  //    A spoofed User-Agent alone earns no trust: it never reaches the signed
  //    tiers below.
  if (req.signature_input.empty() && req.signature.empty()) {
    VerifyResult r;
    r.verdict = Verdict::kHuman;
    r.reason = "no-signature";
    return r;
  }
  // Present-but-empty one side, or any partial state, is treated strictly.
  if (req.signature_input.empty() || req.signature.empty()) {
    return Unknown("partial-signature-headers");
  }

  // 2. Parse + validate the headers into the supported profile, selecting
  //    the first web-bot-auth-tagged signature.
  SignatureRequest sig;
  std::string reason;
  ParseStatus status =
      ParseSignatureHeaders(req.signature_input, req.signature, &sig, &reason);
  if (status == ParseStatus::kNoWebBotAuthSignature) {
    // Parseable signature material, but none of it is tagged "web-bot-auth":
    // some OTHER signing scheme (e.g. a CDN signature). NOT web-bot-auth
    // material -- classify exactly as an unsigned request (not invalid).
    VerifyResult r;
    r.verdict = Verdict::kHuman;
    r.reason = "no-web-bot-auth-signature";
    return r;
  }
  if (status != ParseStatus::kOk) {
    VerifyResult r = Unknown("parse-failed");
    r.reason = reason;
    return r;
  }

  // 2b. Web Bot Auth architecture draft section 4.2: a Signature-Agent
  //     header, when sent, MUST be covered by the signature -- an uncovered
  //     Signature-Agent could be swapped in transit without breaking the
  //     signature. Fail closed. (@authority coverage is enforced by the
  //     header parser.)
  bool has_signature_agent_field = false;
  for (const HeaderField& field : req.fields) {
    if (EqualsIgnoreAsciiCase(field.name, "signature-agent")) {
      has_signature_agent_field = true;
      break;
    }
  }
  if (has_signature_agent_field) {
    bool agent_covered = false;
    for (const std::string& c : sig.covered) {
      if (c == "signature-agent") {
        agent_covered = true;
        break;
      }
    }
    if (!agent_covered) {
      VerifyResult r = Unknown("signature-agent-not-covered");
      r.keyid = sig.keyid;
      return r;
    }
  }

  // 3. Freshness.
  if (!TimestampsFresh(sig, now_unix_sec)) {
    VerifyResult r = Unknown("stale-or-future-signature");
    r.keyid = sig.keyid;
    return r;
  }

  // 4. Resolve the signer's public key via the injectable provider. The host
  //    is operator-mapped (NOT request-controlled). A Signature-Agent field
  //    (covered, per 2b) is passed as a hint only: a provider that reads
  //    several configured key sources may read just the one it names, and
  //    never anything the operator did not configure. Any provider error (off
  //    allowlist / SSRF refusal / fetch failure / not found / a keyid that
  //    names different keys in several sources) -> kUnknown.
  if (provider == nullptr) {
    return Unknown("no-provider");
  }
  const std::string agent_host = has_signature_agent_field
                                     ? SignatureAgentHost(req.fields)
                                     : std::string();
  KeyLookupResult key = provider->GetKeyWithSourceHint(
      req.directory_host, sig.keyid, now_unix_sec, agent_host);
  if (key.status != KeyLookupResult::kFound) {
    const char* why = "key-lookup-error";
    if (key.status == KeyLookupResult::kNotFound) why = "key-not-found";
    if (key.status == KeyLookupResult::kAmbiguous) why = "ambiguous-keyid";
    VerifyResult r = Unknown(why);
    r.keyid = sig.keyid;
    return r;
  }
  if (key.raw_key_32.size() != 32) {
    VerifyResult r = Unknown("bad-key-length");
    r.keyid = sig.keyid;
    return r;
  }

  // 5. Rebuild the canonical signature base and verify with the reused
  //    @ed25519 primitive (same dep as src/crypto license verification; NOT
  //    the license token schema).
  BaseRequestView brv;
  brv.method = req.method;
  brv.authority = req.authority;
  brv.path = req.path;
  brv.fields = req.fields;
  std::string base;
  if (!BuildSignatureBase(brv, sig.covered, sig.signature_params_value,
                          &base)) {
    // A covered field component is absent from the request (or an unknown
    // derived component slipped through): the base cannot be constructed, so
    // the signature can never verify. Fail closed.
    VerifyResult r = Unknown("missing-covered-field");
    r.keyid = sig.keyid;
    return r;
  }

  if (sig.signature_bytes.size() != 64) {
    VerifyResult r = Unknown("signature-not-64-bytes");
    r.keyid = sig.keyid;
    return r;
  }

  int ok = ed25519_verify(
      reinterpret_cast<const unsigned char*>(sig.signature_bytes.data()),
      reinterpret_cast<const unsigned char*>(base.data()), base.size(),
      reinterpret_cast<const unsigned char*>(key.raw_key_32.data()));
  if (ok != 1) {
    VerifyResult r = Unknown("signature-verify-failed");
    r.keyid = sig.keyid;
    return r;
  }

  // 6. Cryptographically valid -> classify signed-agent vs verified-bot. The
  //    registry entry must be bound to the key that verified: pass the
  //    source it came from and, when the decision can depend on it, the
  //    key's own RFC 7638 thumbprint (computed from its bytes, not read from
  //    a directory).
  std::string thumbprint;
  if (NeedsKeyThumbprint(sig.keyid, registry)) {
    thumbprint = Ed25519JwkThumbprint(Base64UrlEncodeUnpadded(key.raw_key_32));
  }
  VerifiedKey verified_key;
  verified_key.keyid = sig.keyid;
  verified_key.thumbprint = thumbprint;
  verified_key.source = key.source;
  verified_key.other_sources = &key.other_sources;
  Classification c = ClassifyVerified(verified_key, registry);
  VerifyResult r;
  r.verdict = c.verdict;
  r.keyid = sig.keyid;
  r.bot_name = std::move(c.bot_name);
  r.key_source = std::move(key.source);
  r.counter_key = std::move(c.counter_key);
  r.reason = "verified";
  return r;
}

}  // namespace webbotauth
}  // namespace pagespeed
