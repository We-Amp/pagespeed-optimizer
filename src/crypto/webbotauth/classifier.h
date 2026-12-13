// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// In sync with mod_pagespeed pagespeed/kernel/webbotauth/classifier.h @
// 626ddfa95 (2026-07-03). Keep logic in sync manually; the RFC 9421/8941 core
// is standards-frozen.
//
// Verdict enum and the static operator-curated keyid -> bot-name map used to
// promote a cryptographically-valid signed agent to "verified bot". The
// verified-bot tier is a check against an operator-owned map: the keyid must
// be in it, and the entry must be bound to the key that verified, by the
// key's thumbprint, by the key source the entry names, or because only one
// key source is configured. The map is intentionally empty by default and is
// populated by the operator; nothing is hardcoded as trusted.

#ifndef PAGESPEED_SRC_CRYPTO_WEBBOTAUTH_CLASSIFIER_H_
#define PAGESPEED_SRC_CRYPTO_WEBBOTAUTH_CLASSIFIER_H_

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "src/crypto/webbotauth/key_directory.h"

namespace pagespeed {
namespace webbotauth {

enum class Verdict : std::uint8_t {
  // No web-bot-auth signature material: either the request carries no
  // Signature-Input/Signature headers at all, or it carries parseable
  // signature material with NO member tagged "web-bot-auth" (some other
  // signing scheme -- classified exactly as if unsigned, never invalid).
  // LOAD-BEARING INVARIANT (the nginx wiring depends on it): after the
  // wiring's no-material short-circuit, kHuman is reachable ONLY via the
  // untagged/other-tag path -- do not add other kHuman returns to
  // VerifyAndClassify without revisiting the wiring's label/counter logic.
  // (2.0 extension; 1.15's kHuman is still headers-absent-only.)
  kHuman,
  kSignedAgent,  // valid Ed25519 signature; no verified-bot entry names the key
  kVerifiedBot,  // valid signature AND an operator verified-bot entry names it
  kUnknown,      // any failure: malformed, unsupported, bad sig, fetch/SSRF
                 //   refusal, expired, etc. NEVER throws.
};

// Stable short token for logging / nginx variable surfacing.
const char* VerdictToken(Verdict v);

// Operator-curated verified-bot registry: keyid -> human-readable bot name.
// Default-empty. Injectable so the unit test can register a test keyid without
// touching global state across tests.
//
// An entry is either unqualified (a keyid) or source-qualified (a keyid and
// the name of the key source the key must come from; written
// `keyid@source=name` in the operator map, see ParseVerifiedBotsMap). The
// registry also records how many key sources are configured, which decides
// whether an unqualified entry may name a key (see ClassifyVerified).
class VerifiedBotRegistry {
 public:
  VerifiedBotRegistry() = default;

  // Register an unqualified entry (operator config). Replaces an earlier
  // unqualified entry for the same keyid.
  void Register(std::string_view keyid, std::string_view bot_name);

  // Register a source-qualified entry. `source` is kept as written and
  // compared ASCII case-insensitively. Replaces an earlier entry for the same
  // keyid and source.
  void RegisterForSource(std::string_view keyid, std::string_view source,
                         std::string_view bot_name);

  // Returns true and sets *bot_name if the keyid has an unqualified entry.
  bool Lookup(std::string_view keyid, std::string* bot_name) const;

  // Returns true and sets *bot_name and *key_spec (the entry as written,
  // `keyid@source`) if the keyid has an entry qualified with `source` or with
  // one of `other_sources` (may be null).
  bool LookupForSource(std::string_view keyid, std::string_view source,
                       const std::vector<std::string>* other_sources,
                       std::string* bot_name, std::string* key_spec) const;

  // True when the keyid has any entry, qualified or not.
  bool HasKeyid(std::string_view keyid) const;

  // True when `text` reads as the key spec (`keyid@source`) of a
  // source-qualified entry.
  bool IsQualifiedKeySpec(std::string_view text) const;

  // The number of configured key sources (key directories, plus a local key
  // file where the product has one); see KeySources::count. An embedding
  // with several sources must set it; the default is a single source.
  void set_key_source_count(size_t n) { key_source_count_ = n; }
  size_t key_source_count() const { return key_source_count_; }

  // Iterate every registered (key spec, bot_name) pair, where the key spec is
  // the entry as written: `keyid` or `keyid@source`.  Used by the opt-in
  // counter endpoint to join operator-assigned names against the per-signer
  // slots by key-spec hash.  Read-only; order is the map's.
  template <typename Fn>
  void ForEach(Fn&& fn) const {
    for (const auto& [keyid, entries] : map_) {
      if (entries.has_unqualified) {
        fn(std::string_view(keyid), std::string_view(entries.unqualified_name));
      }
      for (const QualifiedEntry& q : entries.qualified) {
        const std::string spec = keyid + "@" + q.source;
        fn(std::string_view(spec), std::string_view(q.name));
      }
    }
  }

  bool empty() const { return map_.empty(); }

