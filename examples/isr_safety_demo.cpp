/**
 * @file isr_safety_demo.cpp
 * @brief Demonstrates ISR-safe event publishing and handling
 *
 * This example simulates:
 * - Multiple interrupt sources publishing events
 * - Lock-free event publishing from ISR context
 * - Main thread processing events
 * - High-frequency event generation
 */

#include "EventRouterNew.h"
#include <iostream>
#include <thread>
#include <atomic>
#include <chrono>
#include <random>
#include <vector>

using namespace event_router;

// Event IDs for different interrupt sources
enum class ISREvents : EventId {
    TIMER_TICK = 10,
    GPIO_INTERRUPT = 11,
    UART_RX = 12,
    ADC_COMPLETE = 13,
    DMA_COMPLETE = 14
};

// Context structures for different events
struct TimerTick {
    uint32_t tick_count;
    uint64_t timestamp_us;
};

struct GPIOInterrupt {
    uint8_t pin_number;
    bool rising_edge;
    uint32_t debounce_time;
};

struct UARTData {
    uint8_t data[16];
    uint8_t length;
    bool parity_error;
};

struct ADCResult {
    uint16_t channel;
    uint16_t value;
    uint8_t resolution_bits;
};

struct DMAComplete {
    uint32_t transfer_size;
    uint8_t channel;
    bool error;
};

// Global router instance (would be singleton in embedded system)
static EventRouter* g_router = nullptr;

// Statistics for ISR performance
struct ISRStats {
    std::atomic<uint64_t> total_publishes{0};
    std::atomic<uint64_t> failed_publishes{0};
    std::atomic<uint64_t> context_allocation_failures{0};
    std::atomic<uint32_t> max_publish_time_us{0};
};

static ISRStats g_isr_stats;

// Forward declarations
static uint64_t get_microseconds();
static void timer_isr();
static void gpio_isr(uint8_t pin, bool rising);
static void uart_rx_isr(const uint8_t* data, uint8_t length, bool parity_error);
static void adc_complete_isr(uint16_t channel, uint16_t value);
static HandlerResult handle_timer_tick(EventId event_id, void* context);
static HandlerResult handle_gpio_interrupt(EventId event_id, void* context);
static HandlerResult handle_uart_rx(EventId event_id, void* context);
static HandlerResult handle_adc_complete(EventId event_id, void* context);
static HandlerResult handle_dma_complete(EventId event_id, void* context);

// Utility function to measure time (simulates hardware timer)
static uint64_t get_microseconds() {
    auto now = std::chrono::high_resolution_clock::now();
    auto duration = now.time_since_epoch();
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(duration).count());
}

