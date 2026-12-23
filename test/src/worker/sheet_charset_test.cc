// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/worker/sheet_charset.h"

#include <string>
#include <string_view>

#include "gtest/gtest.h"

namespace pagespeed {
namespace {

constexpr std::string_view kUtf8Css = ".a:before{content:\"\xC3\xA9\"}";

bool Fits(std::string_view type, std::string_view css, std::string page) {
  return SheetFitsPageCharset(type, css, [&] { return page; });
}

TEST(SheetCharsetTest, ReadsTheContentTypeParameter) {
  EXPECT_EQ(CharsetOfContentType("text/css"), "");
  EXPECT_EQ(CharsetOfContentType("text/css; charset=UTF-8"), "utf-8");
  EXPECT_EQ(CharsetOfContentType("text/css;x=1; Charset = \"Latin1\" ;y"),
            "windows-1252");
  EXPECT_EQ(CharsetOfContentType("text/css; charset=Shift_JIS"), "shift_jis");
}

TEST(SheetCharsetTest, TheSheetsNamesInABrowsersOrder) {
  EXPECT_EQ(DeclaredSheetCharset("text/css", ".a{}"), "");
  EXPECT_EQ(DeclaredSheetCharset("text/css", "@charset \"latin1\";.a{}"),
            "windows-1252");
  EXPECT_EQ(DeclaredSheetCharset("text/css", "@charset \"utf-16\";"), "utf-8");
  EXPECT_EQ(DeclaredSheetCharset("text/css; charset=koi8-r",
                                 "@charset \"utf-8\";.a{}"),
            "koi8-r");
  EXPECT_EQ(
      DeclaredSheetCharset("text/css; charset=koi8-r", "\xEF\xBB\xBF.a{}"),
      "utf-8");
  // Not the form a browser reads.
  EXPECT_EQ(DeclaredSheetCharset("", " @charset \"latin1\";"), "");
  EXPECT_EQ(DeclaredSheetCharset("", "@charset 'latin1';"), "");
}

TEST(SheetCharsetTest, AnAsciiSheetFitsEveryPage) {
  EXPECT_TRUE(SheetFitsPageCharset("text/css; charset=koi8-r", ".a{}", [] {
    ADD_FAILURE() << "the page's encoding does not matter here";
    return std::string();
  }));
}

TEST(SheetCharsetTest, ASheetThatNamesNoneIsReadAsThePage) {
  EXPECT_TRUE(Fits("text/css", kUtf8Css, "utf-8"));
  EXPECT_TRUE(Fits("text/css", kUtf8Css, "windows-1252"));
  EXPECT_TRUE(Fits("text/css", kUtf8Css, ""));
}

// A sheet that names no encoding is read in that of the sheet importing it.
TEST(SheetCharsetTest, AnImportingSheetHasToMatchEvenInAscii) {
  constexpr std::string_view kImports = "@import \"a.css\";.a{}";
  EXPECT_FALSE(Fits("text/css; charset=iso-8859-1", kImports, "utf-8"));
  EXPECT_FALSE(Fits("text/css; charset=utf-8", kImports, ""));
  EXPECT_TRUE(Fits("text/css; charset=utf-8", kImports, "utf-8"));
  EXPECT_TRUE(Fits("text/css", kImports, "utf-8"));
}

TEST(SheetCharsetTest, ASheetInAnotherEncodingDoesNotFit) {
  EXPECT_TRUE(Fits("text/css; charset=utf8", kUtf8Css, "utf-8"));
  EXPECT_FALSE(Fits("text/css; charset=utf-8", kUtf8Css, "windows-1252"));
  EXPECT_FALSE(Fits("text/css; charset=utf-8", kUtf8Css, ""));
  EXPECT_FALSE(
      Fits("text/css", std::string_view("\xFF\xFE.\0a\0", 6), "utf-8"));
  EXPECT_FALSE(Fits("text/css; charset=iso-2022-jp", "\x1B$B", "utf-8"));
}

}  // namespace
}  // namespace pagespeed
