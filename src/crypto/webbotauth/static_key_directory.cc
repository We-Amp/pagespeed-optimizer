// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Ported from mod_pagespeed
// pagespeed/kernel/webbotauth/static_key_directory.cc @ 8e15a19ce
// (2026-07-02). Keep logic in sync manually; the RFC 9421/8941 core is
// standards-frozen.

#include "src/crypto/webbotauth/static_key_directory.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "src/crypto/webbotauth/jwks.h"

namespace pagespeed {
namespace webbotauth {

StaticKeyDirectory::StaticKeyDirectory(std::string_view jwks_document)
    : empty_(jwks_document.empty()) {
  bool single_jwk = false;
  ParseEd25519Keys(jwks_document, &keys_, &single_jwk);
  single_jwk_ = single_jwk;
}

KeyLookupResult StaticKeyDirectory::GetKey(std::string_view /*host*/,
                                           std::string_view keyid,
                                           int64_t /*now_unix_sec*/) {
  if (empty_ || keyid.empty()) {
    return KeyLookupResult::NotFound();
  }
  const DirectoryKey* match = FindDirectoryKey(keys_, keyid);
  // Single-JWK shape: a missing kid is the documented operator convenience.
  if (match == nullptr && single_jwk_ &&
      SingleKidlessKeyMatches(keys_, keyid)) {
    match = &keys_[0];
  }
  if (match == nullptr) return KeyLookupResult::NotFound();
  return KeyLookupResult::Found(match->raw_key_32, kKeySourceFile);
}

}  // namespace webbotauth
}  // namespace pagespeed
