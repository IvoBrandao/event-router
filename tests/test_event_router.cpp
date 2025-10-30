/**
 * @file test_event_router.cpp
 * @brief Comprehensive unit tests for the EventRouter library
 *
 * This test suite covers:
 * - Basic functionality tests
 * - Edge cases and error conditions
 * - Performance and stress tests
 * - Thread safety validation
 * - Memory management tests
 * - ISR safety verification
 */

#include "EventRouterNew.h"
#include <gtest/gtest.h>
#include <thread>
#include <atomic>
#include <chrono>
#include <vector>
#include <random>

using namespace event_router;

// Test fixture for EventRouter tests
class EventRouterTest : public ::testing::Test {
protected:
    void SetUp() override {
        config_ = EventRouter::Config{};
        config_.context_pool_size = 32;
        config_.context_slot_size = 64;
        config_.incoming_queue_capacity = 64;

        router_ = std::make_unique<EventRouter>(config_);

        // Calculate and allocate storage
        size_t total_memory, context_memory, queue_memory;
        router_->get_memory_usage(total_memory, context_memory, queue_memory);
        storage_.resize(total_memory);

        Result result = router_->initialize(storage_.data(), storage_.size());
        ASSERT_EQ(result, Result::Success);
    }

    void TearDown() override {
        router_.reset();
        storage_.clear();
    }

    EventRouter::Config config_;
    std::unique_ptr<EventRouter> router_;
    std::vector<uint8_t> storage_;
};

// Test context structures
struct TestContext {
    uint32_t id;
    float value;
    char name[16];

    TestContext(uint32_t i = 0, float v = 0.0f, const char* n = "test")
        : id(i), value(v) {
        strncpy(name, n, sizeof(name) - 1);
        name[sizeof(name) - 1] = '\0';
    }

    bool operator==(const TestContext& other) const {
        return id == other.id && value == other.value &&
               strcmp(name, other.name) == 0;
    }
};

// =============================================================================
// BASIC FUNCTIONALITY TESTS
// =============================================================================

TEST_F(EventRouterTest, InitializationAndDestruction) {
    EXPECT_TRUE(router_->is_initialized());

    // Test diagnostics are initialized
    const auto& diag = router_->get_diagnostics();
    EXPECT_EQ(diag.events_published, 0);
    EXPECT_EQ(diag.events_processed, 0);
    EXPECT_EQ(diag.events_dropped, 0);
}

TEST_F(EventRouterTest, ContextAllocationAndRelease) {
    // Test basic allocation
    ContextIndex ctx1 = router_->allocate_context();
    EXPECT_NE(ctx1, INVALID_CONTEXT_INDEX);

    ContextIndex ctx2 = router_->allocate_context();
    EXPECT_NE(ctx2, INVALID_CONTEXT_INDEX);
    EXPECT_NE(ctx1, ctx2);

    // Test context access
    void* ptr1 = router_->get_context(ctx1);
    void* ptr2 = router_->get_context(ctx2);
    EXPECT_NE(ptr1, nullptr);
    EXPECT_NE(ptr2, nullptr);
    EXPECT_NE(ptr1, ptr2);

    // Test typed access
    TestContext* typed_ptr = router_->get_context_as<TestContext>(ctx1);
    EXPECT_EQ(typed_ptr, static_cast<TestContext*>(ptr1));

    // Release contexts
    router_->release_context(ctx1);
    router_->release_context(ctx2);

    // Verify diagnostics
    const auto& diag = router_->get_diagnostics();
    EXPECT_EQ(diag.context_allocations, 2);
    EXPECT_EQ(diag.context_deallocations, 2);
    EXPECT_EQ(diag.current_contexts_used, 0);
}

TEST_F(EventRouterTest, ContextPoolExhaustion) {
    std::vector<ContextIndex> contexts;

    // Allocate all available contexts
    for (size_t i = 0; i < config_.context_pool_size; ++i) {
        ContextIndex ctx = router_->allocate_context();
        EXPECT_NE(ctx, INVALID_CONTEXT_INDEX);
        contexts.push_back(ctx);
    }

    // Next allocation should fail
    ContextIndex ctx = router_->allocate_context();
    EXPECT_EQ(ctx, INVALID_CONTEXT_INDEX);

    // Release one and try again
    router_->release_context(contexts[0]);
    contexts[0] = router_->allocate_context();
    EXPECT_NE(contexts[0], INVALID_CONTEXT_INDEX);

    // Release all
    for (ContextIndex idx : contexts) {
        router_->release_context(idx);
    }
}

