/*
 * CYD XPT2046 Resistive Touchscreen Driver (Software SPI Bit-Bang)
 * ELEGOO 2.8" ESP32 Touch Display (ESP32-2432S028R / CYD)
 */

#include "cyd_touch.h"
#include "app_config.h"
#include <stdlib.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>
#include <hal/gpio_ll.h>
#include <soc/gpio_struct.h>

LOG_MODULE_REGISTER(cyd_touch, LOG_LEVEL_INF);

/* ESP32 Hardware Pin Mappings */
#define PIN_TOUCH_CLK   25  /* SCLK (gpio0 pin 25) */
#define PIN_TOUCH_MOSI  32  /* DIN  (gpio1 pin 0)  */
#define PIN_TOUCH_CS    33  /* CS   (gpio1 pin 1)  */
#define PIN_TOUCH_IRQ   36  /* PENIRQ (gpio1 pin 4) */
#define PIN_TOUCH_MISO  39  /* DOUT (gpio1 pin 7) */

/* Runtime Screen & Touch Matrix Parameters (Unified Portrait & Landscape) */
static uint16_t s_screen_width  = 240;
static uint16_t s_screen_height = 320;
static uint8_t  s_swap_xy       = 1;
static uint8_t  s_invert_x      = 1;
static uint8_t  s_invert_y      = 0;

static uint16_t s_cal_min_x = 220;
static uint16_t s_cal_max_x = 3800;
static uint16_t s_cal_min_y = 200;
static uint16_t s_cal_max_y = 3850;

static uint16_t s_last_raw_x = 0;
static uint16_t s_last_raw_y = 0;
static uint16_t s_last_z1 = 0;

static uint16_t xpt2046_read_spi(uint8_t cmd)
{
	uint16_t result = 0;

	/* Assert CS (Active Low) */
	gpio_ll_set_level(&GPIO, PIN_TOUCH_CS, 0);
	k_busy_wait(5);

	/* 1. Send 8-bit command byte MSB-first (Clocks 1 to 8) */
	for (int i = 7; i >= 0; i--) {
		gpio_ll_set_level(&GPIO, PIN_TOUCH_MOSI, (cmd >> i) & 1);
		k_busy_wait(2);
		gpio_ll_set_level(&GPIO, PIN_TOUCH_CLK, 1);
		k_busy_wait(2);
		gpio_ll_set_level(&GPIO, PIN_TOUCH_CLK, 0);
		k_busy_wait(2);
	}

	gpio_ll_set_level(&GPIO, PIN_TOUCH_MOSI, 0);

	/* 2. Pulse Clock 9 (XPT2046 conversion BUSY cycle - must discard) */
	gpio_ll_set_level(&GPIO, PIN_TOUCH_CLK, 1);
	k_busy_wait(2);
	gpio_ll_set_level(&GPIO, PIN_TOUCH_CLK, 0);
	k_busy_wait(2);

	/* 3. Read 12-bit data MSB-first (Clocks 10 to 21) */
	for (int i = 11; i >= 0; i--) {
		gpio_ll_set_level(&GPIO, PIN_TOUCH_CLK, 1);
		k_busy_wait(2);
		if (gpio_ll_get_level(&GPIO, PIN_TOUCH_MISO)) {
			result |= (1 << i);
		}
		gpio_ll_set_level(&GPIO, PIN_TOUCH_CLK, 0);
		k_busy_wait(2);
	}

	/* Deassert CS */
	gpio_ll_set_level(&GPIO, PIN_TOUCH_CS, 1);
	k_busy_wait(5);

	return result;
}

static inline uint16_t median3(uint16_t a, uint16_t b, uint16_t c)
{
	if ((a <= b && b <= c) || (c <= b && b <= a)) return b;
	if ((b <= a && a <= c) || (c <= a && a <= b)) return a;
	return c;
}

