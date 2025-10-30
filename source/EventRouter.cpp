/**
 * @file EventRouterNew.cpp
 * @brief Implementation of the EventRouter library optimized for embedded systems
 */

#include "EventRouterNew.h"
#include <algorithm>
#include <chrono>
#include <memory>

#ifdef ER_ENABLE_PARAMETER_VALIDATION
#include <cassert>
#endif

#ifdef ER_ENABLE_VERBOSE_LOGGING
#include <iostream>
#endif

namespace event_router {

// =============================================================================
// UTILITY FUNCTIONS
// =============================================================================

namespace {

/**
 * @brief Get current timestamp in microseconds
 */
uint32_t get_current_timestamp() noexcept {
#ifdef ER_ENABLE_HIGH_RES_TIMING
    auto now = std::chrono::high_resolution_clock::now();
    auto duration = now.time_since_epoch();
    return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::microseconds>(duration).count());
#else
    return 0;
#endif
}

/**
 * @brief Round up to next power of 2
 */
constexpr size_t round_up_to_power_of_2(size_t value) noexcept {
    if (value == 0) return 1;
    --value;
    value |= value >> 1;
    value |= value >> 2;
    value |= value >> 4;
    value |= value >> 8;
    value |= value >> 16;
#if SIZE_MAX > UINT32_MAX
    value |= value >> 32;
#endif
    return ++value;
}

/**
 * @brief Align size to specified alignment
 */
constexpr size_t align_size(size_t size, size_t alignment) noexcept {
    return (size + alignment - 1) & ~(alignment - 1);
}

} // anonymous namespace

// =============================================================================
// DIAGNOSTICS IMPLEMENTATION
// =============================================================================

void Diagnostics::reset() noexcept {
#ifdef ER_ENABLE_LOCKFREE_STATS
    events_published.store(0, std::memory_order_relaxed);
    events_processed.store(0, std::memory_order_relaxed);
    events_dropped.store(0, std::memory_order_relaxed);
    context_allocations.store(0, std::memory_order_relaxed);
    context_deallocations.store(0, std::memory_order_relaxed);
    queue_overflows.store(0, std::memory_order_relaxed);
    handler_exceptions.store(0, std::memory_order_relaxed);
    current_queue_size.store(0, std::memory_order_relaxed);
    peak_queue_size.store(0, std::memory_order_relaxed);
    current_contexts_used.store(0, std::memory_order_relaxed);
    peak_contexts_used.store(0, std::memory_order_relaxed);

#ifdef ER_ENABLE_HIGH_RES_TIMING
    total_processing_time_us.store(0, std::memory_order_relaxed);
    max_processing_time_us.store(0, std::memory_order_relaxed);
#endif
#else
    events_published = 0;
    events_processed = 0;
    events_dropped = 0;
    context_allocations = 0;
    context_deallocations = 0;
    queue_overflows = 0;
    handler_exceptions = 0;
    current_queue_size = 0;
    peak_queue_size = 0;
    current_contexts_used = 0;
    peak_contexts_used = 0;
#endif
}

uint8_t Diagnostics::get_memory_utilization() const noexcept {
#ifdef ER_ENABLE_LOCKFREE_STATS
    uint32_t used = current_contexts_used.load(std::memory_order_relaxed);
    uint32_t peak = peak_contexts_used.load(std::memory_order_relaxed);
#else
    uint32_t used = current_contexts_used;
    uint32_t peak = peak_contexts_used;
#endif

    if (peak == 0) return 0;
    return static_cast<uint8_t>((used * 100) / peak);
}

uint8_t Diagnostics::get_queue_utilization() const noexcept {
#ifdef ER_ENABLE_LOCKFREE_STATS
    uint32_t current = current_queue_size.load(std::memory_order_relaxed);
    uint32_t peak = peak_queue_size.load(std::memory_order_relaxed);
#else
    uint32_t current = current_queue_size;
    uint32_t peak = peak_queue_size;
#endif

    if (peak == 0) return 0;
    return static_cast<uint8_t>((current * 100) / peak);
}

// =============================================================================
// LOCK-FREE CONTEXT POOL IMPLEMENTATION
// =============================================================================

