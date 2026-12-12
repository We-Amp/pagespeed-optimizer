// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Cost of deriving the Markdown copy of a stored page: extraction time per
// page and per MiB (p50/p95), and the bytes a derived copy adds per page.
// Not a test; `manual` keeps it out of `//...`.  Build with -c opt and run
// pinned to one core:
//
//   bazel build -c opt //test/src/worker:markdown_extract_bench
//   taskset -c 3 bazel-bin/test/src/worker/markdown_extract_bench \
//       [--idle] [--reps N] page1.html page2.html ...
//
// Each file is one page (its URL is taken from the file name).  `--idle`
// lowers the thread to SCHED_IDLE first, as the worker's extraction thread
// does, to show what it gets under a parallel CPU load.  Two synthetic pages
// (1 MiB and 4 MiB) are added to the corpus.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#if defined(__linux__)
#include <pthread.h>
#include <sched.h>
#endif

#include "lib/cache/html_withheld_marker.h"
#include "lib/html/markdown_extractor_filter.h"

namespace {

struct Page {
  std::string name;
  std::string html;
};

std::string Synthetic(size_t bytes) {
  std::string html =
      "<html><head><title>Synthetic</title></head><body><main>"
      "<h1>A long article</h1>";
  int i = 0;
  while (html.size() < bytes) {
    ++i;
    html += "<h2>Section " + std::to_string(i) +
            "</h2><p>Lorem ipsum dolor sit amet, <a href=\"/p/" +
            std::to_string(i) +
            "\">consectetur</a> adipiscing elit, sed do eiusmod tempor "
            "incididunt ut labore et dolore magna aliqua.</p><ul><li>one</li>"
            "<li>two</li><li>three</li></ul><table><tr><td>a</td><td>b</td>"
            "</tr></table>";
  }
  html += "</main></body></html>";
  return html;
}

double Percentile(std::vector<double> v, double p) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  size_t i = static_cast<size_t>(p * (v.size() - 1) + 0.5);
  return v[std::min(i, v.size() - 1)];
}

}  // namespace

int main(int argc, char** argv) {
  int reps = 20;
  bool idle = false;
  std::vector<Page> pages;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    if (a == "--idle") {
      idle = true;
    } else if (a == "--reps" && i + 1 < argc) {
      reps = std::atoi(argv[++i]);
    } else {
      std::ifstream f(a, std::ios::binary);
      std::stringstream ss;
      ss << f.rdbuf();
      pages.push_back({a, ss.str()});
    }
  }
  pages.push_back({"synthetic-1MiB", Synthetic(1 << 20)});
  pages.push_back({"synthetic-4MiB", Synthetic(4 << 20)});
#if defined(__linux__)
  if (idle) {
    sched_param p{};
    if (pthread_setschedparam(pthread_self(), SCHED_IDLE, &p) != 0) {
      std::fprintf(stderr, "could not set SCHED_IDLE\n");
      return 1;
    }
  }
#endif

  std::vector<double> small_ms;  // pages <= 200 KiB, every repetition
  std::vector<double> per_mib;   // ms per MiB, every page and repetition
  std::vector<double> ratio;     // copy bytes / HTML bytes, per page
  size_t copy_bytes = 0;
  size_t real_pages = 0;
  std::printf("%-60s %10s %10s %10s %10s\n", "page", "html_B", "md_B", "p50_ms",
              "p95_ms");
  for (const Page& page : pages) {
    std::vector<double> ms;
    std::string md;
    const std::string url = "https://example.com/" + page.name;
    for (int r = 0; r < reps; ++r) {
      const auto t0 = std::chrono::steady_clock::now();
      md = net_instaweb::ExtractAgentMarkdown(page.html, url);
      (void)pagespeed::MarkdownBelowFidelityFloor(md);
      const auto t1 = std::chrono::steady_clock::now();
      ms.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    }
    const double mib = page.html.size() / (1024.0 * 1024.0);
    for (double m : ms) {
      per_mib.push_back(m / mib);
      if (page.html.size() <= 200 * 1024) small_ms.push_back(m);
    }
    if (page.name.rfind("synthetic", 0) != 0) {
      ratio.push_back(static_cast<double>(md.size()) / page.html.size());
      copy_bytes += md.size();
      ++real_pages;
    }
    std::printf("%-60s %10zu %10zu %10.2f %10.2f\n", page.name.c_str(),
                page.html.size(), md.size(), Percentile(ms, 0.5),
                Percentile(ms, 0.95));
  }
  std::printf("\npages<=200KiB: p50 %.2f ms, p95 %.2f ms (n=%zu)\n",
              Percentile(small_ms, 0.5), Percentile(small_ms, 0.95),
              small_ms.size());
  std::printf("per MiB: p50 %.1f ms, p95 %.1f ms\n", Percentile(per_mib, 0.5),
              Percentile(per_mib, 0.95));
  if (real_pages > 0) {
    std::printf(
        "copy bytes per page: mean %.0f B; copy/HTML ratio p50 %.3f p95 "
        "%.3f (n=%zu)\n",
        static_cast<double>(copy_bytes) / real_pages, Percentile(ratio, 0.5),
        Percentile(ratio, 0.95), real_pages);
  }
  return 0;
}
