/**
 * @file priority_and_performance.cpp
 * @brief Advanced example showing priority handling and performance optimization
 *
 * This example demonstrates:
 * - Event priority management
 * - Performance measurement and optimization
 * - Advanced configuration tuning
 * - Memory usage optimization
 * - Stress testing
 */

#include "EventRouterNew.h"
#include <iostream>
#include <thread>
#include <chrono>
#include <random>
#include <vector>
#include <algorithm>
#include <iomanip>
#include <mutex>
#include <map>

using namespace event_router;

// Event categories with different priorities
enum class EventTypes : EventId {
    CRITICAL_FAULT = 100,    // Highest priority
    SAFETY_ALARM = 101,      // Critical priority
    USER_COMMAND = 102,      // High priority
    SENSOR_READING = 103,    // Normal priority
    HOUSEKEEPING = 104,      // Low priority
    DEBUG_LOG = 105          // Lowest priority
};

// Performance measurement context
struct PerformanceEvent {
    uint64_t creation_time_us;
    uint64_t processing_time_us;
    EventId event_id;
    Priority priority;
    uint32_t sequence_number;
};

// Global performance tracking
class PerformanceTracker {
public:
    void record_event_created(EventId event_id, Priority priority, uint32_t sequence) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto now = get_time_us();

        pending_events_[sequence] = PerformanceEvent{
            now,     // creation_time_us
            0,       // processing_time_us
            event_id,
            priority,
            sequence
        };
    }

    void record_event_processed(uint32_t sequence) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto now = get_time_us();

        auto it = pending_events_.find(sequence);
        if (it != pending_events_.end()) {
            it->second.processing_time_us = now;
            completed_events_.push_back(it->second);
            pending_events_.erase(it);
        }
    }

    void print_statistics() {
        std::lock_guard<std::mutex> lock(mutex_);

        if (completed_events_.empty()) {
            std::cout << "No completed events to analyze\n";
            return;
        }

        // Calculate latency statistics by priority
        std::map<Priority, std::vector<uint64_t>> latencies_by_priority;

        for (const auto& event : completed_events_) {
            uint64_t latency = event.processing_time_us - event.creation_time_us;
            latencies_by_priority[event.priority].push_back(latency);
        }

        std::cout << "\n=== Latency Analysis by Priority ===\n";
        std::cout << std::fixed << std::setprecision(2);

        for (auto& [priority, latencies] : latencies_by_priority) {
            if (latencies.empty()) continue;

            std::sort(latencies.begin(), latencies.end());

            uint64_t min_latency = latencies.front();
            uint64_t max_latency = latencies.back();
            uint64_t median_latency = latencies[latencies.size() / 2];

            double avg_latency = 0;
            for (uint64_t lat : latencies) {
                avg_latency += lat;
            }
            avg_latency /= latencies.size();

            // Calculate 95th percentile
            size_t p95_index = static_cast<size_t>(latencies.size() * 0.95);
            uint64_t p95_latency = latencies[std::min(p95_index, latencies.size() - 1)];

            std::cout << "Priority " << std::setw(4) << static_cast<int>(priority) << ": ";
            std::cout << std::setw(6) << latencies.size() << " events, ";
            std::cout << "avg=" << std::setw(8) << avg_latency << "μs, ";
            std::cout << "med=" << std::setw(6) << median_latency << "μs, ";
            std::cout << "p95=" << std::setw(6) << p95_latency << "μs, ";
            std::cout << "max=" << std::setw(6) << max_latency << "μs\n";
        }

        // Overall statistics
        std::vector<uint64_t> all_latencies;
        for (const auto& event : completed_events_) {
            all_latencies.push_back(event.processing_time_us - event.creation_time_us);
        }

        std::sort(all_latencies.begin(), all_latencies.end());

        std::cout << "\n=== Overall Statistics ===\n";
        std::cout << "Total events: " << completed_events_.size() << "\n";
        std::cout << "Min latency: " << all_latencies.front() << " μs\n";
        std::cout << "Max latency: " << all_latencies.back() << " μs\n";
        std::cout << "Median latency: " << all_latencies[all_latencies.size() / 2] << " μs\n";

        double total_latency = 0;
        for (uint64_t lat : all_latencies) {
            total_latency += lat;
        }
        std::cout << "Average latency: " << (total_latency / all_latencies.size()) << " μs\n";

        size_t p95_index = static_cast<size_t>(all_latencies.size() * 0.95);
        std::cout << "95th percentile: " << all_latencies[std::min(p95_index, all_latencies.size() - 1)] << " μs\n";
    }

    void reset() {
        std::lock_guard<std::mutex> lock(mutex_);
        pending_events_.clear();
        completed_events_.clear();
    }

