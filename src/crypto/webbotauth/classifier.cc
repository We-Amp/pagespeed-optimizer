// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Ported from mod_pagespeed pagespeed/kernel/webbotauth/classifier.cc
// @ 8e15a19ce (2026-07-02). Keep logic in sync manually; the RFC 9421/8941
// core is standards-frozen.

#include "src/crypto/webbotauth/classifier.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "src/crypto/webbotauth/jwks.h"

namespace pagespeed {
namespace webbotauth {

const char* VerdictToken(Verdict v) {
  switch (v) {
    case Verdict::kHuman:
      return "human";
    case Verdict::kSignedAgent:
      return "signed-agent";
    case Verdict::kVerifiedBot:
      return "verified-bot";
    case Verdict::kUnknown:
      return "unknown";
  }
  return "unknown";
}

std::string_view TrimMapWhitespace(std::string_view text) {
  auto is_space = [](char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
  };
  while (!text.empty() && is_space(text.front())) text.remove_prefix(1);
  while (!text.empty() && is_space(text.back())) text.remove_suffix(1);
  return text;
}

void VerifiedBotRegistry::Register(std::string_view keyid,
                                   std::string_view bot_name) {
  Entries& entries = map_[std::string(keyid)];
  entries.has_unqualified = true;
  entries.unqualified_name = std::string(bot_name);
}

void VerifiedBotRegistry::RegisterForSource(std::string_view keyid,
                                            std::string_view source,
                                            std::string_view bot_name) {
  Entries& entries = map_[std::string(keyid)];
  for (QualifiedEntry& q : entries.qualified) {
    if (absl::EqualsIgnoreCase(q.source, source)) {
      q.source = std::string(source);
      q.name = std::string(bot_name);
      return;
    }
  }
  entries.qualified.push_back({std::string(source), std::string(bot_name)});
}

bool VerifiedBotRegistry::Lookup(std::string_view keyid,
                                 std::string* bot_name) const {
  auto it = map_.find(keyid);
  if (it == map_.end() || !it->second.has_unqualified) return false;
  if (bot_name != nullptr) *bot_name = it->second.unqualified_name;
  return true;
}

bool VerifiedBotRegistry::LookupForSource(
    std::string_view keyid, std::string_view source,
    const std::vector<std::string>* other_sources, std::string* bot_name,
    std::string* key_spec) const {
  auto it = map_.find(keyid);
  if (it == map_.end()) return false;
  auto names = [&](const QualifiedEntry& q) {
    if (!source.empty() && absl::EqualsIgnoreCase(q.source, source)) {
      return true;
    }
    if (other_sources != nullptr) {
      for (const std::string& other : *other_sources) {
        if (!other.empty() && absl::EqualsIgnoreCase(q.source, other)) {
          return true;
        }
      }
    }
    return false;
  };
  for (const QualifiedEntry& q : it->second.qualified) {
    if (!names(q)) continue;
    if (bot_name != nullptr) *bot_name = q.name;
    if (key_spec != nullptr) *key_spec = absl::StrCat(keyid, "@", q.source);
    return true;
  }
  return false;
}

bool VerifiedBotRegistry::HasKeyid(std::string_view keyid) const {
  return map_.find(keyid) != map_.end();
}

bool VerifiedBotRegistry::IsQualifiedKeySpec(std::string_view text) const {
  const size_t at = text.rfind('@');
  if (at == std::string_view::npos) return false;
  auto it = map_.find(text.substr(0, at));
  if (it == map_.end()) return false;
  const std::string_view source = text.substr(at + 1);
  for (const QualifiedEntry& q : it->second.qualified) {
    if (absl::EqualsIgnoreCase(q.source, source)) return true;
  }
  return false;
}

void ParseVerifiedBotsMap(std::string_view map,
                          const std::vector<std::string>& source_names,
                          VerifiedBotRegistry* registry,
                          VerifiedBotsMapDiagnostics* diagnostics) {
  KeySources sources;
  sources.names = source_names;
  ParseVerifiedBotsMap(map, sources, registry, diagnostics);
}

void ParseVerifiedBotsMap(std::string_view map, const KeySources& sources,
                          VerifiedBotRegistry* registry,
                          VerifiedBotsMapDiagnostics* diagnostics) {
  if (registry == nullptr) return;
  registry->set_key_source_count(sources.count());
  VerifiedBotsMapDiagnostics unused;
  VerifiedBotsMapDiagnostics* diag =
      diagnostics != nullptr ? diagnostics : &unused;
  size_t pos = 0;
  while (pos < map.size()) {
    size_t comma = map.find(',', pos);
    if (comma == std::string_view::npos) comma = map.size();
    const std::string_view entry =
        TrimMapWhitespace(map.substr(pos, comma - pos));
    pos = comma + 1;
    if (entry.empty()) continue;
    const size_t eq = entry.find('=');
    const std::string_view key_spec =
        eq == std::string_view::npos ? std::string_view{}
                                     : TrimMapWhitespace(entry.substr(0, eq));
    const std::string_view name = eq == std::string_view::npos
                                      ? std::string_view{}
                                      : TrimMapWhitespace(entry.substr(eq + 1));
    if (key_spec.empty() || name.empty()) {
      diag->malformed.emplace_back(entry);
      continue;
    }
    // Source-qualified only when the text after the last "@" names a
    // configured key source; otherwise the whole key spec is the keyid.
    const size_t at = key_spec.rfind('@');
    const std::string_view suffix = at == std::string_view::npos
                                        ? std::string_view{}
                                        : key_spec.substr(at + 1);
    if (sources.IsName(suffix)) {
      const std::string_view keyid = key_spec.substr(0, at);
      if (keyid.empty()) {
        diag->malformed.emplace_back(entry);
        continue;
      }
      if (sources.IsSharedName(suffix)) {
        // The name stands for several key directories: it does not say which
        // one, so the entry names no key.
        diag->shared_source.emplace_back(key_spec);
        continue;
      }
      registry->RegisterForSource(keyid, suffix, name);
      if (sources.single()) {
        // One source: the keyid may just as well be the whole key spec.
        registry->Register(key_spec, name);
      } else {
        diag->read_as_qualified.emplace_back(key_spec);
      }
      continue;
    }
    registry->Register(key_spec, name);
    if (!sources.single() && sources.count() > 0 &&
        !IsJwkThumbprintShaped(key_spec)) {
      diag->needs_source.emplace_back(key_spec);
    }
  }
}

bool NeedsKeyThumbprint(std::string_view keyid,
                        const VerifiedBotRegistry& registry) {
  return registry.key_source_count() != 1 && IsJwkThumbprintShaped(keyid) &&
         registry.Lookup(keyid, nullptr);
}

Classification ClassifyVerified(const VerifiedKey& key,
                                const VerifiedBotRegistry& registry) {
  Classification c;
  // 1. An entry qualified with the source the key came from.
  if (registry.LookupForSource(key.keyid, key.source, key.other_sources,
                               &c.bot_name, &c.counter_key)) {
    c.verdict = Verdict::kVerifiedBot;
    return c;
  }
  // 2. An unqualified entry, when the keyid is bound to this key: it is the
  //    key's own thumbprint, or there is only one key source it can name.
  const bool keyid_is_thumbprint =
      !key.thumbprint.empty() && key.keyid == key.thumbprint;
  if ((keyid_is_thumbprint || registry.key_source_count() == 1) &&
      registry.Lookup(key.keyid, &c.bot_name)) {
    c.verdict = Verdict::kVerifiedBot;
    c.counter_key = std::string(key.keyid);
    return c;
  }
  // 3. A valid signature that no entry names: a signed agent. When the keyid
  //    is in the map all the same, or reads as the key spec of a qualified
  //    entry, count it apart from the map's entries (a keyid cannot contain a
  //    line feed, so this form never equals a key spec).
  c.verdict = Verdict::kSignedAgent;
  c.bot_name.clear();
  c.counter_key =
      registry.HasKeyid(key.keyid) || registry.IsQualifiedKeySpec(key.keyid)
          ? absl::StrCat(key.source, "\n", key.keyid)
          : std::string(key.keyid);
  return c;
}

}  // namespace webbotauth
}  // namespace pagespeed
