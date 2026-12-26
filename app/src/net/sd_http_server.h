/*
 * Lightweight HTTP CSV Log Offloader Header
 * ELEGOO 2.8" ESP32 CYD (ESP32-2432S028R) + Sensirion SEN69C Probe
 */

#ifndef SD_HTTP_SERVER_H_
#define SD_HTTP_SERVER_H_

#include <stdbool.h>

/**
 * @brief Initialize the HTTP Web Server on TCP Port 80.
 */
void sd_http_server_init(void);

/**
 * @brief Non-blocking poll & process for incoming HTTP requests (called from net thread).
 */
void sd_http_server_process(void);

/**
 * @brief Return true while a non-blocking dashboard HTTP stream is active.
 */
bool sd_http_server_has_active_stream(void);

#endif /* SD_HTTP_SERVER_H_ */
