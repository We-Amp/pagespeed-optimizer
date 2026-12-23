// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Whether a stylesheet's bytes may be copied into a page: a browser decodes a
// sheet it loads by the sheet's own character encoding, and a copy in the page
// by the page's.

#ifndef PAGESPEED_SRC_WORKER_SHEET_CHARSET_H_
#define PAGESPEED_SRC_WORKER_SHEET_CHARSET_H_

#include <functional>
#include <string>
#include <string_view>

namespace pagespeed {

// One name for the labels of an encoding: lower case, without surrounding
// whitespace or quotes, and the common aliases of UTF-8 and windows-1252
// (which "iso-8859-1" and "us-ascii" are to a browser) folded.  Any other
// label stays as written, so two names of another encoding differ.
std::string CanonicalCharset(std::string_view label);

// The same for a label inside a page or a sheet, where a browser reads
// "utf-16" as UTF-8.
std::string CanonicalCharsetInText(std::string_view label);

// The canonical charset parameter of a Content-Type value, or "".
std::string CharsetOfContentType(std::string_view content_type);

// The encoding the sheet itself names, in the order a browser looks: a byte
// order mark, the Content-Type, `@charset`.  "" when it names none; a browser
// then uses the encoding of the page.
std::string DeclaredSheetCharset(std::string_view content_type,
                                 std::string_view css);

// Whether every byte means the same in all encodings a page can have: ASCII
// without NUL (UTF-16) and ESC (ISO-2022-JP).
bool IsPlainAscii(std::string_view text);

// Whether `css` reads the same in the page as in its own file, and so do the
// sheets it imports: one that names no encoding is read in that of the sheet
// that imports it, so an importing sheet of another encoding does not fit even
// when it is ASCII itself.  A sheet that `css` is merged into takes the place
// of the page.
// `page_charset` gives the page's canonical encoding, "" when it is not known
// (then a sheet that names one does not fit); it is called only when the
// answer depends on it.
bool SheetFitsPageCharset(std::string_view content_type, std::string_view css,
                          const std::function<std::string()>& page_charset);

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_WORKER_SHEET_CHARSET_H_