class ContextPool {
public:
    Result initialize(void* storage, size_t slot_size, size_t slot_count) noexcept {
#ifdef ER_ENABLE_PARAMETER_VALIDATION
        if (!storage || slot_size == 0 || slot_count == 0) {
            return Result::InvalidParameter;
        }
        if (slot_count > static_cast<size_t>(std::numeric_limits<int32_t>::max())) {
            return Result::InvalidParameter;
        }
#endif

        slot_size_ = align_size(slot_size, ER_MEMORY_ALIGNMENT);
        slot_count_ = slot_count;

        // Calculate required memory
        size_t data_size = slot_size_ * slot_count_;
        size_t index_size = sizeof(int32_t) * slot_count_;
        size_t total_size = data_size + index_size;

        // Allocate storage
        storage_ = storage;

        // Ensure proper alignment for int32_t array
        char* base_ptr = static_cast<char*>(storage);
        size_t offset = data_size;
        // Align to int32_t boundary
        offset = (offset + sizeof(int32_t) - 1) & ~(sizeof(int32_t) - 1);
        next_indices_ = reinterpret_cast<int32_t*>(base_ptr + offset);

        // Initialize freelist
        for (size_t i = 0; i < slot_count_ - 1; ++i) {
            next_indices_[i] = static_cast<int32_t>(i + 1);
        }
        next_indices_[slot_count_ - 1] = -1;

        free_head_.store(0, std::memory_order_release);
        used_count_.store(0, std::memory_order_relaxed);
        peak_used_.store(0, std::memory_order_relaxed);

        return Result::Success;
    }

    ContextIndex allocate() noexcept {
        int32_t head = free_head_.load(std::memory_order_acquire);

        while (head != -1) {
            int32_t next = next_indices_[head];
            if (free_head_.compare_exchange_weak(head, next,
                                                std::memory_order_acq_rel,
                                                std::memory_order_acquire)) {
                // Clear the allocated slot
                void* slot = get_slot_ptr(head);
                std::memset(slot, 0, slot_size_);

                // Update statistics
                uint32_t current_used = used_count_.fetch_add(1, std::memory_order_relaxed) + 1;
                uint32_t peak = peak_used_.load(std::memory_order_relaxed);
                while (current_used > peak) {
                    if (peak_used_.compare_exchange_weak(peak, current_used, std::memory_order_relaxed)) {
                        break;
                    }
                }

                return static_cast<ContextIndex>(head);
            }
        }

        return INVALID_CONTEXT_INDEX;
    }

    void release(ContextIndex index) noexcept {
#ifdef ER_ENABLE_PARAMETER_VALIDATION
        if (!is_valid_index(index)) {
            return;
        }
#endif

        int32_t idx = static_cast<int32_t>(index);
        int32_t head = free_head_.load(std::memory_order_acquire);

        do {
            next_indices_[idx] = head;
        } while (!free_head_.compare_exchange_weak(head, idx,
                                                  std::memory_order_acq_rel,
                                                  std::memory_order_acquire));

        // Update statistics
        used_count_.fetch_sub(1, std::memory_order_relaxed);
    }

    void* get_context(ContextIndex index) noexcept {
#ifdef ER_ENABLE_PARAMETER_VALIDATION
        if (!is_valid_index(index)) {
            return nullptr;
        }
#endif
        return get_slot_ptr(static_cast<int32_t>(index));
    }

    void get_statistics(uint32_t& used, uint32_t& total, uint32_t& peak) const noexcept {
        used = used_count_.load(std::memory_order_relaxed);
        total = static_cast<uint32_t>(slot_count_);
        peak = peak_used_.load(std::memory_order_relaxed);
    }

    bool is_initialized() const noexcept {
        return storage_ != nullptr;
    }

private:
    void* storage_ = nullptr;
    size_t slot_size_ = 0;
    size_t slot_count_ = 0;
    int32_t* next_indices_ = nullptr;
    std::atomic<int32_t> free_head_{-1};
    std::atomic<uint32_t> used_count_{0};
    std::atomic<uint32_t> peak_used_{0};

    void* get_slot_ptr(int32_t index) const noexcept {
        return static_cast<char*>(storage_) + (static_cast<size_t>(index) * slot_size_);
    }

#ifdef ER_ENABLE_PARAMETER_VALIDATION
    bool is_valid_index(ContextIndex index) const noexcept {
        return index >= 0 && static_cast<size_t>(index) < slot_count_;
    }
#endif
};

