/**
 * @file test_c_api.c
 * @brief Unit tests for the EventRouter C API
 *
 * This test suite validates:
 * - C API functionality
 * - Memory management in C context
 * - Error handling in C
 * - Integration with C-only codebases
 */

#include "EventRouterNew.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef ER_ENABLE_C_API

// Test framework macros
#define TEST_ASSERT(condition) \
    do { \
        if (!(condition)) { \
            printf("ASSERTION FAILED: %s at %s:%d\n", #condition, __FILE__, __LINE__); \
            test_failures++; \
            return; \
        } \
    } while(0)

#define TEST_ASSERT_EQ(actual, expected) \
    do { \
        if ((actual) != (expected)) { \
            printf("ASSERTION FAILED: %s (%d) != %s (%d) at %s:%d\n", \
                   #actual, (int)(actual), #expected, (int)(expected), __FILE__, __LINE__); \
            test_failures++; \
            return; \
        } \
    } while(0)

#define RUN_TEST(test_func) \
    do { \
        printf("Running %s... ", #test_func); \
        fflush(stdout); \
        int failures_before = test_failures; \
        test_func(); \
        if (test_failures == failures_before) { \
            printf("PASSED\n"); \
            tests_passed++; \
        } else { \
            printf("FAILED\n"); \
        } \
        tests_run++; \
    } while(0)

// Global test counters
static int tests_run = 0;
static int tests_passed = 0;
static int test_failures = 0;

// Test context structure
typedef struct {
    uint32_t id;
    float value;
    char name[16];
} test_context_t;

// Global test state
static int g_events_received = 0;
static EventId g_last_event_id = 0;
static test_context_t g_last_context = {0};

// Test handler implementations
HandlerResult test_handler_simple(EventId event_id, void* context, void* user_data) {
    g_events_received++;
    g_last_event_id = event_id;
    return HandlerResult_NotConsumed;
}

HandlerResult test_handler_with_context(EventId event_id, void* context, void* user_data) {
    g_events_received++;
    g_last_event_id = event_id;

    if (context) {
        memcpy(&g_last_context, context, sizeof(test_context_t));
    }

    return HandlerResult_NotConsumed;
}

HandlerResult test_handler_consumed(EventId event_id, void* context, void* user_data) {
    g_events_received++;
    g_last_event_id = event_id;
    return HandlerResult_Consumed;  // Indicate context consumption
}

HandlerResult test_handler_counting(EventId event_id, void* context, void* user_data) {
    int* counter = (int*)user_data;
    if (counter) {
        (*counter)++;
    }
    return HandlerResult_NotConsumed;
}

// Helper function to create router with test configuration
EventRouterHandle* create_test_router(void** storage_out, size_t* storage_size_out) {
    EventRouter_Config config;
    config.incoming_queue_capacity = 32;
    config.context_pool_size = 16;
    config.context_slot_size = 64;
    config.priority_queue_size = 8;
    config.drop_policy = DropPolicy_DropNewest;
    config.default_priority = Priority_Normal;
    config.enable_timestamps = false;

    EventRouterHandle* router = er_create(&config);
    if (!router) {
        return NULL;
    }

    // Calculate memory requirements
    size_t context_size = config.context_pool_size * config.context_slot_size;
    size_t index_size = config.context_pool_size * sizeof(int32_t);
    size_t total_size = context_size + index_size;

    void* storage = malloc(total_size);
    if (!storage) {
        er_destroy(router);
        return NULL;
    }

    Result result = er_initialize(router, storage, total_size);
    if (result != Result_Success) {
        free(storage);
        er_destroy(router);
        return NULL;
    }

    *storage_out = storage;
    *storage_size_out = total_size;
    return router;
}

// Reset test state
void reset_test_state(void) {
    g_events_received = 0;
    g_last_event_id = 0;
    memset(&g_last_context, 0, sizeof(g_last_context));
}

// =============================================================================
// BASIC FUNCTIONALITY TESTS
// =============================================================================

void test_router_creation_and_destruction(void) {
    void* storage;
    size_t storage_size;

    EventRouterHandle* router = create_test_router(&storage, &storage_size);
    TEST_ASSERT(router != NULL);

    // Cleanup
    er_destroy(router);
    free(storage);
}

void test_context_allocation_and_release(void) {
    void* storage;
    size_t storage_size;
    EventRouterHandle* router = create_test_router(&storage, &storage_size);
    TEST_ASSERT(router != NULL);

    // Test basic allocation
    ContextIndex ctx1 = er_allocate_context(router);
    TEST_ASSERT(ctx1 != INVALID_CONTEXT_INDEX);

    ContextIndex ctx2 = er_allocate_context(router);
    TEST_ASSERT(ctx2 != INVALID_CONTEXT_INDEX);
    TEST_ASSERT(ctx1 != ctx2);

    // Test context access
    void* ptr1 = er_get_context(router, ctx1);
    void* ptr2 = er_get_context(router, ctx2);
    TEST_ASSERT(ptr1 != NULL);
    TEST_ASSERT(ptr2 != NULL);
    TEST_ASSERT(ptr1 != ptr2);

    // Release contexts
    er_release_context(router, ctx1);
    er_release_context(router, ctx2);

    // Cleanup
    er_destroy(router);
    free(storage);
}

void test_basic_event_publishing_and_processing(void) {
    void* storage;
    size_t storage_size;
    EventRouterHandle* router = create_test_router(&storage, &storage_size);
    TEST_ASSERT(router != NULL);

    reset_test_state();

    // Subscribe to test event
    SubscriptionToken token = er_subscribe(router, 123, test_handler_simple, NULL, Priority_Normal);
    TEST_ASSERT(token.subscriber_id != 0);
    TEST_ASSERT(token.event_id == 123);

    // Publish event without context
    Result result = er_publish_from_isr(router, 123, INVALID_CONTEXT_INDEX, Priority_Normal);
    TEST_ASSERT_EQ(result, Result_Success);

    // Process event
    bool processed = er_process_one(router);
    TEST_ASSERT(processed);
    TEST_ASSERT_EQ(g_events_received, 1);
    TEST_ASSERT_EQ(g_last_event_id, 123);

    // Unsubscribe
    result = er_unsubscribe(router, token);
    TEST_ASSERT_EQ(result, Result_Success);

    // Cleanup
    er_destroy(router);
    free(storage);
}

void test_event_with_context(void) {
    void* storage;
    size_t storage_size;
    EventRouterHandle* router = create_test_router(&storage, &storage_size);
    TEST_ASSERT(router != NULL);

    reset_test_state();

    // Subscribe to test event
    SubscriptionToken token = er_subscribe(router, 456, test_handler_with_context, NULL, Priority_Normal);
    TEST_ASSERT(token.subscriber_id != 0);

    // Allocate and fill context
    ContextIndex ctx_index = er_allocate_context(router);
    TEST_ASSERT(ctx_index != INVALID_CONTEXT_INDEX);

    test_context_t* ctx_data = (test_context_t*)er_get_context(router, ctx_index);
    TEST_ASSERT(ctx_data != NULL);

    ctx_data->id = 42;
    ctx_data->value = 3.14f;
    strcpy(ctx_data->name, "test");

    // Publish event with context
    Result result = er_publish_from_isr(router, 456, ctx_index, Priority_Normal);
    TEST_ASSERT_EQ(result, Result_Success);

    // Process event
    bool processed = er_process_one(router);
    TEST_ASSERT(processed);
    TEST_ASSERT_EQ(g_events_received, 1);
    TEST_ASSERT_EQ(g_last_event_id, 456);
    TEST_ASSERT_EQ(g_last_context.id, 42);
    TEST_ASSERT(g_last_context.value == 3.14f);
    TEST_ASSERT(strcmp(g_last_context.name, "test") == 0);

    // Cleanup
    er_unsubscribe(router, token);
    er_destroy(router);
    free(storage);
}

void test_multiple_subscribers(void) {
    void* storage;
    size_t storage_size;
    EventRouterHandle* router = create_test_router(&storage, &storage_size);
    TEST_ASSERT(router != NULL);

    int counter1 = 0, counter2 = 0, counter3 = 0;

    // Subscribe multiple handlers to same event
    SubscriptionToken token1 = er_subscribe(router, 789, test_handler_counting, &counter1, Priority_Low);
    SubscriptionToken token2 = er_subscribe(router, 789, test_handler_counting, &counter2, Priority_High);
    SubscriptionToken token3 = er_subscribe(router, 789, test_handler_counting, &counter3, Priority_Normal);

    TEST_ASSERT(token1.subscriber_id != 0);
    TEST_ASSERT(token2.subscriber_id != 0);
    TEST_ASSERT(token3.subscriber_id != 0);

    // Publish single event
    Result result = er_publish_from_isr(router, 789, INVALID_CONTEXT_INDEX, Priority_Normal);
    TEST_ASSERT_EQ(result, Result_Success);

    // Process event - all handlers should be called
    bool processed = er_process_one(router);
    TEST_ASSERT(processed);

    TEST_ASSERT_EQ(counter1, 1);
    TEST_ASSERT_EQ(counter2, 1);
    TEST_ASSERT_EQ(counter3, 1);

    // Cleanup
    er_unsubscribe(router, token1);
    er_unsubscribe(router, token2);
    er_unsubscribe(router, token3);
    er_destroy(router);
    free(storage);
}

// =============================================================================
// ERROR HANDLING TESTS
// =============================================================================

void test_invalid_parameters(void) {
    void* storage;
    size_t storage_size;
    EventRouterHandle* router = create_test_router(&storage, &storage_size);
    TEST_ASSERT(router != NULL);

    // Test NULL router
    ContextIndex ctx = er_allocate_context(NULL);
    TEST_ASSERT_EQ(ctx, INVALID_CONTEXT_INDEX);

    // Test invalid context index
    void* ptr = er_get_context(router, -999);
    TEST_ASSERT(ptr == NULL);

    // Test NULL handler subscription
    SubscriptionToken token = er_subscribe(router, 123, NULL, NULL, Priority_Normal);
    TEST_ASSERT(token.subscriber_id == 0);

    // Test invalid event ID
    Result result = er_publish_from_isr(router, INVALID_EVENT_ID, INVALID_CONTEXT_INDEX, Priority_Normal);
    TEST_ASSERT_EQ(result, Result_InvalidParameter);

    // Cleanup
    er_destroy(router);
    free(storage);
}

void test_context_pool_exhaustion(void) {
    void* storage;
    size_t storage_size;
    EventRouterHandle* router = create_test_router(&storage, &storage_size);
    TEST_ASSERT(router != NULL);

    ContextIndex contexts[20];  // More than pool size
    int allocated_count = 0;

    // Allocate all available contexts
    for (int i = 0; i < 20; i++) {
        contexts[i] = er_allocate_context(router);
        if (contexts[i] != INVALID_CONTEXT_INDEX) {
            allocated_count++;
        } else {
            break;
        }
    }

    // Should have allocated at least some contexts
    TEST_ASSERT(allocated_count > 0);

    // Next allocation should fail
    ContextIndex ctx = er_allocate_context(router);
    TEST_ASSERT_EQ(ctx, INVALID_CONTEXT_INDEX);

    // Release one and try again
    er_release_context(router, contexts[0]);
    ctx = er_allocate_context(router);
    TEST_ASSERT(ctx != INVALID_CONTEXT_INDEX);

    // Release all contexts
    for (int i = 1; i < allocated_count; i++) {
        er_release_context(router, contexts[i]);
    }
    er_release_context(router, ctx);

    // Cleanup
    er_destroy(router);
    free(storage);
}

void test_queue_overflow(void) {
    // Create router with very small queue
    EventRouter_Config config;
    config.incoming_queue_capacity = 4;  // Very small for testing
    config.context_pool_size = 8;
    config.context_slot_size = 32;
    config.priority_queue_size = 4;
    config.drop_policy = DropPolicy_DropNewest;
    config.default_priority = Priority_Normal;
    config.enable_timestamps = false;

    EventRouterHandle* router = er_create(&config);
    TEST_ASSERT(router != NULL);

    size_t storage_size = config.context_pool_size * config.context_slot_size +
                         config.context_pool_size * sizeof(int32_t);
    void* storage = malloc(storage_size);
    TEST_ASSERT(storage != NULL);

    Result init_result = er_initialize(router, storage, storage_size);
    TEST_ASSERT_EQ(init_result, Result_Success);

    // Fill queue beyond capacity
    int successful_publishes = 0;
    for (int i = 0; i < 10; i++) {
        Result result = er_publish_from_isr(router, 999, INVALID_CONTEXT_INDEX, Priority_Normal);
        if (result == Result_Success) {
            successful_publishes++;
        }
    }

    // Should have published up to queue capacity
    TEST_ASSERT(successful_publishes <= (int)config.incoming_queue_capacity);

    // Check diagnostics show drops
    const Diagnostics* diag = er_get_diagnostics(router);
    TEST_ASSERT(diag != NULL);
    TEST_ASSERT(diag->events_dropped > 0);

    // Cleanup
    er_destroy(router);
    free(storage);
}

// =============================================================================
// PERFORMANCE AND STRESS TESTS
// =============================================================================

void test_batch_processing(void) {
    void* storage;
    size_t storage_size;
    EventRouterHandle* router = create_test_router(&storage, &storage_size);
    TEST_ASSERT(router != NULL);

    int event_count = 0;
    SubscriptionToken token = er_subscribe(router, 555, test_handler_counting, &event_count, Priority_Normal);
    TEST_ASSERT(token.subscriber_id != 0);

    // Publish multiple events
    const int num_events = 10;
    for (int i = 0; i < num_events; i++) {
        Result result = er_publish_from_isr(router, 555, INVALID_CONTEXT_INDEX, Priority_Normal);
        TEST_ASSERT_EQ(result, Result_Success);
    }

    // Process events in batch
    size_t processed = er_process_batch(router, 5);  // Process 5 at a time
    TEST_ASSERT(processed == 5);
    TEST_ASSERT_EQ(event_count, 5);

    // Process remaining
    processed = er_process_batch(router, 0);  // Process all remaining
    TEST_ASSERT(processed == 5);
    TEST_ASSERT_EQ(event_count, 10);

    // Cleanup
    er_unsubscribe(router, token);
    er_destroy(router);
    free(storage);
}

void test_high_frequency_events(void) {
    void* storage;
    size_t storage_size;
    EventRouterHandle* router = create_test_router(&storage, &storage_size);
    TEST_ASSERT(router != NULL);

    int event_count = 0;
    SubscriptionToken token = er_subscribe(router, 777, test_handler_counting, &event_count, Priority_Normal);

    // Publish and process many events rapidly
    const int num_events = 100;
    for (int i = 0; i < num_events; i++) {
        Result result = er_publish_from_isr(router, 777, INVALID_CONTEXT_INDEX, Priority_Normal);
        if (result != Result_Success) {
            // If queue fills, process some events and continue
            er_process_batch(router, 10);
            result = er_publish_from_isr(router, 777, INVALID_CONTEXT_INDEX, Priority_Normal);
        }

        // Process occasionally to prevent queue overflow
        if (i % 5 == 0) {
            er_process_batch(router, 3);
        }
    }

    // Process all remaining events
    size_t remaining = er_process_batch(router, 0);

    printf("Processed %d high-frequency events\n", event_count);
    TEST_ASSERT(event_count > 0);
    TEST_ASSERT(event_count <= num_events);

    // Cleanup
    er_unsubscribe(router, token);
    er_destroy(router);
    free(storage);
}

// =============================================================================
// INTEGRATION TESTS
// =============================================================================

void test_mixed_priority_events(void) {
    void* storage;
    size_t storage_size;
    EventRouterHandle* router = create_test_router(&storage, &storage_size);
    TEST_ASSERT(router != NULL);

    int low_count = 0, high_count = 0, critical_count = 0;

    // Subscribe with different priorities
    SubscriptionToken token_low = er_subscribe(router, 111, test_handler_counting, &low_count, Priority_Low);
    SubscriptionToken token_high = er_subscribe(router, 111, test_handler_counting, &high_count, Priority_High);
    SubscriptionToken token_critical = er_subscribe(router, 111, test_handler_counting, &critical_count, Priority_Critical);

    // Publish event
    Result result = er_publish_from_isr(router, 111, INVALID_CONTEXT_INDEX, Priority_Normal);
    TEST_ASSERT_EQ(result, Result_Success);

    // Process event - all handlers should run
    bool processed = er_process_one(router);
    TEST_ASSERT(processed);

    TEST_ASSERT_EQ(low_count, 1);
    TEST_ASSERT_EQ(high_count, 1);
    TEST_ASSERT_EQ(critical_count, 1);

    // Cleanup
    er_unsubscribe(router, token_low);
    er_unsubscribe(router, token_high);
    er_unsubscribe(router, token_critical);
    er_destroy(router);
    free(storage);
}

void test_diagnostics_reporting(void) {
    void* storage;
    size_t storage_size;
    EventRouterHandle* router = create_test_router(&storage, &storage_size);
    TEST_ASSERT(router != NULL);

    const Diagnostics* diag = er_get_diagnostics(router);
    TEST_ASSERT(diag != NULL);

    // Initial state
    uint64_t initial_published = diag->events_published;
    uint64_t initial_processed = diag->events_processed;

    // Subscribe and publish some events
    int event_count = 0;
    SubscriptionToken token = er_subscribe(router, 888, test_handler_counting, &event_count, Priority_Normal);

    for (int i = 0; i < 5; i++) {
        er_publish_from_isr(router, 888, INVALID_CONTEXT_INDEX, Priority_Normal);
    }

    er_process_batch(router, 0);  // Process all

    // Check diagnostics updated
    TEST_ASSERT(diag->events_published > initial_published);
    TEST_ASSERT(diag->events_processed > initial_processed);
    TEST_ASSERT_EQ(event_count, 5);

    printf("Diagnostics: Published=%llu, Processed=%llu, Dropped=%llu\n",
           (unsigned long long)diag->events_published,
           (unsigned long long)diag->events_processed,
           (unsigned long long)diag->events_dropped);

    // Cleanup
    er_unsubscribe(router, token);
    er_destroy(router);
    free(storage);
}

// =============================================================================
// MAIN TEST RUNNER
// =============================================================================

int main(void) {
    printf("=== EventRouter C API Test Suite ===\n\n");

    // Basic functionality tests
    RUN_TEST(test_router_creation_and_destruction);
    RUN_TEST(test_context_allocation_and_release);
    RUN_TEST(test_basic_event_publishing_and_processing);
    RUN_TEST(test_event_with_context);
    RUN_TEST(test_multiple_subscribers);

    // Error handling tests
    RUN_TEST(test_invalid_parameters);
    RUN_TEST(test_context_pool_exhaustion);
    RUN_TEST(test_queue_overflow);

    // Performance tests
    RUN_TEST(test_batch_processing);
    RUN_TEST(test_high_frequency_events);

    // Integration tests
    RUN_TEST(test_mixed_priority_events);
    RUN_TEST(test_diagnostics_reporting);

    // Print results
    printf("\n=== Test Results ===\n");
    printf("Tests run: %d\n", tests_run);
    printf("Tests passed: %d\n", tests_passed);
    printf("Tests failed: %d\n", tests_run - tests_passed);
    printf("Total assertions failed: %d\n", test_failures);

    if (tests_passed == tests_run && test_failures == 0) {
        printf("\nALL TESTS PASSED! ✓\n");
        return 0;
    } else {
        printf("\nSOME TESTS FAILED! ✗\n");
        return 1;
    }
}

#else
int main(void) {
    printf("C API is disabled. Enable ER_ENABLE_C_API to run C API tests.\n");
    return 0;
}
#endif // ER_ENABLE_C_API