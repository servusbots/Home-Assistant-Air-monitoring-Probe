/*
 * CYD XPT2046 Resistive Touchscreen Driver (Software SPI Bit-Bang)
 * ELEGOO 2.8" ESP32 Touch Display (ESP32-2432S028R / CYD)
 *
 * Pinout:
 *   T_CLK:  GPIO 25 (gpio0, pin 25)
 *   T_MOSI: GPIO 32 (gpio1, pin 0)
 *   T_CS:   GPIO 33 (gpio1, pin 1)
 *   T_IRQ:  GPIO 36 (gpio1, pin 4)
 *   T_MISO: GPIO 39 (gpio1, pin 7)
 */

#ifndef CYD_TOUCH_H_
#define CYD_TOUCH_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize the CYD XPT2046 touch hardware via software SPI.
 *
 * @return 0 on success, negative errno on failure.
 */
int cyd_touch_init(void);

/**
 * @brief Read touch coordinates and pressure from XPT2046.
 *
 * @param out_x Pointer to receive mapped screen X coordinate (0..319).
 * @param out_y Pointer to receive mapped screen Y coordinate (0..239).
 * @return true if screen is pressed with valid coordinates, false otherwise.
 */
bool cyd_touch_read(int16_t *out_x, int16_t *out_y);

/**
 * @brief Configure physical touch mapping orientation.
 *
 * @param orientation enum app_display_orientation (0=Portrait/Vertical,
 *                    1=Landscape Right 270 deg, 2=Landscape Left 90 deg).
 */
void cyd_touch_set_orientation(uint8_t orientation);

/**
 * @brief Get latest raw touch readings (for on-screen diagnostic/calibration tool).
 */
void cyd_touch_get_raw(uint16_t *raw_x, uint16_t *raw_y, uint16_t *z1);

/**
 * @brief Set calibration parameters for XPT2046 resistive screen.
 */
void cyd_touch_set_calibration(uint16_t min_x, uint16_t max_x, uint16_t min_y, uint16_t max_y);

/**
 * @brief Get current calibration parameters.
 */
void cyd_touch_get_calibration(uint16_t *min_x, uint16_t *max_x, uint16_t *min_y, uint16_t *max_y);

#ifdef __cplusplus
}
#endif

#endif /* CYD_TOUCH_H_ */