// =============================================================================
// LOCK-FREE MPMC QUEUE IMPLEMENTATION
// =============================================================================

template<typename T, size_t Capacity>
class LockFreeMpmcQueue {
    static_assert((Capacity >= 2) && ((Capacity & (Capacity - 1)) == 0),
                  "Capacity must be a power of 2");
    static_assert(Capacity <= 65536, "Capacity too large");

public:
    LockFreeMpmcQueue() noexcept {
        for (size_t i = 0; i < Capacity; ++i) {
            buffer_[i].sequence.store(i, std::memory_order_relaxed);
        }
        enqueue_pos_.store(0, std::memory_order_relaxed);
        dequeue_pos_.store(0, std::memory_order_relaxed);
    }

    bool try_enqueue(const T& item) noexcept {
        return enqueue_impl(item);
    }

    bool try_enqueue(T&& item) noexcept {
        return enqueue_impl(std::move(item));
    }

    bool try_dequeue(T& item) noexcept {
        Cell* cell;
        size_t pos = dequeue_pos_.load(std::memory_order_relaxed);

        for (;;) {
            cell = &buffer_[pos & index_mask_];
            size_t seq = cell->sequence.load(std::memory_order_acquire);
            intptr_t diff = static_cast<intptr_t>(seq) - static_cast<intptr_t>(pos + 1);

            if (diff == 0) {
                if (dequeue_pos_.compare_exchange_weak(pos, pos + 1,
                                                       std::memory_order_relaxed)) {
                    item = std::move(cell->data);
                    cell->sequence.store(pos + Capacity, std::memory_order_release);
                    return true;
                }
            } else if (diff < 0) {
                return false;
            } else {
                pos = dequeue_pos_.load(std::memory_order_relaxed);
            }
        }
    }

    size_t size() const noexcept {
        size_t enq = enqueue_pos_.load(std::memory_order_relaxed);
        size_t deq = dequeue_pos_.load(std::memory_order_relaxed);
        return enq - deq;
    }

    bool empty() const noexcept {
        return size() == 0;
    }

    static constexpr size_t capacity() noexcept {
        return Capacity;
    }

private:
    struct Cell {
        std::atomic<size_t> sequence;
        T data;
    };

    static constexpr size_t index_mask_ = Capacity - 1;

    alignas(ER_CACHE_LINE_SIZE) Cell buffer_[Capacity];
    alignas(ER_CACHE_LINE_SIZE) std::atomic<size_t> enqueue_pos_;
    alignas(ER_CACHE_LINE_SIZE) std::atomic<size_t> dequeue_pos_;

    template<typename U>
    bool enqueue_impl(U&& item) noexcept {
        Cell* cell;
        size_t pos = enqueue_pos_.load(std::memory_order_relaxed);

        for (;;) {
            cell = &buffer_[pos & index_mask_];
            size_t seq = cell->sequence.load(std::memory_order_acquire);
            intptr_t diff = static_cast<intptr_t>(seq) - static_cast<intptr_t>(pos);

            if (diff == 0) {
                if (enqueue_pos_.compare_exchange_weak(pos, pos + 1,
                                                       std::memory_order_relaxed)) {
                    cell->data = std::forward<U>(item);
                    cell->sequence.store(pos + 1, std::memory_order_release);
                    return true;
                }
            } else if (diff < 0) {
                return false;
            } else {
                pos = enqueue_pos_.load(std::memory_order_relaxed);
            }
        }
    }
};

// =============================================================================
// SUBSCRIBER MANAGEMENT
// =============================================================================

struct SubscriberEntry {
    SubscriberId id;
    EventRouter::HandlerFunction handler;
    Priority priority;
    uint64_t registration_order;

    SubscriberEntry() noexcept : id(INVALID_SUBSCRIBER_ID), priority(Priority::Normal), registration_order(0) {}

    SubscriberEntry(SubscriberId subscriber_id, EventRouter::HandlerFunction&& h, Priority p, uint64_t order) noexcept
        : id(subscriber_id), handler(std::move(h)), priority(p), registration_order(order) {}
};

