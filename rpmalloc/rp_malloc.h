/* rp_malloc.h  -  Memory allocator  -  Public Domain  -  2016 Mattias Jansson
 *
 * This library provides a cross-platform lock free thread caching malloc implementation in C11.
 * The latest source code is always available at
 *
 * https://github.com/mjansson/rpmalloc
 *
 * This library is put in the public domain; you can redistribute it and/or modify it without any restrictions.
 *
 */

#pragma once

#include <stddef.h>

#if defined(__SCE__)
#include <sys/types.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__clang__) || defined(__GNUC__)
# define RP_MALLOC_EXPORT __attribute__((visibility("default")))
# define RP_MALLOC_ALLOCATOR
# if (defined(__clang_major__) && (__clang_major__ < 4)) || (defined(__GNUC__) && defined(ENABLE_PRELOAD) && ENABLE_PRELOAD)
# define RP_MALLOC_ATTRIB_MALLOC
# define RP_MALLOC_ATTRIB_ALLOC_SIZE(size)
# define RP_MALLOC_ATTRIB_ALLOC_SIZE2(count, size)
# else
# define RP_MALLOC_ATTRIB_MALLOC __attribute__((__malloc__))
# define RP_MALLOC_ATTRIB_ALLOC_SIZE(size) __attribute__((alloc_size(size)))
# define RP_MALLOC_ATTRIB_ALLOC_SIZE2(count, size)  __attribute__((alloc_size(count, size)))
# endif
# define RP_MALLOC_CDECL
#elif defined(_MSC_VER)
# define RP_MALLOC_EXPORT
# define RP_MALLOC_ALLOCATOR __declspec(allocator) __declspec(restrict)
# define RP_MALLOC_ATTRIB_MALLOC
# define RP_MALLOC_ATTRIB_ALLOC_SIZE(size)
# define RP_MALLOC_ATTRIB_ALLOC_SIZE2(count,size)
# define RP_MALLOC_CDECL __cdecl
#else
# define RP_MALLOC_EXPORT
# define RP_MALLOC_ALLOCATOR
# define RP_MALLOC_ATTRIB_MALLOC
# define RP_MALLOC_ATTRIB_ALLOC_SIZE(size)
# define RP_MALLOC_ATTRIB_ALLOC_SIZE2(count,size)
# define RP_MALLOC_CDECL
#endif

//! Define RP_MALLOC_CONFIGURABLE to enable configuring sizes. Will introduce
//  a very small overhead due to some size calculations not being compile time constants
#ifndef RP_MALLOC_CONFIGURABLE
#define RP_MALLOC_CONFIGURABLE 0
#endif

//! Define RP_MALLOC_FIRST_CLASS_HEAPS to enable heap based API (rp_malloc_heap_* functions).
//  Will introduce a very small overhead to track fully allocated spans in heaps
#ifndef RP_MALLOC_FIRST_CLASS_HEAPS
#define RP_MALLOC_FIRST_CLASS_HEAPS 0
#endif

//! Flag to rp_aligned_realloc to not preserve content in reallocation
#define RP_MALLOC_NO_PRESERVE    1
//! Flag to rp_aligned_realloc to fail and return null pointer if grow cannot be done in-place,
//  in which case the original pointer is still valid (just like a call to realloc which failes to allocate
//  a new block).
#define RP_MALLOC_GROW_OR_FAIL   2

typedef struct rp_malloc_global_statistics_t {
	//! Current amount of virtual memory mapped, all of which might not have been committed (only if ENABLE_STATISTICS=1)
	size_t mapped;
	//! Peak amount of virtual memory mapped, all of which might not have been committed (only if ENABLE_STATISTICS=1)
	size_t mapped_peak;
	//! Current amount of memory in global caches for small and medium sizes (<32KiB)
	size_t cached;
	//! Current amount of memory allocated in huge allocations, i.e larger than LARGE_SIZE_LIMIT which is 2MiB by default (only if ENABLE_STATISTICS=1)
	size_t huge_alloc;
	//! Peak amount of memory allocated in huge allocations, i.e larger than LARGE_SIZE_LIMIT which is 2MiB by default (only if ENABLE_STATISTICS=1)
	size_t huge_alloc_peak;
	//! Total amount of memory mapped since initialization (only if ENABLE_STATISTICS=1)
	size_t mapped_total;
	//! Total amount of memory unmapped since initialization  (only if ENABLE_STATISTICS=1)
	size_t unmapped_total;
} rp_malloc_global_statistics_t;

