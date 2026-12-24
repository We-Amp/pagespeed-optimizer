// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Memory that the worker requests starts at zero.
//
// Replaces the allocation functions of glibc in the worker program, and through
// malloc() also operator new. Part of the program itself and not of a library:
// the choice belongs to the process, and libpagespeed runs in someone else's.
// Other platforms and the sanitizers, which bring their own allocator, keep
// what they have.

#include <cerrno>  // Also defines __GLIBC__: keep it above the test for it.

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(memory_sanitizer) || \
    __has_feature(thread_sanitizer)
#define PAGESPEED_SANITIZER_ALLOCATOR 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define PAGESPEED_SANITIZER_ALLOCATOR 1
#endif

#if defined(__GLIBC__) && !defined(PAGESPEED_SANITIZER_ALLOCATOR)

#include <dlfcn.h>

#include <cstddef>
#include <cstdlib>
#include <cstring>

namespace {

// malloc_usable_size() of glibc itself: when another allocator is preloaded,
// the plain name is that one's, which does not know the blocks of glibc.
// Not set yet while the program is being loaded.
size_t (*glibc_usable_size)(void* block) = nullptr;

__attribute__((constructor(101))) void FindUsableSize() {
  void* glibc = dlopen("libc.so.6", RTLD_LAZY | RTLD_NOLOAD);
  if (glibc == nullptr) return;
  glibc_usable_size =
      reinterpret_cast<size_t (*)(void*)>(dlsym(glibc, "malloc_usable_size"));
}

// The bytes that a block of at least `size` bytes has.
size_t UsableSize(void* block, size_t size) {
  return glibc_usable_size != nullptr ? glibc_usable_size(block) : size;
}

}  // namespace

extern "C" {

// The names under which glibc offers its own functions to a replacement.
// NOLINTBEGIN(bugprone-reserved-identifier)
void* __libc_malloc(size_t size);
void* __libc_calloc(size_t count, size_t size);
void* __libc_realloc(void* block, size_t size);
void* __libc_memalign(size_t alignment, size_t size);
void __libc_free(void* block);
// NOLINTEND(bugprone-reserved-identifier)

// calloc() knows which large blocks are zero already. Before glibc 2.41 it does
// not use the small blocks that a thread keeps for itself, so those are cleared
// here.
void* malloc(size_t size) noexcept {
  constexpr size_t kLargestSmallBlock = 1024;
  if (size > kLargestSmallBlock) return __libc_calloc(1, size);
  void* block = __libc_malloc(size);
  if (block != nullptr) memset(block, 0, UsableSize(block, size));
  return block;
}

void* calloc(size_t count, size_t size) noexcept {
  return __libc_calloc(count, size);
}

void free(void* block) noexcept { __libc_free(block); }

void* realloc(void* block, size_t size) noexcept {
  if (block == nullptr) return malloc(size);
  const size_t before = UsableSize(block, size);
  void* resized = __libc_realloc(block, size);
  if (resized == nullptr) return nullptr;
  const size_t after = UsableSize(resized, size);
  if (after > before) {
    memset(static_cast<char*>(resized) + before, 0, after - before);
  }
  return resized;
}

void* memalign(size_t alignment, size_t size) noexcept {
  void* block = __libc_memalign(alignment, size);
  if (block != nullptr) memset(block, 0, UsableSize(block, size));
  return block;
}

void* aligned_alloc(size_t alignment, size_t size) noexcept {
  return memalign(alignment, size);
}

int posix_memalign(void** result, size_t alignment, size_t size) noexcept {
  if (alignment < sizeof(void*) || (alignment & (alignment - 1)) != 0) {
    return EINVAL;
  }
  void* block = memalign(alignment, size);
  if (block == nullptr) return ENOMEM;
  *result = block;
  return 0;
}

}  // extern "C"

#endif  // glibc, no sanitizer
