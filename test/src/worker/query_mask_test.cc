// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/worker/query_mask.h"

#include <string>

#include "gtest/gtest.h"

namespace pagespeed {
namespace {

TEST(QueryMaskTest, KeepsAUrlWithoutAQuery) {
  EXPECT_EQ(MaskQueryValues(""), "");
  EXPECT_EQ(MaskQueryValues("/a/b.css"), "/a/b.css");
}

TEST(QueryMaskTest, MasksEveryValueAndKeepsTheNames) {
  EXPECT_EQ(MaskQueryValues("/p?id=42&name=x"), "/p?id=***&name=***");
  EXPECT_EQ(MaskQueryValues("https://h/p?id=42"), "https://h/p?id=***");
  EXPECT_EQ(MaskQueryValues("/p?a[0].b-c_d~e=1&_x=2"),
            "/p?a[0].b-c_d~e=***&_x=***");
  EXPECT_EQ(MaskQueryValues("/p?a=1=2;b=3"), "/p?a=***;b=***");
}

TEST(QueryMaskTest, MasksAPartWithoutAName) {
  EXPECT_EQ(MaskQueryValues("/p?abc123"), "/p?***");
  EXPECT_EQ(MaskQueryValues("/p?=abc&x"), "/p?***&***");
  EXPECT_EQ(MaskQueryValues("/p?a1;b=2"), "/p?***;b=***");
  EXPECT_EQ(MaskQueryValues("/p?b=2;a1&c=3"), "/p?b=***;***&c=***");
}

// Text that ends in '=' may be a value with padding, not a name.
TEST(QueryMaskTest, MasksAPartThatEndsInEqualsSigns) {
  EXPECT_EQ(MaskQueryValues("/p?a="), "/p?***");
  EXPECT_EQ(MaskQueryValues("/p?dG9rZW4="), "/p?***");
  EXPECT_EQ(MaskQueryValues("/p?c2VjcmV0MQ=="), "/p?***");
  EXPECT_EQ(MaskQueryValues("/p?c2VjcmV0MQ==&a=1"), "/p?***&a=***");
  EXPECT_EQ(MaskQueryValues("/p?c2VjcmV0MQ==;a=1"), "/p?***;a=***");
  EXPECT_EQ(MaskQueryValues("/p?a==1"), "/p?***");
}

TEST(QueryMaskTest, MasksANameThatMayBeAValue) {
  for (const char* url :
       {"/p?id%3Dsecret=1", "/p?a%26b=1", "/p?a%3Bb=1", "/p?ab+cd=1",
        "/p?ab/cd=1", "/p?12345=1", "/p?me@example.com=1", "/p?a b=1",
        "/p?a\xC3\xA9=1"}) {
    EXPECT_EQ(MaskQueryValues(url), "/p?***") << url;
  }
}

TEST(QueryMaskTest, MasksALongName) {
  EXPECT_EQ(MaskQueryValues("/p?" + std::string(32, 'a') + "=1"),
            "/p?" + std::string(32, 'a') + "=***");
  EXPECT_EQ(MaskQueryValues("/p?" + std::string(33, 'a') + "=1"), "/p?***");
}

TEST(QueryMaskTest, KeepsTheSeparators) {
  EXPECT_EQ(MaskQueryValues("/p?"), "/p?");
  EXPECT_EQ(MaskQueryValues("/p?&a=1&&b=2&"), "/p?&a=***&&b=***&");
  EXPECT_EQ(MaskQueryValues("/p?;a=1;&b=2;"), "/p?;a=***;&b=***;");
}

TEST(QueryMaskTest, MasksAfterTheFirstQuestionMark) {
  EXPECT_EQ(MaskQueryValues("/p?next=/q?id=1"), "/p?next=***");
}

// A console that shows a masked URL may mask it again.
TEST(QueryMaskTest, KeepsAMaskedUrl) {
  for (const char* url : {"/p?id=42&x", "/p?dG9rZW4=;b=1"}) {
    const std::string masked = MaskQueryValues(url);
    EXPECT_EQ(MaskQueryValues(masked), masked);
  }
}

}  // namespace
}  // namespace pagespeed
