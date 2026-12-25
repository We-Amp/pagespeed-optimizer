// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Memory that the worker requests starts at zero. The first tests run the
// functions, which are linked into this test too. The last one looks at the
// worker program: without its own malloc() it still works, so nothing else
// would show that they are missing there.

#include <cerrno>

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(memory_sanitizer) || \
    __has_feature(thread_sanitizer)
#define PAGESPEED_SANITIZER_ALLOCATOR 1
#endif
#endif

#if defined(__GLIBC__) && !defined(PAGESPEED_SANITIZER_ALLOCATOR)

#include <elf.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <new>
#include <set>
#include <string>
#include <vector>

#include "gtest/gtest.h"

namespace pagespeed {
namespace {

constexpr size_t kSizes[] = {1, 40, 1000, 1024, 1025, 5000, 70000, 3000000};

// Hides a block from the compiler, which may otherwise drop the writes to it.
void* Hide(void* block) {
  __asm__ volatile("" : "+r"(block) : : "memory");
  return block;
}

// Leaves blocks behind that are full of something else.
void Dirty(size_t size) {
  std::vector<void*> blocks(20);
  for (void*& block : blocks) {
    block = Hide(std::malloc(size));
    ASSERT_NE(block, nullptr);
    std::memset(block, 0x5a, size);
    Hide(block);
  }
  for (void* block : blocks) std::free(block);
}

bool IsZero(const void* block, size_t size) {
  const char* bytes = static_cast<const char*>(block);
  return std::all_of(bytes, bytes + size, [](char c) { return c == 0; });
}

TEST(ZeroedMemoryTest, NewBlocks) {
  for (const size_t size : kSizes) {
    SCOPED_TRACE(size);
    Dirty(size);
    std::vector<void*> blocks(30);
    for (void*& block : blocks) {
      block = Hide(std::malloc(size));
      ASSERT_NE(block, nullptr);
      EXPECT_TRUE(IsZero(block, size));
    }
    for (void* block : blocks) std::free(block);

    Dirty(size);
    void* object = Hide(::operator new(size));
    EXPECT_TRUE(IsZero(object, size));
    ::operator delete(object);
  }
}

TEST(ZeroedMemoryTest, AlignedBlocks) {
  for (const size_t size : kSizes) {
    for (const size_t alignment : {size_t{16}, size_t{64}, size_t{4096}}) {
      SCOPED_TRACE(testing::Message() << size << " at " << alignment);
      Dirty(size + alignment);
      void* block = nullptr;
      ASSERT_EQ(posix_memalign(&block, alignment, size), 0);
      Hide(block);
      EXPECT_EQ(reinterpret_cast<uintptr_t>(block) % alignment, 0u);
      EXPECT_TRUE(IsZero(block, size));
      std::free(block);

      Dirty(size + alignment);
      block = Hide(aligned_alloc(alignment, size));
      ASSERT_NE(block, nullptr);
      EXPECT_EQ(reinterpret_cast<uintptr_t>(block) % alignment, 0u);
      EXPECT_TRUE(IsZero(block, size));
      std::free(block);
    }
  }
  void* block = nullptr;
  EXPECT_EQ(posix_memalign(&block, 24, 100), EINVAL);
  EXPECT_EQ(posix_memalign(&block, 0, 100), EINVAL);
}

TEST(ZeroedMemoryTest, GrownBlockKeepsItsContentAndEndsInZeros) {
  for (const size_t size : kSizes) {
    SCOPED_TRACE(size);
    Dirty(size);
    Dirty(3 * size);
    char* block = static_cast<char*>(Hide(std::malloc(size)));
    ASSERT_NE(block, nullptr);
    std::memset(block, 'x', size);
    block = static_cast<char*>(Hide(std::realloc(block, 3 * size)));
    ASSERT_NE(block, nullptr);
    EXPECT_EQ(std::count(block, block + size, 'x'),
              static_cast<ptrdiff_t>(size));
    EXPECT_TRUE(IsZero(block + size, 2 * size));
    std::free(block);
  }
}

TEST(ZeroedMemoryTest, ImpossibleSizeFails) {
  volatile size_t size = SIZE_MAX / 2;
  EXPECT_EQ(std::malloc(size), nullptr);
  void* block = std::malloc(10);
  EXPECT_EQ(std::realloc(block, size), nullptr);
  std::free(block);
  EXPECT_EQ(posix_memalign(&block, 64, size), ENOMEM);
}

// The names of the functions that a program defines for its whole process.
std::set<std::string> DefinedFunctions(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  const std::string elf{std::istreambuf_iterator<char>(file),
                        std::istreambuf_iterator<char>()};
  std::set<std::string> names;
  const auto read = [&elf](auto* into, uint64_t offset) {
    if (offset > elf.size() || elf.size() - offset < sizeof(*into)) {
      return false;
    }
    std::memcpy(into, elf.data() + offset, sizeof(*into));
    return true;
  };
  Elf64_Ehdr header;
  if (!read(&header, 0) || std::memcmp(header.e_ident, ELFMAG, SELFMAG) != 0) {
    return names;
  }
  for (int i = 0; i < header.e_shnum; ++i) {
    Elf64_Shdr table;
    Elf64_Shdr strings;
    if (!read(&table, header.e_shoff + i * sizeof(table))) return names;
    if (table.sh_type != SHT_DYNSYM) continue;
    if (!read(&strings, header.e_shoff + table.sh_link * sizeof(strings))) {
      return names;
    }
    for (uint64_t at = 0; at < table.sh_size; at += sizeof(Elf64_Sym)) {
      Elf64_Sym symbol;
      if (!read(&symbol, table.sh_offset + at)) return names;
      const uint64_t name = strings.sh_offset + symbol.st_name;
      if (symbol.st_shndx != SHN_UNDEF && name < elf.size()) {
        names.insert(elf.c_str() + name);
      }
    }
  }
  return names;
}

TEST(ZeroedMemoryTest, WorkerProgramHasTheFunctions) {
  const char* worker = std::getenv("FACTORY_WORKER");
  ASSERT_NE(worker, nullptr);
  const std::set<std::string> defined = DefinedFunctions(worker);
  for (const char* name : {"malloc", "calloc", "realloc", "free", "memalign",
                           "posix_memalign", "aligned_alloc"}) {
    EXPECT_TRUE(defined.contains(name)) << name;
  }
}

}  // namespace
}  // namespace pagespeed

#endif  // glibc, no sanitizer
