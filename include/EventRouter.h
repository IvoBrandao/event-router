#pragma once
#ifndef EVENT_ROUTER_NEW_H
#define EVENT_ROUTER_NEW_H

/**
 * @file EventRouterNew.h
 * @brief High-performance, ISR-safe event routing library for embedded systems
 *
 * This library provides a lock-free, allocation-free event routing system
 * designed specifically for embedded systems where events need to be safely
 * communicated from interrupt service routines (ISRs) to main application code.
 *
 * Key Features:
 * - ISR-safe event publishing with no dynamic allocation
 * - Lock-free MPMC queue implementation
 * - Priority-based event processing
 * - Static memory allocation with configurable pool sizes
 * - C and C++ APIs
 * - Comprehensive diagnostics and statistics
 *
 * @author Event Router Library
 * @version 2.0
 */

#include "EventRouterConfig.h"

// Standard includes (can be disabled via config)
#ifndef ER_DISABLE_STD_LIBRARY
#include <atomic>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <type_traits>
#ifdef ER_ENABLE_EXCEPTION_HANDLING
#include <new>
#endif
#endif

// Platform-specific includes
#ifdef ER_TARGET_ARM
#include <arm_acle.h>
#endif

namespace event_router {

// =============================================================================
// FORWARD DECLARATIONS AND TYPES
// =============================================================================

// Error codes for better error handling
enum class Result : uint8_t {
    Success = 0,
    QueueFull,
    InvalidParameter,
    OutOfMemory,
    InvalidState,
    NotFound,
    AlreadyExists
};

// Event priority levels
enum class Priority : int8_t {
    Lowest = -128,
    Low = -64,
    Normal = 0,
    High = 64,
    Highest = 127,
    Critical = 127  // Alias for highest
};

// Drop policies for when queues are full
enum class DropPolicy : uint8_t {
    DropNewest = 0,  ///< Drop incoming events when queue is full
    DropOldest = 1,  ///< Drop oldest events to make room for new ones
    Block = 2        ///< Block until space is available (not ISR-safe)
};

// Event handler return codes
enum class HandlerResult : uint8_t {
    Consumed = 0,     ///< Handler consumed the context, router should not free it
    NotConsumed = 1,  ///< Handler did not consume, router should free context
    Error = 2         ///< Handler encountered an error
};

// Event types and IDs
using EventId = uint32_t;
using ContextIndex = int32_t;
using SequenceNumber = uint64_t;
using SubscriberId = uint64_t;

// Invalid/empty values
static constexpr ContextIndex INVALID_CONTEXT_INDEX = -1;
static constexpr EventId INVALID_EVENT_ID = 0;
static constexpr SubscriberId INVALID_SUBSCRIBER_ID = 0;

// =============================================================================
// DIAGNOSTICS AND STATISTICS
// =============================================================================

/**
 * @brief Comprehensive diagnostics for monitoring EventRouter performance
 */
struct Diagnostics {
#ifdef ER_ENABLE_LOCKFREE_STATS
    std::atomic<uint64_t> events_published{0};        ///< Total events published
    std::atomic<uint64_t> events_processed{0};        ///< Total events processed
    std::atomic<uint64_t> events_dropped{0};          ///< Total events dropped
    std::atomic<uint64_t> context_allocations{0};     ///< Total context allocations
    std::atomic<uint64_t> context_deallocations{0};   ///< Total context deallocations
    std::atomic<uint64_t> queue_overflows{0};         ///< Queue overflow events
    std::atomic<uint64_t> handler_exceptions{0};      ///< Handler exceptions caught
    std::atomic<uint32_t> current_queue_size{0};      ///< Current queue occupancy
    std::atomic<uint32_t> peak_queue_size{0};         ///< Peak queue occupancy
    std::atomic<uint32_t> current_contexts_used{0};   ///< Current contexts in use
    std::atomic<uint32_t> peak_contexts_used{0};      ///< Peak contexts used
#else
    volatile uint64_t events_published;
    volatile uint64_t events_processed;
    volatile uint64_t events_dropped;
    volatile uint64_t context_allocations;
    volatile uint64_t context_deallocations;
    volatile uint64_t queue_overflows;
    volatile uint64_t handler_exceptions;
    volatile uint32_t current_queue_size;
    volatile uint32_t peak_queue_size;
    volatile uint32_t current_contexts_used;
    volatile uint32_t peak_contexts_used;
#endif

#ifdef ER_ENABLE_HIGH_RES_TIMING
    std::atomic<uint64_t> total_processing_time_us{0}; ///< Total processing time in microseconds
    std::atomic<uint64_t> max_processing_time_us{0};   ///< Maximum single event processing time
#endif

