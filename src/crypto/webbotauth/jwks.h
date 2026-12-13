// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Ported from mod_pagespeed pagespeed/kernel/webbotauth/jwks.h
// @ 8e15a19ce (2026-07-02). Keep logic in sync manually; the RFC 9421/8941
// core is standards-frozen.
//
// Parse a JWKS document (`{"keys":[ ... ]}`) or a single JWK and extract the
// raw 32-byte Ed25519 public key for a given keyid (a `kid` or an RFC 7638
// JWK thumbprint). Only OKP/Ed25519 keys are accepted; the `x` member is
// base64url-decoded to exactly 32 bytes.
//
// A small, tolerant JSON scanner restricted to the JWK shape is used (objects,
// string members, arrays of objects). It never throws and never reads out of
// bounds; anything it cannot parse yields a not-found result.

#ifndef PAGESPEED_SRC_CRYPTO_WEBBOTAUTH_JWKS_H_
#define PAGESPEED_SRC_CRYPTO_WEBBOTAUTH_JWKS_H_

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pagespeed {
namespace webbotauth {

// One OKP/Ed25519 public key read from a key directory.
struct DirectoryKey {
  std::string kid;         // the JWK "kid" member; empty when absent
  std::string thumbprint;  // RFC 7638 JWK SHA-256 thumbprint, base64url
  std::string raw_key_32;  // the 32-byte Ed25519 public key
};

// The RFC 7638 JWK SHA-256 thumbprint of an OKP/Ed25519 key whose `x` member
// is `x_member` (RFC 8037 Appendix A.3): base64url, unpadded, of the SHA-256
// of {"crv":"Ed25519","kty":"OKP","x":"<x_member>"}. The Web Bot Auth
// architecture draft makes this the signature's `keyid`, and key directories
// are not required to carry a `kid`.
std::string Ed25519JwkThumbprint(std::string_view x_member);

// Read every valid OKP/Ed25519 key in `jwks_document` (a `{"keys":[...]}` JWKS
// or a single JWK), appending each to *out with its thumbprint computed. Keys
// are kept with or without a `kid`. JSON string escapes, \uXXXX included, are
// decoded, so an escaped member compares equal to its literal form. Malformed
// entries, other key types, keys whose `kid` holds a control character
// (0x00-0x1F, 0x7F), and
// `x` values that do not decode to 32 bytes are skipped; parsing stops at the
// first structurally malformed array entry, keeping what came before it. If
// `single_jwk` is non-null it is set to true when the document is a single
// JWK rather than a JWKS. Never throws. Returns the number of keys appended.
size_t ParseEd25519Keys(std::string_view jwks_document,
                        std::vector<DirectoryKey>* out,
                        bool* single_jwk = nullptr);

// True when `s` has the form of an RFC 7638 SHA-256 thumbprint: exactly 43
// base64url characters. A `kid` of this form that is not the key's own
// thumbprint is ignored when a directory is read.
bool IsJwkThumbprintShaped(std::string_view s);

// The key in `keys` that `keyid` names, or nullptr. A key whose thumbprint
// equals `keyid` wins; otherwise a key whose `kid` equals `keyid`. A key is
// never chosen because it lacks a `kid`, and a keyid in thumbprint form only
// ever matches the key it is the thumbprint of.
const DirectoryKey* FindDirectoryKey(const std::vector<DirectoryKey>& keys,
                                     std::string_view keyid);

// True when `keys` is exactly one key without a `kid` and the single-JWK
// convenience may resolve `keyid` to it: any keyid, except one in thumbprint
// form that is not that key's thumbprint.
bool SingleKidlessKeyMatches(const std::vector<DirectoryKey>& keys,
                             std::string_view keyid);

// On success, *raw_key_32 receives the 32-byte Ed25519 public key and returns
// true. `kid` is the signature's keyid: it matches a key's RFC 7638 thumbprint or
// its `kid` member (see FindDirectoryKey). A single JWK without a `kid`
// matches as SingleKidlessKeyMatches allows (the operator-local single-key
// convenience). Returns false if no key matches, or the document is
// malformed, or `x` does not decode to 32 bytes.
bool ExtractEd25519Key(std::string_view jwks_document, std::string_view kid,
                       std::string* raw_key_32);

// Append (keyid, raw_key_32) pairs for every keyid that names one of `keys`:
// each key's RFC 7638 thumbprint, then each key's `kid` when present unless
// that string was already emitted (a thumbprint takes precedence, and the
// first key wins among duplicates, as in FindDirectoryKey). Returns the
// number of pairs appended.
size_t AppendKeyIdPairs(const std::vector<DirectoryKey>& keys,
                        std::vector<std::pair<std::string, std::string>>* out);

// Enumerate every OKP/Ed25519 key in `jwks_document` under every keyid that
// names it (ParseEd25519Keys followed by AppendKeyIdPairs). This is the
// whole-directory-per-host read the background warmer uses to populate the
// key store from one fetch (D2): the request path then resolves each keyid
// store-only, never fetching. A key without a `kid` is stored under its
// thumbprint only. Malformed entries, non-OKP/Ed25519 keys, and `x` values
// that do not decode to 32 bytes are skipped. Never throws. Returns the number
// of pairs appended.
size_t ExtractAllEd25519Keys(
    std::string_view jwks_document,
    std::vector<std::pair<std::string, std::string>>* out);

}  // namespace webbotauth
}  // namespace pagespeed

#endif  // PAGESPEED_SRC_CRYPTO_WEBBOTAUTH_JWKS_H_