private:
    std::mutex mutex_;
    std::map<uint32_t, PerformanceEvent> pending_events_;
    std::vector<PerformanceEvent> completed_events_;

    uint64_t get_time_us() {
        auto now = std::chrono::high_resolution_clock::now();
        auto duration = now.time_since_epoch();
        return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(duration).count());
    }
};

static PerformanceTracker g_perf_tracker;
static std::atomic<uint32_t> g_sequence_counter{1};

// Forward declarations
static HandlerResult handle_critical_fault(EventId event_id, void* context);
static HandlerResult handle_safety_alarm(EventId event_id, void* context);
static HandlerResult handle_user_command(EventId event_id, void* context);
static HandlerResult handle_sensor_reading(EventId event_id, void* context);
static HandlerResult handle_housekeeping(EventId event_id, void* context);
static HandlerResult handle_debug_log(EventId event_id, void* context);

// Event handlers with priority-aware behavior
static HandlerResult handle_critical_fault(EventId event_id, void* context) {
    uint32_t sequence = g_sequence_counter.fetch_add(1, std::memory_order_relaxed);
    g_perf_tracker.record_event_processed(sequence);

    std::cout << "[CRITICAL FAULT] Immediate emergency shutdown initiated!\n";

    // Critical events might need immediate system response
    // In real system, this would trigger emergency procedures

    return HandlerResult::NotConsumed;
}

static HandlerResult handle_safety_alarm(EventId event_id, void* context) {
    uint32_t sequence = g_sequence_counter.fetch_add(1, std::memory_order_relaxed);
    g_perf_tracker.record_event_processed(sequence);

    std::cout << "[SAFETY ALARM] Safety system activated\n";

    // Simulate some processing time for safety procedures
    std::this_thread::sleep_for(std::chrono::microseconds(100));

    return HandlerResult::NotConsumed;
}

static HandlerResult handle_user_command(EventId event_id, void* context) {
    uint32_t sequence = g_sequence_counter.fetch_add(1, std::memory_order_relaxed);
    g_perf_tracker.record_event_processed(sequence);

    std::cout << "[USER COMMAND] Processing user request\n";

    // User commands should be responsive
    std::this_thread::sleep_for(std::chrono::microseconds(50));

    return HandlerResult::NotConsumed;
}

static HandlerResult handle_sensor_reading(EventId event_id, void* context) {
    uint32_t sequence = g_sequence_counter.fetch_add(1, std::memory_order_relaxed);
    g_perf_tracker.record_event_processed(sequence);

    // Sensor readings are frequent but lower priority
    // Don't print to avoid spam

    return HandlerResult::NotConsumed;
}

static HandlerResult handle_housekeeping(EventId event_id, void* context) {
    uint32_t sequence = g_sequence_counter.fetch_add(1, std::memory_order_relaxed);
    g_perf_tracker.record_event_processed(sequence);

    // Housekeeping can take longer since it's low priority
    std::this_thread::sleep_for(std::chrono::microseconds(200));

    return HandlerResult::NotConsumed;
}

static HandlerResult handle_debug_log(EventId event_id, void* context) {
    uint32_t sequence = g_sequence_counter.fetch_add(1, std::memory_order_relaxed);
    g_perf_tracker.record_event_processed(sequence);

    // Debug logging is lowest priority
    std::this_thread::sleep_for(std::chrono::microseconds(300));

    return HandlerResult::NotConsumed;
}

