idf_component_register(SRCS "main.c" "example.c" "board.c" "media.c" "audio_smoke.c" "afe_wake.c" "p1_ready.c" "p2_transport.c" "p2_dispatch_credential.c" "p2_direct_dispatch.c" "p2_wake_dedupe.c" "p2_direct_dispatch_metrics.c" "p2_media_config.c" "p2_handshake.c" "p2_session_grant.c" "p2_mqtt.c"
                       EMBED_TXTFILES "p2_mqtt_ca.pem"
                       INCLUDE_DIRS ".")