TEST_F(EventRouterTest, BasicEventPublishingAndProcessing) {
    std::atomic<int> event_count{0};

    // Subscribe to test event
    auto handler = [&event_count](EventId event_id, void* context) -> HandlerResult {
        EXPECT_EQ(event_id, 123);
        event_count++;
        return HandlerResult::NotConsumed;
    };

    auto token = router_->subscribe(123, FixedFunction<>(handler));
    EXPECT_TRUE(token.is_valid());

    // Publish event without context
    Result result = router_->publish_from_isr(123);
    EXPECT_EQ(result, Result::Success);

    // Process event
    bool processed = router_->process_one();
    EXPECT_TRUE(processed);
    EXPECT_EQ(event_count.load(), 1);

    // Unsubscribe
    result = router_->unsubscribe(token);
    EXPECT_EQ(result, Result::Success);
}

TEST_F(EventRouterTest, EventPublishingWithContext) {
    std::atomic<int> event_count{0};
    TestContext received_context;

    // Subscribe with context handling
    auto handler = [&](EventId event_id, void* context) -> HandlerResult {
        EXPECT_EQ(event_id, 456);
        if (context) {
            received_context = *static_cast<TestContext*>(context);
        }
        event_count++;
        return HandlerResult::NotConsumed;
    };

    auto token = router_->subscribe(456, FixedFunction<>(handler));

    // Create test context
    TestContext test_data(42, 3.14f, "hello");
    Result result = router_->publish_event(456, test_data);
    EXPECT_EQ(result, Result::Success);

    // Process event
    bool processed = router_->process_one();
    EXPECT_TRUE(processed);
    EXPECT_EQ(event_count.load(), 1);
    EXPECT_EQ(received_context, test_data);

    router_->unsubscribe(token);
}

TEST_F(EventRouterTest, MultipleSubscribersForSameEvent) {
    std::atomic<int> handler1_count{0};
    std::atomic<int> handler2_count{0};
    std::atomic<int> handler3_count{0};

    // Create multiple handlers for same event
    auto handler1 = [&handler1_count](EventId, void*) -> HandlerResult {
        handler1_count++;
        return HandlerResult::NotConsumed;
    };

    auto handler2 = [&handler2_count](EventId, void*) -> HandlerResult {
        handler2_count++;
        return HandlerResult::NotConsumed;
    };

    auto handler3 = [&handler3_count](EventId, void*) -> HandlerResult {
        handler3_count++;
        return HandlerResult::NotConsumed;
    };

    auto token1 = router_->subscribe(100, FixedFunction<>(handler1), Priority::Low);
    auto token2 = router_->subscribe(100, FixedFunction<>(handler2), Priority::High);
    auto token3 = router_->subscribe(100, FixedFunction<>(handler3), Priority::Normal);

    EXPECT_EQ(router_->get_subscriber_count(100), 3);

    // Publish single event
    Result result = router_->publish_from_isr(100);
    EXPECT_EQ(result, Result::Success);

    // Process event - all handlers should be called
    bool processed = router_->process_one();
    EXPECT_TRUE(processed);

    EXPECT_EQ(handler1_count.load(), 1);
    EXPECT_EQ(handler2_count.load(), 1);
    EXPECT_EQ(handler3_count.load(), 1);

    // Cleanup
    router_->unsubscribe(token1);
    router_->unsubscribe(token2);
    router_->unsubscribe(token3);

    EXPECT_EQ(router_->get_subscriber_count(100), 0);
}

// =============================================================================
// PRIORITY TESTS
// =============================================================================

TEST_F(EventRouterTest, EventPriorityOrdering) {
    std::vector<Priority> execution_order;

    auto create_handler = [&execution_order](Priority p) {
        return [&execution_order, p](EventId, void*) -> HandlerResult {
            execution_order.push_back(p);
            return HandlerResult::NotConsumed;
        };
    };

    // Subscribe with different priorities
    auto token_low = router_->subscribe(200, FixedFunction<>(create_handler(Priority::Low)), Priority::Low);
    auto token_high = router_->subscribe(200, FixedFunction<>(create_handler(Priority::High)), Priority::High);
    auto token_normal = router_->subscribe(200, FixedFunction<>(create_handler(Priority::Normal)), Priority::Normal);
    auto token_critical = router_->subscribe(200, FixedFunction<>(create_handler(Priority::Critical)), Priority::Critical);

    // Publish event
    router_->publish_from_isr(200);
    router_->process_one();

    // Verify execution order (highest priority first)
    ASSERT_EQ(execution_order.size(), 4);
    EXPECT_EQ(execution_order[0], Priority::Critical);
    EXPECT_EQ(execution_order[1], Priority::High);
    EXPECT_EQ(execution_order[2], Priority::Normal);
    EXPECT_EQ(execution_order[3], Priority::Low);

    // Cleanup
    router_->unsubscribe(token_low);
    router_->unsubscribe(token_high);
    router_->unsubscribe(token_normal);
    router_->unsubscribe(token_critical);
}

