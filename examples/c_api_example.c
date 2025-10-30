/**
 * @file c_api_example.c
 * @brief Example of using the EventRouter C API
 *
 * This example demonstrates:
 * - Using the C API for embedded C projects
 * - Static memory allocation
 * - C-style event handlers
 * - Integration with C-only codebases
 * - ISR-safe event publishing
 */

#include "EventRouterC.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <unistd.h>
#include <time.h>
#include <pthread.h>

// Event IDs for this example
#define EVENT_BUTTON_PRESS    1001
#define EVENT_SENSOR_DATA     1002
#define EVENT_COMM_MESSAGE    1003
#define EVENT_SYSTEM_ERROR    1004

// Forward declarations to avoid missing declarations warnings
static er_handler_result_t handle_button_press(er_event_id_t event_id, void* context);
static er_handler_result_t handle_sensor_data(er_event_id_t event_id, void* context);
static er_handler_result_t handle_comm_message(er_event_id_t event_id, void* context);
static er_handler_result_t handle_system_error(er_event_id_t event_id, void* context);
static void* interrupt_simulator(void* arg);
static void print_statistics(er_router_t* router);

// Context structures for different events
typedef struct {
    uint32_t button_id;
    uint32_t press_count;
    uint64_t timestamp_us;
} button_context_t;

typedef struct {
    uint32_t sensor_id;
    float temperature;
    float humidity;
    uint32_t sequence_number;
} sensor_context_t;

typedef struct {
    uint32_t message_id;
    uint8_t priority;
    char data[32];
} comm_context_t;

// Global variables for demonstration
static volatile bool g_running = true;
static uint32_t g_button_count = 0;
static uint32_t g_sensor_count = 0;
static uint32_t g_comm_count = 0;

// Handler for button press events
static er_handler_result_t handle_button_press(er_event_id_t event_id, void* context) {
    button_context_t* btn_ctx = (button_context_t*)context;

    if (btn_ctx) {
        printf("Button %u pressed (count: %u) at %llu us\n",
               btn_ctx->button_id, btn_ctx->press_count,
               (unsigned long long)btn_ctx->timestamp_us);
    } else {
        printf("Button pressed (no context)\n");
    }

    g_button_count++;

    // Critical button - stop system after 5 presses
    if (btn_ctx && btn_ctx->button_id == 0 && btn_ctx->press_count >= 5) {
        printf("Emergency stop triggered!\n");
        g_running = false;
    }

    return ER_HANDLER_SUCCESS;
}

// Handler for sensor data events
static er_handler_result_t handle_sensor_data(er_event_id_t event_id, void* context) {
    sensor_context_t* sensor_ctx = (sensor_context_t*)context;

    if (sensor_ctx) {
        printf("Sensor %u: temp=%.1f°C, humidity=%.1f%% (seq: %u)\n",
               sensor_ctx->sensor_id, sensor_ctx->temperature,
               sensor_ctx->humidity, sensor_ctx->sequence_number);

        // Alert on high temperature
        if (sensor_ctx->temperature > 35.0f) {
            printf("WARNING: High temperature detected!\n");
        }
    } else {
        printf("Sensor data received (no context)\n");
    }

    g_sensor_count++;
    return ER_HANDLER_SUCCESS;
}

// Handler for communication messages
static er_handler_result_t handle_comm_message(er_event_id_t event_id, void* context) {
    comm_context_t* comm_ctx = (comm_context_t*)context;

    if (comm_ctx) {
        printf("Message %u (priority %u): %s\n",
               comm_ctx->message_id, comm_ctx->priority, comm_ctx->data);

        // Handle shutdown command
        if (strstr(comm_ctx->data, "shutdown") != NULL) {
            printf("Shutdown command received\n");
            g_running = false;
        }
    } else {
        printf("Communication message received (no context)\n");
    }

    g_comm_count++;
    return ER_HANDLER_SUCCESS;
}

