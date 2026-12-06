// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Throughput of the worker's URL resolution, for comparing two builds by
// hand; not a test, nothing here passes or fails. Build it optimized and run
// it on a quiet host:
//
//     bazel run -c opt //test/src/worker:url_resolution_bench
//
// For each page URL form (a path, as the worker's notification carries it,
// and an absolute URL) it prints the median time of a whole scan of a page
// with many references, then of resolving a set of references against the
// page's base (ResolveAgainstBase, the call every consumer of a scan makes)
// and against every possible base (ResolveUnderEveryBase), per reference and
// in reference bytes per second, for short and for long references. Only
// the scanner's long-standing interface is used, so the same file builds
// against an older tree for a comparison.

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "src/worker/html_scanner.h"

namespace pagespeed {
namespace {

constexpr int kRepetitions = 41;

template <typename F>
double MedianNs(F&& f) {
  std::vector<double> times;
  times.reserve(kRepetitions);
  for (int r = 0; r < kRepetitions; ++r) {
    const auto start = std::chrono::steady_clock::now();
    f();
    const auto end = std::chrono::steady_clock::now();
    times.push_back(
        std::chrono::duration<double, std::nano>(end - start).count());
  }
  std::sort(times.begin(), times.end());
  return times[times.size() / 2];
}

std::string Page() {
  std::string html = "<html><head>";
  for (int i = 0; i < 200; ++i) {
    html += "<link rel=\"stylesheet\" href=\"css/s" + std::to_string(i) +
            ".css?v=1\">";
  }
  for (int i = 0; i < 200; ++i) {
    html += "<script src=\"/js/a" + std::to_string(i) +
            ".js\" integrity=\"x\"></script>";
  }
  html += "</head><body>";
  for (int i = 0; i < 2000; ++i) {
    std::string src = "../img/p";
    src += std::to_string(i);
    src += ".png";
    html += "<img src=\"";
    html += src;
    html += "\" class=\"lazy\"><noscript><img src=\"";
    html += src;
    html += "\"></noscript>";
  }
  html += "</body></html>";
  return html;
}

std::string Concat(std::initializer_list<std::string_view> parts) {
  std::string out;
  for (const std::string_view part : parts) out += part;
  return out;
}

// References of every kind: relative with dot segments, root-relative with
// a query, protocol-relative and absolute; `pad` bytes longer each.
std::vector<std::string> References(size_t pad) {
  const std::string extra(pad, 'x');
  std::vector<std::string> refs;
  for (int i = 0; i < 1000; ++i) {
    const std::string n = std::to_string(i);
    refs.push_back(Concat({"../img/", extra, "/./p", n, ".png"}));
    refs.push_back(Concat({"/css/", extra, "/s", n, ".css?v=1&b=", n}));
    refs.push_back(Concat({"//cdn.example.org/", extra, "/x", n, ".js"}));
    refs.push_back(Concat({"https://cdn.example.net/", extra, "/y", n, ".js"}));
  }
  return refs;
}

int Run() {
  const std::string html = Page();
  size_t sink = 0;
  std::printf("page bytes=%zu repetitions=%d\n", html.size(), kRepetitions);
  for (const char* page : {"/a/b/p.html", "https://example.com/a/b/p.html"}) {
    HtmlScanner scanner;
    const double scan_ns = MedianNs([&] {
      const HtmlScanResult r = scanner.Scan(page, html);
      sink += r.stylesheets.size();
    });
    std::printf("page=%-30s scan_ms=%.3f\n", page, scan_ns / 1e6);
    const HtmlScanResult scan = scanner.Scan(page, html);
    const DocumentBase base =
        DocumentBaseOf(page, scan, "example.com", "https");
    const std::vector<DocumentBase> bases =
        PossibleDocumentBases(page, scan, "example.com", "https");
    for (const size_t pad : {size_t{0}, size_t{1000}}) {
      const std::vector<std::string> refs = References(pad);
      size_t bytes = 0;
      for (const std::string& r : refs) bytes += r.size();
      const double base_ns = MedianNs([&] {
        for (const std::string& r : refs) {
          sink += ResolveAgainstBase(base, r).size();
        }
      });
      const double every_ns = MedianNs([&] {
        for (const std::string& r : refs) {
          sink += ResolveUnderEveryBase(bases, r).has_value();
        }
      });
      const auto count = static_cast<double>(refs.size());
      const auto total = static_cast<double>(bytes);
      std::printf(
          "  refs=%zu avg_ref_bytes=%zu  against_base: %.1f ns/ref %.1f MB/s"
          "  under_every_base: %.1f ns/ref %.1f MB/s\n",
          refs.size(), bytes / refs.size(), base_ns / count,
          total * 1e3 / base_ns, every_ns / count, total * 1e3 / every_ns);
    }
  }
  return sink == 1 ? 1 : 0;
}

}  // namespace
}  // namespace pagespeed

int main() { return pagespeed::Run(); }