    /**
     * @brief Reset all statistics to zero
     */
    void reset() noexcept;

    /**
     * @brief Get memory utilization percentage (0-100)
     */
    uint8_t get_memory_utilization() const noexcept;

    /**
     * @brief Get queue utilization percentage (0-100)
     */
    uint8_t get_queue_utilization() const noexcept;
};

// =============================================================================
// SMALL BUFFER OPTIMIZED FUNCTION WRAPPER
// =============================================================================

/**
 * @brief Fixed-size function wrapper optimized for embedded systems
 *
 * Uses small buffer optimization to avoid heap allocation for small
 * function objects like lambdas and function pointers.
 *
 * @tparam BufferSize Size of the internal buffer for storing callables
 */
template<size_t BufferSize = ER_FUNCTION_SBO_SIZE>
class FixedFunction {
public:
    using signature_type = HandlerResult(EventId, void*);

    FixedFunction() noexcept : invoker_(nullptr), destroyer_(nullptr) {
        static_assert(BufferSize >= sizeof(void*), "Buffer size too small");
    }

    /**
     * @brief Construct from function pointer
     */
    FixedFunction(HandlerResult (*fn)(EventId, void*)) noexcept {
        static_assert(sizeof(fn) <= BufferSize, "Function pointer too large");
        new (buffer_) auto(fn);
        invoker_ = &invoke_function_ptr;
        destroyer_ = nullptr;
    }

    /**
     * @brief Construct from callable object (lambda, functor, etc.)
     */
    template<typename Callable>
    FixedFunction(Callable&& callable) {
        using DecayedType = typename std::decay<Callable>::type;
        static_assert(sizeof(DecayedType) <= BufferSize, "Callable too large for buffer");
        static_assert(std::is_invocable_r_v<HandlerResult, DecayedType, EventId, void*>,
                      "Callable must match HandlerResult(EventId, void*) signature");

        new (buffer_) DecayedType(std::forward<Callable>(callable));
        invoker_ = &invoke_callable<DecayedType>;
        destroyer_ = &destroy_callable<DecayedType>;
    }

    /**
     * @brief Move constructor
     */
    FixedFunction(FixedFunction&& other) noexcept {
        move_from(std::move(other));
    }

    /**
     * @brief Move assignment
     */
    FixedFunction& operator=(FixedFunction&& other) noexcept {
        if (this != &other) {
            destroy();
            move_from(std::move(other));
        }
        return *this;
    }

    // Disable copy operations
    FixedFunction(const FixedFunction&) = delete;
    FixedFunction& operator=(const FixedFunction&) = delete;

    /**
     * @brief Destructor
     */
    ~FixedFunction() {
        destroy();
    }

    /**
     * @brief Check if function is valid (callable)
     */
    bool valid() const noexcept {
        return invoker_ != nullptr;
    }

    /**
     * @brief Invoke the stored function
     */
    HandlerResult operator()(EventId event_id, void* context) const {
        if (!invoker_) {
            return HandlerResult::Error;
        }
        return invoker_(buffer_, event_id, context);
    }

private:
    alignas(std::max_align_t) char buffer_[BufferSize];
    HandlerResult (*invoker_)(const void*, EventId, void*);
    void (*destroyer_)(void*);

    void move_from(FixedFunction&& other) noexcept {
        invoker_ = other.invoker_;
        destroyer_ = other.destroyer_;
        std::memcpy(buffer_, other.buffer_, BufferSize);
        other.invoker_ = nullptr;
        other.destroyer_ = nullptr;
    }

    void destroy() noexcept {
        if (destroyer_) {
            destroyer_(buffer_);
        }
        invoker_ = nullptr;
        destroyer_ = nullptr;
    }

    static HandlerResult invoke_function_ptr(const void* buffer, EventId event_id, void* context) {
        auto fn = *static_cast<HandlerResult (*const*)(EventId, void*)>(buffer);
        return fn(event_id, context);
    }

    template<typename Callable>
    static HandlerResult invoke_callable(const void* buffer, EventId event_id, void* context) {
        const auto& callable = *static_cast<const Callable*>(buffer);
        return callable(event_id, context);
    }