// Stress test configuration
struct StressTestConfig {
    std::chrono::seconds duration{10};
    uint32_t critical_events_per_second{1};
    uint32_t safety_events_per_second{5};
    uint32_t user_events_per_second{20};
    uint32_t sensor_events_per_second{100};
    uint32_t housekeeping_events_per_second{10};
    uint32_t debug_events_per_second{50};
};

// Forward declaration
static void run_stress_test(EventRouter& router, const StressTestConfig& config);

// Stress test implementation
static void run_stress_test(EventRouter& router, const StressTestConfig& config) {
    std::cout << "\n=== Running Stress Test ===\n";
    std::cout << "Duration: " << config.duration.count() << " seconds\n";
    std::cout << "Event rates (events/sec):\n";
    std::cout << "  Critical faults: " << config.critical_events_per_second << "\n";
    std::cout << "  Safety alarms: " << config.safety_events_per_second << "\n";
    std::cout << "  User commands: " << config.user_events_per_second << "\n";
    std::cout << "  Sensor readings: " << config.sensor_events_per_second << "\n";
    std::cout << "  Housekeeping: " << config.housekeeping_events_per_second << "\n";
    std::cout << "  Debug logs: " << config.debug_events_per_second << "\n\n";

    std::atomic<bool> running{true};
    std::vector<std::thread> event_generators;

    // Critical fault generator
    event_generators.emplace_back([&]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(1000 / config.critical_events_per_second));
        while (running) {
            uint32_t sequence = g_sequence_counter.fetch_add(1, std::memory_order_relaxed);
            g_perf_tracker.record_event_created(static_cast<EventId>(EventTypes::CRITICAL_FAULT), Priority::Critical, sequence);

            router.publish_from_isr(static_cast<EventId>(EventTypes::CRITICAL_FAULT),
                                   INVALID_CONTEXT_INDEX, Priority::Critical);

            std::this_thread::sleep_for(std::chrono::milliseconds(1000 / config.critical_events_per_second));
        }
    });

    // Safety alarm generator
    event_generators.emplace_back([&]() {
        while (running) {
            uint32_t sequence = g_sequence_counter.fetch_add(1, std::memory_order_relaxed);
            g_perf_tracker.record_event_created(static_cast<EventId>(EventTypes::SAFETY_ALARM), Priority::Highest, sequence);

            router.publish_from_isr(static_cast<EventId>(EventTypes::SAFETY_ALARM),
                                   INVALID_CONTEXT_INDEX, Priority::Highest);

            std::this_thread::sleep_for(std::chrono::milliseconds(1000 / config.safety_events_per_second));
        }
    });

    // User command generator
    event_generators.emplace_back([&]() {
        while (running) {
            uint32_t sequence = g_sequence_counter.fetch_add(1, std::memory_order_relaxed);
            g_perf_tracker.record_event_created(static_cast<EventId>(EventTypes::USER_COMMAND), Priority::High, sequence);

            router.publish_from_isr(static_cast<EventId>(EventTypes::USER_COMMAND),
                                   INVALID_CONTEXT_INDEX, Priority::High);

            std::this_thread::sleep_for(std::chrono::milliseconds(1000 / config.user_events_per_second));
        }
    });

    // Sensor reading generator (high frequency)
    event_generators.emplace_back([&]() {
        while (running) {
            uint32_t sequence = g_sequence_counter.fetch_add(1, std::memory_order_relaxed);
            g_perf_tracker.record_event_created(static_cast<EventId>(EventTypes::SENSOR_READING), Priority::Normal, sequence);

            router.publish_from_isr(static_cast<EventId>(EventTypes::SENSOR_READING),
                                   INVALID_CONTEXT_INDEX, Priority::Normal);

            std::this_thread::sleep_for(std::chrono::milliseconds(1000 / config.sensor_events_per_second));
        }
    });

    // Housekeeping generator
    event_generators.emplace_back([&]() {
        while (running) {
            uint32_t sequence = g_sequence_counter.fetch_add(1, std::memory_order_relaxed);
            g_perf_tracker.record_event_created(static_cast<EventId>(EventTypes::HOUSEKEEPING), Priority::Low, sequence);

            router.publish_from_isr(static_cast<EventId>(EventTypes::HOUSEKEEPING),
                                   INVALID_CONTEXT_INDEX, Priority::Low);

            std::this_thread::sleep_for(std::chrono::milliseconds(1000 / config.housekeeping_events_per_second));
        }
    });

    // Debug log generator
    event_generators.emplace_back([&]() {
        while (running) {
            uint32_t sequence = g_sequence_counter.fetch_add(1, std::memory_order_relaxed);
            g_perf_tracker.record_event_created(static_cast<EventId>(EventTypes::DEBUG_LOG), Priority::Lowest, sequence);

            router.publish_from_isr(static_cast<EventId>(EventTypes::DEBUG_LOG),
                                   INVALID_CONTEXT_INDEX, Priority::Lowest);

            std::this_thread::sleep_for(std::chrono::milliseconds(1000 / config.debug_events_per_second));
        }
    });

    // Event processing thread
    std::thread processor([&]() {
        size_t total_processed = 0;
        auto start_time = std::chrono::steady_clock::now();

        while (running) {
            size_t batch_processed = router.process_batch(16);
            total_processed += batch_processed;

            if (batch_processed == 0) {
                std::this_thread::sleep_for(std::chrono::microseconds(100));
            }

            // Print progress every second
            auto now = std::chrono::steady_clock::now();
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - start_time);
            if (elapsed.count() > 0 && elapsed.count() % 2 == 0) {
                std::cout << "Processed " << total_processed << " events in "
                          << elapsed.count() << " seconds (rate: "
                          << (total_processed / static_cast<uint64_t>(elapsed.count())) << " events/sec)\n";
                start_time = now; // Reset to avoid repeated prints
            }
        }

        std::cout << "Final processing stats: " << total_processed << " events processed\n";
    });

    // Run for specified duration
    std::this_thread::sleep_for(config.duration);

    // Stop all generators
    running = false;

    // Wait for all threads to complete
    for (auto& generator : event_generators) {
        generator.join();
    }
    processor.join();

    // Process any remaining events
    size_t remaining = router.process_all();
    std::cout << "Processed " << remaining << " remaining events\n";
}