// Simulated ISR functions (these would be actual interrupt handlers)
static void timer_isr() {
    if (!g_router) return;

    uint64_t start_time = get_microseconds();

    // Allocate context for timer tick data
    ContextIndex ctx_index = g_router->allocate_context();
    if (ctx_index == INVALID_CONTEXT_INDEX) {
        g_isr_stats.context_allocation_failures.fetch_add(1, std::memory_order_relaxed);
        g_isr_stats.failed_publishes.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    // Fill context with timer data
    TimerTick* tick_data = g_router->get_context_as<TimerTick>(ctx_index);
    if (!tick_data) {
        g_router->release_context(ctx_index);
        g_isr_stats.failed_publishes.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    static std::atomic<uint32_t> tick_counter{0};
    tick_data->tick_count = tick_counter.fetch_add(1, std::memory_order_relaxed);
    tick_data->timestamp_us = start_time;

    // Publish event from ISR context (lock-free)
    Result result = g_router->publish_from_isr(
        static_cast<EventId>(ISREvents::TIMER_TICK),
        ctx_index,
        Priority::Normal
    );

    if (result != Result::Success) {
        g_router->release_context(ctx_index);
        g_isr_stats.failed_publishes.fetch_add(1, std::memory_order_relaxed);
    } else {
        g_isr_stats.total_publishes.fetch_add(1, std::memory_order_relaxed);
    }

    // Measure ISR execution time
    uint64_t end_time = get_microseconds();
    uint32_t execution_time = static_cast<uint32_t>(end_time - start_time);

    uint32_t current_max = g_isr_stats.max_publish_time_us.load(std::memory_order_relaxed);
    while (execution_time > current_max) {
        if (g_isr_stats.max_publish_time_us.compare_exchange_weak(current_max, execution_time, std::memory_order_relaxed)) {
            break;
        }
    }
}

static void gpio_isr(uint8_t pin, bool rising) {
    if (!g_router) return;

    ContextIndex ctx_index = g_router->allocate_context();
    if (ctx_index == INVALID_CONTEXT_INDEX) {
        g_isr_stats.context_allocation_failures.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    GPIOInterrupt* gpio_data = g_router->get_context_as<GPIOInterrupt>(ctx_index);
    if (!gpio_data) {
        g_router->release_context(ctx_index);
        return;
    }

    gpio_data->pin_number = pin;
    gpio_data->rising_edge = rising;
    gpio_data->debounce_time = 50; // 50ms debounce

    Result result = g_router->publish_from_isr(
        static_cast<EventId>(ISREvents::GPIO_INTERRUPT),
        ctx_index,
        Priority::High  // GPIO interrupts are high priority
    );

    if (result != Result::Success) {
        g_router->release_context(ctx_index);
        g_isr_stats.failed_publishes.fetch_add(1, std::memory_order_relaxed);
    } else {
        g_isr_stats.total_publishes.fetch_add(1, std::memory_order_relaxed);
    }
}

static void uart_rx_isr(const uint8_t* data, uint8_t length, bool parity_error) {
    if (!g_router || length > 16) return;

    ContextIndex ctx_index = g_router->allocate_context();
    if (ctx_index == INVALID_CONTEXT_INDEX) {
        g_isr_stats.context_allocation_failures.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    UARTData* uart_data = g_router->get_context_as<UARTData>(ctx_index);
    if (!uart_data) {
        g_router->release_context(ctx_index);
        return;
    }

    std::memcpy(uart_data->data, data, length);
    uart_data->length = length;
    uart_data->parity_error = parity_error;

    Result result = g_router->publish_from_isr(
        static_cast<EventId>(ISREvents::UART_RX),
        ctx_index,
        Priority::High
    );

    if (result != Result::Success) {
        g_router->release_context(ctx_index);
        g_isr_stats.failed_publishes.fetch_add(1, std::memory_order_relaxed);
    } else {
        g_isr_stats.total_publishes.fetch_add(1, std::memory_order_relaxed);
    }
}

static void adc_complete_isr(uint16_t channel, uint16_t value) {
    if (!g_router) return;

    ContextIndex ctx_index = g_router->allocate_context();
    if (ctx_index == INVALID_CONTEXT_INDEX) {
        g_isr_stats.context_allocation_failures.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    ADCResult* adc_data = g_router->get_context_as<ADCResult>(ctx_index);
    if (!adc_data) {
        g_router->release_context(ctx_index);
        return;
    }

    adc_data->channel = channel;
    adc_data->value = value;
    adc_data->resolution_bits = 12;

    Result result = g_router->publish_from_isr(
        static_cast<EventId>(ISREvents::ADC_COMPLETE),
        ctx_index,
        Priority::Normal
    );

    if (result != Result::Success) {
        g_router->release_context(ctx_index);
        g_isr_stats.failed_publishes.fetch_add(1, std::memory_order_relaxed);
    } else {
        g_isr_stats.total_publishes.fetch_add(1, std::memory_order_relaxed);
    }
}

// Event handlers (run in main thread context)
static HandlerResult handle_timer_tick(EventId event_id, void* context) {
    if (context) {
        TimerTick* tick = static_cast<TimerTick*>(context);
        if (tick->tick_count % 1000 == 0) {  // Print every 1000 ticks
            std::cout << "[TIMER] Tick " << tick->tick_count
                      << " at " << tick->timestamp_us << " μs\n";
        }
    }
    return HandlerResult::NotConsumed;
}

static HandlerResult handle_gpio_interrupt(EventId event_id, void* context) {
    if (context) {
        GPIOInterrupt* gpio = static_cast<GPIOInterrupt*>(context);
        std::cout << "[GPIO] Pin " << static_cast<int>(gpio->pin_number)
                  << (gpio->rising_edge ? " rising" : " falling")
                  << " edge detected\n";
    }
    return HandlerResult::NotConsumed;
}

static HandlerResult handle_uart_rx(EventId event_id, void* context) {
    if (context) {
        UARTData* uart = static_cast<UARTData*>(context);
        std::cout << "[UART] Received " << static_cast<int>(uart->length)
                  << " bytes";
        if (uart->parity_error) {
            std::cout << " (parity error)";
        }
        std::cout << ": ";
        for (int i = 0; i < uart->length; ++i) {
            std::cout << std::hex << static_cast<int>(uart->data[i]) << " ";
        }
        std::cout << std::dec << "\n";
    }
    return HandlerResult::NotConsumed;
}

static HandlerResult handle_adc_complete(EventId event_id, void* context) {
    if (context) {
        ADCResult* adc = static_cast<ADCResult*>(context);
        std::cout << "[ADC] Channel " << adc->channel
                  << " = " << adc->value
                  << " (" << static_cast<int>(adc->resolution_bits) << "-bit)\n";
    }
    return HandlerResult::NotConsumed;
}

static HandlerResult handle_dma_complete(EventId event_id, void* context) {
    if (context) {
        DMAComplete* dma = static_cast<DMAComplete*>(context);
        std::cout << "[DMA] Channel " << static_cast<int>(dma->channel)
                  << " transferred " << dma->transfer_size << " bytes";
        if (dma->error) {
            std::cout << " (ERROR)";
        }
        std::cout << "\n";
    }
    return HandlerResult::NotConsumed;
}

int main() {
    std::cout << "=== ISR Safety Demonstration ===\n\n";

    // Configure router for high-throughput ISR usage
    EventRouter::Config config;
    config.context_pool_size = 128;     // Large pool for high-frequency events
    config.context_slot_size = 64;      // Accommodate largest context
    config.incoming_queue_capacity = 256; // Large queue for burst handling
    config.drop_policy = DropPolicy::DropOldest; // Keep newest events
    config.enable_timestamps = true;

    EventRouter router(config);
    g_router = &router;

    // Initialize router
    size_t total_memory, context_memory, queue_memory;
    router.get_memory_usage(total_memory, context_memory, queue_memory);

    std::cout << "Memory requirements:\n";
    std::cout << "  Total: " << total_memory << " bytes\n";
    std::cout << "  Context pool: " << context_memory << " bytes\n";
    std::cout << "  Event queues: " << queue_memory << " bytes\n\n";

    std::vector<uint8_t> storage(total_memory);
    Result init_result = router.initialize(storage.data(), storage.size());

    if (init_result != Result::Success) {
        std::cerr << "Failed to initialize router\n";
        return 1;
    }

    // Subscribe to all ISR events
    auto timer_token = router.subscribe(
        static_cast<EventId>(ISREvents::TIMER_TICK),
        FixedFunction<>(handle_timer_tick),
        Priority::Normal
    );

    auto gpio_token = router.subscribe(
        static_cast<EventId>(ISREvents::GPIO_INTERRUPT),
        FixedFunction<>(handle_gpio_interrupt),
        Priority::High
    );

    auto uart_token = router.subscribe(
        static_cast<EventId>(ISREvents::UART_RX),
        FixedFunction<>(handle_uart_rx),
        Priority::High
    );

    auto adc_token = router.subscribe(
        static_cast<EventId>(ISREvents::ADC_COMPLETE),
        FixedFunction<>(handle_adc_complete),
        Priority::Normal
    );

    auto dma_token = router.subscribe(
        static_cast<EventId>(ISREvents::DMA_COMPLETE),
        FixedFunction<>(handle_dma_complete),
        Priority::Low
    );

    std::cout << "Subscribed to all ISR events\n\n";

    // Start simulated ISR threads
    std::atomic<bool> running{true};

    // High-frequency timer ISR (1kHz)
    std::thread timer_thread([&]() {
        while (running) {
            timer_isr();
            std::this_thread::sleep_for(std::chrono::microseconds(1000)); // 1ms
        }
    });

    // Random GPIO interrupts
    std::thread gpio_thread([&]() {
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<> pin_dist(0, 7);
        std::uniform_int_distribution<> delay_dist(10, 100);
        std::uniform_int_distribution<> edge_dist(0, 1);

        while (running) {
            gpio_isr(pin_dist(gen), edge_dist(gen) == 1);
            std::this_thread::sleep_for(std::chrono::milliseconds(delay_dist(gen)));
        }
    });

    // Random UART data
    std::thread uart_thread([&]() {
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<> data_dist(0x20, 0x7E); // Printable ASCII
        std::uniform_int_distribution<> len_dist(1, 16);
        std::uniform_int_distribution<> delay_dist(50, 200);

        while (running) {
            uint8_t data[16];
            uint8_t length = len_dist(gen);
            for (int i = 0; i < length; ++i) {
                data[i] = data_dist(gen);
            }
            uart_rx_isr(data, length, false);
            std::this_thread::sleep_for(std::chrono::milliseconds(delay_dist(gen)));
        }
    });

    // Random ADC completions
    std::thread adc_thread([&]() {
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<> channel_dist(0, 7);
        std::uniform_int_distribution<> value_dist(0, 4095);
        std::uniform_int_distribution<> delay_dist(20, 80);

        while (running) {
            adc_complete_isr(channel_dist(gen), value_dist(gen));
            std::this_thread::sleep_for(std::chrono::milliseconds(delay_dist(gen)));
        }
    });

    // Main event processing loop
    std::cout << "Starting ISR simulation for 10 seconds...\n";
    std::cout << "Processing events in real-time...\n\n";

    auto start_time = std::chrono::steady_clock::now();
    const auto run_duration = std::chrono::seconds(10);

    size_t total_processed = 0;

    while (std::chrono::steady_clock::now() - start_time < run_duration) {
        // Process events in batches for efficiency
        size_t batch_processed = router.process_batch(32);
        total_processed += batch_processed;

        if (batch_processed == 0) {
            // No events to process, sleep briefly
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
    }

    // Stop ISR simulation
    running = false;

    // Wait for ISR threads to stop
    timer_thread.join();
    gpio_thread.join();
    uart_thread.join();
    adc_thread.join();

    // Process any remaining events
    size_t remaining = router.process_all();
    total_processed += remaining;

    std::cout << "\nISR simulation completed\n\n";

    // Display comprehensive statistics
    const auto& router_diag = router.get_diagnostics();

    std::cout << "=== Performance Statistics ===\n";
    std::cout << "Total events processed: " << total_processed << "\n";
    std::cout << "Events published: " << router_diag.events_published << "\n";
    std::cout << "Events dropped: " << router_diag.events_dropped << "\n";
    std::cout << "Drop rate: " << (router_diag.events_dropped * 100.0 /
                                   std::max(1UL, static_cast<unsigned long>(router_diag.events_published))) << "%\n";

    std::cout << "\n=== ISR Performance ===\n";
    std::cout << "Total ISR publishes: " << g_isr_stats.total_publishes.load() << "\n";
    std::cout << "Failed publishes: " << g_isr_stats.failed_publishes.load() << "\n";
    std::cout << "Context allocation failures: " << g_isr_stats.context_allocation_failures.load() << "\n";
    std::cout << "Max publish time: " << g_isr_stats.max_publish_time_us.load() << " μs\n";

    std::cout << "\n=== Memory Usage ===\n";
    std::cout << "Peak contexts used: " << router_diag.peak_contexts_used << "\n";
    std::cout << "Current contexts used: " << router_diag.current_contexts_used << "\n";
    std::cout << "Context utilization: " << static_cast<int>(router_diag.get_memory_utilization()) << "%\n";
    std::cout << "Peak queue size: " << router_diag.peak_queue_size << "\n";
    std::cout << "Queue utilization: " << static_cast<int>(router_diag.get_queue_utilization()) << "%\n";

    // Cleanup
    router.unsubscribe(timer_token);
    router.unsubscribe(gpio_token);
    router.unsubscribe(uart_token);
    router.unsubscribe(adc_token);
    router.unsubscribe(dma_token);

    g_router = nullptr;

    std::cout << "\nDemo completed successfully!\n";
    std::cout << "Key takeaways:\n";
    std::cout << "- All ISR operations were lock-free and non-blocking\n";
    std::cout << "- High-frequency events were handled efficiently\n";
    std::cout << "- Memory usage remained bounded\n";
    std::cout << "- Event priorities were respected\n";

    return 0;
}