    template<typename Callable>
    static void destroy_callable(void* buffer) {
        static_cast<Callable*>(buffer)->~Callable();
    }
};

// =============================================================================
// EVENT STRUCTURES
// =============================================================================

/**
 * @brief Internal event record structure
 */
struct EventRecord {
    SequenceNumber sequence;    ///< Unique sequence number for ordering
    EventId event_id;          ///< Event identifier
    ContextIndex context_index; ///< Index into context pool, or INVALID_CONTEXT_INDEX
    Priority priority;          ///< Event priority level
    uint32_t timestamp;         ///< Optional timestamp (platform-specific)

    EventRecord() noexcept
        : sequence(0), event_id(INVALID_EVENT_ID),
          context_index(INVALID_CONTEXT_INDEX), priority(Priority::Normal), timestamp(0) {}
};

/**
 * @brief Subscription token for managing subscriptions
 */
struct SubscriptionToken {
    SubscriberId subscriber_id; ///< Unique subscriber identifier
    EventId event_id;          ///< Event ID this subscription is for

    SubscriptionToken() noexcept
        : subscriber_id(INVALID_SUBSCRIBER_ID), event_id(INVALID_EVENT_ID) {}

    SubscriptionToken(SubscriberId id, EventId event) noexcept
        : subscriber_id(id), event_id(event) {}

    bool is_valid() const noexcept {
        return subscriber_id != INVALID_SUBSCRIBER_ID && event_id != INVALID_EVENT_ID;
    }
};

// =============================================================================
// MAIN EVENT ROUTER CLASS
// =============================================================================

/**
 * @brief High-performance event router for embedded systems
 *
 * Provides ISR-safe event publishing and thread-safe event processing
 * with priority support and comprehensive diagnostics.
 */
class EventRouter {
public:
    using HandlerFunction = FixedFunction<ER_FUNCTION_SBO_SIZE>;

    /**
     * @brief Configuration structure for EventRouter initialization
     */
    struct Config {
        size_t incoming_queue_capacity = ER_DEFAULT_INCOMING_CAPACITY;
        size_t context_pool_size = ER_DEFAULT_CONTEXT_POOL_SIZE;
        size_t context_slot_size = ER_DEFAULT_CONTEXT_SLOT_SIZE;
        size_t priority_queue_size = ER_DEFAULT_PRIORITY_QUEUE_SIZE;
        DropPolicy drop_policy = DropPolicy::DropNewest;
        Priority default_priority = Priority::Normal;
        bool enable_timestamps = false;

        // Validation
        bool is_valid() const noexcept;
    };

    /**
     * @brief Default constructor
     */
    EventRouter() noexcept;

    /**
     * @brief Constructor with configuration
     */
    explicit EventRouter(const Config& config) noexcept;

    /**
     * @brief Destructor
     */
    ~EventRouter() noexcept;

    // Disable copy and assignment
    EventRouter(const EventRouter&) = delete;
    EventRouter& operator=(const EventRouter&) = delete;

    /**
     * @brief Initialize with provided memory storage
     * @param storage Pointer to pre-allocated storage
     * @param storage_size Size of storage in bytes
     * @return Result code
     */
    Result initialize(void* storage, size_t storage_size) noexcept;

    /**
     * @brief Check if router is initialized and ready
     */
    bool is_initialized() const noexcept;

    // =========================================================================
    // CONTEXT MANAGEMENT (ISR-SAFE)
    // =========================================================================

    /**
     * @brief Allocate context from pool (ISR-safe)
     * @return Context index or INVALID_CONTEXT_INDEX if pool is full
     */
    ContextIndex allocate_context() noexcept;

    /**
     * @brief Release context back to pool (ISR-safe)
     * @param index Context index to release
     */
    void release_context(ContextIndex index) noexcept;

    /**
     * @brief Get pointer to context data (ISR-safe)
     * @param index Context index
     * @return Pointer to context data or nullptr if invalid
     */
    void* get_context(ContextIndex index) noexcept;

    /**
     * @brief Get context as typed pointer (ISR-safe)
     * @tparam T Context type
     * @param index Context index
     * @return Typed pointer or nullptr if invalid
     */
    template<typename T>
    T* get_context_as(ContextIndex index) noexcept {
        static_assert(sizeof(T) <= ER_DEFAULT_CONTEXT_SLOT_SIZE,
                      "Context type too large for slot");
        return static_cast<T*>(get_context(index));
    }

    // =========================================================================
    // EVENT PUBLISHING (ISR-SAFE)
    // =========================================================================

    /**
     * @brief Publish event from ISR context (lock-free, non-blocking)
     * @param event_id Event identifier
     * @param context_index Context index or INVALID_CONTEXT_INDEX
     * @param priority Event priority
     * @return Result code
     */
    Result publish_from_isr(EventId event_id,
                           ContextIndex context_index = INVALID_CONTEXT_INDEX,
                           Priority priority = Priority::Normal) noexcept;

