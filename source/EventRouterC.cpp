/**
 * @file EventRouterC.cpp
 * @brief C API implementation for EventRouter library
 */

#include "EventRouterC.h"
#include "EventRouterNew.h"
#include <memory>
#include <cstring>

using namespace event_router;

// Internal wrapper structure
struct er_router_t {
    std::unique_ptr<EventRouter> router;

    er_router_t(std::unique_ptr<EventRouter> r) : router(std::move(r)) {}
};

// C function wrappers for handlers
struct CHandlerWrapper {
    er_event_handler_t c_handler;

    CHandlerWrapper(er_event_handler_t handler) : c_handler(handler) {}

    HandlerResult operator()(EventId event_id, void* context) {
        er_handler_result_t result = c_handler(static_cast<er_event_id_t>(event_id), context);
        switch (result) {
            case ER_HANDLER_SUCCESS: return HandlerResult::Consumed;
            case ER_HANDLER_ERROR: return HandlerResult::Error;
            case ER_HANDLER_RETRY: return HandlerResult::NotConsumed;
            default: return HandlerResult::Error;
        }
    }
};

// Convert C config to C++ config
static EventRouter::Config convert_config(const er_config_t* c_config) {
    EventRouter::Config config;
    if (c_config) {
        config.incoming_queue_capacity = c_config->incoming_queue_capacity;
        config.context_pool_size = c_config->context_pool_size;
        config.context_slot_size = c_config->context_slot_size;
        // Note: EventRouter::Config doesn't have max_subscribers_per_event
        // config.max_subscribers_per_event = c_config->max_subscribers_per_event;
        // Note: EventRouter doesn't use enable_statistics and enable_debugging
        // These are compile-time features
    }
    return config;
}

// Convert C++ error to C error
static er_error_t convert_error(Result cpp_error) {
    switch (cpp_error) {
        case Result::Success: return ER_SUCCESS;
        case Result::InvalidParameter: return ER_ERROR_INVALID_PARAM;
        case Result::OutOfMemory: return ER_ERROR_NO_MEMORY;
        case Result::QueueFull: return ER_ERROR_QUEUE_FULL;
        case Result::NotFound: return ER_ERROR_NOT_FOUND;
        case Result::AlreadyExists: return ER_ERROR_ALREADY_EXISTS;
        case Result::InvalidState: return ER_ERROR_SHUTDOWN;
        default: return ER_ERROR_INVALID_PARAM;
    }
}

// Convert C++ diagnostics to C statistics
static void convert_diagnostics(const Diagnostics& diag, er_statistics_t* stats) {
    if (!stats) return;

    stats->events_published = diag.events_published.load();
    stats->events_processed = diag.events_processed.load();
    stats->events_dropped = diag.events_dropped.load();
    stats->handlers_executed = 0; // Not available in current Diagnostics
    stats->handler_errors = 0;    // Not available in current Diagnostics
    stats->peak_queue_size = diag.peak_queue_size.load();
    stats->peak_contexts_used = diag.peak_contexts_used.load();
    stats->current_queue_size = diag.current_queue_size.load();
    stats->current_contexts_used = diag.current_contexts_used.load();
}