template<size_t MaxSubscribers = ER_MAX_SUBSCRIBERS_PER_EVENT>
class SubscriberList {
public:
    Result add_subscriber(SubscriberId id, EventRouter::HandlerFunction&& handler, Priority priority, uint64_t order) noexcept {
        if (count_ >= MaxSubscribers) {
            return Result::OutOfMemory;
        }

        subscribers_[count_] = SubscriberEntry(id, std::move(handler), priority, order);
        ++count_;

        // Sort by priority (high to low), then by registration order (early to late)
        std::sort(subscribers_, subscribers_ + count_,
                  [](const SubscriberEntry& a, const SubscriberEntry& b) {
                      if (a.priority != b.priority) {
                          return static_cast<int>(a.priority) > static_cast<int>(b.priority);
                      }
                      return a.registration_order < b.registration_order;
                  });

        return Result::Success;
    }

    Result remove_subscriber(SubscriberId id) noexcept {
        for (size_t i = 0; i < count_; ++i) {
            if (subscribers_[i].id == id) {
                // Move remaining elements down
                for (size_t j = i; j < count_ - 1; ++j) {
                    subscribers_[j] = std::move(subscribers_[j + 1]);
                }
                --count_;
                return Result::Success;
            }
        }
        return Result::NotFound;
    }

    size_t get_count() const noexcept {
        return count_;
    }

    const SubscriberEntry* begin() const noexcept {
        return subscribers_;
    }

    const SubscriberEntry* end() const noexcept {
        return subscribers_ + count_;
    }

private:
    SubscriberEntry subscribers_[MaxSubscribers];
    size_t count_ = 0;
};

// =============================================================================
// EVENT ROUTER IMPLEMENTATION
// =============================================================================

#ifndef ER_DISABLE_HEAP_ALLOCATION
#include <unordered_map>
using SubscriberMap = std::unordered_map<EventId, SubscriberList<>>;
#else
// Static array-based map for heap-free operation
template<size_t MaxEvents = 64>
class StaticSubscriberMap {
    struct Entry {
        EventId event_id;
        SubscriberList<> subscribers;
        bool in_use;

        Entry() : event_id(INVALID_EVENT_ID), in_use(false) {}
    };

public:
    SubscriberList<>* find(EventId event_id) noexcept {
        for (size_t i = 0; i < MaxEvents; ++i) {
            if (entries_[i].in_use && entries_[i].event_id == event_id) {
                return &entries_[i].subscribers;
            }
        }
        return nullptr;
    }

    SubscriberList<>* find_or_create(EventId event_id) noexcept {
        // First try to find existing
        SubscriberList<>* existing = find(event_id);
        if (existing) {
            return existing;
        }

        // Find empty slot
        for (size_t i = 0; i < MaxEvents; ++i) {
            if (!entries_[i].in_use) {
                entries_[i].event_id = event_id;
                entries_[i].in_use = true;
                return &entries_[i].subscribers;
            }
        }

        return nullptr; // No space available
    }

private:
    Entry entries_[MaxEvents];
};

using SubscriberMap = StaticSubscriberMap<>;
#endif

struct EventRouter::Impl {
    Config config;
    ContextPool context_pool;
    LockFreeMpmcQueue<EventRecord, ER_DEFAULT_INCOMING_CAPACITY> main_queue;
    SubscriberMap subscribers;
    std::atomic<SequenceNumber> next_sequence{1};
    std::atomic<SubscriberId> next_subscriber_id{1};
    std::atomic<uint64_t> next_registration_order{1};

#ifdef ER_ENABLE_PRIORITY_PROCESSING
    // Priority queues for different priority levels
    LockFreeMpmcQueue<EventRecord, ER_DEFAULT_PRIORITY_QUEUE_SIZE> high_priority_queue;
    LockFreeMpmcQueue<EventRecord, ER_DEFAULT_PRIORITY_QUEUE_SIZE> low_priority_queue;
#endif

    // Simple spin lock for subscriber management (only used during subscribe/unsubscribe)
    std::atomic_flag subscriber_lock = ATOMIC_FLAG_INIT;