// =============================================================================
// ERROR HANDLING TESTS
// =============================================================================

TEST_F(EventRouterTest, InvalidParameterHandling) {
    // Test invalid event ID
    Result result = router_->publish_from_isr(INVALID_EVENT_ID);
    EXPECT_EQ(result, Result::InvalidParameter);

    // Test invalid context index
    void* ptr = router_->get_context(-999);
    EXPECT_EQ(ptr, nullptr);

    // Test invalid subscription
    auto invalid_handler = FixedFunction<>();  // Empty handler
    auto token = router_->subscribe(123, std::move(invalid_handler));
    EXPECT_FALSE(token.is_valid());

    // Test unsubscribing invalid token
    SubscriptionToken invalid_token;
    result = router_->unsubscribe(invalid_token);
    EXPECT_EQ(result, Result::InvalidParameter);
}

TEST_F(EventRouterTest, QueueOverflowHandling) {
    // Fill up the queue beyond capacity
    for (size_t i = 0; i < config_.incoming_queue_capacity + 10; ++i) {
        Result result = router_->publish_from_isr(999);
        if (i < config_.incoming_queue_capacity) {
            EXPECT_EQ(result, Result::Success);
        } else {
            // Should fail after queue is full
            EXPECT_EQ(result, Result::QueueFull);
        }
    }

    // Verify diagnostics show dropped events
    const auto& diag = router_->get_diagnostics();
    EXPECT_GT(diag.events_dropped, 0);
    EXPECT_GT(diag.queue_overflows, 0);
}

TEST_F(EventRouterTest, ExceptionHandlingInHandlers) {
    std::atomic<int> exception_count{0};

    // Handler that throws exception
    auto throwing_handler = [&exception_count](EventId, void*) -> HandlerResult {
        exception_count++;
        throw std::runtime_error("Test exception");
        return HandlerResult::NotConsumed;
    };

    // Handler that should still run after exception
    std::atomic<int> normal_count{0};
    auto normal_handler = [&normal_count](EventId, void*) -> HandlerResult {
        normal_count++;
        return HandlerResult::NotConsumed;
    };

    auto token1 = router_->subscribe(300, FixedFunction<>(throwing_handler), Priority::High);
    auto token2 = router_->subscribe(300, FixedFunction<>(normal_handler), Priority::Low);

    // Publish event
    router_->publish_from_isr(300);

    // Process should not crash despite exception
    bool processed = router_->process_one();
    EXPECT_TRUE(processed);

    // Exception handler should have run
    EXPECT_EQ(exception_count.load(), 1);

    // Normal handler may or may not run depending on exception handling policy
    // But the system should remain stable

    // Verify exception was recorded in diagnostics
    const auto& diag = router_->get_diagnostics();
    EXPECT_GT(diag.handler_exceptions, 0);

    router_->unsubscribe(token1);
    router_->unsubscribe(token2);
}

// =============================================================================
// THREAD SAFETY TESTS
// =============================================================================

