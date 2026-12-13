// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Ported from mod_pagespeed
// pagespeed/kernel/webbotauth/rsl_cap_validator.cc @
// f6c24e8d34ba0c58acb22d626f6213d666d73e41 (2026-07-04; AgentPass A3).
// Keep logic in sync manually; reviewers diff this against the 1.15 source.

#include "src/crypto/webbotauth/rsl_cap_validator.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "absl/strings/match.h"
#include "ed25519.h"  // NOLINT(build/include_subdir)
#include "src/crypto/webbotauth/key_directory.h"
#include "src/crypto/webbotauth/rsl_cap_token.h"

namespace pagespeed {
namespace webbotauth {

namespace {
// RFC 8032 Ed25519: 32-byte public key, 64-byte signature.
const size_t kEd25519PublicKeyBytes = 32;
const size_t kEd25519SignatureBytes = 64;

bool VectorContains(const std::vector<std::string>& haystack,
                    std::string_view needle) {
  for (const std::string& v : haystack) {
    if (std::string_view(v) == needle) {
      return true;
    }
  }
  return false;
}
}  // namespace

const char RslCapValidator::kSchemePrefix[] = "License ";

RslCapValidator::RslCapValidator(KeyDirectoryProvider* provider)
    : provider_(provider) {}

RslCapStatus RslCapValidator::Validate(std::string_view auth_header,
                                       std::string_view requested_license,
                                       std::string_view requested_scope,
                                       std::string_view directory_host,
                                       int64_t now_unix_sec,
                                       RslCapToken* out_token) const {
  RslCapToken local;
  RslCapToken* token = (out_token != nullptr) ? out_token : &local;
  *token = RslCapToken();

  // 1. Require the "License " scheme prefix; strip it to get the compact token.
  if (!absl::StartsWith(auth_header, kSchemePrefix)) {
    return RslCapStatus::kNoToken;
  }
  std::string_view compact = auth_header;
  compact.remove_prefix(std::strlen(kSchemePrefix));
  if (compact.empty()) {
    return RslCapStatus::kNoToken;
  }

  // 2-4. Parse + strict header check (typ=="RSL-CAP", alg=="EdDSA", kid). The
  //      parser also base64url-decodes all 3 segments and rejects alg-confusion
  //      (alg "none"/"HS256"/... never reaches any verify).
  if (ParseRslCapToken(compact, token) != RslCapParseStatus::kOk) {
    return RslCapStatus::kMalformed;
  }

  // 5. Resolve the issuer key by kid via the WS3 KeyDirectoryProvider. The
  //    provider may be a static trusted-key set and/or a warmed store (whose
  //    off-allowlist / empty-directory results are already kError/kNotFound,
  //    with NO network fetch on the request path). `directory_host` is
  //    operator-mapped, NOT request-derived (plane-split). Any non-kFound
  //    result => kUnknownIssuer.
  if (provider_ == nullptr) {
    return RslCapStatus::kUnknownIssuer;
  }
  KeyLookupResult key =
      provider_->GetKey(directory_host, token->kid, now_unix_sec);
  if (key.status != KeyLookupResult::kFound) {
    return RslCapStatus::kUnknownIssuer;
  }
  if (key.raw_key_32.size() != kEd25519PublicKeyBytes) {
    return RslCapStatus::kBadSignature;
  }

  // 6. Verify the Ed25519 signature over the ORIGINAL received signing input
  //    (never re-encoded). This runs BEFORE expiry/authorization so a tampered
  //    exp or lic[]/scope[] can never influence those checks. Same call shape
  //    as verifier.cc (sig, msg, msg_len, pub).
  if (token->signature_bytes.size() != kEd25519SignatureBytes) {
    return RslCapStatus::kBadSignature;
  }
  int ok = ed25519_verify(
      reinterpret_cast<const unsigned char*>(token->signature_bytes.data()),
      reinterpret_cast<const unsigned char*>(token->signing_input.data()),
      token->signing_input.size(),
      reinterpret_cast<const unsigned char*>(key.raw_key_32.data()));
  if (ok != 1) {
    return RslCapStatus::kBadSignature;
  }
  token->key_source = std::move(key.source);
  token->key_other_sources = std::move(key.other_sources);

  // 7-8. Expiry. exp is unix seconds; compare against the supplied clock.
  if (token->exp <= now_unix_sec) {
    return RslCapStatus::kExpired;
  }

  // 9. Authorize: the requested license MUST be in lic[] AND the requested
  //    scope MUST be in scope[]. Empty requested fields are treated as
  //    "not granted" (fail-closed) to avoid an empty-request bypass.
  if (requested_license.empty() || requested_scope.empty()) {
    return RslCapStatus::kUnlicensed;
  }
  if (VectorContains(token->lic, requested_license) &&
      VectorContains(token->scope, requested_scope)) {
    return RslCapStatus::kAuthorized;
  }
  return RslCapStatus::kUnlicensed;
}

RslCapIssuerPin ParseRslCapIssuerPin(
    std::string_view pin, const std::vector<std::string>& source_names) {
  KeySources sources;
  sources.names = source_names;
  return ParseRslCapIssuerPin(pin, sources);
}

RslCapIssuerPin ParseRslCapIssuerPin(std::string_view pin,
                                     const KeySources& sources) {
  RslCapIssuerPin out;
  out.text = std::string(pin);
  out.source_count = sources.count();
  const size_t at = pin.rfind('@');
  if (at != std::string_view::npos && at > 0) {
    const std::string* written = nullptr;
    if (sources.IsName(pin.substr(at + 1), &written)) {
      out.issuer = std::string(pin.substr(0, at));
      out.source = *written;
      out.shared_source = sources.IsSharedName(*written);
      return out;
    }
  }
  out.issuer = std::string(pin);
  return out;
}

RslCapStatus ApplyRslCapIssuerPin(RslCapStatus status, const RslCapToken& token,
                                  const RslCapIssuerPin& pin) {
  if (status != RslCapStatus::kAuthorized || pin.empty()) return status;
  if (pin.shared_source) return RslCapStatus::kUnknownIssuer;
  if (pin.source.empty()) {
    // Unqualified: the pinned issuer's keys are the one configured source's.
    return token.iss == pin.issuer && pin.source_count == 1
               ? status
               : RslCapStatus::kUnknownIssuer;
  }
  // One source: the issuer may just as well be the whole pin as written.
  if (pin.source_count == 1 && token.iss == pin.text) return status;
  if (token.iss != pin.issuer) return RslCapStatus::kUnknownIssuer;
  if (absl::EqualsIgnoreCase(token.key_source, pin.source)) return status;
  for (const std::string& other : token.key_other_sources) {
    if (absl::EqualsIgnoreCase(other, pin.source)) return status;
  }
  return RslCapStatus::kUnknownIssuer;
}

int RslCapStatusToHttpStatus(RslCapStatus status) {
  // No `default:` so a future enum value is caught by -Werror=switch; the
  // trailing return after the switch is the fail-closed safety net.
  switch (status) {
    case RslCapStatus::kAuthorized:
      return 0;  // allow: no enforcement response
    case RslCapStatus::kUnlicensed:
      return 402;  // valid identity, license/scope ungranted
    case RslCapStatus::kNoToken:
    case RslCapStatus::kMalformed:
    case RslCapStatus::kUnknownIssuer:
    case RslCapStatus::kBadSignature:
    case RslCapStatus::kExpired:
      return 401;  // no valid licensed identity
  }
  return 401;  // fail closed
}

}  // namespace webbotauth
}  // namespace pagespeed