typedef struct rp_malloc_thread_statistics_t {
	//! Current number of bytes available in thread size class caches for small and medium sizes (<32KiB)
	size_t sizecache;
	//! Current number of bytes available in thread span caches for small and medium sizes (<32KiB)
	size_t spancache;
	//! Total number of bytes transitioned from thread cache to global cache (only if ENABLE_STATISTICS=1)
	size_t thread_to_global;
	//! Total number of bytes transitioned from global cache to thread cache (only if ENABLE_STATISTICS=1)
	size_t global_to_thread;
	//! Per span count statistics (only if ENABLE_STATISTICS=1)
	struct {
		//! Currently used number of spans
		size_t current;
		//! High water mark of spans used
		size_t peak;
		//! Number of spans transitioned to global cache
		size_t to_global;
		//! Number of spans transitioned from global cache
		size_t from_global;
		//! Number of spans transitioned to thread cache
		size_t to_cache;
		//! Number of spans transitioned from thread cache
		size_t from_cache;
		//! Number of spans transitioned to reserved state
		size_t to_reserved;
		//! Number of spans transitioned from reserved state
		size_t from_reserved;
		//! Number of raw memory map calls (not hitting the reserve spans but resulting in actual OS mmap calls)
		size_t map_calls;
	} span_use[64];
	//! Per size class statistics (only if ENABLE_STATISTICS=1)
	struct {
		//! Current number of allocations
		size_t alloc_current;
		//! Peak number of allocations
		size_t alloc_peak;
		//! Total number of allocations
		size_t alloc_total;
		//! Total number of frees
		size_t free_total;
		//! Number of spans transitioned to cache
		size_t spans_to_cache;
		//! Number of spans transitioned from cache
		size_t spans_from_cache;
		//! Number of spans transitioned from reserved state
		size_t spans_from_reserved;
		//! Number of raw memory map calls (not hitting the reserve spans but resulting in actual OS mmap calls)
		size_t map_calls;
	} size_use[128];
} rp_malloc_thread_statistics_t;