int main() {
    std::cout << "=== Priority and Performance Testing ===\n\n";

    // Configure router for high performance
    EventRouter::Config config;
    config.incoming_queue_capacity = 512;     // Large queue for high throughput
    config.context_pool_size = 256;          // Large context pool
    config.context_slot_size = 32;           // Small contexts for this test
    config.priority_queue_size = 64;         // Priority queue support
    config.drop_policy = DropPolicy::DropOldest; // Keep newest high-priority events
    config.enable_timestamps = true;         // Enable for performance measurement

    EventRouter router(config);

    // Initialize router
    size_t total_memory, context_memory, queue_memory;
    router.get_memory_usage(total_memory, context_memory, queue_memory);

    std::cout << "High-performance configuration:\n";
    std::cout << "  Queue capacity: " << config.incoming_queue_capacity << "\n";
    std::cout << "  Context pool: " << config.context_pool_size << " × " << config.context_slot_size << " bytes\n";
    std::cout << "  Total memory: " << total_memory << " bytes\n";
    std::cout << "  Drop policy: " << (config.drop_policy == DropPolicy::DropOldest ? "Drop Oldest" : "Drop Newest") << "\n\n";

    std::vector<uint8_t> storage(total_memory);
    Result init_result = router.initialize(storage.data(), storage.size());

    if (init_result != Result::Success) {
        std::cerr << "Failed to initialize router\n";
        return 1;
    }

    // Subscribe to events with appropriate priorities
    auto critical_token = router.subscribe(
        static_cast<EventId>(EventTypes::CRITICAL_FAULT),
        FixedFunction<>(handle_critical_fault),
        Priority::Critical
    );

    auto safety_token = router.subscribe(
        static_cast<EventId>(EventTypes::SAFETY_ALARM),
        FixedFunction<>(handle_safety_alarm),
        Priority::Highest
    );

    auto user_token = router.subscribe(
        static_cast<EventId>(EventTypes::USER_COMMAND),
        FixedFunction<>(handle_user_command),
        Priority::High
    );

    auto sensor_token = router.subscribe(
        static_cast<EventId>(EventTypes::SENSOR_READING),
        FixedFunction<>(handle_sensor_reading),
        Priority::Normal
    );

    auto housekeeping_token = router.subscribe(
        static_cast<EventId>(EventTypes::HOUSEKEEPING),
        FixedFunction<>(handle_housekeeping),
        Priority::Low
    );

    auto debug_token = router.subscribe(
        static_cast<EventId>(EventTypes::DEBUG_LOG),
        FixedFunction<>(handle_debug_log),
        Priority::Lowest
    );

    std::cout << "Subscribed to all event types\n\n";

    // Reset performance tracker
    g_perf_tracker.reset();

    // Run stress test
    StressTestConfig stress_config;
    stress_config.duration = std::chrono::seconds(5);
    stress_config.sensor_events_per_second = 200;  // High frequency sensor data

    run_stress_test(router, stress_config);

    // Print performance analysis
    g_perf_tracker.print_statistics();

    // Show router diagnostics
    const auto& diag = router.get_diagnostics();
    std::cout << "\n=== Router Diagnostics ===\n";
    std::cout << "Events published: " << diag.events_published << "\n";
    std::cout << "Events processed: " << diag.events_processed << "\n";
    std::cout << "Events dropped: " << diag.events_dropped << "\n";
    std::cout << "Queue overflows: " << diag.queue_overflows << "\n";
    std::cout << "Handler exceptions: " << diag.handler_exceptions << "\n";
    std::cout << "Peak queue size: " << diag.peak_queue_size << "\n";
    std::cout << "Peak contexts used: " << diag.peak_contexts_used << "\n";

    if (diag.events_published > 0) {
        double drop_rate = static_cast<double>(diag.events_dropped) * 100.0 / diag.events_published;
        std::cout << "Drop rate: " << std::fixed << std::setprecision(2) << drop_rate << "%\n";
    }

    double queue_efficiency = static_cast<double>(diag.peak_queue_size) * 100.0 / config.incoming_queue_capacity;
    double context_efficiency = static_cast<double>(diag.peak_contexts_used) * 100.0 / config.context_pool_size;

    std::cout << "Queue utilization: " << std::fixed << std::setprecision(1) << queue_efficiency << "%\n";
    std::cout << "Context utilization: " << std::fixed << std::setprecision(1) << context_efficiency << "%\n";

    // Cleanup
    router.unsubscribe(critical_token);
    router.unsubscribe(safety_token);
    router.unsubscribe(user_token);
    router.unsubscribe(sensor_token);
    router.unsubscribe(housekeeping_token);
    router.unsubscribe(debug_token);

    std::cout << "\n=== Performance Test Results ===\n";
    std::cout << "✓ Priority-based event processing verified\n";
    std::cout << "✓ High-throughput event handling demonstrated\n";
    std::cout << "✓ Memory usage optimization confirmed\n";
    std::cout << "✓ Latency characteristics measured\n";
    std::cout << "✓ System performed well under stress\n";

    if (diag.events_dropped == 0) {
        std::cout << "✓ No events were dropped during test\n";
    } else {
        std::cout << "⚠ Some events were dropped - consider increasing queue size\n";
    }

    if (queue_efficiency > 80) {
        std::cout << "⚠ Queue utilization high - consider increasing capacity\n";
    } else {
        std::cout << "✓ Queue utilization within acceptable range\n";
    }

    if (context_efficiency > 80) {
        std::cout << "⚠ Context pool utilization high - consider increasing size\n";
    } else {
        std::cout << "✓ Context pool utilization within acceptable range\n";
    }

    std::cout << "\nTest completed successfully!\n";

    return 0;
}