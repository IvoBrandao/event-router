/**
 * @file basic_usage.cpp
 * @brief Basic usage example of the EventRouter library
 *
 * This example demonstrates:
 * - Basic event router setup
 * - Context allocation and usage
 * - Event publishing and handling
 * - Simple subscription management
 */

#include "EventRouterNew.h"
#include <iostream>
#include <thread>
#include <chrono>
#include <cstring>
#include <vector>

using namespace event_router;

// Example event IDs
enum class Events : EventId {
    SENSOR_DATA = 1,
    USER_INPUT = 2,
    SYSTEM_ALERT = 3
};

// Example context structures
struct SensorData {
    float temperature;
    float humidity;
    uint32_t timestamp;
};

struct UserInput {
    char button_id;
    bool pressed;
};

struct SystemAlert {
    uint8_t severity;
    char message[32];
};

// Forward declarations
static HandlerResult handle_sensor_data(EventId event_id, void* context);
static HandlerResult handle_user_input(EventId event_id, void* context);
static HandlerResult handle_system_alert(EventId event_id, void* context);

// Event handlers
static HandlerResult handle_sensor_data(EventId event_id, void* context) {
    std::cout << "[SENSOR] Event " << event_id << " received\n";

    if (context) {
        SensorData* data = static_cast<SensorData*>(context);
        std::cout << "  Temperature: " << data->temperature << "°C\n";
        std::cout << "  Humidity: " << data->humidity << "%\n";
        std::cout << "  Timestamp: " << data->timestamp << "\n";
    }

    return HandlerResult::NotConsumed; // Let router free the context
}

static HandlerResult handle_user_input(EventId event_id, void* context) {
    std::cout << "[INPUT] Event " << event_id << " received\n";

    if (context) {
        UserInput* input = static_cast<UserInput*>(context);
        std::cout << "  Button " << input->button_id
                  << (input->pressed ? " pressed" : " released") << "\n";
    }

    return HandlerResult::NotConsumed;
}

static HandlerResult handle_system_alert(EventId event_id, void* context) {
    std::cout << "[ALERT] Event " << event_id << " received\n";

    if (context) {
        SystemAlert* alert = static_cast<SystemAlert*>(context);
        std::cout << "  Severity: " << static_cast<int>(alert->severity) << "\n";
        std::cout << "  Message: " << alert->message << "\n";
    }

    return HandlerResult::NotConsumed;
}