    /**
     * @brief Publish event (same as publish_from_isr for compatibility)
     */
    Result publish(EventId event_id,
                  ContextIndex context_index = INVALID_CONTEXT_INDEX,
                  Priority priority = Priority::Normal) noexcept {
        return publish_from_isr(event_id, context_index, priority);
    }

    /**
     * @brief Publish typed event with automatic context allocation
     * @tparam T Event data type
     * @param event_id Event identifier
     * @param data Event data
     * @param priority Event priority
     * @return Result code
     */
    template<typename T>
    Result publish_event(EventId event_id, const T& data,
                        Priority priority = Priority::Normal) noexcept {
        static_assert(sizeof(T) <= ER_DEFAULT_CONTEXT_SLOT_SIZE,
                      "Event data too large for context slot");

        ContextIndex ctx_index = allocate_context();
        if (ctx_index == INVALID_CONTEXT_INDEX) {
            return Result::OutOfMemory;
        }

        T* ctx_data = get_context_as<T>(ctx_index);
        if (!ctx_data) {
            release_context(ctx_index);
            return Result::InvalidState;
        }

        *ctx_data = data;
        return publish_from_isr(event_id, ctx_index, priority);
    }

    // =========================================================================
    // SUBSCRIPTION MANAGEMENT
    // =========================================================================

    /**
     * @brief Subscribe to an event
     * @param event_id Event identifier to subscribe to
     * @param handler Event handler function
     * @param priority Handler priority (higher values processed first)
     * @return Subscription token for unsubscribing
     */
    SubscriptionToken subscribe(EventId event_id,
                               HandlerFunction handler,
                               Priority priority = Priority::Normal) noexcept;

    /**
     * @brief Unsubscribe from an event
     * @param token Subscription token returned by subscribe()
     * @return Result code
     */
    Result unsubscribe(const SubscriptionToken& token) noexcept;

    /**
     * @brief Get number of subscribers for an event
     * @param event_id Event identifier
     * @return Number of subscribers
     */
    size_t get_subscriber_count(EventId event_id) const noexcept;

    // =========================================================================
    // EVENT PROCESSING
    // =========================================================================

    /**
     * @brief Process one pending event
     * @return true if an event was processed, false if queue is empty
     */
    bool process_one() noexcept;

    /**
     * @brief Process multiple events
     * @param max_count Maximum number of events to process (0 = no limit)
     * @return Number of events processed
     */
    size_t process_batch(size_t max_count = ER_MAX_BATCH_PROCESS_SIZE) noexcept;

    /**
     * @brief Process all pending events
     * @return Number of events processed
     */
    size_t process_all() noexcept;

    /**
     * @brief Check if there are pending events
     */
    bool has_pending_events() const noexcept;

    // =========================================================================
    // CONFIGURATION AND DIAGNOSTICS
    // =========================================================================

    /**
     * @brief Get current configuration
     */
    const Config& get_config() const noexcept { return config_; }

    /**
     * @brief Get diagnostics and statistics
     */
    const Diagnostics& get_diagnostics() const noexcept { return diagnostics_; }

    /**
     * @brief Reset all statistics
     */
    void reset_diagnostics() noexcept { diagnostics_.reset(); }

    /**
     * @brief Set drop policy
     */
    void set_drop_policy(DropPolicy policy) noexcept { config_.drop_policy = policy; }

    /**
     * @brief Get memory usage information
     * @param total_bytes Total memory used
     * @param context_bytes Memory used by context pool
     * @param queue_bytes Memory used by event queues
     */
    void get_memory_usage(size_t& total_bytes, size_t& context_bytes, size_t& queue_bytes) const noexcept;

private:
    Config config_;
    mutable Diagnostics diagnostics_;

    // Implementation details (forward declared)
    struct Impl;
    Impl* impl_;

    // Internal helper methods
    void update_statistics(const EventRecord& event) noexcept;
    bool process_event_internal(const EventRecord& event) noexcept;
    SequenceNumber get_next_sequence() noexcept;
    uint32_t get_timestamp() const noexcept;

#ifdef ER_ENABLE_PARAMETER_VALIDATION
    bool validate_event_id(EventId event_id) const noexcept;
    bool validate_context_index(ContextIndex index) const noexcept;
#endif
};

// =============================================================================
// C API (when enabled)
// =============================================================================

} // namespace event_router

#endif // EVENT_ROUTER_NEW_H