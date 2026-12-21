#include "esp_log.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "codec_init.h"
#include "codec_board.h"
#include "board.h"

static const char *TAG = "board";

#define BOARD_CODEC_POWER_PIN      GPIO_NUM_48
#define BOARD_PA_EN_PIN            GPIO_NUM_15
#define BOARD_POWER_CTRL_PIN       GPIO_NUM_9
#define BOARD_LCD_BACKLIGHT_PIN    GPIO_NUM_44
#define BOARD_ES8311_ADDR          0x18
#define BOARD_ES7210_ADDR          0x40

static void board_power_init(void)
{
    gpio_set_level(BOARD_CODEC_POWER_PIN, 1);
    gpio_set_level(BOARD_POWER_CTRL_PIN, 0);
    gpio_set_level(BOARD_LCD_BACKLIGHT_PIN, 0);
    gpio_set_level(BOARD_PA_EN_PIN, 0);

    gpio_config_t outputs = {
        .pin_bit_mask = (1ULL << BOARD_CODEC_POWER_PIN) | (1ULL << BOARD_POWER_CTRL_PIN) |
                        (1ULL << BOARD_LCD_BACKLIGHT_PIN) | (1ULL << BOARD_PA_EN_PIN),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&outputs);
    vTaskDelay(pdMS_TO_TICKS(50));
}

static void board_probe_codecs(void)
{
    i2c_master_bus_handle_t bus = (i2c_master_bus_handle_t)get_i2c_bus_handle(0);
    if (bus == NULL) {
        ESP_LOGE(TAG, "Audio I2C bus not available");
        return;
    }
    esp_err_t dac = i2c_master_probe(bus, BOARD_ES8311_ADDR, 50);
    esp_err_t adc = i2c_master_probe(bus, BOARD_ES7210_ADDR, 50);
    ESP_LOGI(TAG, "Codec probe ES8311=0x%02x:%s ES7210=0x%02x:%s",
             BOARD_ES8311_ADDR, esp_err_to_name(dac),
             BOARD_ES7210_ADDR, esp_err_to_name(adc));
}

void board_init()
{
    ESP_LOGI(TAG, "Initializing board");

    board_power_init();

    // Initialize codec board
    set_codec_board_type(CONFIG_LK_EXAMPLE_CODEC_BOARD_TYPE);
    codec_init_cfg_t cfg = {
        .in_mode = CODEC_I2S_MODE_TDM,
        .in_use_tdm = true,
        .reuse_dev = false
    };
    int ret = init_codec(&cfg);
    ESP_LOGI(TAG, "init_codec ret=%d", ret);
    board_probe_codecs();
}