typedef struct rp_malloc_config_t {
	//! Map memory pages for the given number of bytes. The returned address MUST be
	//  aligned to the rp_malloc span size, which will always be a power of two.
	//  Optionally the function can store an alignment offset in the offset variable
	//  in case it performs alignment and the returned pointer is offset from the
	//  actual start of the memory region due to this alignment. The alignment offset
	//  will be passed to the memory unmap function. The alignment offset MUST NOT be
	//  larger than 65535 (storable in an uint16_t), if it is you must use natural
	//  alignment to shift it into 16 bits. If you set a memory_map function, you
	//  must also set a memory_unmap function or else the default implementation will
	//  be used for both. This function must be thread safe, it can be called by
	//  multiple threads simultaneously.
	void* (*memory_map)(size_t size, size_t* offset);
	//! Unmap the memory pages starting at address and spanning the given number of bytes.
	//  If release is set to non-zero, the unmap is for an entire span range as returned by
	//  a previous call to memory_map and that the entire range should be released. The
	//  release argument holds the size of the entire span range. If release is set to 0,
	//  the unmap is a partial decommit of a subset of the mapped memory range.
	//  If you set a memory_unmap function, you must also set a memory_map function or
	//  else the default implementation will be used for both. This function must be thread
	//  safe, it can be called by multiple threads simultaneously.
	void (*memory_unmap)(void* address, size_t size, size_t offset, size_t release);
	//! Called when an assert fails, if asserts are enabled. Will use the standard assert()
	//  if this is not set.
	void (*error_callback)(const char* message);
	//! Called when a call to map memory pages fails (out of memory). If this callback is
	//  not set or returns zero the library will return a null pointer in the allocation
	//  call. If this callback returns non-zero the map call will be retried. The argument
	//  passed is the number of bytes that was requested in the map call. Only used if
	//  the default system memory map function is used (memory_map callback is not set).
	int (*map_fail_callback)(size_t size);
	//! Size of memory pages. The page size MUST be a power of two. All memory mapping
	//  requests to memory_map will be made with size set to a multiple of the page size.
	//  Used if RP_MALLOC_CONFIGURABLE is defined to 1, otherwise system page size is used.
	size_t page_size;
	//! Size of a span of memory blocks. MUST be a power of two, and in [4096,262144]
	//  range (unless 0 - set to 0 to use the default span size). Used if RP_MALLOC_CONFIGURABLE
	//  is defined to 1.
	size_t span_size;
	//! Number of spans to map at each request to map new virtual memory blocks. This can
	//  be used to minimize the system call overhead at the cost of virtual memory address
	//  space. The extra mapped pages will not be written until actually used, so physical
	//  committed memory should not be affected in the default implementation. Will be
	//  aligned to a multiple of spans that match memory page size in case of huge pages.
	size_t span_map_count;
	//! Enable use of large/huge pages. If this flag is set to non-zero and page size is
	//  zero, the allocator will try to enable huge pages and auto detect the configuration.
	//  If this is set to non-zero and page_size is also non-zero, the allocator will
	//  assume huge pages have been configured and enabled prior to initializing the
	//  allocator.
	//  For Windows, see https://docs.microsoft.com/en-us/windows/desktop/memory/large-page-support
	//  For Linux, see https://www.kernel.org/doc/Documentation/vm/hugetlbpage.txt
	int enable_huge_pages;
	//! Respectively allocated pages and huge allocated pages names for systems
	//  supporting it to be able to distinguish among anonymous regions.
	const char *page_name;
	const char *huge_page_name;
} rp_malloc_config_t;

//! Initialize allocator with default configuration
RP_MALLOC_EXPORT int
rp_malloc_initialize(void);

//! Initialize allocator with given configuration
RP_MALLOC_EXPORT int
rp_malloc_initialize_config(const rp_malloc_config_t* config);

//! Get allocator configuration
RP_MALLOC_EXPORT const rp_malloc_config_t*
rp_malloc_config(void);

//! Finalize allocator
RP_MALLOC_EXPORT void
rp_malloc_finalize(void);

//! Initialize allocator for calling thread
RP_MALLOC_EXPORT void
rp_malloc_thread_initialize(void);

//! Finalize allocator for calling thread
RP_MALLOC_EXPORT void
rp_malloc_thread_finalize(int release_caches);

//! Perform deferred deallocations pending for the calling thread heap
RP_MALLOC_EXPORT void
rp_malloc_thread_collect(void);

//! Query if allocator is initialized for calling thread
RP_MALLOC_EXPORT int
rp_malloc_is_thread_initialized(void);

//! Get per-thread statistics
RP_MALLOC_EXPORT void
rp_malloc_thread_statistics(rp_malloc_thread_statistics_t* stats);

//! Get global statistics
RP_MALLOC_EXPORT void
rp_malloc_global_statistics(rp_malloc_global_statistics_t* stats);

#if defined(__SCE__)
RP_MALLOC_EXPORT size_t
rp_malloc_global_usage();

RP_MALLOC_EXPORT size_t
rp_malloc_global_peak_usage();
#endif

//! Dump all statistics in human readable format to file (should be a FILE*)
RP_MALLOC_EXPORT void
rp_malloc_dump_statistics(void* file);

//! Allocate a memory block of at least the given size
RP_MALLOC_EXPORT RP_MALLOC_ALLOCATOR void*
rp_malloc(size_t size) RP_MALLOC_ATTRIB_MALLOC RP_MALLOC_ATTRIB_ALLOC_SIZE(1);

//! Free the given memory block
RP_MALLOC_EXPORT void
rp_free(void* ptr);

//! Allocate a memory block of at least the given size and zero initialize it
RP_MALLOC_EXPORT RP_MALLOC_ALLOCATOR void*
rp_calloc(size_t num, size_t size) RP_MALLOC_ATTRIB_MALLOC RP_MALLOC_ATTRIB_ALLOC_SIZE2(1, 2);

