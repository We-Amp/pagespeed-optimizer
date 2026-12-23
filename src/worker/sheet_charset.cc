// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/worker/sheet_charset.h"

#include <algorithm>
#include <functional>
#include <string>
#include <string_view>

#include "absl/strings/ascii.h"
#include "absl/strings/match.h"
#include "lib/css/css_import_flattener.h"

namespace pagespeed {

std::string CanonicalCharset(std::string_view label) {
  label = absl::StripAsciiWhitespace(label);
  if (!label.empty() && (label.front() == '"' || label.front() == '\'')) {
    label.remove_prefix(1);
  }
  if (!label.empty() && (label.back() == '"' || label.back() == '\'')) {
    label.remove_suffix(1);
  }
  std::string name = absl::AsciiStrToLower(absl::StripAsciiWhitespace(label));
  if (name == "utf8" || name == "unicode-1-1-utf-8" ||
      name == "unicode11utf8" || name == "unicode20utf8" ||
      name == "x-unicode20utf8") {
    return "utf-8";
  }
  if (name == "iso-8859-1" || name == "iso8859-1" || name == "iso_8859-1" ||
      name == "latin1" || name == "l1" || name == "us-ascii" ||
      name == "ascii" || name == "cp1252" || name == "x-cp1252" ||
      name == "ansi_x3.4-1968" || name == "cp819" || name == "csisolatin1" ||
      name == "ibm819" || name == "iso-ir-100" || name == "iso88591" ||
      name == "iso_8859-1:1987") {
    return "windows-1252";
  }
  return name;
}

std::string CanonicalCharsetInText(std::string_view label) {
  std::string name = CanonicalCharset(label);
  if (name.starts_with("utf-16")) return "utf-8";
  return name;
}

std::string CharsetOfContentType(std::string_view content_type) {
  size_t pos = content_type.find(';');
  while (pos != std::string_view::npos) {
    content_type.remove_prefix(pos + 1);
    pos = content_type.find(';');
    const std::string_view parameter =
        absl::StripAsciiWhitespace(content_type.substr(0, pos));
    const size_t equals = parameter.find('=');
    if (equals != std::string_view::npos &&
        absl::EqualsIgnoreCase(
            absl::StripAsciiWhitespace(parameter.substr(0, equals)),
            "charset")) {
      return CanonicalCharset(parameter.substr(equals + 1));
    }
  }
  return "";
}

std::string DeclaredSheetCharset(std::string_view content_type,
                                 std::string_view css) {
  if (css.starts_with("\xEF\xBB\xBF")) return "utf-8";
  if (css.starts_with("\xFE\xFF")) return "utf-16be";
  if (css.starts_with("\xFF\xFE")) return "utf-16le";
  std::string charset = CharsetOfContentType(content_type);
  if (!charset.empty()) return charset;
  constexpr std::string_view kAtCharset = "@charset \"";
  if (css.starts_with(kAtCharset)) {
    css.remove_prefix(kAtCharset.size());
    const size_t end = css.find("\";");
    if (end != std::string_view::npos) {
      return CanonicalCharsetInText(css.substr(0, end));
    }
  }
  return "";
}

bool IsPlainAscii(std::string_view text) {
  return std::all_of(text.begin(), text.end(), [](char c) {
    const auto byte = static_cast<unsigned char>(c);
    return byte < 0x80 && byte != 0 && byte != 0x1B;
  });
}

bool SheetFitsPageCharset(std::string_view content_type, std::string_view css,
                          const std::function<std::string()>& page_charset) {
  if (IsPlainAscii(css) && css::ExtractImports(css).empty()) return true;
  const std::string declared = DeclaredSheetCharset(content_type, css);
  return declared.empty() || declared == page_charset();
}

}  // namespace pagespeed
