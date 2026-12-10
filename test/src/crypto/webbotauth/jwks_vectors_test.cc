// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Runs the key-directory parser over testdata/jwks_vectors.json, the vectors
// for JSON string escapes and control characters in a JWK `kid`. The same
// file is kept, byte for byte, with the mod_pagespeed key-directory parser's
// tests, so both parsers read a directory the same way.
//
// Each vector is {"name", "jwks_b64url", "kids_hex"}: the JWKS document
// (base64url, unpadded) and, in document order, the decoded `kid` (lowercase
// hex of its bytes; "" for a key without one) of every key the parser must
// accept. A key it must skip is absent.

#include <cstddef>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "absl/strings/escaping.h"
#include "gtest/gtest.h"
#include "nlohmann/json.hpp"
#include "src/crypto/webbotauth/base64.h"
#include "src/crypto/webbotauth/jwks.h"

namespace pagespeed {
namespace webbotauth {
namespace {

const char kVectorsPath[] =
    "test/src/crypto/webbotauth/testdata/jwks_vectors.json";

TEST(JwksVectorsTest, ParserAcceptsExactlyTheListedKids) {
  std::ifstream file(kVectorsPath, std::ios::binary);
  ASSERT_TRUE(file.good()) << "cannot open " << kVectorsPath;
  std::stringstream buffer;
  buffer << file.rdbuf();
  const nlohmann::json doc =
      nlohmann::json::parse(buffer.str(), nullptr, /*allow_exceptions=*/false);
  ASSERT_TRUE(doc.is_object());
  ASSERT_TRUE(doc.contains("vectors"));
  const nlohmann::json& vectors = doc["vectors"];
  ASSERT_TRUE(vectors.is_array());
  ASSERT_GE(vectors.size(), 20u);

  for (const nlohmann::json& vector : vectors) {
    const std::string name = vector.value("name", "");
    SCOPED_TRACE(name);
    std::string jwks;
    ASSERT_TRUE(Base64UrlDecode(vector.value("jwks_b64url", ""), &jwks));
    std::vector<std::string> want;
    for (const nlohmann::json& kid : vector["kids_hex"]) {
      want.push_back(kid.get<std::string>());
    }

    std::vector<DirectoryKey> keys;
    ParseEd25519Keys(jwks, &keys);
    std::vector<std::string> got;
    got.reserve(keys.size());
    for (const DirectoryKey& key : keys) {
      got.push_back(absl::BytesToHexString(key.kid));
    }
    EXPECT_EQ(want, got);
  }
}

}  // namespace
}  // namespace webbotauth
}  // namespace pagespeed
