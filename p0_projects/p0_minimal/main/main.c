#include "esp_log.h"
#include "board.h"
#include "esp_netif_sntp.h"
#include "example.h"
#include "livekit_example_utils.h"
#include "media.h"
#include "audio_smoke.h"
#include "afe_wake.h"

#include "livekit.h"

void app_main(void)
{
    esp_log_level_set("*", ESP_LOG_INFO);

    livekit_system_init();
    board_init();
#if CONFIG_LK_EXAMPLE_AUDIO_SMOKE
    audio_smoke_run();
#endif
    afe_wake_init();
    afe_wake_set_callback(handle_wake_detected);
    media_init();
    log_memory_info("after_media_init");
    esp_sntp_config_t sntp_config = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(2,
        ESP_SNTP_SERVER_LIST("time.google.com", "pool.ntp.org"));
    esp_netif_sntp_init(&sntp_config);

    if (lk_example_network_connect()) {
        log_memory_info("after_wifi_connect");
        join_room(); // See example.c
    }
}