// Handler for system errors
static er_handler_result_t handle_system_error(er_event_id_t event_id, void* context) {
    printf("CRITICAL: System error detected (event %u)\n", event_id);
    g_running = false;
    return ER_HANDLER_SUCCESS;
}

// Simulate hardware interrupt that publishes events
void* interrupt_simulator(void* arg) {
    er_router_t* router = (er_router_t*)arg;
    uint32_t sequence = 0;

    while (g_running && sequence < 20) {  // Limit for demo
        usleep(100000); // 100ms

        // Simulate different types of events
        if (sequence % 5 == 0) {
            // Button press event
            button_context_t btn_ctx = {
                .button_id = sequence % 3,
                .press_count = (sequence / 5) + 1,
                .timestamp_us = (uint64_t)time(NULL) * 1000000
            };

            er_error_t result = er_publish_isr(router, EVENT_BUTTON_PRESS,
                                              &btn_ctx, sizeof(btn_ctx));
            if (result != ER_SUCCESS) {
                printf("Failed to publish button event: %d\n", result);
            }
        }

        if (sequence % 3 == 0) {
            // Sensor data event
            sensor_context_t sensor_ctx = {
                .sensor_id = sequence % 2,
                .temperature = 20.0f + (sequence % 20),
                .humidity = 40.0f + (sequence % 40),
                .sequence_number = sequence
            };

            er_error_t result = er_publish_isr(router, EVENT_SENSOR_DATA,
                                              &sensor_ctx, sizeof(sensor_ctx));
            if (result != ER_SUCCESS) {
                printf("Failed to publish sensor event: %d\n", result);
            }
        }

        if (sequence % 7 == 0) {
            // Communication message event
            comm_context_t comm_ctx = {
                .message_id = sequence,
                .priority = (sequence % 3) + 1
            };
            snprintf(comm_ctx.data, sizeof(comm_ctx.data),
                    "Message %u from node %u", sequence, sequence % 5);

            er_error_t result = er_publish_isr(router, EVENT_COMM_MESSAGE,
                                              &comm_ctx, sizeof(comm_ctx));
            if (result != ER_SUCCESS) {
                printf("Failed to publish comm event: %d\n", result);
            }
        }

        sequence++;
    }

    // Trigger shutdown after demo
    comm_context_t shutdown_ctx = {
        .message_id = 9999,
        .priority = 1
    };
    strcpy(shutdown_ctx.data, "shutdown");

    er_publish_isr(router, EVENT_COMM_MESSAGE,
                  &shutdown_ctx, sizeof(shutdown_ctx));

    return NULL;
}

// Print current statistics
void print_statistics(er_router_t* router) {
    er_statistics_t stats;
    er_error_t result = er_get_statistics(router, &stats);

    if (result == ER_SUCCESS) {
        printf("\n=== EventRouter Statistics ===\n");
        printf("Events published:    %llu\n", (unsigned long long)stats.events_published);
        printf("Events processed:    %llu\n", (unsigned long long)stats.events_processed);
        printf("Events dropped:      %llu\n", (unsigned long long)stats.events_dropped);
        printf("Peak queue size:     %u\n", stats.peak_queue_size);
        printf("Peak contexts used:  %u\n", stats.peak_contexts_used);
        printf("Current queue size:  %u\n", stats.current_queue_size);
        printf("Current contexts:    %u\n", stats.current_contexts_used);
        printf("Local counters: buttons=%u, sensors=%u, comm=%u\n",
               g_button_count, g_sensor_count, g_comm_count);
    } else {
        printf("Failed to get statistics: %d\n", result);
    }
}