TEST_F(EventRouterTest, ConcurrentEventPublishing) {
    const int num_threads = 4;
    const int events_per_thread = 100;
    std::atomic<int> total_received{0};

    // Handler that counts events
    auto handler = [&total_received](EventId, void*) -> HandlerResult {
        total_received++;
        return HandlerResult::NotConsumed;
    };

    auto token = router_->subscribe(400, FixedFunction<>(handler));

    // Start multiple publisher threads
    std::vector<std::thread> publishers;
    for (int i = 0; i < num_threads; ++i) {
        publishers.emplace_back([this, events_per_thread]() {
            for (int j = 0; j < events_per_thread; ++j) {
                router_->publish_from_isr(400);
            }
        });
    }

    // Process events concurrently
    std::thread processor([this]() {
        for (int i = 0; i < 1000; ++i) {  // Process for a while
            router_->process_batch(10);
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
    });

    // Wait for publishers to complete
    for (auto& pub : publishers) {
        pub.join();
    }

    processor.join();

    // Process remaining events
    router_->process_all();

    // Verify all events were processed
    EXPECT_EQ(total_received.load(), num_threads * events_per_thread);

    router_->unsubscribe(token);
}

TEST_F(EventRouterTest, ConcurrentSubscriptionManagement) {
    const int num_threads = 8;
    const int ops_per_thread = 50;
    std::atomic<int> successful_subscriptions{0};
    std::atomic<int> successful_unsubscriptions{0};

    std::vector<std::thread> workers;

    // Create worker threads that subscribe and unsubscribe
    for (int i = 0; i < num_threads; ++i) {
        workers.emplace_back([this, i, ops_per_thread, &successful_subscriptions, &successful_unsubscriptions]() {
            std::vector<SubscriptionToken> tokens;

            for (int j = 0; j < ops_per_thread; ++j) {
                EventId event_id = 500 + (i * ops_per_thread + j) % 10;  // Use 10 different event IDs

                auto handler = [](EventId, void*) -> HandlerResult {
                    return HandlerResult::NotConsumed;
                };

                auto token = router_->subscribe(event_id, FixedFunction<>(handler));
                if (token.is_valid()) {
                    successful_subscriptions++;
                    tokens.push_back(token);
                }

                // Unsubscribe some tokens
                if (!tokens.empty() && j % 3 == 0) {
                    auto result = router_->unsubscribe(tokens.back());
                    if (result == Result::Success) {
                        successful_unsubscriptions++;
                    }
                    tokens.pop_back();
                }
            }

            // Cleanup remaining subscriptions
            for (const auto& token : tokens) {
                auto result = router_->unsubscribe(token);
                if (result == Result::Success) {
                    successful_unsubscriptions++;
                }
            }
        });
    }

    // Wait for all workers to complete
    for (auto& worker : workers) {
        worker.join();
    }

    std::cout << "Successful subscriptions: " << successful_subscriptions.load() << std::endl;
    std::cout << "Successful unsubscriptions: " << successful_unsubscriptions.load() << std::endl;

    // Verify system is still functional
    EXPECT_GT(successful_subscriptions.load(), 0);
    EXPECT_GT(successful_unsubscriptions.load(), 0);
}

// =============================================================================
// PERFORMANCE TESTS
// =============================================================================

TEST_F(EventRouterTest, HighThroughputTest) {
    const int num_events = 10000;
    std::atomic<int> processed_count{0};

    auto handler = [&processed_count](EventId, void*) -> HandlerResult {
        processed_count++;
        return HandlerResult::NotConsumed;
    };

    auto token = router_->subscribe(600, FixedFunction<>(handler));

    auto start_time = std::chrono::high_resolution_clock::now();

    // Publish many events
    for (int i = 0; i < num_events; ++i) {
        Result result = router_->publish_from_isr(600);
        if (result != Result::Success) {
            // If queue fills up, process some events and continue
            router_->process_batch(32);
            router_->publish_from_isr(600);
        }
    }

    // Process all events
    router_->process_all();

    auto end_time = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time);

    std::cout << "Processed " << processed_count.load() << " events in "
              << duration.count() << " μs" << std::endl;
    std::cout << "Throughput: " << (processed_count.load() * 1000000.0 / duration.count())
              << " events/sec" << std::endl;

    EXPECT_EQ(processed_count.load(), num_events);

    router_->unsubscribe(token);
}