    Impl(const Config& cfg) : config(cfg) {
        // Queues are now constructed by default - no need for dynamic allocation
        size_t queue_capacity = round_up_to_power_of_2(config.incoming_queue_capacity);
        if (queue_capacity > ER_MAX_INCOMING_CAPACITY) {
            queue_capacity = ER_MAX_INCOMING_CAPACITY;
        }

        // Queues are statically allocated - already constructed
    }

    void lock_subscribers() noexcept {
        while (subscriber_lock.test_and_set(std::memory_order_acquire)) {
            // Busy wait
            #ifdef ER_TARGET_ARM
            __yield();
            #endif
        }
    }

    void unlock_subscribers() noexcept {
        subscriber_lock.clear(std::memory_order_release);
    }
};

// =============================================================================
// EVENT ROUTER PUBLIC INTERFACE
// =============================================================================

bool EventRouter::Config::is_valid() const noexcept {
    return incoming_queue_capacity > 0 &&
           context_pool_size > 0 &&
           context_slot_size >= sizeof(void*) &&
           priority_queue_size > 0;
}

EventRouter::EventRouter() noexcept
    : config_(Config{}), impl_(nullptr) {
}

EventRouter::EventRouter(const Config& config) noexcept
    : config_(config), impl_(nullptr) {

    if (!config_.is_valid()) {
        // Use default configuration
        config_ = Config{};
    }

    try {
        impl_ = new Impl(config_);
    } catch (...) {
        impl_ = nullptr;
    }
}

EventRouter::~EventRouter() noexcept {
    delete impl_;
}

Result EventRouter::initialize(void* storage, size_t storage_size) noexcept {
#ifdef ER_ENABLE_PARAMETER_VALIDATION
    if (!storage || storage_size == 0) {
        return Result::InvalidParameter;
    }
    if (!impl_) {
        return Result::InvalidState;
    }
#endif

    // Calculate memory layout
    size_t context_pool_size = config_.context_pool_size *
                              align_size(config_.context_slot_size, ER_MEMORY_ALIGNMENT);
    size_t index_array_size = config_.context_pool_size * sizeof(int32_t);
    size_t total_context_memory = context_pool_size + index_array_size;

    if (storage_size < total_context_memory) {
        return Result::OutOfMemory;
    }

    // Initialize context pool
    return impl_->context_pool.initialize(storage, config_.context_slot_size, config_.context_pool_size);
}

bool EventRouter::is_initialized() const noexcept {
    return impl_ && impl_->context_pool.is_initialized();
}

ContextIndex EventRouter::allocate_context() noexcept {
    if (!impl_) {
        return INVALID_CONTEXT_INDEX;
    }

    ContextIndex index = impl_->context_pool.allocate();

    if (index != INVALID_CONTEXT_INDEX) {
#ifdef ER_ENABLE_LOCKFREE_STATS
        diagnostics_.context_allocations.fetch_add(1, std::memory_order_relaxed);
        uint32_t current = diagnostics_.current_contexts_used.fetch_add(1, std::memory_order_relaxed) + 1;
        uint32_t peak = diagnostics_.peak_contexts_used.load(std::memory_order_relaxed);
        while (current > peak) {
            if (diagnostics_.peak_contexts_used.compare_exchange_weak(peak, current, std::memory_order_relaxed)) {
                break;
            }
        }
#else
        ++diagnostics_.context_allocations;
        ++diagnostics_.current_contexts_used;
        if (diagnostics_.current_contexts_used > diagnostics_.peak_contexts_used) {
            diagnostics_.peak_contexts_used = diagnostics_.current_contexts_used;
        }
#endif
    }

    return index;
}

void EventRouter::release_context(ContextIndex index) noexcept {
    if (!impl_) {
        return;
    }

    impl_->context_pool.release(index);

#ifdef ER_ENABLE_LOCKFREE_STATS
    diagnostics_.context_deallocations.fetch_add(1, std::memory_order_relaxed);
    diagnostics_.current_contexts_used.fetch_sub(1, std::memory_order_relaxed);
#else
    ++diagnostics_.context_deallocations;
    --diagnostics_.current_contexts_used;
#endif
}

void* EventRouter::get_context(ContextIndex index) noexcept {
    if (!impl_) {
        return nullptr;
    }

    return impl_->context_pool.get_context(index);
}

