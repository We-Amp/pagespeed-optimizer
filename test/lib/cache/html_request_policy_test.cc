// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// The request side of the HTML cache policy. The shared policy cases
// (daemon_html_policy_cases.json) state the verdicts through the C API; these
// cover what that file does not reach: spans, ordering and combinations.

#include "lib/cache/html_request_policy.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "lib/cache/html_cache_policy_fuzz.h"

namespace pagespeed {
namespace {

std::string Text(std::span<const std::string_view> lines,
                 const HtmlCookieSpan& s) {
  return std::string(lines[s.line].substr(s.offset, s.length));
}

TEST(HtmlRequestPolicyTest, GuardChecksThePathBeforeAnyHeader) {
  const HeaderField h[] = {{"X-Forwarded-Host", "a.example"}};
  const HtmlGuardVerdict v = HtmlRequestGuard("/a;b", h, "https");
  EXPECT_EQ(v.reason, HtmlGuardReason::kPath);
  EXPECT_EQ(v.header_index, -1);
  EXPECT_FALSE(v.xfp);
}

TEST(HtmlRequestPolicyTest, GuardReportsTheFirstRefusedLine) {
  const HeaderField h[] = {{"Accept", "text/html"},
                           {"X-Forwarded-Proto", " http "},
                           {"X-Host", "a.example"}};
  const HtmlGuardVerdict v = HtmlRequestGuard("/page", h, "https");
  EXPECT_EQ(v.reason, HtmlGuardReason::kRequestHeader);
  EXPECT_EQ(v.header_index, 1);
  EXPECT_TRUE(v.xfp);
  EXPECT_EQ(HtmlRequestGuard("/page", h, "http").header_index, 2);
}

TEST(HtmlRequestPolicyTest, OriginalUrlPassesOnlyAsTheRequestTarget) {
  const auto guard = [](std::string_view raw_path,
                        std::vector<HeaderField> lines) {
    return HtmlRequestGuard(raw_path, lines, "https");
  };
  // Equal to the target, path and query, on every line.
  EXPECT_EQ(guard("/page?a=1", {{"X-Original-URL", "/page?a=1"}}).reason,
            HtmlGuardReason::kNone);
  EXPECT_EQ(guard("/page", {{"X-ORIGINAL-URL", " /page\t"}}).reason,
            HtmlGuardReason::kNone);
  EXPECT_EQ(
      guard("/p", {{"X-Original-URL", "/p"}, {"X-Original-URL", "/p"}}).reason,
      HtmlGuardReason::kNone);
  EXPECT_EQ(guard("/a?x=//", {{"X-Original-URL", "/a?x=//"}}).reason,
            HtmlGuardReason::kNone);
  // Anything else names another URL.
  for (const auto& [target, value] :
       std::vector<std::pair<std::string_view, std::string_view>>{
           {"/page", "/other"},
           {"/page", "/page/"},
           {"/page", "/page?a=1"},
           {"/page?a=1", "/page"},
           {"/page?a=1", "/page?a=2"},
           {"/page", "/Page"},
           {"/caf%C3%A9", "/caf%c3%a9"},
           {"/a%20b", "/a b"},
           {"/page", "https://a.example/page"},
           {"/page", "/page, /page"},
           {"/page", "/page#top"},
           {"/page", "\v/page"},
           {"/a%20b", "/a+b"},
           {"/p?a=1&b=2", "/p?b=2&a=1"},
           {"//a/b", "//a/b"},
           {"/a//b", "/a//b"},
           {"", ""},
           {"/", ""}}) {
    const HtmlGuardVerdict v = guard(target, {{"X-Original-URL", value}});
    EXPECT_EQ(v.reason, HtmlGuardReason::kRequestHeader) << value;
    EXPECT_EQ(v.header_index, 0) << value;
    EXPECT_FALSE(v.xfp) << value;
  }
  // A second line that differs, and the underscore spelling, are refused.
  EXPECT_EQ(guard("/p", {{"X-Original-URL", "/p"}, {"X-Original-URL", "/q"}})
                .header_index,
            1);
  EXPECT_EQ(guard("/p", {{"X_Original_URL", "/p"}}).reason,
            HtmlGuardReason::kRequestHeader);
  EXPECT_EQ(guard("/p", {{"X-Original-URL", "/p"}, {"x_original-url", "/p"}})
                .header_index,
            1);
}

TEST(HtmlRequestPolicyTest, GuardDecodesTheLastSegmentForItsExtension) {
  EXPECT_EQ(HtmlRequestGuard("/a/style%2Ecss", {}, "https").reason,
            HtmlGuardReason::kPath);
  EXPECT_EQ(HtmlRequestGuard("/a/style%2", {}, "https").reason,
            HtmlGuardReason::kNone);
  EXPECT_EQ(HtmlRequestGuard("/", {}, "https").reason, HtmlGuardReason::kNone);
  EXPECT_EQ(HtmlRequestGuard("/a%2", {}, "https").reason,
            HtmlGuardReason::kNone);
}

TEST(HtmlRequestPolicyTest, CookieSpansPointIntoTheCallersLines) {
  const std::string_view lines[] = {" _ga = \"GA1.2\" ; _gid=x",
                                    "_fbp=fb.1; sid=abc"};
  const HtmlCookieVerdict v = ClassifyHtmlCookies(lines, true, {});
  EXPECT_EQ(v.cookie_class, HtmlCookieClass::kBlocking);
  EXPECT_FALSE(v.malformed);
  EXPECT_EQ(Text(lines, v.first_blocking), "sid");
  EXPECT_EQ(v.first_blocking.line, 1u);
  EXPECT_TRUE(v.ignorable_values.empty());

  const std::string_view ok[] = {" _ga = \"GA1.2\" ; _gid=x"};
  const HtmlCookieVerdict w = ClassifyHtmlCookies(ok, true, {});
  ASSERT_EQ(w.cookie_class, HtmlCookieClass::kIgnorableOnly);
  ASSERT_EQ(w.ignorable_values.size(), 2u);
  EXPECT_EQ(Text(ok, w.ignorable_values[0]), "GA1.2");
  EXPECT_EQ(Text(ok, w.ignorable_values[1]), "x");
}

TEST(HtmlRequestPolicyTest, MalformedPairsBlockWithoutAName) {
  for (std::string_view line :
       {"a", "=v", "a=\x01", "a=\"unclosed", "a=b\"c", "a b=1", "", ";"}) {
    const std::string_view lines[] = {line};
    const HtmlCookieVerdict v = ClassifyHtmlCookies(lines, true, {});
    EXPECT_EQ(v.cookie_class, HtmlCookieClass::kBlocking) << line;
    EXPECT_TRUE(v.malformed) << line;
    EXPECT_EQ(v.first_blocking.length, 0u) << line;
  }
}

TEST(HtmlRequestPolicyTest, ARefusedAdditionIsIgnored) {
  const std::string_view lines[] = {"sess_x=1"};
  const std::string_view additions[] = {"sess*", "*"};
  EXPECT_EQ(ClassifyHtmlCookies(lines, true, additions).cookie_class,
            HtmlCookieClass::kBlocking);
  // Session names block in any case, whatever an accepted prefix covers.
  const std::string_view upper[] = {"abtest_SESSION=1"};
  const std::string_view prefix[] = {"abtest_*"};
  EXPECT_EQ(ClassifyHtmlCookies(upper, true, prefix).cookie_class,
            HtmlCookieClass::kBlocking);
}

bool SessionOrMalformed(std::vector<std::string_view> lines) {
  return HtmlCookiesCarrySessionOrMalformed(lines);
}

TEST(HtmlRequestPolicyTest, SessionOrMalformedFindsSessionNames) {
  EXPECT_FALSE(SessionOrMalformed({}));
  EXPECT_TRUE(SessionOrMalformed({"wordpress_logged_in_abc=x"}));
  EXPECT_TRUE(SessionOrMalformed({"WOOCOMMERCE_cart_hash=1"}));
  EXPECT_TRUE(SessionOrMalformed({"_ga=GA1.2.3.4; theme=dark; PHPSESSID=a"}));
  EXPECT_TRUE(SessionOrMalformed({"theme=dark", "my_session=1"}));
  EXPECT_FALSE(SessionOrMalformed({"_ga=GA1.2.3.4; theme=dark; visitor=bob"}));
  EXPECT_FALSE(SessionOrMalformed({"abc*=1; a*b=2; wor*=3"}));
  EXPECT_FALSE(SessionOrMalformed({"_ga=1;; theme=\"dark\";"}));
}

TEST(HtmlRequestPolicyTest, SessionOrMalformedFailsClosedOnMalformed) {
  for (const char* line : {"", ";", "theme", "=dark", "theme=a,b", "theme=a b",
                           "theme=\"a", "the(me=dark"}) {
    EXPECT_TRUE(SessionOrMalformed({line})) << '"' << line << '"';
  }
}

TEST(HtmlRequestPolicyTest, SessionOrMalformedAgreesWithTheClassifier) {
  // With the built-in list, a request ClassifyHtmlCookies calls
  // ignorable-only carries no session cookie and nothing malformed; a
  // malformed verdict is always reported.
  for (const char* line : {"_ga=1; _gid=2", "_fbp=x", "_ga=1; PHPSESSID=2",
                           "_ga=1; theme", "_ga=1;;", "x=1, y=2"}) {
    const std::vector<std::string_view> lines = {line};
    const HtmlCookieVerdict v = ClassifyHtmlCookies(lines, true, {});
    if (v.cookie_class == HtmlCookieClass::kIgnorableOnly) {
      EXPECT_FALSE(HtmlCookiesCarrySessionOrMalformed(lines)) << line;
    }
    if (v.malformed) {
      EXPECT_TRUE(HtmlCookiesCarrySessionOrMalformed(lines)) << line;
    }
  }
}

// True in AddressSanitizer and ThreadSanitizer builds, which run this scan
// roughly an order of magnitude slower (the detection forms of
// test/test_util/worker_quiescence.h, whose header pulls in the worker).
#if defined(__SANITIZE_THREAD__) || defined(__SANITIZE_ADDRESS__)
constexpr bool kSanitizerBuild = true;
#elif defined(__clang__)
#if __has_feature(thread_sanitizer) || __has_feature(address_sanitizer)
constexpr bool kSanitizerBuild = true;
#else
constexpr bool kSanitizerBuild = false;
#endif
#else
constexpr bool kSanitizerBuild = false;
#endif

std::chrono::nanoseconds TimeScans(const std::vector<std::string_view>& lines,
                                   int calls) {
  const auto start = std::chrono::steady_clock::now();
  for (int i = 0; i < calls; ++i) {
    EXPECT_FALSE(HtmlCookiesCarrySessionOrMalformed(lines));
  }
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
      std::chrono::steady_clock::now() - start);
}

// `pairs` repeated short pairs (the cheapest header to send in bulk) on one
// line and `pairs` distinct names on another.
std::vector<std::string> CookieLines(int pairs) {
  std::string repeated;
  std::string distinct;
  for (int i = 0; i < pairs; ++i) {
    repeated += "a=;";
    distinct += "c" + std::to_string(i) + "=1; ";
  }
  return {repeated, distinct};
}

TEST(HtmlRequestPolicyTest, SessionOrMalformedIsLinear) {
  // Four times the pairs costs about four times as much when the scan is
  // linear and about sixteen times as much when it is quadratic.  The limit
  // sits between them with room for a noisy sample on a shared host.
  constexpr int kGrowth = 4;
  constexpr int kSamples = 5;
  constexpr int kCalls = 3;
  const std::vector<std::string> small = CookieLines(5000);
  const std::vector<std::string> large = CookieLines(5000 * kGrowth);
  const std::vector<std::string_view> small_lines(small.begin(), small.end());
  const std::vector<std::string_view> large_lines(large.begin(), large.end());
  TimeScans(large_lines, kCalls);  // warm up
  // The fastest of several samples drops the ones a loaded host stretched.
  // The two sizes take turns, and the small one is scanned kGrowth times as
  // often, so that a sample of either takes about as long and a change in the
  // load meets both alike.
  auto small_time = std::chrono::nanoseconds::max();
  auto large_time = std::chrono::nanoseconds::max();
  for (int i = 0; i < kSamples; ++i) {
    small_time = std::min(small_time, TimeScans(small_lines, kCalls * kGrowth));
    large_time = std::min(large_time, TimeScans(large_lines, kCalls));
  }
  ASSERT_GT(small_time.count(), 0);
  const double ratio = kGrowth * static_cast<double>(large_time.count()) /
                       static_cast<double>(small_time.count());
  EXPECT_LT(ratio, 8.0) << "four times the pairs took " << ratio << "x as long";
  // Only for a hang, in builds without a sanitizer: three scans of 20,000
  // pairs take about 80 ms unoptimized and far less at -O2.
  if (!kSanitizerBuild) {
    EXPECT_LT(large_time, std::chrono::seconds(5));
  }
  // The session cookie behind them is still found.
  const std::string tail = large[1] + "wordpress_logged_in_x=1";
  const std::vector<std::string_view> with_session = {large[0], tail};
  EXPECT_TRUE(HtmlCookiesCarrySessionOrMalformed(with_session));
}

TEST(HtmlRequestPolicyTest, ShortSessionNamesAreExact) {
  for (const char* line : {"sid=1", "SID=1", "Auth=x", "TOKEN=x", "jwt=a.b.c",
                           "theme=dark; token=abc"}) {
    EXPECT_TRUE(SessionOrMalformed({line})) << line;
  }
  for (const char* line : {"sidebar=1", "tokenizer=1", "author=1", "jwt_hint=1",
                           "my_token=1", "x_sid=1", "authz=1", "s.id=1"}) {
    EXPECT_FALSE(SessionOrMalformed({line})) << line;
  }
}

TEST(HtmlRequestPolicyTest, SessionTestReadsADotAsAnUnderscore) {
  // PHP hands `wordpress.logged_in_x` to WordPress as `wordpress_logged_in_x`.
  EXPECT_TRUE(SessionOrMalformed({"wordpress.logged_in_x=1"}));
  EXPECT_TRUE(SessionOrMalformed({"wp.woocommerce.session.x=1"}));
  EXPECT_TRUE(SessionOrMalformed({"laravel.session=1"}));
  EXPECT_TRUE(SessionOrMalformed({"abtest.session=1"}));
  // The dotted patterns keep matching, and their underscore spellings too.
  EXPECT_TRUE(SessionOrMalformed({"ASP.NET_SessionId=1"}));
  EXPECT_TRUE(SessionOrMalformed({"ASP_NET_SessionId=1"}));
  EXPECT_TRUE(SessionOrMalformed({"connect_sid=1"}));
  EXPECT_TRUE(SessionOrMalformed({".AspNetCore.Cookies=1"}));
  // The ignore lists still compare names as sent.
  const std::string_view matomo[] = {"_pk_id.1.abc=x; _pk_ses.1.abc=1"};
  EXPECT_EQ(ClassifyHtmlCookies(matomo, true, {}).cookie_class,
            HtmlCookieClass::kIgnorableOnly);
  EXPECT_FALSE(HtmlCookiesCarrySessionOrMalformed(matomo));
  const std::string_view underscored[] = {"_pk_id_1_abc=x"};
  EXPECT_EQ(ClassifyHtmlCookies(underscored, true, {}).cookie_class,
            HtmlCookieClass::kBlocking);
}

TEST(HtmlRequestPolicyTest, GuardWarnsOnNewSessionNamesInsteadOfRefusing) {
  // Session coverage added after 1.16 is accepted with a warning: the
  // refusal set is frozen, so a configuration that loaded keeps loading.
  for (std::string_view warned :
       {"sid", "SID", "auth", "Token", "jwt", "wordpress.logged_in_x",
        "wordpress.logged_in*", "Wordpress.*", "connect_sid", "sidebar*",
        "token_*", "author*", "jwt*", "laravel.session"}) {
    const HtmlIgnoreCookieGuardVerdict g = HtmlIgnoreCookieGuard(warned);
    EXPECT_TRUE(g.accepted) << warned;
    EXPECT_TRUE(g.warning) << warned;
  }
  for (std::string_view plain :
       {"sidebar", "tokenizer", "author", "my_token", "_ga_x"}) {
    const HtmlIgnoreCookieGuardVerdict g = HtmlIgnoreCookieGuard(plain);
    EXPECT_TRUE(g.accepted) << plain;
    EXPECT_FALSE(g.warning) << plain;
  }
  // The 1.16 refusals stand.
  for (std::string_view refused :
       {"PHPSESSID", "connect.sid", "wordpress_x", "wordpress*", "SESSx",
        "abc_session", "*", "ab*", "a*b", ""}) {
    EXPECT_FALSE(HtmlIgnoreCookieGuard(refused).accepted) << refused;
  }
  // A warned addition has no effect: the session cookie still blocks.
  const std::string_view lines[] = {"sid=1; wordpress.logged_in_x=2"};
  const std::string_view additions[] = {"sid", "wordpress.logged_in*"};
  const HtmlCookieVerdict v = ClassifyHtmlCookies(lines, true, additions);
  EXPECT_EQ(v.cookie_class, HtmlCookieClass::kBlocking);
  EXPECT_EQ(Text(lines, v.first_blocking), "sid");
  const std::string_view second[] = {"wordpress.logged_in_x=2"};
  EXPECT_EQ(ClassifyHtmlCookies(second, true, additions).cookie_class,
            HtmlCookieClass::kBlocking);
  // An accepted exact addition makes its own name ignorable.
  const std::string_view plain_lines[] = {"sidebar=1; tokenizer=2"};
  const std::string_view plain_additions[] = {"sidebar", "tokenizer"};
  EXPECT_EQ(
      ClassifyHtmlCookies(plain_lines, true, plain_additions).cookie_class,
      HtmlCookieClass::kIgnorableOnly);
}

// GOLDEN: the guard's verdicts, pinned.  The refusals are the 1.16 ones and
// never change; a name the session test learned since is accepted with a
// warning.
TEST(HtmlRequestPolicyTest, GuardVerdictsGolden) {
  enum Verdict : std::uint8_t { kRefused, kAccepted, kWarned };
  const std::pair<std::string_view, Verdict> kGolden[] = {
      // 1.16 refusals.
      {"", kRefused},
      {"*", kRefused},
      {"ab*", kRefused},
      {"a*b", kRefused},
      {"a b", kRefused},
      {"PHPSESSID", kRefused},
      {"phpsessid", kRefused},
      {"ASP.NET_SessionId", kRefused},
      {".AspNetCore.Cookies", kRefused},
      {"connect.sid", kRefused},
      {"XSRF-TOKEN", kRefused},
      {"SESSabc", kRefused},
      {"wordpress_logged_in_x", kRefused},
      {"wordpress*", kRefused},
      {"wordpress_*", kRefused},
      {"woo*", kRefused},
      {"abtest_session", kRefused},
      // Accepted, no warning.
      {"sidebar", kAccepted},
      {"tokenizer", kAccepted},
      {"author", kAccepted},
      {"my_token", kAccepted},
      {"_my_analytics", kAccepted},
      // Accepted with a warning: a prefix, or a session-shaped name that
      // has no effect.
      {"sidebar*", kWarned},
      {"token_*", kWarned},
      {"author*", kWarned},
      {"jwt*", kWarned},
      {"abtest_*", kWarned},
      {"_pk_id.*", kWarned},
      {"sid", kWarned},
      {"SID", kWarned},
      {"auth", kWarned},
      {"token", kWarned},
      {"jwt", kWarned},
      {"connect_sid", kWarned},
      {"ASP_NET_SessionId", kWarned},
      {"wordpress.logged_in_x", kWarned},
      {"wordpress.logged_in*", kWarned},
      {"laravel.session", kWarned},
  };
  for (const auto& [addition, want] : kGolden) {
    const HtmlIgnoreCookieGuardVerdict g = HtmlIgnoreCookieGuard(addition);
    const Verdict got = !g.accepted ? kRefused
                        : g.warning ? kWarned
                                    : kAccepted;
    EXPECT_EQ(got, want) << '"' << addition << '"';
  }
  // A loaded prefix takes effect for the names it matches that are not
  // session names: sidebar* still ignores sidebar_x, and token_* token_x.
  const std::string_view lines[] = {"sidebar_x=1; token_x=2"};
  const std::string_view additions[] = {"sidebar*", "token_*"};
  EXPECT_EQ(ClassifyHtmlCookies(lines, true, additions).cookie_class,
            HtmlCookieClass::kIgnorableOnly);
}

// A frozen copy of the PS_API 1.16 ignore-list guard, kept verbatim in
// behaviour: the guard must refuse exactly what it refused.
namespace guard116 {

char Lower(char c) {
  return (c >= 'A' && c <= 'Z') ? static_cast<char>(c | 0x20) : c;
}

bool EqualsFold(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (Lower(a[i]) != Lower(b[i])) return false;
  }
  return true;
}

bool StartsFold(std::string_view s, std::string_view prefix) {
  return s.size() >= prefix.size() &&
         EqualsFold(s.substr(0, prefix.size()), prefix);
}

bool Matches(std::string_view name, std::string_view pattern) {
  if (!pattern.empty() && pattern.back() == '*') {
    return StartsFold(name, pattern.substr(0, pattern.size() - 1));
  }
  if (!pattern.empty() && pattern.front() == '*') {
    const std::string_view suffix = pattern.substr(1);
    return name.size() >= suffix.size() &&
           EqualsFold(name.substr(name.size() - suffix.size()), suffix);
  }
  return EqualsFold(name, pattern);
}

bool IsToken(char c) {
  const auto u = static_cast<unsigned char>(c);
  if ((u >= '0' && u <= '9') || (u >= 'a' && u <= 'z') ||
      (u >= 'A' && u <= 'Z')) {
    return true;
  }
  return std::string_view("!#$%&'*+-.^_`|~").find(c) != std::string_view::npos;
}

constexpr std::string_view kPatterns[] = {"PHPSESSID",
                                          "JSESSIONID",
                                          "ASP.NET_SessionId",
                                          ".ASPXAUTH",
                                          ".AspNetCore.*",
                                          "laravel_session",
                                          "connect.sid",
                                          "sessionid",
                                          "csrftoken",
                                          "XSRF-TOKEN",
                                          "SESS*",
                                          "SSESS*",
                                          "wordpress_*",
                                          "wp-postpass_*",
                                          "comment_author_*",
                                          "woocommerce_*",
                                          "wp_woocommerce_session_*",
                                          "*_session"};

HtmlIgnoreCookieGuardVerdict Guard(std::string_view addition) {
  HtmlIgnoreCookieGuardVerdict v;
  if (addition.empty()) return v;
  const size_t stars =
      static_cast<size_t>(std::count(addition.begin(), addition.end(), '*'));
  const bool prefix = stars == 1 && addition.back() == '*';
  if (stars > 1 || (stars == 1 && !prefix)) return v;
  const std::string_view base =
      prefix ? addition.substr(0, addition.size() - 1) : addition;
  if (base.empty() || (prefix && base.size() < 3)) return v;
  for (char c : base) {
    if (!IsToken(c) || c == '*') return v;
  }
  for (std::string_view pattern : kPatterns) {
    if (!prefix) {
      if (Matches(base, pattern)) return v;
      continue;
    }
    std::string_view lead = pattern;
    if (!lead.empty() && lead.front() == '*') continue;
    if (!lead.empty() && lead.back() == '*') lead.remove_suffix(1);
    if (StartsFold(lead, base) || StartsFold(base, lead)) return v;
  }
  v.accepted = true;
  v.warning = prefix;
  return v;
}

}  // namespace guard116