int cyd_touch_init(void)
{
	const struct device *g0 = DEVICE_DT_GET(DT_NODELABEL(gpio0));
	const struct device *g1 = DEVICE_DT_GET(DT_NODELABEL(gpio1));

	if (!device_is_ready(g0) || !device_is_ready(g1)) {
		LOG_ERR("GPIO controllers not ready for CYD touch");
		return -ENODEV;
	}

	/* Configure via Zephyr GPIO driver:
	 * GPIO 25: CLK  (gpio0 pin 25) -> Output Low
	 * GPIO 32: MOSI (gpio1 pin 0)  -> Output Low
	 * GPIO 33: CS   (gpio1 pin 1)  -> Output High (Deselected)
	 * GPIO 36: IRQ  (gpio1 pin 4)  -> Input
	 * GPIO 39: MISO (gpio1 pin 7)  -> Input
	 */
	int r;
	r = gpio_pin_configure(g0, 25, GPIO_OUTPUT_INACTIVE);
	if (r) LOG_ERR("Failed to configure GPIO25: %d", r);
	r = gpio_pin_configure(g1, 0,  GPIO_OUTPUT_INACTIVE);
	if (r) LOG_ERR("Failed to configure GPIO32: %d", r);
	r = gpio_pin_configure(g1, 1,  GPIO_OUTPUT_ACTIVE);
	if (r) LOG_ERR("Failed to configure GPIO33: %d", r);
	r = gpio_pin_configure(g1, 4,  GPIO_INPUT);
	if (r) LOG_ERR("Failed to configure GPIO36: %d", r);
	r = gpio_pin_configure(g1, 7,  GPIO_INPUT);
	if (r) LOG_ERR("Failed to configure GPIO39: %d", r);

	/* Prime XPT2046 into low-power mode with PENIRQ enabled (0xB0 command) */
	(void)xpt2046_read_spi(0xB0);

	LOG_INF("CYD XPT2046 Bitbang Touch Initialized (CLK=25, MOSI=32, MISO=39, CS=33, IRQ=36)");
	return 0;
}

void cyd_touch_set_orientation(uint8_t orientation)
{
	const char *name;
	if (orientation == APP_ORIENTATION_LANDSCAPE_LEFT) {
		s_screen_width  = 320;
		s_screen_height = 240;
		s_swap_xy       = 0;
		s_invert_x      = 0;
		s_invert_y      = 0;
		name = "Landscape Left (90)";
	} else if (orientation == APP_ORIENTATION_LANDSCAPE_RIGHT) {
		s_screen_width  = 320;
		s_screen_height = 240;
		s_swap_xy       = 0;
		s_invert_x      = 1;
		s_invert_y      = 1;
		name = "Landscape Right (270)";
	} else {
		s_screen_width  = 240;
		s_screen_height = 320;
		s_swap_xy       = 1;
		s_invert_x      = 1;
		s_invert_y      = 0;
		name = "Vertical (Portrait)";
	}
	LOG_INF("CYD Touch orientation updated: %s (%ux%u, swap=%u, invX=%u, invY=%u)",
		name, s_screen_width, s_screen_height, s_swap_xy, s_invert_x, s_invert_y);
}