int main(void) {
    printf("EventRouter C API Example\n");
    printf("========================\n\n");

    // Get default configuration
    er_config_t config;
    er_get_default_config(&config);

    // Customize for this example
    config.incoming_queue_capacity = 128;
    config.context_pool_size = 64;
    config.enable_statistics = true;
    config.enable_debugging = false;

    printf("Creating EventRouter with config:\n");
    printf("- Queue capacity: %zu\n", config.incoming_queue_capacity);
    printf("- Context pool: %zu\n", config.context_pool_size);
    printf("- Context slot size: %zu\n", config.context_slot_size);
    printf("- Max subscribers per event: %zu\n", config.max_subscribers_per_event);
    printf("\n");

    // Create the router
    er_router_t* router = er_create(&config);
    if (!router) {
        printf("Failed to create EventRouter\n");
        return 1;
    }

    printf("EventRouter created successfully\n");

    // Subscribe to events
    er_error_t result;

    result = er_subscribe(router, EVENT_BUTTON_PRESS, handle_button_press, ER_PRIORITY_HIGH);
    if (result != ER_SUCCESS) {
        printf("Failed to subscribe to button events: %d\n", result);
        er_destroy(router);
        return 1;
    }

    result = er_subscribe(router, EVENT_SENSOR_DATA, handle_sensor_data, ER_PRIORITY_NORMAL);
    if (result != ER_SUCCESS) {
        printf("Failed to subscribe to sensor events: %d\n", result);
        er_destroy(router);
        return 1;
    }

    result = er_subscribe(router, EVENT_COMM_MESSAGE, handle_comm_message, ER_PRIORITY_NORMAL);
    if (result != ER_SUCCESS) {
        printf("Failed to subscribe to comm events: %d\n", result);
        er_destroy(router);
        return 1;
    }

    result = er_subscribe(router, EVENT_SYSTEM_ERROR, handle_system_error, ER_PRIORITY_CRITICAL);
    if (result != ER_SUCCESS) {
        printf("Failed to subscribe to error events: %d\n", result);
        er_destroy(router);
        return 1;
    }

    printf("Subscribed to all events\n");
    printf("- Button events: %zu subscribers\n", er_get_subscriber_count(router, EVENT_BUTTON_PRESS));
    printf("- Sensor events: %zu subscribers\n", er_get_subscriber_count(router, EVENT_SENSOR_DATA));
    printf("- Comm events: %zu subscribers\n", er_get_subscriber_count(router, EVENT_COMM_MESSAGE));
    printf("- Error events: %zu subscribers\n", er_get_subscriber_count(router, EVENT_SYSTEM_ERROR));
    printf("\n");

    // Start the router
    result = er_start(router);
    if (result != ER_SUCCESS) {
        printf("Failed to start EventRouter: %d\n", result);
        er_destroy(router);
        return 1;
    }

    printf("EventRouter started, processing events...\n\n");

    // Start interrupt simulator thread
    pthread_t interrupt_thread;
    if (pthread_create(&interrupt_thread, NULL, interrupt_simulator, router) != 0) {
        printf("Failed to create interrupt simulator thread\n");
        er_stop(router, 1000);
        er_destroy(router);
        return 1;
    }

    // Main loop - monitor and print stats
    time_t last_stats = time(NULL);
    while (g_running && er_is_running(router)) {
        usleep(500000); // 500ms

        time_t now = time(NULL);
        if (now - last_stats >= 2) {
            print_statistics(router);
            last_stats = now;
            printf("\n");
        }
    }

    printf("\nShutting down...\n");

    // Wait for interrupt thread to finish
    pthread_join(interrupt_thread, NULL);

    // Final statistics
    print_statistics(router);

    // Stop the router
    result = er_stop(router, 2000);
    if (result != ER_SUCCESS) {
        printf("Warning: Router stop returned error: %d\n", result);
    }

    // Clean up
    er_destroy(router);

    printf("\nEventRouter C API example completed successfully!\n");
    printf("\nThis example demonstrated:\n");
    printf("- Creating and configuring EventRouter from C\n");
    printf("- Subscribing to events with C function handlers\n");
    printf("- Publishing events from ISR context\n");
    printf("- Passing structured context data\n");
    printf("- Monitoring statistics and performance\n");
    printf("- Graceful shutdown and cleanup\n");
    printf("- Thread-safe operation\n");
    printf("- Simple integration with existing C code\n");
    printf("- Suitable for microcontrollers and embedded systems\n");

    return 0;
}