int main() {
    std::cout << "=== Basic EventRouter Usage Example ===\n\n";

    // Configure the event router
    EventRouter::Config config;
    config.context_pool_size = 32;
    config.context_slot_size = 64;  // Large enough for our largest context
    config.incoming_queue_capacity = 64;
    config.drop_policy = DropPolicy::DropNewest;
    config.enable_timestamps = true;

    // Create event router
    EventRouter router(config);

    // Allocate memory for the router (in embedded systems, this would be static)
    size_t total_memory, context_memory, queue_memory;
    router.get_memory_usage(total_memory, context_memory, queue_memory);

    std::cout << "Required memory: " << total_memory << " bytes\n";
    std::cout << "  Context pool: " << context_memory << " bytes\n";
    std::cout << "  Event queues: " << queue_memory << " bytes\n\n";

    // Allocate storage
    std::vector<uint8_t> storage(total_memory);
    Result init_result = router.initialize(storage.data(), storage.size());

    if (init_result != Result::Success) {
        std::cerr << "Failed to initialize router\n";
        return 1;
    }

    std::cout << "Router initialized successfully\n\n";

    // Subscribe to events
    auto sensor_token = router.subscribe(
        static_cast<EventId>(Events::SENSOR_DATA),
        FixedFunction<>(handle_sensor_data),
        Priority::Normal
    );

    auto input_token = router.subscribe(
        static_cast<EventId>(Events::USER_INPUT),
        FixedFunction<>(handle_user_input),
        Priority::High  // Higher priority for user input
    );

    auto alert_token = router.subscribe(
        static_cast<EventId>(Events::SYSTEM_ALERT),
        FixedFunction<>(handle_system_alert),
        Priority::Critical  // Highest priority for alerts
    );

    std::cout << "Subscribed to " << router.get_subscriber_count(static_cast<EventId>(Events::SENSOR_DATA))
              << " sensor data subscribers\n";
    std::cout << "Subscribed to " << router.get_subscriber_count(static_cast<EventId>(Events::USER_INPUT))
              << " user input subscribers\n";
    std::cout << "Subscribed to " << router.get_subscriber_count(static_cast<EventId>(Events::SYSTEM_ALERT))
              << " system alert subscribers\n\n";

    // Simulate event generation
    std::cout << "Publishing events...\n\n";

    // Publish sensor data event
    SensorData sensor_data = {23.5f, 65.2f, 12345};
    Result result = router.publish_event(static_cast<EventId>(Events::SENSOR_DATA), sensor_data);
    if (result != Result::Success) {
        std::cerr << "Failed to publish sensor data event\n";
    }

    // Publish user input event
    UserInput user_input = {'A', true};
    result = router.publish_event(static_cast<EventId>(Events::USER_INPUT), user_input);
    if (result != Result::Success) {
        std::cerr << "Failed to publish user input event\n";
    }

    // Publish system alert event
    SystemAlert alert = {3, "Temperature critical!"};
    result = router.publish_event(static_cast<EventId>(Events::SYSTEM_ALERT), alert);
    if (result != Result::Success) {
        std::cerr << "Failed to publish system alert event\n";
    }

    // Process all events
    std::cout << "Processing events...\n\n";
    size_t processed = router.process_all();
    std::cout << "Processed " << processed << " events\n\n";

    // Show diagnostics
    const auto& diag = router.get_diagnostics();
    std::cout << "=== Diagnostics ===\n";
    std::cout << "Events published: " << diag.events_published << "\n";
    std::cout << "Events processed: " << diag.events_processed << "\n";
    std::cout << "Events dropped: " << diag.events_dropped << "\n";
    std::cout << "Context allocations: " << diag.context_allocations << "\n";
    std::cout << "Context deallocations: " << diag.context_deallocations << "\n";
    std::cout << "Current contexts used: " << diag.current_contexts_used << "\n";
    std::cout << "Peak contexts used: " << diag.peak_contexts_used << "\n";
    std::cout << "Memory utilization: " << static_cast<int>(diag.get_memory_utilization()) << "%\n";
    std::cout << "Queue utilization: " << static_cast<int>(diag.get_queue_utilization()) << "%\n\n";

    // Demonstrate manual context management
    std::cout << "=== Manual Context Management ===\n";

    // Allocate context manually
    ContextIndex ctx_index = router.allocate_context();
    if (ctx_index != INVALID_CONTEXT_INDEX) {
        // Get context pointer and fill data
        SensorData* ctx_data = router.get_context_as<SensorData>(ctx_index);
        if (ctx_data) {
            ctx_data->temperature = 25.0f;
            ctx_data->humidity = 70.0f;
            ctx_data->timestamp = 67890;

            // Publish with manual context
            result = router.publish_from_isr(
                static_cast<EventId>(Events::SENSOR_DATA),
                ctx_index,
                Priority::Normal
            );

            if (result == Result::Success) {
                std::cout << "Published event with manual context\n";
            } else {
                // Failed to publish, must release context manually
                router.release_context(ctx_index);
                std::cerr << "Failed to publish manual context event\n";
            }
        } else {
            router.release_context(ctx_index);
            std::cerr << "Failed to get context pointer\n";
        }
    } else {
        std::cerr << "Failed to allocate context\n";
    }

    // Process the manual event
    processed = router.process_all();
    std::cout << "Processed " << processed << " additional events\n\n";

    // Unsubscribe from events
    router.unsubscribe(sensor_token);
    router.unsubscribe(input_token);
    router.unsubscribe(alert_token);

    std::cout << "Unsubscribed from all events\n";
    std::cout << "Example completed successfully!\n";

    return 0;
}