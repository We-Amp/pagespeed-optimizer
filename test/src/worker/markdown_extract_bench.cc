// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Cost of deriving the Markdown copy of a stored page: extraction time per
// page and per MiB (p50/p95), and the bytes a derived copy adds per page.
// Time is reported twice: as the thread's own CPU time, which does not depend
// on what else the host runs, and as wall time.
// Not a test; `manual` keeps it out of `//...`.  Build with -c opt and run
// pinned to one core:
//
//   bazel build -c opt //test/src/worker:markdown_extract_bench
//   taskset -c 3 bazel-bin/test/src/worker/markdown_extract_bench \
//       [--reps N] page1.html page2.html ...
//
// Each file is one page (its URL is taken from the file name).  Two
// synthetic pages (1 MiB and 4 MiB) are added to the corpus.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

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

// The calling thread's CPU time in milliseconds (wall time where the
// platform has no per-thread clock).
double ThreadCpuMs() {
#if defined(CLOCK_THREAD_CPUTIME_ID)
  timespec ts{};
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
  return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
#else
  return std::chrono::duration<double, std::milli>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
#endif
}

double Percentile(std::vector<double> v, double p) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  size_t i = static_cast<size_t>(p * (v.size() - 1) + 0.5);
  return v[std::min(i, v.size() - 1)];
}

struct Samples {
  std::vector<double> wall;
  std::vector<double> cpu;
};

}  // namespace

int main(int argc, char** argv) {
  int reps = 20;
  std::vector<Page> pages;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    if (a == "--reps" && i + 1 < argc) {
      reps = std::atoi(argv[++i]);
    } else {
      std::ifstream f(a, std::ios::binary);
      std::stringstream ss;
      ss << f.rdbuf();
      pages.push_back({a, ss.str()});
    }
  }
  pages.push_back({"synthetic-256KiB", Synthetic(256 << 10)});
  pages.push_back({"synthetic-512KiB", Synthetic(512 << 10)});
  pages.push_back({"synthetic-1MiB", Synthetic(1 << 20)});
  pages.push_back({"synthetic-4MiB", Synthetic(4 << 20)});

  // Per MiB over pages at most this size (the background size cap and
  // around it), every repetition.
  const std::vector<size_t> caps = {256 << 10, 512 << 10, 1 << 20};
  std::vector<std::vector<double>> per_mib_cpu_capped(caps.size());
  Samples small;              // pages <= 200 KiB, every repetition (ms)
  Samples per_mib;            // every page and repetition (ms per MiB)
  std::vector<double> ratio;  // copy bytes / HTML bytes, per real page
  size_t copy_bytes = 0;
  size_t real_pages = 0;
  std::printf("%-50s %9s %8s %9s %9s\n", "page", "html_B", "md_B", "p95_cpu",
              "p95_wall");
  for (const Page& page : pages) {
    Samples s;
    std::string md;
    const std::string url = "https://example.com/" + page.name;
    for (int r = 0; r < reps; ++r) {
      const double c0 = ThreadCpuMs();
      const auto t0 = std::chrono::steady_clock::now();
      md = net_instaweb::ExtractAgentMarkdown(page.html, url);
      (void)pagespeed::MarkdownBelowFidelityFloor(md);
      const auto t1 = std::chrono::steady_clock::now();
      s.cpu.push_back(ThreadCpuMs() - c0);
      s.wall.push_back(
          std::chrono::duration<double, std::milli>(t1 - t0).count());
    }
    const double mib = page.html.size() / (1024.0 * 1024.0);
    for (size_t r = 0; r < s.wall.size(); ++r) {
      per_mib.wall.push_back(s.wall[r] / mib);
      per_mib.cpu.push_back(s.cpu[r] / mib);
      for (size_t c = 0; c < caps.size(); ++c) {
        if (page.html.size() <= caps[c]) {
          per_mib_cpu_capped[c].push_back(s.cpu[r] / mib);
        }
      }
      if (page.html.size() <= 200 * 1024) {
        small.wall.push_back(s.wall[r]);
        small.cpu.push_back(s.cpu[r]);
      }
    }
    if (page.name.rfind("synthetic", 0) != 0) {
      ratio.push_back(static_cast<double>(md.size()) / page.html.size());
      copy_bytes += md.size();
      ++real_pages;
    }
    std::printf("%-50s %9zu %8zu %9.2f %9.2f\n", page.name.c_str(),
                page.html.size(), md.size(), Percentile(s.cpu, 0.95),
                Percentile(s.wall, 0.95));
  }
  std::printf(
      "\npages<=200KiB (n=%zu): cpu p50 %.2f ms p95 %.2f ms; wall p50 %.2f "
      "ms p95 %.2f ms\n",
      small.wall.size(), Percentile(small.cpu, 0.5),
      Percentile(small.cpu, 0.95), Percentile(small.wall, 0.5),
      Percentile(small.wall, 0.95));
  std::printf(
      "per MiB: cpu p50 %.1f ms p95 %.1f ms; wall p50 %.1f ms p95 %.1f ms\n",
      Percentile(per_mib.cpu, 0.5), Percentile(per_mib.cpu, 0.95),
      Percentile(per_mib.wall, 0.5), Percentile(per_mib.wall, 0.95));
  for (size_t c = 0; c < caps.size(); ++c) {
    std::printf("per MiB, pages <= %zu KiB: cpu p50 %.1f ms p95 %.1f ms\n",
                caps[c] >> 10, Percentile(per_mib_cpu_capped[c], 0.5),
                Percentile(per_mib_cpu_capped[c], 0.95));
  }
  if (real_pages > 0) {
    std::printf(
        "copy bytes per page: mean %.0f B; copy/HTML ratio p50 %.3f p95 "
        "%.3f (n=%zu)\n",
        static_cast<double>(copy_bytes) / real_pages, Percentile(ratio, 0.5),
        Percentile(ratio, 0.95), real_pages);
  }
  return 0;
}
