// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Tests for the server-name and alias matching that decides which request
// hostnames a server block stands behind (src/nginx/host_vouch.h).

#include "src/nginx/host_vouch.h"

#include <initializer_list>
#include <string>
#include <string_view>
#include <unordered_map>

#include "gtest/gtest.h"

using pagespeed::AuthorityHost;
using pagespeed::HostAliasesName;
using pagespeed::ServerNameCanVouch;
using pagespeed::ServerNameMatchesHost;
using pagespeed::VouchHostEntryIsValid;

namespace {

TEST(HostVouch, AuthorityHostDropsPortCaseAndTrailingDot) {
  EXPECT_EQ("example.com", AuthorityHost("Example.COM"));
  EXPECT_EQ("example.com", AuthorityHost("example.com:8080"));
  EXPECT_EQ("example.com", AuthorityHost("example.com.:443"));
  EXPECT_EQ("[::1]", AuthorityHost("[::1]:8080"));
  EXPECT_EQ("[::1]", AuthorityHost("[::1]"));
  EXPECT_EQ("10.0.0.5", AuthorityHost("10.0.0.5:80"));
  EXPECT_EQ("", AuthorityHost(""));
  EXPECT_EQ("", AuthorityHost("[::1"));
}

TEST(HostVouch, ExactNameMatchesOnlyThatName) {
  EXPECT_TRUE(ServerNameMatchesHost("example.com", "example.com"));
  EXPECT_TRUE(ServerNameMatchesHost("Example.com", "example.com"));
  EXPECT_FALSE(ServerNameMatchesHost("example.com", "www.example.com"));
  EXPECT_FALSE(ServerNameMatchesHost("example.com", "example.com.evil"));
  EXPECT_FALSE(ServerNameMatchesHost("example.com", "10.0.0.5"));
}

TEST(HostVouch, LeadingWildcardNeedsALabelBelowTheDomain) {
  EXPECT_TRUE(ServerNameMatchesHost("*.example.com", "www.example.com"));
  EXPECT_TRUE(ServerNameMatchesHost("*.example.com", "a.b.example.com"));
  EXPECT_FALSE(ServerNameMatchesHost("*.example.com", "example.com"));
  EXPECT_FALSE(ServerNameMatchesHost("*.example.com", "badexample.com"));
  EXPECT_FALSE(ServerNameMatchesHost("*.example.com", "example.com.other"));
}

TEST(HostVouch, DotWildcardAlsoNamesTheDomainItself) {
  EXPECT_TRUE(ServerNameMatchesHost(".example.com", "example.com"));
  EXPECT_TRUE(ServerNameMatchesHost(".example.com", "www.example.com"));
  EXPECT_FALSE(ServerNameMatchesHost(".example.com", "badexample.com"));
}

// A trailing wildcard matches the prefix under any domain: it never vouches.
TEST(HostVouch, TrailingWildcardNamesNothing) {
  for (const char* host :
       {"www.example.org", "www.example.co.uk", "www.example.other.test",
        "www.example.", "www.example.*"}) {
    EXPECT_FALSE(ServerNameMatchesHost("www.example.*", host)) << host;
  }
  EXPECT_FALSE(ServerNameMatchesHost("*", "example.com"));
  EXPECT_FALSE(ServerNameCanVouch("www.example.*"));
}

TEST(HostVouch, CatchAllNamesVouchForNothing) {
  EXPECT_FALSE(ServerNameMatchesHost("", "example.com"));
  EXPECT_FALSE(ServerNameMatchesHost("_", "example.com"));
  EXPECT_FALSE(ServerNameMatchesHost("example.com", ""));
  // "_" is a valid authority byte string, and still names nothing.
  EXPECT_TRUE(pagespeed::HostnameIsAuthority("_"));
  EXPECT_FALSE(ServerNameMatchesHost("_", "_"));
  EXPECT_FALSE(ServerNameCanVouch("_"));
  EXPECT_FALSE(ServerNameCanVouch(""));
}

TEST(HostVouch, OnlyExactAndLeadingWildcardNamesCanVouch) {
  EXPECT_TRUE(ServerNameCanVouch("example.com"));
  EXPECT_TRUE(ServerNameCanVouch("*.example.com"));
  EXPECT_TRUE(ServerNameCanVouch(".example.com"));
  EXPECT_FALSE(ServerNameCanVouch("~^www\\.example\\."));
  EXPECT_FALSE(ServerNameCanVouch("www.example.*"));
}

// The vouch requires an authority (HostnameIsAuthority) before any name
// matcher runs: the matchers compare names, not authorities.
TEST(HostVouch, RequiresAnAuthorityBeforeNameMatch) {
  for (const char* host :
       {"a.invalid?.example.com", "a.invalid#.example.com",
        "a.invalid\\.example.com", "b.invalid@a.example.com"}) {
    const std::string h = AuthorityHost(host);
    EXPECT_TRUE(ServerNameMatchesHost("*.example.com", h)) << host;
    EXPECT_TRUE(ServerNameMatchesHost(".example.com", h)) << host;
    EXPECT_FALSE(pagespeed::HostnameIsAuthority(host)) << host;
  }
  // The control: a name below the wildcard is still an authority.
  EXPECT_TRUE(pagespeed::HostnameIsAuthority("a.example.com"));
  EXPECT_TRUE(ServerNameMatchesHost("*.example.com", "a.example.com"));
}

TEST(HostVouch, VouchHostsAcceptsExactAndLeadingWildcardNames) {
  for (const char* entry :
       {"example.com", "Example.COM", "example.com.", "*.example.com",
        ".example.com", ".example.com.", "*.sub.example.com", "localhost",
        "my_host.example", "10.0.0.5", "[::1]", "xn--bcher-kva.example"}) {
    std::string why;
    EXPECT_TRUE(VouchHostEntryIsValid(entry, &why)) << entry << ": " << why;
  }
}

TEST(HostVouch, VouchHostsRefusesEverythingElse) {
  for (std::string_view entry :
       std::initializer_list<std::string_view>{"",
                                               "~x",
                                               "~^x",
                                               "~^www\\.example\\.",
                                               "www.example.*",
                                               "www.*",
                                               "*",
                                               "*.",
                                               ".",
                                               "_",
                                               "a?b",
                                               "a#b",
                                               "a/b",
                                               "a\\b",
                                               "a@b",
                                               "a b",
                                               "a*b",
                                               "*.*.example.com",
                                               "**.example.com",
                                               "..example.com",
                                               "*..example.com",
                                               "example.com:8080",
                                               "*.example.com:80",
                                               "[::1]:80",
                                               "*.[::1]",
                                               ".[::1]",
                                               "*.10.0.0.5:1",
                                               "*.com",
                                               ".com",
                                               "*.uk",
                                               ".uk",
                                               "*.com.",
                                               ".localhost",
                                               "*.10.0.0.1",
                                               ".10.0.0.1",
                                               "*.0.0.1",
                                               ".1",
                                               std::string_view("a\0b", 3),
                                               "a%2fb",
                                               "b\xc3\xa4.example"}) {
    std::string why;
    EXPECT_FALSE(VouchHostEntryIsValid(entry, &why))
        << std::string(entry.data(), entry.size());
    EXPECT_FALSE(why.empty()) << std::string(entry.data(), entry.size());
  }
  EXPECT_FALSE(VouchHostEntryIsValid("~x", nullptr));
}

// A vouch-hosts entry is matched with the same matcher as a server name.
TEST(HostVouch, VouchHostsEntriesMatchLikeServerNames) {
  EXPECT_TRUE(ServerNameMatchesHost("*.wild.test", "www.wild.test"));
  EXPECT_FALSE(ServerNameMatchesHost("*.wild.test", "www.wild.other.test"));
  EXPECT_FALSE(ServerNameMatchesHost("*.wild.test", "wild.test"));
  EXPECT_TRUE(ServerNameMatchesHost(".wild.test", "wild.test"));
}

TEST(HostVouch, AliasTableNamesBothSides) {
  const std::unordered_map<std::string, std::string> aliases = {
      {"www.example.com", "example.com"}, {"cdn.example.net:8080", "cdn"}};
  EXPECT_TRUE(HostAliasesName(aliases, "www.example.com"));
  EXPECT_TRUE(HostAliasesName(aliases, "example.com"));
  EXPECT_TRUE(HostAliasesName(aliases, "cdn.example.net:8080"));
  EXPECT_FALSE(HostAliasesName(aliases, "cdn.example.net"));
  EXPECT_FALSE(HostAliasesName(aliases, "other.example.com"));
  EXPECT_FALSE(HostAliasesName(aliases, ""));
  EXPECT_FALSE(HostAliasesName({}, "example.com"));
}

}  // namespace
