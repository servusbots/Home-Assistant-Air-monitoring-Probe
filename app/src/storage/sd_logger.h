/*
 * MicroSD Offline FIFO CSV Data Logger Header
 * ELEGOO 2.8" ESP32 CYD (ESP32-2432S028R) + Sensirion SEN69C Probe
 */

#ifndef SD_LOGGER_H_
#define SD_LOGGER_H_

#include "app_config.h"
#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Initialize the SD card logger module, mount FatFS at /SD: and ensure /SD:/LOGS exists.
 */
int sd_logger_init(void);

/**
 * @brief Check if the MicroSD card is mounted and ready for file operations.
 */
bool sd_logger_is_mounted(void);

/**
 * @brief Get free space on the MicroSD card in megabytes.
 */
uint32_t sd_logger_get_free_space_mb(void);

/**
 * @brief Export all CSV files over UART (115200 baud) for zero-disassembly PC offload.
 */
void sd_logger_dump_logs_to_uart(void);

#endif /* SD_LOGGER_H_ */
