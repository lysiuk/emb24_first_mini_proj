#include <stdint.h>
#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

constexpr adc_channel_t LDR_CHANNEL = ADC_CHANNEL_8;
constexpr gpio_num_t LED_PIN = GPIO_NUM_13;
constexpr uint32_t SAMPLE_INTERVAL_MS = 100;
constexpr uint8_t SMA_WINDOW_SIZE = 10;
constexpr int DARK_THRESHOLD = 1500;
constexpr int LIGHT_THRESHOLD = 2000;

static_assert(DARK_THRESHOLD < LIGHT_THRESHOLD);
static_assert(SMA_WINDOW_SIZE > 0);

static const char *TAG = "LDR";
static adc_oneshot_unit_handle_t adc_handle = nullptr;
static bool led_state = false;

class SMAFilter
{
private:
    int buffer[SMA_WINDOW_SIZE] = {};
    uint8_t index = 0;
    uint8_t count = 0;
    int32_t sum = 0;

public:
    int update(int value)
    {
        sum -= buffer[index];

        buffer[index] = value;
        sum += value;

        index = (index + 1) % SMA_WINDOW_SIZE;

        if (count < SMA_WINDOW_SIZE)
        {
            count++;
        }

        return sum / count;
    }
};

static SMAFilter sma_filter;

static void led_init()
{
    gpio_config_t config = {};

    config.pin_bit_mask = (1ULL << LED_PIN);
    config.mode = GPIO_MODE_OUTPUT;
    config.pull_up_en = GPIO_PULLUP_DISABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;

    ESP_ERROR_CHECK(gpio_config(&config));
    ESP_ERROR_CHECK(gpio_set_level(LED_PIN, 0));
}

static void led_set(bool state)
{
    ESP_ERROR_CHECK(gpio_set_level(LED_PIN, state ? 1 : 0));

    led_state = state;

    ESP_LOGI(TAG, "LED: %s", state ? "ON" : "OFF");
}

static void adc_init()
{
    adc_oneshot_unit_init_cfg_t unit_config = {};

    unit_config.unit_id = ADC_UNIT_1;
    unit_config.ulp_mode = ADC_ULP_MODE_DISABLE;

    ESP_ERROR_CHECK(
        adc_oneshot_new_unit(&unit_config, &adc_handle)
    );

    adc_oneshot_chan_cfg_t channel_config = {};

    channel_config.bitwidth = ADC_BITWIDTH_12;
    channel_config.atten = ADC_ATTEN_DB_12;

    ESP_ERROR_CHECK(
        adc_oneshot_config_channel(
            adc_handle,
            LDR_CHANNEL,
            &channel_config
        )
    );
}

static void update_led(int filtered_value)
{
    if (!led_state && filtered_value <= DARK_THRESHOLD)
    {
        led_set(true);
    }

    else if (led_state && filtered_value >= LIGHT_THRESHOLD)
    {
        led_set(false);
    }
}

extern "C" void app_main(void)
{
    led_init();
    adc_init();

    ESP_LOGI(TAG, "LDR monitoring started");
    ESP_LOGI(TAG, "SMA window: %d", SMA_WINDOW_SIZE);
    ESP_LOGI(TAG, "Dark threshold: %d", DARK_THRESHOLD);
    ESP_LOGI(TAG, "Light threshold: %d", LIGHT_THRESHOLD);

    TickType_t last_wake_time = xTaskGetTickCount();

    while (true)
    {
        int raw_value = 0;

        esp_err_t result = adc_oneshot_read(
            adc_handle,
            LDR_CHANNEL,
            &raw_value
        );

        if (result == ESP_OK)
        {
            int filtered_value = sma_filter.update(raw_value);

            update_led(filtered_value);

            ESP_LOGI(
                TAG,
                "RAW: %4d | SMA: %4d | LED: %s",
                raw_value,
                filtered_value,
                led_state ? "ON" : "OFF"
            );
        }
        else
        {
            ESP_LOGE(
                TAG,
                "ADC read failed: %s",
                esp_err_to_name(result)
            );
        }

        vTaskDelayUntil(
            &last_wake_time,
            pdMS_TO_TICKS(SAMPLE_INTERVAL_MS)
        );
    }
}