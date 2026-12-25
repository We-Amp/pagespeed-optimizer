// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

#include "lib/cache/html_head_policy.h"

#include <chrono>
#include <iostream>
#include <string>
#include <string_view>

#include "gtest/gtest.h"

namespace pagespeed {
namespace {

constexpr HeadPolicyVerdict kNone = HeadPolicyVerdict::kNone;
constexpr HeadPolicyVerdict kNonce = HeadPolicyVerdict::kNonceInMeta;
constexpr HeadPolicyVerdict kUnread = HeadPolicyVerdict::kHeadUnread;

const char kMeta[] =
    "<meta http-equiv=\"Content-Security-Policy\" "
    "content=\"script-src 'nonce-abc'\">";

HeadPolicyVerdict Whole(std::string_view page) {
  return ClassifyHeadPolicy(page, page.size());
}

std::string InHead(std::string_view markup) {
  return "<!DOCTYPE html>\n<html lang=\"en\">\n<head><title>t</title>" +
         std::string(markup) + "</head><body><p>text</p></body></html>";
}

TEST(HtmlHeadPolicyTest, Names) {
  EXPECT_EQ(HeadPolicyVerdictName(kNone), "none");
  EXPECT_EQ(HeadPolicyVerdictName(kNonce), "nonce_csp");
  EXPECT_EQ(HeadPolicyVerdictName(kUnread), "head_unread");
}

TEST(HtmlHeadPolicyTest, FindsPolicyHoweverItIsWritten) {
  for (std::string_view meta : {
           std::string_view(kMeta),
           std::string_view("<META HTTP-EQUIV='CONTENT-SECURITY-POLICY' "
                            "CONTENT=\"script-src 'NONCE-abc'\">"),
           std::string_view(
               "<meta content=\"default-src 'self'; script-src "
               "'nonce-abc'\" http-equiv=content-security-policy>"),
           std::string_view("<meta http-equiv=content-security-policy "
                            "content=script-src&#32;'nonce-abc'>"),
           std::string_view("<meta\n\thttp-equiv = \"content-security-policy\""
                            "\n\tcontent = \"script-src 'nonce-abc'\"\n/>"),
           std::string_view("<meta/http-equiv=\"content-security-policy\""
                            "content=\"script-src 'nonce-abc'\">"),
           std::string_view("<meta http-equiv=\"content-security-policy\" "
                            "content=\"script-src &#39;nonce-abc&#39;\">"),
           std::string_view("<meta http-equiv=\"content&#45;security-policy\" "
                            "content=\"script-src '&#x6e;once&#0045abc'\">"),
           std::string_view("<meta data-a='>' http-equiv=\"content-security-"
                            "policy\" content=\"img-src >; script-src "
                            "'nonce-abc'\">"),
           std::string_view("<meta a\"b http-equiv=\"content-security-policy\" "
                            "content=\"script-src 'nonce-abc'\">"),
           std::string_view("<meta http-equiv=\"content-security-policy\" "
                            "content=\"script-src 'nonce-abc'\" content=\"\">"),
       }) {
    EXPECT_EQ(Whole(InHead(meta)), kNonce) << meta;
  }
}

TEST(HtmlHeadPolicyTest, OtherPagesHaveNone) {
  for (std::string_view markup : {
           std::string_view(""),
           std::string_view("<meta charset=utf-8>"),
           std::string_view("<meta http-equiv=\"Content-Security-Policy\" "
                            "content=\"script-src 'self' 'sha256-abc'\">"),
           std::string_view("<meta http-equiv=\"Content-Security-Policy\">"),
           // Browsers ignore this one in a <meta>.
           std::string_view(
               "<meta http-equiv=\"Content-Security-Policy-Report-Only\" "
               "content=\"script-src 'nonce-abc'\">"),
           std::string_view(
               "<meta name=\"description\" content=\"script 'nonce-abc'\">"),
           std::string_view(
               "<meta http-equiv=\"\" http-equiv=\"content-security-policy\" "
               "content=\"script-src 'nonce-abc'\">"),
           std::string_view("<script nonce=\"abc\">x()</script>"),
           std::string_view("<metadata http-equiv=content-security-policy "
                            "content='nonce-abc'>"),
       }) {
    EXPECT_EQ(Whole(InHead(markup)), kNone) << markup;
  }
}

TEST(HtmlHeadPolicyTest, PolicyInTextDoesNotCount) {
  const std::string m = kMeta;
  EXPECT_EQ(Whole(InHead("<!-- " + m + " -->")), kNone);
  EXPECT_EQ(Whole(InHead("<!-- - -- " + m + " --!>")), kNone);
  EXPECT_EQ(Whole(InHead("<script>var a = '" + m + "';</script>")), kNone);
  EXPECT_EQ(Whole(InHead("<style>/* " + m + " */</style>")), kNone);
  EXPECT_EQ(Whole(InHead("<title>" + m + "</title>")), kNone);
  EXPECT_EQ(Whole(InHead("<!x " + std::string("\"") + "><!-- " + m + "-->")),
            kNone);
  // An unclosed comment runs to the end of the page.
  EXPECT_EQ(Whole("<head><!-- " + m), kNone);
}

TEST(HtmlHeadPolicyTest, PolicyAfterTextElementsCounts) {
  const std::string m = kMeta;
  for (std::string_view before : {
           std::string_view("<!---->"),
           std::string_view("<!-->"),
           std::string_view("<!--->"),
           std::string_view("<!-- a --!>"),
           std::string_view("<!-- <title> -->"),
           std::string_view("<?xml version=\"1.0\"?>"),
           std::string_view("</>"),
           std::string_view("</ x>"),
           std::string_view("<![CDATA[ x >"),
           std::string_view("<script>if (a</b/.exec('<title>')) {}</script>"),
           std::string_view("<script>'</scripts>'</SCRIPT\n>"),
           std::string_view("<script><!--\nx\n//--></script>"),
           std::string_view("<script><!--></script>"),
           std::string_view("<script><!-- <script>a</script> --> b</script>"),
           std::string_view("<script><!-- <script> --></script>"),
           std::string_view("<style>a::before{content:\"<\"}</style>"),
           std::string_view("<title>a <b> &amp; c</title>"),
           std::string_view("<noscript><img src=\"a.png\"></noscript>"),
           std::string_view("<noscript><style>a{}</style></noscript>"),
           std::string_view("<template><div><p>text</p></div></template>"),
           std::string_view("<template><template><p></template>x</template>"),
           std::string_view("<link rel=stylesheet href=a.css>"),
           std::string_view("<base href=/>"),
           std::string_view("</head>"),
           std::string_view("</head> <!-- a --> "),
           std::string_view("</div></p>"),
           std::string_view(" &#32;&#x0a;&Tab;&NewLine; "),
       }) {
    EXPECT_EQ(Whole(InHead(std::string(before) + m)), kNonce) << before;
  }
}

TEST(HtmlHeadPolicyTest, PolicyInTemplateOrNoscriptCounts) {
  const std::string m = kMeta;
  EXPECT_EQ(Whole(InHead("<noscript>" + m + "</noscript>")), kNonce);
  EXPECT_EQ(Whole(InHead("<template><p>" + m + "</template>")), kNonce);
}

TEST(HtmlHeadPolicyTest, HeadEndsWhereAParserEndsIt) {
  const std::string m = kMeta;
  for (std::string_view end : {
           std::string_view("<body>"),
           std::string_view("</body>"),
           std::string_view("</html>"),
           std::string_view("</br>"),
           std::string_view("text"),
           std::string_view("&nbsp;"),
           std::string_view("&#65;"),
           std::string_view("<p>"),
           std::string_view("<div>"),
           std::string_view("<img src=a>"),
           std::string_view("< "),
           std::string_view("<1>"),
       }) {
    EXPECT_EQ(Whole("<html><head>" + std::string(end) + m + "</html>"), kNone)
        << end;
  }
}

TEST(HtmlHeadPolicyTest, PageWithoutHeadTags) {
  const std::string m = kMeta;
  EXPECT_EQ(Whole(m), kNonce);
  EXPECT_EQ(Whole("\n<!-- a -->\n" + m + "<p>x"), kNonce);
  EXPECT_EQ(Whole("\xEF\xBB\xBF<!doctype html>" + m), kNonce);
  EXPECT_EQ(Whole(""), kNone);
  EXPECT_EQ(Whole("plain text"), kNone);
  EXPECT_EQ(Whole("<"), kNone);
  EXPECT_EQ(Whole("<!"), kNone);
  EXPECT_EQ(Whole("</"), kNone);
}

TEST(HtmlHeadPolicyTest, Utf16) {
  const std::string page = InHead(kMeta);
  const std::string plain = InHead("");
  for (const bool big_endian : {false, true}) {
    for (const bool mark : {false, true}) {
      auto widen = [&](std::string_view s) {
        std::string out;
        if (mark) out = big_endian ? "\xFE\xFF" : "\xFF\xFE";
        for (char c : s) {
          if (big_endian) out.push_back('\0');
          out.push_back(c);
          if (!big_endian) out.push_back('\0');
        }
        return out;
      };
      EXPECT_EQ(Whole(widen(page)), kNonce) << big_endian << mark;
      EXPECT_EQ(Whole(widen(plain)), kNone) << big_endian << mark;
    }
  }
}

// Wherever the bytes handed in stop, a policy behind them is never reported as
// absent.
TEST(HtmlHeadPolicyTest, EveryCutIsUnreadOrFound) {
  const std::string page =
      "\xEF\xBB\xBF<!DOCTYPE html><!-- a -- b --><html> &#32;<head><script>"
      "<!-- <script>a</script> --></script><noscript><img></noscript>"
      "<template><p>x</p></template></ x>" +
      std::string(kMeta) + "</head><body>x";
  const size_t policy_end = page.find(kMeta) + sizeof(kMeta) - 1;
  for (size_t cut = 0; cut <= page.size(); ++cut) {
    EXPECT_EQ(
        ClassifyHeadPolicy(std::string_view(page).substr(0, cut), page.size()),
        cut < policy_end ? kUnread : kNonce)
        << cut;
  }
}

TEST(HtmlHeadPolicyTest, LateHead) {
  const std::string css = "<style>" + std::string(200000, 'a') + "</style>";
  EXPECT_EQ(Whole(InHead(css + kMeta)), kNonce);
  EXPECT_EQ(Whole(InHead(css)), kNone);
  // Only the first 64 KiB handed in.
  const std::string page = InHead(css);
  EXPECT_EQ(
      ClassifyHeadPolicy(std::string_view(page).substr(0, 65536), page.size()),
      kUnread);
}

TEST(HtmlHeadPolicyTest, Limit) {
  const std::string open = "<head><style>";
  const std::string close = "</style></head><body>";
  const size_t fill = kHeadPolicyScanBytes - open.size() - close.size();
  EXPECT_EQ(Whole(open + std::string(fill, 'a') + close + "x"), kNone);
  EXPECT_EQ(Whole(open + std::string(fill + close.size(), 'a') + close),
            kUnread);
  // A long body is not a long head.
  EXPECT_EQ(Whole(InHead("") + std::string(3 * kHeadPolicyScanBytes, 'a')),
            kNone);
}

// Input that makes a careless scanner read the rest again and again.  Prints
// the time; the bound is far above it, for slow machines.
TEST(HtmlHeadPolicyTest, TimeIsLinear) {
  auto repeat = [](std::string_view unit) {
    std::string s = "<head>";
    while (s.size() < kHeadPolicyScanBytes) s += unit;
    return s;
  };
  for (std::string_view unit :
       {std::string_view("<!---->"), std::string_view("<meta a=\"b\">"),
        std::string_view("<script></script>"), std::string_view("<link>"),
        std::string_view("<template>"), std::string_view("<title></title>"),
        std::string_view("<noscript><meta \"></noscript>"),
        std::string_view("&#32;"), std::string_view("&#0000000"),
        std::string_view("<style></"), std::string_view("<script><!--<script "),
        std::string_view("<!--- "), std::string_view("<noscript><meta '")}) {
    const std::string page = repeat(unit);
    const auto start = std::chrono::steady_clock::now();
    const HeadPolicyVerdict v = ClassifyHeadPolicy(page, page.size() + 1);
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now() - start)
                        .count();
    std::cout << unit << " " << HeadPolicyVerdictName(v) << " " << us
              << " us\n";
    EXPECT_LT(us, 5000000) << unit;
  }
}

}  // namespace
}  // namespace pagespeed