void ExpectFrozen(std::string_view addition) {
  const HtmlIgnoreCookieGuardVerdict old = guard116::Guard(addition);
  const HtmlIgnoreCookieGuardVerdict now = HtmlIgnoreCookieGuard(addition);
  ASSERT_EQ(now.accepted, old.accepted) << '"' << addition << '"';
  if (old.warning) {
    ASSERT_TRUE(now.warning) << '"' << addition << '"';
  }
}

TEST(HtmlRequestPolicyTest, GuardRefusalSetIsFrozenAt116) {
  // Every string up to three characters over an alphabet that reaches each
  // branch, and longer ones built around every session pattern's spelling.
  constexpr std::string_view kAlphabet = "sSiIdD._-*aA tw(";
  std::vector<std::string> additions = {""};
  for (size_t length = 1; length <= 3; ++length) {
    std::vector<std::string> next;
    for (const std::string& head : additions) {
      if (head.size() != length - 1) continue;
      for (char c : kAlphabet) next.push_back(head + c);
    }
    additions.insert(additions.end(), next.begin(), next.end());
  }
  for (std::string_view pattern : {"PHPSESSID",
                                   "JSESSIONID",
                                   "ASP.NET_SessionId",
                                   ".ASPXAUTH",
                                   ".AspNetCore.",
                                   "laravel_session",
                                   "connect.sid",
                                   "sessionid",
                                   "csrftoken",
                                   "XSRF-TOKEN",
                                   "SESS",
                                   "SSESS",
                                   "wordpress_",
                                   "wp-postpass_",
                                   "comment_author_",
                                   "woocommerce_",
                                   "wp_woocommerce_session_",
                                   "_session",
                                   "sid",
                                   "auth",
                                   "token",
                                   "jwt",
                                   "sidebar",
                                   "tokenizer",
                                   "_pk_id.",
                                   "_ga_"}) {
    const std::string p(pattern);
    std::string dotted = p;
    std::string underscored = p;
    for (char& c : dotted) c = c == '_' ? '.' : c;
    for (char& c : underscored) c = c == '.' ? '_' : c;
    for (const std::string& base : {p, dotted, underscored}) {
      for (size_t cut = 1; cut <= base.size(); ++cut) {
        const std::string head = base.substr(0, cut);
        for (const std::string& a :
             {head, head + "*", head + "x", head + "x*", "x" + head,
              "my" + head, "MY" + head + "*"}) {
          additions.push_back(a);
        }
      }
    }
  }
  std::mt19937 rng(116);
  constexpr std::string_view kRandom = "aSsEeIiDd._-*tTkKoOnNwWjJ!~ ";
  for (int i = 0; i < 20000; ++i) {
    std::string a;
    const size_t length = rng() % 12;
    for (size_t j = 0; j < length; ++j) a += kRandom[rng() % kRandom.size()];
    additions.push_back(a);
  }
  size_t accepted = 0;
  for (const std::string& a : additions) {
    ExpectFrozen(a);
    if (guard116::Guard(a).accepted) ++accepted;
  }
  EXPECT_GT(accepted, additions.size() / 4);
  EXPECT_LT(accepted, additions.size() - additions.size() / 4);
}