Result EventRouter::publish_from_isr(EventId event_id, ContextIndex context_index, Priority priority) noexcept {
    if (!impl_) {
        return Result::InvalidState;
    }

#ifdef ER_ENABLE_PARAMETER_VALIDATION
    if (event_id == INVALID_EVENT_ID) {
        return Result::InvalidParameter;
    }
#endif

    EventRecord event;
    event.sequence = impl_->next_sequence.fetch_add(1, std::memory_order_relaxed);
    event.event_id = event_id;
    event.context_index = context_index;
    event.priority = priority;

    if (config_.enable_timestamps) {
        event.timestamp = get_current_timestamp();
    }

    // Choose appropriate queue based on priority
    bool enqueued = false;

#ifdef ER_ENABLE_PRIORITY_PROCESSING
    if (priority >= Priority::High) {
        enqueued = impl_->high_priority_queue.try_enqueue(std::move(event));
    } else if (priority <= Priority::Low) {
        enqueued = impl_->low_priority_queue.try_enqueue(std::move(event));
    }
#endif

    if (!enqueued) {
        enqueued = impl_->main_queue.try_enqueue(std::move(event));
    }

    if (enqueued) {
#ifdef ER_ENABLE_LOCKFREE_STATS
        diagnostics_.events_published.fetch_add(1, std::memory_order_relaxed);
        uint32_t current_size = diagnostics_.current_queue_size.fetch_add(1, std::memory_order_relaxed) + 1;
        uint32_t peak = diagnostics_.peak_queue_size.load(std::memory_order_relaxed);
        while (current_size > peak) {
            if (diagnostics_.peak_queue_size.compare_exchange_weak(peak, current_size, std::memory_order_relaxed)) {
                break;
            }
        }
#else
        ++diagnostics_.events_published;
        ++diagnostics_.current_queue_size;
        if (diagnostics_.current_queue_size > diagnostics_.peak_queue_size) {
            diagnostics_.peak_queue_size = diagnostics_.current_queue_size;
        }
#endif
        return Result::Success;
    } else {
#ifdef ER_ENABLE_LOCKFREE_STATS
        diagnostics_.events_dropped.fetch_add(1, std::memory_order_relaxed);
        diagnostics_.queue_overflows.fetch_add(1, std::memory_order_relaxed);
#else
        ++diagnostics_.events_dropped;
        ++diagnostics_.queue_overflows;
#endif

        // Handle drop policy
        if (config_.drop_policy == DropPolicy::DropNewest) {
            // Release context if we're dropping the event
            if (context_index != INVALID_CONTEXT_INDEX) {
                release_context(context_index);
            }
            return Result::QueueFull;
        } else if (config_.drop_policy == DropPolicy::DropOldest) {
            // Try to drop oldest event and retry
            EventRecord dropped_event;
            if (impl_->main_queue.try_dequeue(dropped_event)) {
                if (dropped_event.context_index != INVALID_CONTEXT_INDEX) {
                    release_context(dropped_event.context_index);
                }
                // Retry enqueueing
                if (impl_->main_queue.try_enqueue(std::move(event))) {
                    return Result::Success;
                }
            }

            // Still couldn't enqueue, release context
            if (context_index != INVALID_CONTEXT_INDEX) {
                release_context(context_index);
            }
            return Result::QueueFull;
        }

        return Result::QueueFull;
    }
}

SubscriptionToken EventRouter::subscribe(EventId event_id, HandlerFunction handler, Priority priority) noexcept {
    if (!impl_) {
        return SubscriptionToken{};
    }

#ifdef ER_ENABLE_PARAMETER_VALIDATION
    if (event_id == INVALID_EVENT_ID || !handler.valid()) {
        return SubscriptionToken{};
    }
#endif

    SubscriberId subscriber_id = impl_->next_subscriber_id.fetch_add(1, std::memory_order_relaxed);
    uint64_t registration_order = impl_->next_registration_order.fetch_add(1, std::memory_order_relaxed);

    impl_->lock_subscribers();

#ifndef ER_DISABLE_HEAP_ALLOCATION
    Result result = impl_->subscribers[event_id].add_subscriber(subscriber_id, std::move(handler), priority, registration_order);
#else
    SubscriberList<>* subscriber_list = impl_->subscribers.find_or_create(event_id);
    Result result = Result::OutOfMemory;
    if (subscriber_list) {
        result = subscriber_list->add_subscriber(subscriber_id, std::move(handler), priority, registration_order);
    }
#endif

    impl_->unlock_subscribers();

    if (result == Result::Success) {
        return SubscriptionToken{subscriber_id, event_id};
    } else {
        return SubscriptionToken{};
    }
}