 private:
  struct QualifiedEntry {
    std::string source;  // as written
    std::string name;
  };
  struct Entries {
    bool has_unqualified = false;
    std::string unqualified_name;
    std::vector<QualifiedEntry> qualified;
  };
  // keyid -> entries (transparent comparator: lookup by string_view).
  std::map<std::string, Entries, std::less<>> map_;
  size_t key_source_count_ = 1;
};

// What a verified-bot map could not use, for the caller to log at
// configuration load.
struct VerifiedBotsMapDiagnostics {
  // Entries that are not `keyid=name` (empty keyid or empty name); skipped.
  std::vector<std::string> malformed;
  // Unqualified entries that name a key by a keyid that is not in RFC 7638
  // thumbprint form while more than one key source is configured. They are
  // registered, but name no key until the entry uses the key's thumbprint or
  // names a source (`keyid@source=name`).
  std::vector<std::string> needs_source;
  // Entries qualified with a source name that stands for more than one key
  // directory (KeySources::shared_names). The name cannot say which
  // directory is meant, so the entry is not registered; only the key's
  // thumbprint can name a key from such directories.
  std::vector<std::string> shared_source;
  // Entries read as source-qualified while more than one key source is
  // configured. Not a fault: it records that `a@h` was read as keyid `a`
  // from source `h`. A keyid that itself ends in `@h` is written `a@h@h`.
  std::vector<std::string> read_as_qualified;
};

// What to tell the operator about each kind of diagnostic, after naming the
// entry. One wording for every place that logs them.
inline constexpr char kVerifiedBotNeedsSourceText[] =
    "more than one key directory is configured and the entry does not say "
    "which one its key comes from, so its name is not applied; use the key's "
    "JWK thumbprint as the keyid, or write keyid@host=name when that host "
    "has one key directory";
inline constexpr char kVerifiedBotSharedSourceText[] =
    "more than one key directory is configured on that host, so the host "
    "does not say which one the key comes from and the name is not applied; "
    "use the key's JWK thumbprint as the keyid";
inline constexpr char kVerifiedBotReadAsQualifiedText[] =
    "read as a keyid and the key directory host its key comes from; a keyid "
    "that itself ends in @host is written keyid@host@host";

// The whitespace an operator map is trimmed of, around entries and around
// their parts: space, tab, CR and LF. Every reader of the map (this parser
// and the metrics name join) trims with this function, so they agree on the
// text of a key spec.
std::string_view TrimMapWhitespace(std::string_view text);

// Parse the operator verified-bot map into *registry (added to what it holds)
// and set its key-source count to sources.count().
//
//   map   = entry *( "," entry )
//   entry = keyid [ "@" source ] "=" name
//
// Entries and their parts are trimmed (TrimMapWhitespace); empty entries are
// skipped. An entry splits at its first "="; the left side is the key spec.
// When the text after the LAST "@" of the key spec is the name of a
// configured key source (ASCII case-insensitive), the entry is
// source-qualified: the keyid is the text before that "@". Otherwise the
// whole key spec is the keyid, so a keyid that contains "@" keeps its
// meaning.
//
// With exactly one key source the two readings of `a@<that source>` cannot
// conflict, so both are registered: the qualified entry, and an unqualified
// entry for the whole key spec. A keyid that ends in `@<host>` therefore
// keeps matching when that host is the only source.
//
// An entry qualified with a name that stands for several key directories is
// not registered (see VerifiedBotsMapDiagnostics::shared_source).
// `diagnostics` may be null.
void ParseVerifiedBotsMap(std::string_view map, const KeySources& sources,
                          VerifiedBotRegistry* registry,
                          VerifiedBotsMapDiagnostics* diagnostics);
// The same, for source names that each stand for one key directory.
void ParseVerifiedBotsMap(std::string_view map,
                          const std::vector<std::string>& source_names,
                          VerifiedBotRegistry* registry,
                          VerifiedBotsMapDiagnostics* diagnostics);

// The key a signature verified with, as ClassifyVerified needs it.
struct VerifiedKey {
  std::string_view keyid;  // the signature's keyid
  // RFC 7638 thumbprint of the key that verified. May be left empty when it
  // cannot matter: see NeedsKeyThumbprint.
  std::string_view thumbprint;
  std::string_view source;  // the key source it came from; may be empty
  const std::vector<std::string>* other_sources = nullptr;  // same key bytes
};

struct Classification {
  Verdict verdict = Verdict::kSignedAgent;
  std::string bot_name;  // set when verdict == kVerifiedBot
  // The string the per-signer counter is keyed on. It equals a registry key
  // spec only when that entry named this key, so a counter never carries the
  // name of an entry that did not.
  std::string counter_key;
};

// Given a successful signature verification with `key`, classify as
// kVerifiedBot or kSignedAgent. The keyid names a verified bot when
//   1. it has an entry qualified with the source the key came from; or else
//   2. it has an unqualified entry, and either the keyid is the RFC 7638
//      thumbprint of the key that verified, or exactly one key source is
//      configured.
// A qualified entry never names a key from another source. Any other valid
// signature is a signed agent.
Classification ClassifyVerified(const VerifiedKey& key,
                                const VerifiedBotRegistry& registry);

// True when ClassifyVerified can only decide with the thumbprint of the key
// that verified: more than one key source is configured and `keyid` has an
// unqualified entry in thumbprint form. In every other case the caller may
// leave VerifiedKey::thumbprint empty and skip computing it.
bool NeedsKeyThumbprint(std::string_view keyid,
                        const VerifiedBotRegistry& registry);

}  // namespace webbotauth
}  // namespace pagespeed

#endif  // PAGESPEED_SRC_CRYPTO_WEBBOTAUTH_CLASSIFIER_H_
