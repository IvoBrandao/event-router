#pragma once
#ifndef EVENT_ROUTER_CONFIG_H
#define EVENT_ROUTER_CONFIG_H

/**
 * @file EventRouterConfig.h
 * @brief Compile-time configuration for the EventRouter library
 *
 * This file contains all configurable parameters for the EventRouter library.
 * Modify these defines to customize the library for your specific embedded
 * system requirements.
 */

// =============================================================================
// MEMORY MANAGEMENT CONFIGURATION
// =============================================================================

/**
 * @brief Disable dynamic heap allocation
 *
 * When defined, the EventRouter will use only static/stack allocation.
 * This is recommended for embedded systems where heap usage should be avoided.
 *
 * Default: Defined (heap allocation disabled)
 */
#ifndef ER_DISABLE_HEAP_ALLOCATION
#define ER_DISABLE_HEAP_ALLOCATION
#endif

/**
 * @brief Enable memory pool debugging
 *
 * When defined, adds memory pool usage tracking and debugging features.
 * This adds some overhead but helps during development.
 *
 * Default: Undefined (disabled)
 */
// #define ER_ENABLE_MEMORY_DEBUG

/**
 * @brief Memory alignment for context pools
 *
 * Ensures proper alignment for all context data structures.
 * Should match the maximum alignment requirement of your target platform.
 */
#ifndef ER_MEMORY_ALIGNMENT
#define ER_MEMORY_ALIGNMENT 8
#endif

// =============================================================================
// QUEUE AND BUFFER CONFIGURATION
// =============================================================================

/**
 * @brief Default incoming event queue capacity
 *
 * Must be a power of 2. Larger values provide better burst handling
 * but consume more memory.
 */
#ifndef ER_DEFAULT_INCOMING_CAPACITY
#define ER_DEFAULT_INCOMING_CAPACITY 64
#endif

/**
 * @brief Maximum allowed incoming queue capacity
 *
 * Prevents excessive memory usage. Must be a power of 2.
 */
#ifndef ER_MAX_INCOMING_CAPACITY
#define ER_MAX_INCOMING_CAPACITY 1024
#endif

/**
 * @brief Default context pool size
 *
 * Number of pre-allocated context slots. Should be sized based on
 * maximum expected concurrent events.
 */
#ifndef ER_DEFAULT_CONTEXT_POOL_SIZE
#define ER_DEFAULT_CONTEXT_POOL_SIZE 32
#endif

/**
 * @brief Default context slot size
 *
 * Size in bytes for each context slot. Should accommodate your
 * largest event context structure.
 */
#ifndef ER_DEFAULT_CONTEXT_SLOT_SIZE
#define ER_DEFAULT_CONTEXT_SLOT_SIZE 64
#endif

/**
 * @brief Maximum number of subscribers per event ID
 *
 * Limits memory usage and prevents unbounded growth.
 */
#ifndef ER_MAX_SUBSCRIBERS_PER_EVENT
#define ER_MAX_SUBSCRIBERS_PER_EVENT 16
#endif

/**
 * @brief Default per-event-ID priority queue size
 *
 * Size of priority queues for events with specific priorities.
 */
#ifndef ER_DEFAULT_PRIORITY_QUEUE_SIZE
#define ER_DEFAULT_PRIORITY_QUEUE_SIZE 16
#endif

// =============================================================================
// FUNCTION OBJECT CONFIGURATION
// =============================================================================

/**
 * @brief Size of small buffer optimization for function objects
 *
 * Larger values allow bigger lambdas/functors to be stored without
 * heap allocation, but consume more memory per subscriber.
 */
#ifndef ER_FUNCTION_SBO_SIZE
#define ER_FUNCTION_SBO_SIZE 48
#endif

// =============================================================================
// PERFORMANCE AND TIMING CONFIGURATION
// =============================================================================

/**
 * @brief Enable high-resolution timing for diagnostics
 *
 * When defined, adds timestamp tracking for performance analysis.
 * Adds overhead but useful for performance tuning.
 */
// #define ER_ENABLE_HIGH_RES_TIMING

/**
 * @brief Maximum processing batch size
 *
 * Maximum number of events to process in a single batch operation.
 * Prevents excessive interrupt latency.
 */
#ifndef ER_MAX_BATCH_PROCESS_SIZE
#define ER_MAX_BATCH_PROCESS_SIZE 32
#endif

/**
 * @brief Enable lock-free statistics
 *
 * When defined, uses atomic operations for statistics tracking.
 * When undefined, statistics may be slightly inaccurate but faster.
 */
#ifndef ER_ENABLE_LOCKFREE_STATS
#define ER_ENABLE_LOCKFREE_STATS
#endif

// =============================================================================
// ERROR HANDLING AND SAFETY CONFIGURATION
// =============================================================================

/**
 * @brief Enable runtime parameter validation
 *
 * When defined, adds runtime checks for function parameters.
 * Recommended for development, can be disabled for production.
 */
#ifndef ER_ENABLE_PARAMETER_VALIDATION
#define ER_ENABLE_PARAMETER_VALIDATION
#endif

