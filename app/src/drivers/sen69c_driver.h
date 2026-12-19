/*
 * Sensirion SEN69C (SEN6x Series) I2C Driver for Zephyr RTOS
 * Communicates over CN1 (GPIO27 SDA, GPIO22 SCL) at I2C Address 0x6B
 */

#ifndef SEN69C_DRIVER_H_
#define SEN69C_DRIVER_H_

#include "app_config.h"

/**
 * @brief Initialize the Sensirion SEN69C sensor on I2C0 (0x6B), apply thermal
 *        compensation offset, and start continuous measurement mode.
 * @param temp_offset_mc Temperature offset in milli-Celsius (e.g. -1200 for -1.2C).
 * @return 0 on success, negative errno code on failure.
 */
int sen69c_init(int16_t temp_offset_mc);

/**
 * @brief Poll all 10 environmental channels from the SEN69C, verify CRC-8 on
 *        every 16-bit word, and compute smart appliance demand outputs
 *        (air purifier, ventilation fan, AC cooling, and alert level).
 * @param out_sample Pointer to output sample structure.
 * @param temp_offset_mc Active software temperature offset in milli-Celsius.
 * @return 0 on success, negative errno on I2C or CRC failure.
 */
int sen69c_read_sample(struct sen69c_sample *out_sample, int16_t temp_offset_mc);

/**
 * @brief Start or stop continuous measurement on the SEN69C (used when entering
 *        or leaving POWER_MODE_OFF to shut down the internal fan and heaters).
 * @param enable True to start continuous measurement (0x0021), false to stop (0x0104).
 * @return 0 on success, negative errno on failure.
 */
int sen69c_set_measurement_active(bool enable);

/**
 * @brief Trigger the SEN69C 10-second high-speed fan self-cleaning cycle (0x5607).
 * @return 0 on success, negative errno on failure.
 */
int sen69c_start_fan_cleaning(void);

/**
 * @brief Mark the 10-second fan self-cleaning cycle complete and resume normal polling.
 */
void sen69c_finish_fan_cleaning(void);

/**
 * @brief Non-blocking start of the integrated SHT4x 200mW heater pulse (0x6765):
 *        enters Idle mode (0x0104) and issues 0x6765 without blocking the UI thread.
 *        Caller must invoke sen69c_finish_sht_heater_pulse() after cooldown (~21.3s).
 * @return 0 on success, negative errno on failure.
 */
int sen69c_start_sht_heater_pulse(void);

/**
 * @brief Complete the SHT4x anti-creep heater cooldown and restart continuous
 *        measurement (0x0021).
 * @return 0 on success, negative errno on failure.
 */
int sen69c_finish_sht_heater_pulse(void);

/**
 * @brief Activate the integrated SHT4x 200mW heater for 1s (0x6765) in Idle mode
 *        to remove high-humidity polymer creep (>90% RH) per Sensirion AN D1,
 *        then wait 20s for thermal dissipation before resuming continuous measurement.
 * @return 0 on success, negative errno on failure.
 */
int sen69c_activate_sht_heater(void);

/**
 * @brief Read the 32-bit SEN69C Device Status register (0xD206) for electronic
 *        self-testing of the PM laser, 4000 RPM fan, CO2, VOC/NOx, HCHO, and RHT
 *        subcomponents per Sensirion Testing & Evaluation Guide D1 (Section 5).
 * @param out_status_flags Pointer to store the 32-bit status word (0 = all healthy).
 * @return 0 on success, negative errno on I2C or CRC failure.
 */
int sen69c_read_device_status(uint32_t *out_status_flags);

/**
 * @brief Append a newly validated sample into the 10-channel circular history
 *        ring buffer for Screen 2's multi-sensor line graph.
 */
void sen69c_history_push(struct sensor_history_ring *ring,
			 const struct sen69c_sample *sample);

/**
 * @brief Acquire the shared CN3/SPI3 bus mutex and route GPIO 18 to the SPI3
 *        hardware clock output (VSPICLK_OUT_IDX) while holding I2C SDA high.
 *        Must be called before any MicroSD filesystem (FATFS/SDHC) operation.
 */
void sen69c_spi3_bus_lock(void);

/**
 * @brief Release GPIO 18 back to open-drain pull-up idle state (while SD_CS is
 *        HIGH) and unlock the shared CN3/SPI3 bus mutex.
 */
void sen69c_spi3_bus_unlock(void);

#endif /* SEN69C_DRIVER_H_ */