// Cookie lines built from names near the session patterns, the built-in
// list and the ignore-list syntax, with values and separators that do and do
// not parse.
std::string GeneratedCookieLine(std::mt19937& rng) {
  static constexpr std::string_view kNames[] = {"sid",
                                                "SID",
                                                "Sid",
                                                "sidebar",
                                                "auth",
                                                "AUTH",
                                                "author",
                                                "token",
                                                "tokenizer",
                                                "jwt",
                                                "jwt_",
                                                "xjwt",
                                                "PHPSESSID",
                                                "phpsessid",
                                                "ASP.NET_SessionId",
                                                "ASP_NET_SessionId",
                                                "connect.sid",
                                                "connect_sid",
                                                "wordpress_x",
                                                "wordpress.logged_in_x",
                                                "wordpress",
                                                "wp-postpass_1",
                                                "wp-postpass.1",
                                                "SESSabc",
                                                "sess",
                                                "my_session",
                                                "my.session",
                                                "my_sessionx",
                                                "_ga",
                                                "_ga_ABC",
                                                "_pk_id.1.abc",
                                                "_pk_id_1_abc",
                                                "_hjid",
                                                "theme",
                                                "visitor",
                                                "a*b",
                                                "abc*",
                                                "x.y_z"};
  static constexpr std::string_view kAlphabet = "aSsIdD._-*tJw";
  static constexpr std::string_view kValues[] = {
      "1", "", "\"quoted\"", "GA1.2.3", "a b", "a,b", "\"open", "x=y"};
  std::uniform_int_distribution<int> pick(0, 99);
  std::string line;
  const int members = 1 + pick(rng) % 5;
  for (int m = 0; m < members; ++m) {
    if (m > 0) line += (pick(rng) % 4 == 0) ? ";;" : "; ";
    const int how = pick(rng);
    if (how < 3) continue;  // an empty member
    if (how < 6) {          // a member without `=`
      line += "flag";
      continue;
    }
    std::string name;
    if (how < 80) {
      name = kNames[static_cast<size_t>(pick(rng)) % std::size(kNames)];
    } else {
      const int length = 1 + pick(rng) % 8;
      for (int i = 0; i < length; ++i) {
        name += kAlphabet[static_cast<size_t>(pick(rng)) % kAlphabet.size()];
      }
    }
    line += name;
    line += '=';
    line += kValues[pick(rng) < 85
                        ? 0
                        : static_cast<size_t>(pick(rng)) % std::size(kValues)];
  }
  return line;
}

