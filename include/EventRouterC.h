/**
 * @file EventRouterC.h
 * @brief C API for EventRouter library
 *
 * This header provides a pure C interface to the EventRouter library,
 * allowing integration with C codebases and embedded systems that
 * cannot use C++ directly.
 */

#ifndef EVENT_ROUTER_C_H
#define EVENT_ROUTER_C_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Configuration values from EventRouterConfig.h
#ifndef ER_DEFAULT_INCOMING_CAPACITY
#define ER_DEFAULT_INCOMING_CAPACITY 64
#endif

#ifndef ER_DEFAULT_CONTEXT_POOL_SIZE
#define ER_DEFAULT_CONTEXT_POOL_SIZE 32
#endif

#ifndef ER_DEFAULT_CONTEXT_SLOT_SIZE
#define ER_DEFAULT_CONTEXT_SLOT_SIZE 64
#endif

#ifndef ER_MAX_SUBSCRIBERS_PER_EVENT
#define ER_MAX_SUBSCRIBERS_PER_EVENT 16
#endif

// Forward declarations
typedef struct er_router_t er_router_t;
typedef uint32_t er_event_id_t;
typedef uint8_t er_priority_t;

// Handler result enum
typedef enum {
    ER_HANDLER_SUCCESS = 0,
    ER_HANDLER_ERROR = 1,
    ER_HANDLER_RETRY = 2
} er_handler_result_t;

// Error codes
typedef enum {
    ER_SUCCESS = 0,
    ER_ERROR_INVALID_PARAM = -1,
    ER_ERROR_NO_MEMORY = -2,
    ER_ERROR_QUEUE_FULL = -3,
    ER_ERROR_NOT_FOUND = -4,
    ER_ERROR_ALREADY_EXISTS = -5,
    ER_ERROR_TIMEOUT = -6,
    ER_ERROR_SHUTDOWN = -7
} er_error_t;

// Event handler function pointer
typedef er_handler_result_t (*er_event_handler_t)(er_event_id_t event_id, void* context);

// Configuration structure
typedef struct {
    size_t incoming_queue_capacity;
    size_t context_pool_size;
    size_t context_slot_size;
    size_t max_subscribers_per_event;
    bool enable_statistics;
    bool enable_debugging;
} er_config_t;

// Statistics structure
typedef struct {
    uint64_t events_published;
    uint64_t events_processed;
    uint64_t events_dropped;
    uint64_t handlers_executed;
    uint64_t handler_errors;
    uint32_t peak_queue_size;
    uint32_t peak_contexts_used;
    uint32_t current_queue_size;
    uint32_t current_contexts_used;
} er_statistics_t;

// Priority levels
#define ER_PRIORITY_CRITICAL 0
#define ER_PRIORITY_HIGH     1
#define ER_PRIORITY_NORMAL   2
#define ER_PRIORITY_LOW      3
#define ER_PRIORITY_BACKGROUND 4

// API Functions

/**
 * Create a new EventRouter instance
 * @param config Configuration structure (NULL for defaults)
 * @return Pointer to router instance or NULL on error
 */
er_router_t* er_create(const er_config_t* config);

/**
 * Destroy an EventRouter instance
 * @param router Router instance to destroy
 */
void er_destroy(er_router_t* router);

/**
 * Get default configuration
 * @param config Configuration structure to fill
 */
void er_get_default_config(er_config_t* config);

/**
 * Start the EventRouter processing
 * @param router Router instance
 * @return Error code
 */
er_error_t er_start(er_router_t* router);

/**
 * Stop the EventRouter processing
 * @param router Router instance
 * @param timeout_ms Timeout in milliseconds (0 = no timeout)
 * @return Error code
 */
er_error_t er_stop(er_router_t* router, uint32_t timeout_ms);

/**
 * Subscribe to an event
 * @param router Router instance
 * @param event_id Event ID to subscribe to
 * @param handler Handler function
 * @param priority Handler priority
 * @return Error code
 */
er_error_t er_subscribe(er_router_t* router, er_event_id_t event_id,
                       er_event_handler_t handler, er_priority_t priority);

/**
 * Unsubscribe from an event
 * @param router Router instance
 * @param event_id Event ID to unsubscribe from
 * @param handler Handler function to remove
 * @return Error code
 */
er_error_t er_unsubscribe(er_router_t* router, er_event_id_t event_id,
                         er_event_handler_t handler);

/**
 * Publish an event
 * @param router Router instance
 * @param event_id Event ID to publish
 * @param context Event context data (can be NULL)
 * @param context_size Size of context data
 * @return Error code
 */
er_error_t er_publish(er_router_t* router, er_event_id_t event_id,
                     const void* context, size_t context_size);

/**
 * Publish an event from ISR context (interrupt-safe)
 * @param router Router instance
 * @param event_id Event ID to publish
 * @param context Event context data (can be NULL)
 * @param context_size Size of context data
 * @return Error code
 */
er_error_t er_publish_isr(er_router_t* router, er_event_id_t event_id,
                         const void* context, size_t context_size);

/**
 * Get router statistics
 * @param router Router instance
 * @param stats Statistics structure to fill
 * @return Error code
 */
er_error_t er_get_statistics(er_router_t* router, er_statistics_t* stats);

/**
 * Reset router statistics
 * @param router Router instance
 * @return Error code
 */
er_error_t er_reset_statistics(er_router_t* router);

/**
 * Check if router is running
 * @param router Router instance
 * @return true if running, false otherwise
 */
bool er_is_running(er_router_t* router);

/**
 * Get the number of subscribers for an event
 * @param router Router instance
 * @param event_id Event ID to check
 * @return Number of subscribers (0 if none or error)
 */
size_t er_get_subscriber_count(er_router_t* router, er_event_id_t event_id);

#ifdef __cplusplus
}
#endif

#endif // EVENT_ROUTER_C_H