#include <stdint.h>
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_err.h"

constexpr gpio_num_t FAN_PIN = GPIO_NUM_13;
constexpr gpio_num_t LED_PIN = GPIO_NUM_4;
constexpr bool RELAY_ACTIVE_HIGH = true;
constexpr bool DEBUG_MODE = true;
constexpr uint64_t SECOND = 1000000ULL;
constexpr uint64_t MINUTE = 60 * SECOND;
constexpr uint64_t HOUR = 60 * MINUTE;
constexpr uint64_t FAN_PERIOD = DEBUG_MODE ? 20 * SECOND : HOUR;
constexpr uint64_t FAN_WORK_TIME = DEBUG_MODE ? 5 * SECOND : 15 * MINUTE;

static_assert(
    FAN_WORK_TIME > 0 && FAN_WORK_TIME < FAN_PERIOD,
    "Invalid fan timing configuration"
);

static const char *TAG = "FAN";
static esp_timer_handle_t period_timer = nullptr;
static esp_timer_handle_t fan_off_timer = nullptr;
static bool fan_running = false;
static uint32_t cycle_counter = 0;

static void fan_set(bool state)
{
    gpio_set_level(
        FAN_PIN,
        state == RELAY_ACTIVE_HIGH ? 1 : 0
    );

    gpio_set_level(LED_PIN, state ? 1 : 0);

    fan_running = state;
}

static void gpio_init()
{
    gpio_config_t config = {};

    config.pin_bit_mask = (1ULL << FAN_PIN) | (1ULL << LED_PIN);

    config.mode = GPIO_MODE_OUTPUT;
    config.pull_up_en = GPIO_PULLUP_DISABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;

    ESP_ERROR_CHECK(gpio_config(&config));

    fan_set(false);
}

static void fan_off_callback(void *arg)
{
    fan_set(false);

    ESP_LOGI(TAG, "Fan OFF");
}

static void fan_on_callback(void *arg)
{
    if (fan_running)
    {
        ESP_LOGW(TAG, "Fan is already running");
        return;
    }

    fan_set(true);

    esp_err_t result = esp_timer_start_once(
        fan_off_timer,
        FAN_WORK_TIME
    );

    if (result != ESP_OK)
    {
        fan_set(false);

        ESP_LOGE(
            TAG,
            "Failed to start OFF timer: %s",
            esp_err_to_name(result)
        );

        return;
    }

    cycle_counter++;

    ESP_LOGI(
        TAG,
        "Fan ON | Cycle #%lu",
        static_cast<unsigned long>(cycle_counter)
    );
}

static void timers_init()
{
    esp_timer_create_args_t off_args = {};

    off_args.callback = fan_off_callback;
    off_args.dispatch_method = ESP_TIMER_TASK;
    off_args.name = "fan_off";

    ESP_ERROR_CHECK(
        esp_timer_create(
            &off_args,
            &fan_off_timer
        )
    );

    esp_timer_create_args_t period_args = {};

    period_args.callback = fan_on_callback;
    period_args.dispatch_method = ESP_TIMER_TASK;
    period_args.name = "fan_period";
    period_args.skip_unhandled_events = true;

    ESP_ERROR_CHECK(
        esp_timer_create(
            &period_args,
            &period_timer
        )
    );

    ESP_ERROR_CHECK(
        esp_timer_start_periodic(
            period_timer,
            FAN_PERIOD
        )
    );
}

extern "C" void app_main(void)
{
    gpio_init();
    timers_init();

    ESP_LOGI(TAG, "Fan controller initialized");

    ESP_LOGI(
        TAG,
        "Mode: %s",
        DEBUG_MODE ? "DEBUG" : "NORMAL"
    );

    fan_on_callback(nullptr);
}
