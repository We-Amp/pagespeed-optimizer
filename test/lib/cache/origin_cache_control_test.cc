// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Deriving the stored origin Cache-Control state from the header.
//
// The flags these produce are what every later decision reads: whether an
// entry may be stored, when it goes stale, what goes out downstream. The two
// cases worth staring at are the qualified forms (`private="Set-Cookie"` is
// not `private`) and header-present (an origin that sent `Cache-Control:
// max-age=0` is saying something quite different from an origin that sent no
// Cache-Control at all, and only this bit tells them apart).

#include "lib/cache/origin_cache_control.h"

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "gtest/gtest.h"
#include "lib/cache/cache_control_header.h"
#include "lib/classify/alternate_metadata.h"

namespace pagespeed {
namespace {

using AM = AlternateMetadata;

OriginCacheControl Parse(std::string_view header) {
  OriginCacheControl out;
  AccumulateOriginCacheControl(header, &out);
  return out;
}

// --- header presence -----------------------------------------------------

TEST(OriginCacheControl, HeaderPresentIsSetEvenForAnEmptyValue) {
  // "the origin sent Cache-Control" and "the origin asked for a lifetime" are
  // different questions; the per-content-type freshness defaults turn on the
  // first one.
  const OriginCacheControl cc = Parse("");
  EXPECT_TRUE(cc.cc_flags & AM::kCCOriginHeaderPresent);
  EXPECT_EQ(cc.max_age, 0u);
}

TEST(OriginCacheControl, NoCallMeansNoHeader) {
  OriginCacheControl cc;
  EXPECT_EQ(cc.cc_flags, 0u);
}

// --- the directive table -------------------------------------------------

TEST(OriginCacheControl, EachDirectiveMapsToItsFlag) {
  EXPECT_TRUE(Parse("no-cache").cc_flags & AM::kCCOriginNoCache);
  EXPECT_TRUE(Parse("must-revalidate").cc_flags & AM::kCCOriginMustRevalidate);
  EXPECT_TRUE(Parse("proxy-revalidate").cc_flags &
              AM::kCCOriginProxyRevalidate);
  EXPECT_TRUE(Parse("no-store").cc_flags & AM::kCCOriginNoStore);
  EXPECT_TRUE(Parse("private").cc_flags & AM::kCCOriginPrivate);
  EXPECT_TRUE(Parse("public").cc_flags & AM::kCCOriginPublic);
  EXPECT_TRUE(Parse("immutable").cc_flags & AM::kCCOriginImmutable);
  EXPECT_TRUE(Parse("no-transform").cc_flags & AM::kCCOriginNoTransform);
}

TEST(OriginCacheControl, DirectiveNamesAreCaseInsensitive) {
  EXPECT_TRUE(Parse("NO-STORE").cc_flags & AM::kCCOriginNoStore);
  EXPECT_TRUE(Parse("Public").cc_flags & AM::kCCOriginPublic);
  EXPECT_EQ(Parse("MAX-AGE=42").max_age, 42u);
}

TEST(OriginCacheControl, UnknownDirectivesAreIgnored) {
  const OriginCacheControl cc = Parse("surrogate-control=whatever, max-age=5");
  EXPECT_EQ(cc.max_age, 5u);
  EXPECT_EQ(cc.cc_flags, AM::kCCOriginHeaderPresent);
}

// --- lifetimes -----------------------------------------------------------

TEST(OriginCacheControl, MaxAgeAndSMaxage) {
  const OriginCacheControl cc = Parse("max-age=600, s-maxage=1200");
  EXPECT_EQ(cc.max_age, 600u);
  EXPECT_EQ(cc.s_maxage, 1200u);
  EXPECT_TRUE(cc.cc_flags & AM::kCCOriginSMaxagePresent);
}

TEST(OriginCacheControl, SMaxagePresentIsSetEvenAtZero) {
  const OriginCacheControl cc = Parse("s-maxage=0");
  EXPECT_EQ(cc.s_maxage, 0u);
  EXPECT_TRUE(cc.cc_flags & AM::kCCOriginSMaxagePresent);
}

TEST(OriginCacheControl, DeltaSecondsSaturatesRatherThanWrapping) {
  EXPECT_EQ(ParseCacheControlSeconds("4294967295"), 4294967295u);
  EXPECT_EQ(ParseCacheControlSeconds("99999999999999"), 4294967295u);
}

TEST(OriginCacheControl, MalformedDeltaSecondsIsZeroNotHuge) {
  // Failing toward "no lifetime" keeps a garbled header from granting a long
  // one; the other direction would be a cache poisoning shape.
  EXPECT_EQ(ParseCacheControlSeconds("abc"), 0u);
  EXPECT_EQ(ParseCacheControlSeconds("12x"), 0u);
  EXPECT_EQ(ParseCacheControlSeconds(""), 0u);
  EXPECT_EQ(ParseCacheControlSeconds("-5"), 0u);
}

TEST(OriginCacheControl, DeltaSecondsToleratesQuotesAndLeadingSpace) {
  EXPECT_EQ(ParseCacheControlSeconds("\"600\""), 600u);
  EXPECT_EQ(ParseCacheControlSeconds("  600"), 600u);
}

// --- optional whitespace (RFC 9110 section 5.6.3) ----------------------

TEST(OriginCacheControl, OptionalWhitespaceAroundDirectivesIsIgnored) {
  EXPECT_TRUE(Parse("max-age=60,\tprivate").cc_flags & AM::kCCOriginPrivate);
  EXPECT_TRUE(Parse("max-age=60,\tno-store").cc_flags & AM::kCCOriginNoStore);
  EXPECT_TRUE(Parse("max-age=60,private\t").cc_flags & AM::kCCOriginPrivate);
  EXPECT_TRUE(Parse("\tno-store").cc_flags & AM::kCCOriginNoStore);
  EXPECT_TRUE(Parse("public, max-age=60\t, no-cache").cc_flags &
              AM::kCCOriginNoCache);
  EXPECT_TRUE(Parse(" \t no-store \t ").cc_flags & AM::kCCOriginNoStore);
}

TEST(OriginCacheControl, OptionalWhitespaceAroundNameAndValueIsIgnored) {
  const OriginCacheControl cc = Parse("max-age\t=\t60\t,\ts-maxage=\t30\t");
  EXPECT_EQ(cc.max_age, 60u);
  EXPECT_EQ(cc.s_maxage, 30u);
  EXPECT_TRUE(cc.cc_flags & AM::kCCOriginSMaxagePresent);
  EXPECT_TRUE(Parse("private\t=\t\"Set-Cookie\"").cc_flags &
              AM::kCCOriginPrivateQualified);
}

TEST(OriginCacheControl, DeltaSecondsToleratesSurroundingWhitespace) {
  EXPECT_EQ(ParseCacheControlSeconds("\t600\t"), 600u);
  EXPECT_EQ(ParseCacheControlSeconds("\"600\"\t"), 600u);
  EXPECT_EQ(ParseCacheControlSeconds("\t\"\t600\""), 600u);
}

// --- the qualified forms (RFC 9111 §5.2.2.4 / §5.2.2.7) ------------------

TEST(OriginCacheControl, BarePrivateIsBlanket) {
  const OriginCacheControl cc = Parse("private");
  EXPECT_TRUE(cc.cc_flags & AM::kCCOriginPrivate);
  EXPECT_TRUE(cc.cc_flags & AM::kCCOriginPrivateBare);
  EXPECT_FALSE(cc.cc_flags & AM::kCCOriginPrivateQualified);
}

TEST(OriginCacheControl, QualifiedPrivateIsNotBlanket) {
  // `private="Set-Cookie", max-age=600` restricts ONE field and explicitly
  // permits storing the rest. Reading it as blanket would destroy the entry.
  const OriginCacheControl cc = Parse("private=\"Set-Cookie\", max-age=600");
  EXPECT_TRUE(cc.cc_flags & AM::kCCOriginPrivate);
  EXPECT_TRUE(cc.cc_flags & AM::kCCOriginPrivateQualified);
  EXPECT_FALSE(cc.cc_flags & AM::kCCOriginPrivateBare);
  EXPECT_EQ(cc.max_age, 600u);
}

TEST(OriginCacheControl, EmptyQualifierIsStillTheQualifiedForm) {
  // The grammar permits an empty field-name list, so the test is the presence
  // of '=', not a non-empty argument.
  const OriginCacheControl cc = Parse("private=\"\"");
  EXPECT_TRUE(cc.cc_flags & AM::kCCOriginPrivateQualified);
  EXPECT_FALSE(cc.cc_flags & AM::kCCOriginPrivateBare);
}

TEST(OriginCacheControl, QuotedFieldListCannotManufactureABareDirective) {
  // `private="A, B"` is one qualified element.  On a malformed line the
  // split is not quoted-string aware and `private="A, B` arrives as
  // `private="A` plus a stranded `B`: the first is still qualified and the
  // second matches no directive.  What must never happen is a fragment
  // reading back as a BARE private.
  for (std::string_view line : {"private=\"A, B\"", "private=\"A, B"}) {
    const OriginCacheControl cc = Parse(line);
    EXPECT_TRUE(cc.cc_flags & AM::kCCOriginPrivateQualified) << line;
    EXPECT_FALSE(cc.cc_flags & AM::kCCOriginPrivateBare) << line;
  }
}

// --- commas inside quoted arguments --------------------------------------

TEST(OriginCacheControl, CommaInAQuotedArgumentDoesNotStartADirective) {
  const OriginCacheControl cc = Parse("max-age=600, ext=\"a, max-age=0\"");
  EXPECT_EQ(cc.max_age, 600u);

  // Nor does it set a lifetime the origin did not send.
  const OriginCacheControl unset = Parse("ext=\"x, max-age=99999\"");
  EXPECT_EQ(unset.max_age, 0u);
  const OriginCacheControl s = Parse("ext=\"x, s-maxage=99999\"");
  EXPECT_EQ(s.s_maxage, 0u);
  EXPECT_EQ(s.cc_flags & AM::kCCOriginSMaxagePresent, 0);
}

TEST(OriginCacheControl, EscapedQuoteDoesNotEndAQuotedArgument) {
  const OriginCacheControl cc = Parse("max-age=600, ext=\"a\\\", max-age=0\"");
  EXPECT_EQ(cc.max_age, 600u);
}

TEST(OriginCacheControl, QuotedCommaIsHeldOnEachHeaderLine) {
  OriginCacheControl cc;
  AccumulateOriginCacheControl("max-age=600", &cc);
  AccumulateOriginCacheControl("ext=\"a, max-age=0\"", &cc);
  EXPECT_EQ(cc.max_age, 600u);

  OriginCacheControl later;
  AccumulateOriginCacheControl("ext=\"a, max-age=0\"", &later);
  AccumulateOriginCacheControl("public, max-age=300", &later);
  EXPECT_EQ(later.max_age, 300u);
  EXPECT_TRUE(later.cc_flags & AM::kCCOriginPublic);
}

TEST(OriginCacheControl, MalformedLineStillReadsEveryCommaSeparatedPart) {
  // An unterminated quote is not a list; every comma splits, as before, so a
  // restrictive directive after it is still read.
  const OriginCacheControl cc = Parse("ext=\"a, no-store, max-age=0");
  EXPECT_TRUE(cc.cc_flags & AM::kCCOriginNoStore);
  EXPECT_EQ(cc.max_age, 0u);
}

TEST(OriginCacheControl, DirectivesInsideAQuotedArgumentAreText) {
  // The RFC reading: an origin cannot mean a directive it put inside a
  // quoted value, so none of these sets the directive's bit.
  EXPECT_EQ(Parse("ext=\"a, no-store\"").cc_flags & AM::kCCOriginNoStore, 0);
  EXPECT_EQ(Parse("ext=\"a, no-store, b\"").cc_flags & AM::kCCOriginNoStore, 0);
  EXPECT_EQ(Parse("ext=\"a, must-revalidate, b\"").cc_flags &
                AM::kCCOriginMustRevalidate,
            0);
  const OriginCacheControl p = Parse("private=\"A, private, B\"");
  EXPECT_TRUE(p.cc_flags & AM::kCCOriginPrivateQualified);
  EXPECT_FALSE(p.cc_flags & AM::kCCOriginPrivateBare);
}

TEST(OriginCacheControl, QuotedLifetimeWithACommaIsNotANumber) {
  EXPECT_EQ(Parse("max-age=\"600, x\"").max_age, 0u);
  const OriginCacheControl s = Parse("s-maxage=\"60, x\"");
  EXPECT_EQ(s.s_maxage, 0u);
  EXPECT_NE(s.cc_flags & AM::kCCOriginSMaxagePresent, 0);
}

TEST(OriginCacheControl, EscapedBackslashClosesTheQuotedArgument) {
  // `a="x\\"`: the escaped backslash leaves the next quote to close it.
  EXPECT_NE(Parse("a=\"x\\\\\", no-store").cc_flags & AM::kCCOriginNoStore, 0);
}

TEST(OriginCacheControl, FallbackStillReadsLifetimes) {
  // Pins the historical reading of a malformed line (unterminated quote):
  // every comma splits, and the last max-age wins.
  EXPECT_EQ(Parse("max-age=600, ext=\"a, max-age=99999").max_age, 99999u);
}

TEST(SplitCacheControlDirectives, SplitsOnCommasOutsideQuotes) {
  using V = std::vector<std::string_view>;
  EXPECT_EQ(SplitCacheControlDirectives(""), V{});
  EXPECT_EQ(SplitCacheControlDirectives(" , ,"), V{});
  EXPECT_EQ(SplitCacheControlDirectives(" public ,max-age = 60,,"),
            (V{"public", "max-age = 60"}));
  EXPECT_EQ(SplitCacheControlDirectives("a=\"x, y\", b"),
            (V{"a=\"x, y\"", "b"}));
  EXPECT_EQ(SplitCacheControlDirectives("a=\"x\\\", y\", b"),
            (V{"a=\"x\\\", y\"", "b"}));
  // Not a well-formed list: every comma splits.
  EXPECT_EQ(SplitCacheControlDirectives("a=\"x, y"), (V{"a=\"x", "y"}));
  EXPECT_EQ(SplitCacheControlDirectives("a=\"x, y\"z, b"),
            (V{"a=\"x", "y\"z", "b"}));
  EXPECT_EQ(SplitCacheControlDirectives("a=, b"), (V{"a=", "b"}));
  EXPECT_EQ(SplitCacheControlDirectives("@x, b=\"1, 2\""),
            (V{"@x", "b=\"1", "2\""}));
  // Elements keep their quotes and escapes, undecoded.
  EXPECT_EQ(SplitCacheControlDirectives("a=\"x\\\\\", no-store"),
            (V{"a=\"x\\\\\"", "no-store"}));
  // A backslash as the last byte: malformed, every comma splits.
  EXPECT_EQ(SplitCacheControlDirectives("b, a=\"x\\"), (V{"b", "a=\"x\\"}));
  EXPECT_EQ(SplitCacheControlDirectives("a=\"x\\, no-store"),
            (V{"a=\"x\\", "no-store"}));
  // Optional whitespace, tab included, around `=` before a quoted-string.
  EXPECT_EQ(SplitCacheControlDirectives("a \t=\t \"x, y\", b"),
            (V{"a \t=\t \"x, y\"", "b"}));
  // A token argument with a non-token character reverts the whole line.
  EXPECT_EQ(SplitCacheControlDirectives("a=b;c, d=\"1, 2\""),
            (V{"a=b;c", "d=\"1", "2\""}));
  EXPECT_EQ(SplitCacheControlDirectives("a=b=c, d=\"1, 2\""),
            (V{"a=b=c", "d=\"1", "2\""}));
  EXPECT_EQ(SplitCacheControlDirectives("a b, d=\"1, 2\""),
            (V{"a b", "d=\"1", "2\""}));
}

TEST(CacheControlDirectiveSplitter, ReportsWhichReadingApplies) {
  EXPECT_TRUE(CacheControlDirectiveSplitter("a=\"x, y\", b").well_formed());
  EXPECT_TRUE(CacheControlDirectiveSplitter("").well_formed());
  EXPECT_FALSE(CacheControlDirectiveSplitter("a=\"x, y").well_formed());
  CacheControlDirectiveSplitter split(" , public ,, max-age=1 ");
  std::string_view e;
  ASSERT_TRUE(split.Next(&e));
  EXPECT_EQ(e, "public");
  ASSERT_TRUE(split.Next(&e));
  EXPECT_EQ(e, "max-age=1");
  EXPECT_FALSE(split.Next(&e));
  EXPECT_FALSE(split.Next(&e));
}

TEST(OriginCacheControl, NoCacheHasTheSameTwoForms) {
  const OriginCacheControl bare = Parse("no-cache");
  EXPECT_TRUE(bare.cc_flags & AM::kCCOriginNoCacheBare);
  EXPECT_FALSE(bare.cc_flags & AM::kCCOriginNoCacheQualified);

  const OriginCacheControl qualified = Parse("no-cache=\"Set-Cookie\"");
  EXPECT_TRUE(qualified.cc_flags & AM::kCCOriginNoCacheQualified);
  EXPECT_FALSE(qualified.cc_flags & AM::kCCOriginNoCacheBare);
}

// --- accumulation across header lines ------------------------------------

TEST(OriginCacheControl, FlagsAccumulateAcrossLines) {
  OriginCacheControl cc;
  AccumulateOriginCacheControl("public", &cc);
  AccumulateOriginCacheControl("max-age=300", &cc);
  EXPECT_TRUE(cc.cc_flags & AM::kCCOriginPublic);
  EXPECT_EQ(cc.max_age, 300u);
}

TEST(OriginCacheControl, BareSeenSurvivesAQualifiedOccurrenceElsewhere) {
  // An intermediary appending a bare `private` after the origin's qualified
  // one must win: bare-seen is the monotone signal a destructive consumer
  // keys on, so it must not be washed out by the qualified bit.
  OriginCacheControl cc;
  AccumulateOriginCacheControl("private=\"Set-Cookie\"", &cc);
  AccumulateOriginCacheControl("private", &cc);
  EXPECT_TRUE(cc.cc_flags & AM::kCCOriginPrivateBare);
  EXPECT_TRUE(cc.cc_flags & AM::kCCOriginPrivateQualified);
}

TEST(OriginCacheControl, ALaterLifetimeOverwritesAnEarlierOne) {
  OriginCacheControl cc;
  AccumulateOriginCacheControl("max-age=100", &cc);
  AccumulateOriginCacheControl("max-age=200", &cc);
  EXPECT_EQ(cc.max_age, 200u);
}

TEST(OriginCacheControl, WhitespaceAroundDirectivesAndNamesIsTolerated) {
  const OriginCacheControl cc = Parse("  public ,  max-age =  60 ");
  EXPECT_TRUE(cc.cc_flags & AM::kCCOriginPublic);
  EXPECT_EQ(cc.max_age, 60u);
}

TEST(OriginCacheControl, NullOutIsANoOpRatherThanACrash) {
  AccumulateOriginCacheControl("public", nullptr);
}

// ===========================================================================
// Historical-behaviour pin: the pre-consolidation implementation as an oracle
// ===========================================================================
//
// The nginx front stage no longer carries its own copy of this parse -- it
// calls AccumulateOriginCacheControl per header line (#1300). So this is no
// longer a comparison between two live implementations, and it is NOT kept
// alive as a drift tripwire between copies: there is one copy.
//
// What it is now is what VaryStorabilityEquivalence has been since #1299, and
// for the same reason. The implementation below is the derivation as it stood
// BEFORE consolidation, transcribed verbatim -- down to nginx's own
// ngx_strncasecmp fold, transcribed rather than assumed equivalent, because
// "it is just tolower" is exactly the kind of assumption that hides a
// difference on the bytes either side of the A-Z range. Comparing the shared
// implementation against it pins the SHIPPED behaviour of every front end that
// ever wrote one of these entries: an unintended change to the flags a stored
// entry carries goes red here, and stored entries outlive the code that wrote
// them.
//
// That makes it a behaviour pin with a fixed reference, not a duplicate under
// observation. Retiring it is a decision about how long that reference stays
// interesting -- and one to take together with the Vary oracle, which plays
// exactly this role, rather than as a side effect of a rewire.

namespace legacy {

// Transcribed from nginx's ngx_strncasecmp: folds ONLY A-Z, unsigned compare,
// early return on a shared NUL.
int NgxStrncasecmp(const unsigned char* s1, const unsigned char* s2, size_t n) {
  while (n != 0) {
    unsigned int c1 = *s1++;
    unsigned int c2 = *s2++;
    c1 = (c1 >= 'A' && c1 <= 'Z') ? (c1 | 0x20) : c1;
    c2 = (c2 >= 'A' && c2 <= 'Z') ? (c2 | 0x20) : c2;
    if (c1 == c2) {
      if (c1 != 0) {
        n--;
        continue;
      }
      return 0;
    }
    return static_cast<int>(c1) - static_cast<int>(c2);
  }
  return 0;
}

bool CcNameEq(std::string_view token, const char* name) {
  size_t len = std::strlen(name);
  if (token.size() != len) return false;
  return NgxStrncasecmp(reinterpret_cast<const unsigned char*>(token.data()),
                        reinterpret_cast<const unsigned char*>(name), len) == 0;
}

uint32_t ParseUintSaturating(std::string_view val) {
  while (!val.empty() && val.front() == ' ') val.remove_prefix(1);
  if (!val.empty() && val.front() == '"') val.remove_prefix(1);
  if (!val.empty() && val.back() == '"') val.remove_suffix(1);
  while (!val.empty() && val.front() == ' ') val.remove_prefix(1);
  if (val.empty()) return 0;
  uint64_t result = 0;
  for (char c : val) {
    if (c < '0' || c > '9') return 0;
    result = result * 10 + static_cast<uint64_t>(c - '0');
    if (result > UINT32_MAX) return UINT32_MAX;
  }
  return static_cast<uint32_t>(result);
}

// The pre-consolidation per-header-line body, unchanged.
void ParseInline(std::string_view header_value, OriginCacheControl* result) {
  std::string_view val(header_value);
  while (!val.empty()) {
    size_t comma = val.find(',');
    std::string_view token;
    if (comma == std::string_view::npos) {
      token = val;
      val = {};
    } else {
      token = val.substr(0, comma);
      val.remove_prefix(comma + 1);
    }
    while (!token.empty() && token.front() == ' ') token.remove_prefix(1);
    while (!token.empty() && token.back() == ' ') token.remove_suffix(1);
    if (token.empty()) continue;

    std::string_view name = token;
    std::string_view value;
    size_t eq = token.find('=');
    if (eq != std::string_view::npos) {
      name = token.substr(0, eq);
      value = token.substr(eq + 1);
      while (!name.empty() && name.back() == ' ') name.remove_suffix(1);
    }

    static constexpr struct {
      const char* name;
      uint16_t flag;
    } kCCDirectives[] = {
        {"no-cache", AM::kCCOriginNoCache},
        {"must-revalidate", AM::kCCOriginMustRevalidate},
        {"proxy-revalidate", AM::kCCOriginProxyRevalidate},
        {"no-store", AM::kCCOriginNoStore},
        {"private", AM::kCCOriginPrivate},
        {"public", AM::kCCOriginPublic},
        {"immutable", AM::kCCOriginImmutable},
        {"no-transform", AM::kCCOriginNoTransform},
    };
    const bool has_argument = (eq != std::string_view::npos);

    bool matched = false;
    for (const auto& d : kCCDirectives) {
      if (CcNameEq(name, d.name)) {
        result->cc_flags |= d.flag;
        if (d.flag == AM::kCCOriginPrivate) {
          result->cc_flags |= has_argument ? AM::kCCOriginPrivateQualified
                                           : AM::kCCOriginPrivateBare;
        } else if (d.flag == AM::kCCOriginNoCache) {
          result->cc_flags |= has_argument ? AM::kCCOriginNoCacheQualified
                                           : AM::kCCOriginNoCacheBare;
        }
        matched = true;
        break;
      }
    }
    if (!matched) {
      if (CcNameEq(name, "max-age")) {
        result->max_age = ParseUintSaturating(value);
      } else if (CcNameEq(name, "s-maxage")) {
        result->s_maxage = ParseUintSaturating(value);
        result->cc_flags |= AM::kCCOriginSMaxagePresent;
      }
    }
  }
}

}  // namespace legacy

TEST(OriginCacheControlEquivalence,
     AgreesWithThePreConsolidationImplementation) {
  // No piece puts a directive between commas inside a quoted-string on a
  // well-formed line: that is where the quote-aware split deliberately
  // differs from this oracle, and the tests above pin it.
  const std::vector<std::string> pieces = {
      "",
      " ",
      "public",
      "PUBLIC",
      "private",
      "private=\"Set-Cookie\"",
      "private=\"\"",
      "private=\"A, B\"",
      "no-cache",
      "no-cache=\"Set-Cookie\"",
      "no-store",
      "immutable",
      "must-revalidate",
      "proxy-revalidate",
      "no-transform",
      "max-age=600",
      "max-age =  60",
      "max-age=\"600\"",
      "max-age=abc",
      "max-age=99999999999999",
      "s-maxage=0",
      "s-maxage=1200",
      "surrogate-control=x",
      "publicx",
      "priv",
  };

  size_t compared = 0;
  for (const std::string& a : pieces) {
    for (const std::string& b : pieces) {
      for (const char* sep : {",", ", ", " , ", ",,", ""}) {
        std::string input = a;
        input += sep;
        input += b;

        OriginCacheControl got;
        AccumulateOriginCacheControl(input, &got);

        OriginCacheControl want;
        // The shared function sets header-present per call; the front stage
        // set it once per response after its line loop. Same result for the
        // >= 1 line case this corpus exercises, and both leave it clear when
        // there is no header at all (no call is made).
        want.cc_flags |= AM::kCCOriginHeaderPresent;
        legacy::ParseInline(input, &want);

        // The repeated-s-maxage and no-cache-verified bits postdate the
        // transcription; they are pinned on their own below.  So does the
        // strict no-cache scan, whose only other effect is to add the bare
        // bit to a line whose qualified no-cache it cannot verify.
        const uint16_t later_bits = AM::kCCOriginSMaxageRepeated |
                                    AM::kCCOriginNoCacheVerified |
                                    AM::kCCOriginNoCacheBare;
        EXPECT_EQ(got.cc_flags & ~later_bits, want.cc_flags & ~later_bits)
            << "flags diverged on: [" << input << "]";
        if ((want.cc_flags & AM::kCCOriginNoCacheQualified) == 0) {
          EXPECT_EQ(got.cc_flags & AM::kCCOriginNoCacheBare,
                    want.cc_flags & AM::kCCOriginNoCacheBare)
              << "bare no-cache diverged on: [" << input << "]";
          EXPECT_EQ(got.cc_flags & AM::kCCOriginNoCacheVerified, 0)
              << "verified without a qualified no-cache: [" << input << "]";
        }
        if ((want.cc_flags & AM::kCCOriginNoCacheBare) != 0) {
          EXPECT_NE(got.cc_flags & AM::kCCOriginNoCacheBare, 0)
              << "lost a bare no-cache on: [" << input << "]";
        }
        EXPECT_EQ(got.max_age, want.max_age)
            << "max-age diverged on: [" << input << "]";
        EXPECT_EQ(got.s_maxage, want.s_maxage)
            << "s-maxage diverged on: [" << input << "]";
        ++compared;
      }
    }
  }
  EXPECT_EQ(compared, pieces.size() * pieces.size() * 5);
}

// --- qualified no-cache: Set-Cookie only -----------------------------------
//
// `no-cache="Set-Cookie"` restricts one field that is never stored and never
// replayed, so the response may be reused while fresh.  Verified is set only
// when a strict, quote-aware reading of the line agrees that every
// `no-cache` on it names only Set-Cookie / Set-Cookie2; any other qualified
// occurrence also sets Bare, and NoCacheIsBlanket reads Bare as blanket.

uint16_t ParseLines(std::initializer_list<std::string_view> lines) {
  OriginCacheControl cc;
  for (std::string_view line : lines) AccumulateOriginCacheControl(line, &cc);
  return cc.cc_flags;
}

bool Blanket(uint16_t flags) { return NoCacheIsBlanket(flags); }

TEST(OriginCacheControlNoCacheField, SetCookieNamesAreVerified) {
  for (std::string_view line : {
           "no-cache=\"Set-Cookie\"",
           "no-cache=\"set-cookie2\"",
           "no-cache=\"Set-Cookie, Set-Cookie2\"",
           "no-cache=\"SET-COOKIE\",max-age=60",
           "no-cache=Set-Cookie",
           "no-cache=set-cookie2, max-age=60",
           "max-age=60, no-cache=\"Set-Cookie\"",
           "private=\"x\", no-cache=\"Set-Cookie\"",
           "no-cache = \" Set-Cookie ,Set-Cookie2 \" , max-age=60",
           "No-Cache=\"Set-Cookie\"",
           "no-cache=\"Set-Cookie\", no-cache=\"Set-Cookie2\"",
           "max-age=\"600\", no-cache=\"Set-Cookie\"",
           ", no-cache=\"Set-Cookie\",,",
       }) {
    const uint16_t f = ParseLines({line});
    EXPECT_NE(f & AM::kCCOriginNoCache, 0) << line;
    EXPECT_NE(f & AM::kCCOriginNoCacheQualified, 0) << line;
    EXPECT_NE(f & AM::kCCOriginNoCacheVerified, 0) << line;
    EXPECT_EQ(f & AM::kCCOriginNoCacheBare, 0) << line;
    EXPECT_FALSE(Blanket(f)) << line;
  }
}

TEST(OriginCacheControlNoCacheField, AnythingElseIsBare) {
  for (std::string_view line : {
           "no-cache",
           "no-cache=\"Link\"",
           "no-cache=\"ETag\"",
           "no-cache=\"Set-Cookie, Link\"",
           "no-cache=\"\"",
           "no-cache=\" \"",
           "no-cache=",
           "no-cache=\"x, max-age=99999\"",
           "no-cache=\"Set-Cookie\"junk",
           "no-cache=\"Set-Cookie\" junk",
           "no-cache=\"Set\\-Cookie\"",
           "no-cache=\"Set-Cookie,\"",
           "no-cache=\",Set-Cookie\"",
           "no-cache=\"Set-Cookie Set-Cookie2\"",
           "no-cache=Set-Cookie\"",
           "no-cache=Link",
           "no-cache=\"Set-Cookie\";x",
           "no-cache=\"Set-Cookie\", no-cache",
           "no-cache, no-cache=\"Set-Cookie\"",
           "no-cache=\"Set-Cookie\", no-cache=\"X-Foo\"",
           // The comma split reads a second no-cache inside the quoted
           // extension; the strict scan reads one.  They disagree, so the
           // line is not trusted.
           "no-cache=\"Set-Cookie\", ext=\"x, no-cache=Link\"",
           // A quoted comma anywhere else on the line is where the split
           // reads a directive the origin did not send.
           "no-cache=\"Set-Cookie\", ext=\"a, max-age=99999\"",
           "no-cache=\"Set-Cookie\", ext=\"a\\, max-age=99999\"",
           "max-age=60, x=\"unterminated, no-cache=\"Set-Cookie\"",
           "no-cache=\"Set-Cookie\", @bad",
       }) {
    const uint16_t f = ParseLines({line});
    EXPECT_NE(f & AM::kCCOriginNoCache, 0) << line;
    EXPECT_NE(f & AM::kCCOriginNoCacheBare, 0) << line;
    EXPECT_TRUE(Blanket(f)) << line;
  }
}

TEST(OriginCacheControlNoCacheField, UnterminatedQuoteKeepsTheLaterNoStore) {
  // The strict scan gives up on the line; the comma split still reads the
  // no-store that follows, as it always has.
  const uint16_t f = ParseLines({"no-cache=\"Set-Cookie, no-store"});
  EXPECT_NE(f & AM::kCCOriginNoStore, 0);
  EXPECT_NE(f & AM::kCCOriginNoCacheBare, 0);
  EXPECT_EQ(f & AM::kCCOriginNoCacheVerified, 0);
  EXPECT_TRUE(Blanket(f));
}

TEST(OriginCacheControlNoCacheField, LinesCombineAndBareWins) {
  EXPECT_TRUE(
      Blanket(ParseLines({"no-cache=\"Set-Cookie\"", "no-cache=\"X-Foo\""})));
  EXPECT_TRUE(
      Blanket(ParseLines({"no-cache=\"X-Foo\"", "no-cache=\"Set-Cookie\""})));
  EXPECT_TRUE(Blanket(ParseLines({"no-cache=\"Set-Cookie\"", "no-cache"})));
  EXPECT_TRUE(Blanket(ParseLines({"no-cache", "no-cache=\"Set-Cookie\""})));
  EXPECT_FALSE(
      Blanket(ParseLines({"no-cache=\"Set-Cookie\"", "max-age=60, public"})));
  EXPECT_FALSE(Blanket(
      ParseLines({"no-cache=\"Set-Cookie\"", "no-cache=\"Set-Cookie2\""})));
}

TEST(OriginCacheControlNoCacheField, QuotedNoCacheOnAnotherLineIsText) {
  // On a line of its own, a well-formed quoted argument holding `no-cache`
  // is text: the response's only no-cache is the Set-Cookie one.
  for (std::string_view other :
       {"ext=\"x, no-cache=Link\"", "ext=\"x, no-cache, y\""}) {
    const uint16_t f = ParseLines({"no-cache=\"Set-Cookie\"", other});
    EXPECT_NE(f & AM::kCCOriginNoCacheVerified, 0) << other;
    EXPECT_EQ(f & AM::kCCOriginNoCacheBare, 0) << other;
    EXPECT_FALSE(Blanket(f)) << other;
  }
}

TEST(OriginCacheControlNoCacheField, NoNoCacheIsNotBlanketAndNotVerified) {
  const uint16_t f = ParseLines({"max-age=60, ext=\"a, b\""});
  EXPECT_FALSE(Blanket(f));
  EXPECT_EQ(f & (AM::kCCOriginNoCache | AM::kCCOriginNoCacheBare |
                 AM::kCCOriginNoCacheVerified),
            0);
}

TEST(OriginCacheControlNoCacheField, OtherBitsAndLifetimesAreUnchanged) {
  // The strict scan decides only Verified versus Bare.
  OriginCacheControl cc;
  AccumulateOriginCacheControl(
      "public, max-age=600, s-maxage=120, no-cache=\"Set-Cookie\", "
      "must-revalidate, no-transform",
      &cc);
  EXPECT_EQ(cc.max_age, 600u);
  EXPECT_EQ(cc.s_maxage, 120u);
  EXPECT_EQ(cc.cc_flags,
            AM::kCCOriginHeaderPresent | AM::kCCOriginPublic |
                AM::kCCOriginSMaxagePresent | AM::kCCOriginNoCache |
                AM::kCCOriginNoCacheQualified | AM::kCCOriginNoCacheVerified |
                AM::kCCOriginMustRevalidate | AM::kCCOriginNoTransform);
}

TEST(OriginCacheControlNoCacheField, LegacyQualifiedOnlyFlagsStayBlanket) {
  // Written before the Verified bit existed.
  EXPECT_TRUE(Blanket(AM::kCCOriginHeaderPresent | AM::kCCOriginNoCache |
                      AM::kCCOriginNoCacheQualified));
  // No form bits at all: older still.
  EXPECT_TRUE(Blanket(AM::kCCOriginHeaderPresent | AM::kCCOriginNoCache));
  // Verified alone, without the base or qualified bit, changes nothing.
  EXPECT_FALSE(Blanket(AM::kCCOriginNoCacheVerified));
  EXPECT_TRUE(Blanket(AM::kCCOriginNoCache | AM::kCCOriginNoCacheVerified));
}

TEST(OriginCacheControlTest, RepeatedSMaxageIsMarked) {
  for (const char* line :
       {"s-maxage=60", "max-age=60, s-maxage=60", "public, s-maxage=0"}) {
    OriginCacheControl cc;
    AccumulateOriginCacheControl(line, &cc);
    EXPECT_EQ(cc.cc_flags & AM::kCCOriginSMaxageRepeated, 0) << line;
  }
  for (const char* line :
       {"s-maxage=60, s-maxage=60", "s-maxage=60, S-MaxAge=120",
        "s-maxage=abc, s-maxage=60"}) {
    OriginCacheControl cc;
    AccumulateOriginCacheControl(line, &cc);
    EXPECT_NE(cc.cc_flags & AM::kCCOriginSMaxageRepeated, 0) << line;
    EXPECT_NE(cc.cc_flags & AM::kCCOriginSMaxagePresent, 0) << line;
  }
  // Across header lines too.
  OriginCacheControl cc;
  AccumulateOriginCacheControl("s-maxage=60", &cc);
  AccumulateOriginCacheControl("max-age=10", &cc);
  EXPECT_EQ(cc.cc_flags & AM::kCCOriginSMaxageRepeated, 0);
  AccumulateOriginCacheControl("s-maxage=60", &cc);
  EXPECT_NE(cc.cc_flags & AM::kCCOriginSMaxageRepeated, 0);
}

}  // namespace
}  // namespace pagespeed