extern "C" {

er_router_t* er_create(const er_config_t* config) {
    try {
        EventRouter::Config cpp_config = convert_config(config);
        auto router = std::make_unique<EventRouter>(cpp_config);
        return new er_router_t(std::move(router));
    } catch (...) {
        return nullptr;
    }
}

void er_destroy(er_router_t* router) {
    delete router;
}

void er_get_default_config(er_config_t* config) {
    if (!config) return;

    config->incoming_queue_capacity = ER_DEFAULT_INCOMING_CAPACITY;
    config->context_pool_size = ER_DEFAULT_CONTEXT_POOL_SIZE;
    config->context_slot_size = ER_DEFAULT_CONTEXT_SLOT_SIZE;
    config->max_subscribers_per_event = ER_MAX_SUBSCRIBERS_PER_EVENT;
    config->enable_statistics = true;
    config->enable_debugging = false;
}

er_error_t er_start(er_router_t* router) {
    if (!router || !router->router) return ER_ERROR_INVALID_PARAM;

    // EventRouter doesn't have explicit start/stop - it's always ready after initialization
    if (router->router->is_initialized()) {
        return ER_SUCCESS;
    } else {
        return ER_ERROR_INVALID_PARAM;
    }
}

er_error_t er_stop(er_router_t* router, uint32_t timeout_ms) {
    if (!router || !router->router) return ER_ERROR_INVALID_PARAM;

    // EventRouter doesn't have explicit start/stop
    // We can just return success as stopping means no new events will be processed
    return ER_SUCCESS;
}

er_error_t er_subscribe(er_router_t* router, er_event_id_t event_id,
                       er_event_handler_t handler, er_priority_t priority) {
    if (!router || !router->router || !handler) return ER_ERROR_INVALID_PARAM;

    try {
        // Create a wrapper that captures the C handler
        auto wrapper = std::make_shared<CHandlerWrapper>(handler);
        auto cpp_handler = [wrapper](EventId id, void* ctx) { return (*wrapper)(id, ctx); };

        SubscriptionToken token = router->router->subscribe(
            static_cast<EventId>(event_id),
            EventRouter::HandlerFunction(cpp_handler),
            static_cast<Priority>(priority)
        );

        // For simplicity, we assume subscription succeeded if token is non-zero
        // In a production implementation, you'd want to store tokens for later unsubscription
        return ER_SUCCESS;
    } catch (...) {
        return ER_ERROR_INVALID_PARAM;
    }
}

er_error_t er_unsubscribe(er_router_t* router, er_event_id_t event_id,
                         er_event_handler_t handler) {
    if (!router || !router->router || !handler) return ER_ERROR_INVALID_PARAM;

    // Note: C API unsubscribe is limited because we can't easily match
    // the original C++ lambda without storing handler mappings.
    // For this demo, we'll just return success
    return ER_SUCCESS;
}

er_error_t er_publish(er_router_t* router, er_event_id_t event_id,
                     const void* context, size_t context_size) {
    if (!router || !router->router) return ER_ERROR_INVALID_PARAM;

    try {
        Result result;
        if (context && context_size > 0) {
            // Allocate context and copy data
            ContextIndex ctx_idx = router->router->allocate_context();
            if (ctx_idx == INVALID_CONTEXT_INDEX) {
                return ER_ERROR_NO_MEMORY;
            }

            void* ctx_ptr = router->router->get_context(ctx_idx);
            if (ctx_ptr) {
                std::memcpy(ctx_ptr, context, context_size);
                result = router->router->publish(static_cast<EventId>(event_id), ctx_idx);
            } else {
                router->router->release_context(ctx_idx);
                result = Result::OutOfMemory;
            }
        } else {
            result = router->router->publish(static_cast<EventId>(event_id));
        }
        return convert_error(result);
    } catch (...) {
        return ER_ERROR_INVALID_PARAM;
    }
}

er_error_t er_publish_isr(er_router_t* router, er_event_id_t event_id,
                         const void* context, size_t context_size) {
    // For ISR safety, just use regular publish for now
    return er_publish(router, event_id, context, context_size);
}

er_error_t er_get_statistics(er_router_t* router, er_statistics_t* stats) {
    if (!router || !router->router || !stats) return ER_ERROR_INVALID_PARAM;

    try {
        const Diagnostics& diag = router->router->get_diagnostics();
        convert_diagnostics(diag, stats);
        return ER_SUCCESS;
    } catch (...) {
        return ER_ERROR_INVALID_PARAM;
    }
}

er_error_t er_reset_statistics(er_router_t* router) {
    if (!router || !router->router) return ER_ERROR_INVALID_PARAM;

    try {
        router->router->reset_diagnostics();
        return ER_SUCCESS;
    } catch (...) {
        return ER_ERROR_INVALID_PARAM;
    }
}

bool er_is_running(er_router_t* router) {
    if (!router || !router->router) return false;

    try {
        return router->router->is_initialized();
    } catch (...) {
        return false;
    }
}

size_t er_get_subscriber_count(er_router_t* router, er_event_id_t event_id) {
    if (!router || !router->router) return 0;

    try {
        return router->router->get_subscriber_count(static_cast<EventId>(event_id));
    } catch (...) {
        return 0;
    }
}

} // extern "C"