TEST(HtmlRequestPolicyTest,
     SessionOrMalformedMatchesTheClassifierDifferential) {
  std::mt19937 rng(20261128);
  size_t compared = 0;
  size_t found = 0;
  for (int i = 0; i < 20000; ++i) {
    std::vector<std::string> owned = {GeneratedCookieLine(rng)};
    if (i % 3 == 0) owned.push_back(GeneratedCookieLine(rng));
    const std::vector<std::string_view> lines(owned.begin(), owned.end());
    const std::optional<bool> expected =
        fuzz::SessionOrMalformedByClassifier(lines);
    if (!expected.has_value()) continue;
    ++compared;
    if (*expected) ++found;
    ASSERT_EQ(HtmlCookiesCarrySessionOrMalformed(lines), *expected)
        << owned[0] << (owned.size() > 1 ? " | " + owned[1] : "");
  }
  // Most lines are compared, and both verdicts are common.
  EXPECT_GT(compared, 15000u);
  EXPECT_GT(found, compared / 10);
  EXPECT_LT(found, compared - compared / 10);
}

TEST(HtmlRequestPolicyTest, StampIsStableAndNeverZero) {
  const std::string_view a[] = {"utm_src", "abtest_*"};
  const std::string_view b[] = {"abtest_*", "utm_src", "utm_src"};
  const uint64_t x = HtmlPolicyStamp(HtmlCredentialedPolicy::kAnonymousOnly,
                                     true, kHtmlCookieListVersion, a);
  EXPECT_EQ(x, HtmlPolicyStamp(HtmlCredentialedPolicy::kAnonymousOnly, true,
                               kHtmlCookieListVersion, b));
  EXPECT_NE(x, 0u);
  // An addition cannot be confused with two.
  const std::string_view joined[] = {"utm_src\n7:abtest_*"};
  EXPECT_NE(x, HtmlPolicyStamp(HtmlCredentialedPolicy::kAnonymousOnly, true,
                               kHtmlCookieListVersion, joined));
}

TEST(HtmlRequestPolicyTest, UnsafeMethods) {
  EXPECT_TRUE(HtmlUnsafeMethodInvalidates("POST", 204));
  EXPECT_TRUE(HtmlUnsafeMethodInvalidates("", 301));
  EXPECT_TRUE(HtmlUnsafeMethodInvalidates("get", 200));
  EXPECT_FALSE(HtmlUnsafeMethodInvalidates("POST", 400));
  EXPECT_FALSE(HtmlUnsafeMethodInvalidates("HEAD", 200));
}

}  // namespace
}  // namespace pagespeed