//! Reallocate the given block to at least the given size
RP_MALLOC_EXPORT RP_MALLOC_ALLOCATOR void*
rp_realloc(void* ptr, size_t size) RP_MALLOC_ATTRIB_MALLOC RP_MALLOC_ATTRIB_ALLOC_SIZE(2);

//! Reallocate the given block to at least the given size and alignment,
//  with optional control flags (see RP_MALLOC_NO_PRESERVE).
//  Alignment must be a power of two and a multiple of sizeof(void*),
//  and should ideally be less than memory page size. A caveat of rp_malloc
//  internals is that this must also be strictly less than the span size (default 64KiB)
RP_MALLOC_EXPORT RP_MALLOC_ALLOCATOR void*
rp_aligned_realloc(void* ptr, size_t alignment, size_t size, size_t oldsize, unsigned int flags) RP_MALLOC_ATTRIB_MALLOC RP_MALLOC_ATTRIB_ALLOC_SIZE(3);

//! Allocate a memory block of at least the given size and alignment.
//  Alignment must be a power of two and a multiple of sizeof(void*),
//  and should ideally be less than memory page size. A caveat of rpmalloc
//  internals is that this must also be strictly less than the span size (default 64KiB)
RP_MALLOC_EXPORT RP_MALLOC_ALLOCATOR void*
rp_aligned_alloc(size_t alignment, size_t size) RP_MALLOC_ATTRIB_MALLOC RP_MALLOC_ATTRIB_ALLOC_SIZE(2);

//! Allocate a memory block of at least the given size and alignment, and zero initialize it.
//  Alignment must be a power of two and a multiple of sizeof(void*),
//  and should ideally be less than memory page size. A caveat of rp_malloc
//  internals is that this must also be strictly less than the span size (default 64KiB)
RP_MALLOC_EXPORT RP_MALLOC_ALLOCATOR void*
rp_aligned_calloc(size_t alignment, size_t num, size_t size) RP_MALLOC_ATTRIB_MALLOC RP_MALLOC_ATTRIB_ALLOC_SIZE2(2, 3);

//! Allocate a memory block of at least the given size and alignment.
//  Alignment must be a power of two and a multiple of sizeof(void*),
//  and should ideally be less than memory page size. A caveat of rp_malloc
//  internals is that this must also be strictly less than the span size (default 64KiB)
RP_MALLOC_EXPORT RP_MALLOC_ALLOCATOR void*
rp_memalign(size_t alignment, size_t size) RP_MALLOC_ATTRIB_MALLOC RP_MALLOC_ATTRIB_ALLOC_SIZE(2);

//! Allocate a memory block of at least the given size and alignment.
//  Alignment must be a power of two and a multiple of sizeof(void*),
//  and should ideally be less than memory page size. A caveat of rp_malloc
//  internals is that this must also be strictly less than the span size (default 64KiB)
RP_MALLOC_EXPORT int
rp_posix_memalign(void** memptr, size_t alignment, size_t size);

//! Query the usable size of the given memory block (from given pointer to the end of block)
RP_MALLOC_EXPORT size_t
rp_malloc_usable_size(void* ptr);

//! Dummy empty function for forcing linker symbol inclusion
RP_MALLOC_EXPORT void
rp_malloc_linker_reference(void);

#if RP_MALLOC_FIRST_CLASS_HEAPS

//! Heap type
typedef struct heap_t rp_malloc_heap_t;

//! Acquire a new heap. Will reuse existing released heaps or allocate memory for a new heap
//  if none available. Heap API is implemented with the strict assumption that only one single
//  thread will call heap functions for a given heap at any given time, no functions are thread safe.
RP_MALLOC_EXPORT rp_malloc_heap_t*
rp_malloc_heap_acquire(void);

//! Release a heap (does NOT free the memory allocated by the heap, use rpmalloc_heap_free_all before destroying the heap).
//  Releasing a heap will enable it to be reused by other threads. Safe to pass a null pointer.
RP_MALLOC_EXPORT void
rp_malloc_heap_release(rp_malloc_heap_t* heap);