Result EventRouter::unsubscribe(const SubscriptionToken& token) noexcept {
    if (!impl_ || !token.is_valid()) {
        return Result::InvalidParameter;
    }

    impl_->lock_subscribers();

    Result result = Result::NotFound;

#ifndef ER_DISABLE_HEAP_ALLOCATION
    auto it = impl_->subscribers.find(token.event_id);
    if (it != impl_->subscribers.end()) {
        result = it->second.remove_subscriber(token.subscriber_id);
    }
#else
    SubscriberList<>* subscriber_list = impl_->subscribers.find(token.event_id);
    if (subscriber_list) {
        result = subscriber_list->remove_subscriber(token.subscriber_id);
    }
#endif

    impl_->unlock_subscribers();

    return result;
}

size_t EventRouter::get_subscriber_count(EventId event_id) const noexcept {
    if (!impl_) {
        return 0;
    }

    impl_->lock_subscribers();

    size_t count = 0;

#ifndef ER_DISABLE_HEAP_ALLOCATION
    auto it = impl_->subscribers.find(event_id);
    if (it != impl_->subscribers.end()) {
        count = it->second.get_count();
    }
#else
    SubscriberList<>* subscriber_list = impl_->subscribers.find(event_id);
    if (subscriber_list) {
        count = subscriber_list->get_count();
    }
#endif

    impl_->unlock_subscribers();

    return count;
}

bool EventRouter::process_one() noexcept {
    if (!impl_) {
        return false;
    }

    EventRecord event;
    bool found_event = false;

    // Try priority queues first
#ifdef ER_ENABLE_PRIORITY_PROCESSING
    if (impl_->high_priority_queue.try_dequeue(event)) {
        found_event = true;
    } else if (impl_->low_priority_queue.try_dequeue(event)) {
        found_event = true;
    }
#endif

    // Try main queue
    if (!found_event && impl_->main_queue.try_dequeue(event)) {
        found_event = true;
    }

    if (!found_event) {
        return false;
    }

    // Update queue statistics
#ifdef ER_ENABLE_LOCKFREE_STATS
    diagnostics_.current_queue_size.fetch_sub(1, std::memory_order_relaxed);
#else
    --diagnostics_.current_queue_size;
#endif

    return process_event_internal(event);
}