TEST_F(EventRouterTest, LatencyMeasurement) {
    const int num_events = 1000;
    std::vector<std::chrono::high_resolution_clock::time_point> publish_times(num_events);
    std::vector<std::chrono::high_resolution_clock::time_point> process_times(num_events);
    std::atomic<int> event_index{0};

    auto handler = [&](EventId, void*) -> HandlerResult {
        int idx = event_index.fetch_add(1);
        if (idx < num_events) {
            process_times[idx] = std::chrono::high_resolution_clock::now();
        }
        return HandlerResult::NotConsumed;
    };

    auto token = router_->subscribe(700, FixedFunction<>(handler));

    // Publish events and record timestamps
    for (int i = 0; i < num_events; ++i) {
        publish_times[i] = std::chrono::high_resolution_clock::now();
        router_->publish_from_isr(700);

        // Process immediately to measure latency
        router_->process_one();
    }

    // Calculate latency statistics
    std::vector<double> latencies;
    for (int i = 0; i < num_events; ++i) {
        auto latency = std::chrono::duration_cast<std::chrono::nanoseconds>(
            process_times[i] - publish_times[i]).count();
        latencies.push_back(latency / 1000.0);  // Convert to microseconds
    }

    std::sort(latencies.begin(), latencies.end());

    double avg_latency = std::accumulate(latencies.begin(), latencies.end(), 0.0) / latencies.size();
    double median_latency = latencies[latencies.size() / 2];
    double p95_latency = latencies[static_cast<size_t>(latencies.size() * 0.95)];

    std::cout << "Latency statistics (μs):" << std::endl;
    std::cout << "  Average: " << avg_latency << std::endl;
    std::cout << "  Median: " << median_latency << std::endl;
    std::cout << "  95th percentile: " << p95_latency << std::endl;
    std::cout << "  Min: " << latencies.front() << std::endl;
    std::cout << "  Max: " << latencies.back() << std::endl;

    // Verify reasonable latency (should be under 100μs for most embedded systems)
    EXPECT_LT(p95_latency, 100.0);

    router_->unsubscribe(token);
}

// =============================================================================
// MEMORY MANAGEMENT TESTS
// =============================================================================

TEST_F(EventRouterTest, MemoryLeakDetection) {
    const int num_iterations = 1000;

    auto handler = [](EventId, void*) -> HandlerResult {
        return HandlerResult::NotConsumed;
    };

    // Record initial state
    const auto& initial_diag = router_->get_diagnostics();
    uint64_t initial_allocations = initial_diag.context_allocations;
    uint64_t initial_deallocations = initial_diag.context_deallocations;

    // Perform many allocate/publish/process cycles
    for (int i = 0; i < num_iterations; ++i) {
        auto token = router_->subscribe(800 + i % 10, FixedFunction<>(handler));

        TestContext test_data(i, i * 1.5f, "test");
        router_->publish_event(800 + i % 10, test_data);
        router_->process_one();

        router_->unsubscribe(token);
    }

    // Check final state
    const auto& final_diag = router_->get_diagnostics();
    uint64_t final_allocations = final_diag.context_allocations;
    uint64_t final_deallocations = final_diag.context_deallocations;

    // Verify no leaks
    EXPECT_EQ(final_allocations - initial_allocations,
              final_deallocations - initial_deallocations);
    EXPECT_EQ(final_diag.current_contexts_used, 0);

    std::cout << "Memory test: " << (final_allocations - initial_allocations)
              << " allocations matched by " << (final_deallocations - initial_deallocations)
              << " deallocations" << std::endl;
}

// =============================================================================
// CONFIGURATION TESTS
// =============================================================================

TEST_F(EventRouterTest, ConfigurationValidation) {
    EventRouter::Config valid_config;
    EXPECT_TRUE(valid_config.is_valid());

    EventRouter::Config invalid_config;
    invalid_config.context_pool_size = 0;
    EXPECT_FALSE(invalid_config.is_valid());

    invalid_config = EventRouter::Config{};
    invalid_config.context_slot_size = 0;
    EXPECT_FALSE(invalid_config.is_valid());

    invalid_config = EventRouter::Config{};
    invalid_config.incoming_queue_capacity = 0;
    EXPECT_FALSE(invalid_config.is_valid());
}

TEST_F(EventRouterTest, DropPolicyBehavior) {
    // Test with DropNewest policy
    router_.reset();
    config_.drop_policy = DropPolicy::DropNewest;
    config_.incoming_queue_capacity = 4;  // Small queue for testing
    router_ = std::make_unique<EventRouter>(config_);

    size_t total_memory, context_memory, queue_memory;
    router_->get_memory_usage(total_memory, context_memory, queue_memory);
    storage_.resize(total_memory);
    router_->initialize(storage_.data(), storage_.size());

    // Fill queue beyond capacity
    int successful_publishes = 0;
    for (int i = 0; i < 10; ++i) {
        Result result = router_->publish_from_isr(900);
        if (result == Result::Success) {
            successful_publishes++;
        }
    }

    // Should have published up to queue capacity
    EXPECT_LE(successful_publishes, static_cast<int>(config_.incoming_queue_capacity));

    const auto& diag = router_->get_diagnostics();
    EXPECT_GT(diag.events_dropped, 0);
}

// =============================================================================
// MAIN TEST RUNNER
// =============================================================================

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}