//! Allocate a memory block of at least the given size using the given heap.
RP_MALLOC_EXPORT RP_MALLOC_ALLOCATOR void*
rp_malloc_heap_alloc(rp_malloc_heap_t* heap, size_t size) RP_MALLOC_ATTRIB_MALLOC RP_MALLOC_ATTRIB_ALLOC_SIZE(2);

//! Allocate a memory block of at least the given size using the given heap. The returned
//  block will have the requested alignment. Alignment must be a power of two and a multiple of sizeof(void*),
//  and should ideally be less than memory page size. A caveat of rp_malloc
//  internals is that this must also be strictly less than the span size (default 64KiB).
RP_MALLOC_EXPORT RP_MALLOC_ALLOCATOR void*
rp_malloc_heap_aligned_alloc(rp_malloc_heap_t* heap, size_t alignment, size_t size) RP_MALLOC_ATTRIB_MALLOC RP_MALLOC_ATTRIB_ALLOC_SIZE(3);

//! Allocate a memory block of at least the given size using the given heap and zero initialize it.
RP_MALLOC_EXPORT RP_MALLOC_ALLOCATOR void*
rp_malloc_heap_calloc(rp_malloc_heap_t* heap, size_t num, size_t size) RP_MALLOC_ATTRIB_MALLOC RP_MALLOC_ATTRIB_ALLOC_SIZE2(2, 3);

//! Allocate a memory block of at least the given size using the given heap and zero initialize it. The returned
//  block will have the requested alignment. Alignment must either be zero, or a power of two and a multiple of sizeof(void*),
//  and should ideally be less than memory page size. A caveat of rp_malloc
//  internals is that this must also be strictly less than the span size (default 64KiB).
RP_MALLOC_EXPORT RP_MALLOC_ALLOCATOR void*
rp_malloc_heap_aligned_calloc(rp_malloc_heap_t* heap, size_t alignment, size_t num, size_t size) RP_MALLOC_ATTRIB_MALLOC RP_MALLOC_ATTRIB_ALLOC_SIZE2(2, 3);

//! Reallocate the given block to at least the given size. The memory block MUST be allocated
//  by the same heap given to this function.
RP_MALLOC_EXPORT RP_MALLOC_ALLOCATOR void*
rp_malloc_heap_realloc(rp_malloc_heap_t* heap, void* ptr, size_t size, unsigned int flags) RP_MALLOC_ATTRIB_MALLOC RP_MALLOC_ATTRIB_ALLOC_SIZE(3);

//! Reallocate the given block to at least the given size. The memory block MUST be allocated
//  by the same heap given to this function. The returned block will have the requested alignment.
//  Alignment must be either zero, or a power of two and a multiple of sizeof(void*), and should ideally be
//  less than memory page size. A caveat of rp_malloc internals is that this must also be strictly less than
//  the span size (default 64KiB).
RP_MALLOC_EXPORT RP_MALLOC_ALLOCATOR void*
rp_malloc_heap_aligned_realloc(rp_malloc_heap_t* heap, void* ptr, size_t alignment, size_t size, unsigned int flags) RP_MALLOC_ATTRIB_MALLOC RP_MALLOC_ATTRIB_ALLOC_SIZE(4);

//! Free the given memory block from the given heap. The memory block MUST be allocated
//  by the same heap given to this function.
RP_MALLOC_EXPORT void
rp_malloc_heap_free(rp_malloc_heap_t* heap, void* ptr);

//! Free all memory allocated by the heap
RP_MALLOC_EXPORT void
rp_malloc_heap_free_all(rp_malloc_heap_t* heap);

//! Set the given heap as the current heap for the calling thread. A heap MUST only be current heap
//  for a single thread, a heap can never be shared between multiple threads. The previous
//  current heap for the calling thread is released to be reused by other threads.
RP_MALLOC_EXPORT void
rp_malloc_heap_thread_set_current(rp_malloc_heap_t* heap);

//! Returns which heap the given pointer is allocated on
RP_MALLOC_EXPORT rp_malloc_heap_t*
rp_malloc_get_heap_for_ptr(void* ptr);

#endif

#ifdef __cplusplus
}
#endif