bool EventRouter::process_event_internal(const EventRecord& event) noexcept {
#ifdef ER_ENABLE_HIGH_RES_TIMING
    uint32_t start_time = get_current_timestamp();
#endif

    impl_->lock_subscribers();

    // Get subscriber list (make a copy to avoid holding lock during processing)
    const SubscriberList<>* subscriber_list = nullptr;

#ifndef ER_DISABLE_HEAP_ALLOCATION
    auto it = impl_->subscribers.find(event.event_id);
    if (it != impl_->subscribers.end()) {
        subscriber_list = &it->second;
    }
#else
    subscriber_list = impl_->subscribers.find(event.event_id);
#endif

    if (!subscriber_list || subscriber_list->get_count() == 0) {
        impl_->unlock_subscribers();

        // No subscribers, release context if present
        if (event.context_index != INVALID_CONTEXT_INDEX) {
            release_context(event.context_index);
        }

#ifdef ER_ENABLE_LOCKFREE_STATS
        diagnostics_.events_processed.fetch_add(1, std::memory_order_relaxed);
#else
        ++diagnostics_.events_processed;
#endif

        return true;
    }

    // Process all subscribers
    void* context = nullptr;
    if (event.context_index != INVALID_CONTEXT_INDEX) {
        context = get_context(event.context_index);
    }

    bool context_consumed = false;

    for (const SubscriberEntry& subscriber : *subscriber_list) {
        if (!subscriber.handler.valid()) {
            continue;
        }

        try {
            HandlerResult result = subscriber.handler(event.event_id, context);

            if (result == HandlerResult::Consumed) {
                context_consumed = true;
                // Don't call other handlers if context was consumed
                break;
            } else if (result == HandlerResult::Error) {
#ifdef ER_ENABLE_LOCKFREE_STATS
                diagnostics_.handler_exceptions.fetch_add(1, std::memory_order_relaxed);
#else
                ++diagnostics_.handler_exceptions;
#endif
            }
        } catch (...) {
#ifdef ER_ENABLE_EXCEPTION_HANDLING
#ifdef ER_ENABLE_LOCKFREE_STATS
            diagnostics_.handler_exceptions.fetch_add(1, std::memory_order_relaxed);
#else
            ++diagnostics_.handler_exceptions;
#endif
#else
            // Re-throw if exception handling is disabled
            impl_->unlock_subscribers();
            throw;
#endif
        }
    }

    impl_->unlock_subscribers();

    // Release context if not consumed by any handler
    if (event.context_index != INVALID_CONTEXT_INDEX && !context_consumed) {
        release_context(event.context_index);
    }

#ifdef ER_ENABLE_LOCKFREE_STATS
    diagnostics_.events_processed.fetch_add(1, std::memory_order_relaxed);
#else
    ++diagnostics_.events_processed;
#endif

#ifdef ER_ENABLE_HIGH_RES_TIMING
    uint32_t end_time = get_current_timestamp();
    uint32_t processing_time = end_time - start_time;

    diagnostics_.total_processing_time_us.fetch_add(processing_time, std::memory_order_relaxed);

    uint64_t current_max = diagnostics_.max_processing_time_us.load(std::memory_order_relaxed);
    while (processing_time > current_max) {
        if (diagnostics_.max_processing_time_us.compare_exchange_weak(current_max, processing_time, std::memory_order_relaxed)) {
            break;
        }
    }
#endif

    return true;
}

size_t EventRouter::process_batch(size_t max_count) noexcept {
    if (max_count == 0) {
        max_count = ER_MAX_BATCH_PROCESS_SIZE;
    }

    size_t processed = 0;
    while (processed < max_count && process_one()) {
        ++processed;
    }

    return processed;
}

size_t EventRouter::process_all() noexcept {
    size_t processed = 0;
    while (process_one()) {
        ++processed;

        // Prevent excessive processing that could affect real-time performance
        if (processed >= ER_MAX_BATCH_PROCESS_SIZE) {
            break;
        }
    }

    return processed;
}

bool EventRouter::has_pending_events() const noexcept {
    if (!impl_) {
        return false;
    }

    if (!impl_->main_queue.empty()) {
        return true;
    }

#ifdef ER_ENABLE_PRIORITY_PROCESSING
    if (!impl_->high_priority_queue.empty()) {
        return true;
    }
    if (!impl_->low_priority_queue.empty()) {
        return true;
    }
#endif

    return false;
}

void EventRouter::get_memory_usage(size_t& total_bytes, size_t& context_bytes, size_t& queue_bytes) const noexcept {
    context_bytes = config_.context_pool_size * align_size(config_.context_slot_size, ER_MEMORY_ALIGNMENT);
    context_bytes += config_.context_pool_size * sizeof(int32_t); // Index array

    queue_bytes = sizeof(EventRecord) * config_.incoming_queue_capacity;
#ifdef ER_ENABLE_PRIORITY_PROCESSING
    queue_bytes += sizeof(EventRecord) * config_.priority_queue_size * 2; // High and low priority queues
#endif

    total_bytes = context_bytes + queue_bytes;
}

SequenceNumber EventRouter::get_next_sequence() noexcept {
    return impl_ ? impl_->next_sequence.fetch_add(1, std::memory_order_relaxed) : 0;
}

uint32_t EventRouter::get_timestamp() const noexcept {
    return config_.enable_timestamps ? get_current_timestamp() : 0;
}

#ifdef ER_ENABLE_PARAMETER_VALIDATION
bool EventRouter::validate_event_id(EventId event_id) const noexcept {
    return event_id != INVALID_EVENT_ID;
}

bool EventRouter::validate_context_index(ContextIndex index) const noexcept {
    return index == INVALID_CONTEXT_INDEX ||
           (index >= 0 && static_cast<size_t>(index) < config_.context_pool_size);
}
#endif

// =============================================================================
// C API IMPLEMENTATION
// =============================================================================

} // namespace event_router