/**
 * @brief Enable exception handling
 *
 * When defined, catches and handles exceptions from event handlers.
 * When undefined, exceptions will propagate (not recommended for ISR context).
 */
#ifndef ER_ENABLE_EXCEPTION_HANDLING
#define ER_ENABLE_EXCEPTION_HANDLING
#endif

/**
 * @brief Maximum call stack depth for recursive event processing
 *
 * Prevents stack overflow in recursive event scenarios.
 */
#ifndef ER_MAX_RECURSIVE_DEPTH
#define ER_MAX_RECURSIVE_DEPTH 4
#endif

// =============================================================================
// PLATFORM-SPECIFIC CONFIGURATION
// =============================================================================

/**
 * @brief Disable C++ standard library dependencies
 *
 * When defined, removes dependencies on std::atomic, std::mutex, etc.
 * Requires platform-specific implementations of atomic operations.
 */
// #define ER_DISABLE_STD_LIBRARY

/**
 * @brief Use compiler intrinsics for atomic operations
 *
 * When defined, uses compiler-specific intrinsics instead of std::atomic.
 * Can provide better performance on some platforms.
 */
// #define ER_USE_COMPILER_INTRINSICS

/**
 * @brief Enable ARM-specific optimizations
 *
 * When defined, uses ARM-specific memory barriers and atomic operations.
 */
// #define ER_TARGET_ARM

/**
 * @brief Cache line size for alignment
 *
 * Used for optimizing memory layout to reduce false sharing.
 */
#ifndef ER_CACHE_LINE_SIZE
#define ER_CACHE_LINE_SIZE 64
#endif

// =============================================================================
// DEBUGGING AND TESTING CONFIGURATION
// =============================================================================

/**
 * @brief Enable debug assertions
 *
 * When defined, adds runtime assertions for debugging.
 * Should be disabled in production builds.
 */
#ifdef DEBUG
#define ER_ENABLE_ASSERTIONS
#endif

/**
 * @brief Enable verbose logging
 *
 * When defined, adds detailed logging for debugging purposes.
 * Requires a logging implementation to be provided.
 */
// #define ER_ENABLE_VERBOSE_LOGGING

/**
 * @brief Enable thread safety validation
 *
 * When defined, adds runtime checks for thread safety violations.
 * Useful for testing but adds significant overhead.
 */
// #define ER_ENABLE_THREAD_SAFETY_VALIDATION

// =============================================================================
// FEATURE TOGGLES
// =============================================================================

/**
 * @brief Enable C API
 *
 * When defined, includes C-style API functions for C compatibility.
 */
#ifndef ER_ENABLE_C_API
#define ER_ENABLE_C_API
#endif

/**
 * @brief Enable priority event processing
 *
 * When defined, enables event priority queues and prioritized processing.
 */
#ifndef ER_ENABLE_PRIORITY_PROCESSING
#define ER_ENABLE_PRIORITY_PROCESSING
#endif

/**
 * @brief Enable event filtering
 *
 * When defined, enables event filtering capabilities.
 */
// #define ER_ENABLE_EVENT_FILTERING

/**
 * @brief Enable event batching
 *
 * When defined, enables batched event processing for improved performance.
 */
#ifndef ER_ENABLE_EVENT_BATCHING
#define ER_ENABLE_EVENT_BATCHING
#endif

// =============================================================================
// VALIDATION AND STATIC ASSERTIONS
// =============================================================================

// Ensure power-of-2 requirements
static_assert((ER_DEFAULT_INCOMING_CAPACITY & (ER_DEFAULT_INCOMING_CAPACITY - 1)) == 0,
              "ER_DEFAULT_INCOMING_CAPACITY must be a power of 2");

static_assert((ER_MAX_INCOMING_CAPACITY & (ER_MAX_INCOMING_CAPACITY - 1)) == 0,
              "ER_MAX_INCOMING_CAPACITY must be a power of 2");

static_assert(ER_DEFAULT_INCOMING_CAPACITY <= ER_MAX_INCOMING_CAPACITY,
              "ER_DEFAULT_INCOMING_CAPACITY must not exceed ER_MAX_INCOMING_CAPACITY");

// Ensure reasonable sizes
static_assert(ER_DEFAULT_CONTEXT_POOL_SIZE > 0,
              "ER_DEFAULT_CONTEXT_POOL_SIZE must be greater than 0");

static_assert(ER_DEFAULT_CONTEXT_SLOT_SIZE >= sizeof(void*),
              "ER_DEFAULT_CONTEXT_SLOT_SIZE must be at least pointer size");

static_assert(ER_FUNCTION_SBO_SIZE >= sizeof(void*),
              "ER_FUNCTION_SBO_SIZE must be at least pointer size");

static_assert(ER_MAX_SUBSCRIBERS_PER_EVENT > 0,
              "ER_MAX_SUBSCRIBERS_PER_EVENT must be greater than 0");

// Memory alignment validation
static_assert((ER_MEMORY_ALIGNMENT & (ER_MEMORY_ALIGNMENT - 1)) == 0,
              "ER_MEMORY_ALIGNMENT must be a power of 2");

#endif // EVENT_ROUTER_CONFIG_H