bool cyd_touch_read(int16_t *out_x, int16_t *out_y)
{
	int irq = gpio_ll_get_level(&GPIO, PIN_TOUCH_IRQ);
	if (irq != 0) {
		s_last_z1 = 0;
		return false; /* PENIRQ high = untouched. Fast-path exit without bit-banging */
	}

	/* Sample Z1 pressure */
	uint16_t z1 = xpt2046_read_spi(0xB0);
	s_last_z1 = z1;

	/* Periodic diagnostic output every 1 second */
	static int64_t s_last_diag = 0;
	int64_t now = k_uptime_get();
	if (now - s_last_diag >= 1000) {
		s_last_diag = now;
		uint16_t diag_x = xpt2046_read_spi(0x90);
		uint16_t diag_y = xpt2046_read_spi(0xD0);
		LOG_INF("Touch Diag: IRQ=%d, Z1=%u, raw_x=%u, raw_y=%u",
			irq, z1, diag_x, diag_y);
	}

	/* Fast-path rejection for open-circuit untouched display:
	 * On Board 2, untouched open-air reads Z1 = 0, raw_x = 4095.
	 * Even the lightest stylus touch on the left edge produces Z1 >= 18.
	 */
	if (z1 < 15) {
		return false;
	}

	/* Read X (0x90) and Y (0xD0) with 3-sample median filtering */
	uint16_t x_samples[3];
	uint16_t y_samples[3];

	for (int i = 0; i < 3; i++) {
		x_samples[i] = xpt2046_read_spi(0x90);
		y_samples[i] = xpt2046_read_spi(0xD0);
	}

	uint16_t raw_x = median3(x_samples[0], x_samples[1], x_samples[2]);
	uint16_t raw_y = median3(y_samples[0], y_samples[1], y_samples[2]);

	/* Sample stability check: reject transient electrical noise and open-bus flutter */
	int diff_x0 = abs((int)x_samples[0] - (int)x_samples[1]);
	int diff_x1 = abs((int)x_samples[1] - (int)x_samples[2]);
	int diff_y0 = abs((int)y_samples[0] - (int)y_samples[1]);
	int diff_y1 = abs((int)y_samples[1] - (int)y_samples[2]);

	if ((diff_x0 > 120 && diff_x1 > 120) || (diff_y0 > 120 && diff_y1 > 120)) {
		return false;
	}

	s_last_raw_x = raw_x;
	s_last_raw_y = raw_y;

	/* Active digitizer bounds check:
	 * Rejects Board 1 floating open-circuit readings (~135, ~203)
	 * and Board 2 floating rail readings (4095).
	 */
	if (raw_x < 220 || raw_x > 3950 || raw_y < 180 || raw_y > 3950) {
		return false;
	}

	/* Map raw ADC coordinates to active screen dimensions */
	int32_t sx, sy;
	if (s_swap_xy) {
		sx = (int32_t)(raw_y - s_cal_min_y) * s_screen_width / (s_cal_max_y - s_cal_min_y);
		sy = (int32_t)(raw_x - s_cal_min_x) * s_screen_height / (s_cal_max_x - s_cal_min_x);
	} else {
		sx = (int32_t)(raw_x - s_cal_min_x) * s_screen_width / (s_cal_max_x - s_cal_min_x);
		sy = (int32_t)(raw_y - s_cal_min_y) * s_screen_height / (s_cal_max_y - s_cal_min_y);
	}

	if (s_invert_x) {
		sx = (s_screen_width - 1) - sx;
	}
	if (s_invert_y) {
		sy = (s_screen_height - 1) - sy;
	}

	/* Clamp to display boundaries */
	if (sx < 0) sx = 0;
	if (sx > (s_screen_width - 1)) sx = (s_screen_width - 1);
	if (sy < 0) sy = 0;
	if (sy > (s_screen_height - 1)) sy = (s_screen_height - 1);

	*out_x = (int16_t)sx;
	*out_y = (int16_t)sy;

	static int64_t s_last_touch_log = 0;
	if (now - s_last_touch_log >= 250) {
		s_last_touch_log = now;
		LOG_INF("CYD Touch [PRESSED]: raw_x=%u raw_y=%u z1=%u -> screen(%d, %d)",
			raw_x, raw_y, z1, *out_x, *out_y);
	}

	return true;
}

void cyd_touch_get_raw(uint16_t *raw_x, uint16_t *raw_y, uint16_t *z1)
{
	if (raw_x) *raw_x = s_last_raw_x;
	if (raw_y) *raw_y = s_last_raw_y;
	if (z1) *z1 = s_last_z1;
}

void cyd_touch_set_calibration(uint16_t min_x, uint16_t max_x, uint16_t min_y, uint16_t max_y)
{
	s_cal_min_x = min_x;
	s_cal_max_x = max_x;
	s_cal_min_y = min_y;
	s_cal_max_y = max_y;
}

void cyd_touch_get_calibration(uint16_t *min_x, uint16_t *max_x, uint16_t *min_y, uint16_t *max_y)
{
	if (min_x) *min_x = s_cal_min_x;
	if (max_x) *max_x = s_cal_max_x;
	if (min_y) *min_y = s_cal_min_y;
	if (max_y) *max_y = s_cal_max_y;
}
