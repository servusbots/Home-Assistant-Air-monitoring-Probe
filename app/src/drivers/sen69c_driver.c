/*
 * Sensirion SEN69C (SEN6x Flagship 10-in-1 Sensor) I2C Driver Implementation
 * Includes CRC-8 verification and Smart Appliance Demand Evaluation
 * (Air Purifiers, Ventilation Fans, AC Units & HASS Alert Thresholds)
 */

#include "sen69c_driver.h"
#include <math.h>
#include <hal/gpio_ll.h>
#include <soc.h>
#include <soc/gpio_sig_map.h>
#include <soc/gpio_struct.h>
#include <soc/io_mux_reg.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>

LOG_MODULE_REGISTER(sen69c_drv, LOG_LEVEL_INF);

#define SEN69C_I2C_ADDR 0x6B

/* Sensirion SEN6x / SEN69C 16-Bit I2C Command Codes */
#define SEN69C_CMD_START_CONTINUOUS 0x0021
#define SEN69C_CMD_STOP_MEASUREMENT 0x0104
#define SEN69C_CMD_DATA_READY 0x0202
#define SEN69C_CMD_READ_MEASURED_SEN69C                                        \
  0x04B5 /* Official SEN69C Read (PM, RH/T, VOC, NOx, HCHO, CO2) */
#define SEN69C_CMD_READ_MEASURED_SEN66                                         \
  0x0300 /* Official SEN66 Read (PM, RH/T, VOC, NOx, CO2) */
#define SEN69C_CMD_TEMP_OFFSET_PARAMS 0x60B2
#define SEN69C_CMD_START_FAN_CLEANING 0x5607
#define SEN69C_CMD_ACTIVATE_SHT_HEATER 0x6765
#define SEN69C_CMD_GET_SHT_HEATER_MEAS 0x6790
#define SEN69C_CMD_READ_DEVICE_STATUS 0xD206
#define SEN69C_CMD_DEVICE_RESET 0xD304

/* 10-Sensor Metadata & Signature Color Table (Shared Across UI & HASS) */
const struct sensor_meta g_sensor_meta[SENSOR_COUNT] = {
    [SENSOR_CO2] =
        {
            .id = SENSOR_CO2,
            .short_name = "CO2",
            .full_name = "Carbon Dioxide",
            .unit_str = "ppm",
            .hass_object_id = "co2",
            .hass_device_class = "carbon_dioxide",
            .color_hex = 0x00E5FF, /* Electric Cyan */
            .graph_min = 400.0f,
            .graph_max = 2000.0f,
            .warn_threshold = 1000.0f,
            .alert_threshold = 2000.0f,
            .decimals = 0,
        },
    [SENSOR_PM2_5] =
        {
            .id = SENSOR_PM2_5,
            .short_name = "PM2.5",
            .full_name = "PM <2.5 Fine Dust",
            .unit_str = "ug/m3",
            .hass_object_id = "pm2_5",
            .hass_device_class = "pm25",
            .color_hex = 0xFF9100, /* Vivid Amber */
            .graph_min = 0.0f,
            .graph_max = 50.0f,
            .warn_threshold = 12.0f,
            .alert_threshold = 35.5f,
            .decimals = 1,
        },
    [SENSOR_HCHO] =
        {
            .id = SENSOR_HCHO,
            .short_name = "HCHO",
            .full_name = "Formaldehyde",
            .unit_str = "ppb",
            .hass_object_id = "formaldehyde",
            .hass_device_class = NULL,
            .color_hex = 0xFF4081, /* Neon Magenta */
            .graph_min = 0.0f,
            .graph_max = 150.0f,
            .warn_threshold = 80.0f,
            .alert_threshold = 100.0f,
            .decimals = 1,
        },
    [SENSOR_VOC_IDX] =
        {
            .id = SENSOR_VOC_IDX,
            .short_name = "VOC",
            .full_name = "VOC Index",
            .unit_str = "idx",
            .hass_object_id = "voc_index",
            .hass_device_class = "aqi",
            .color_hex = 0x76FF03, /* Lime Green */
            .graph_min = 0.0f,
            .graph_max = 300.0f,
            .warn_threshold = 150.0f,
            .alert_threshold = 250.0f,
            .decimals = 0,
        },
    [SENSOR_NOX_IDX] =
        {
            .id = SENSOR_NOX_IDX,
            .short_name = "NOx",
            .full_name = "NOx Index",
            .unit_str = "idx",
            .hass_object_id = "nox_index",
            .hass_device_class = "aqi",
            .color_hex = 0xE040FB, /* Vivid Violet */
            .graph_min = 0.0f,
            .graph_max = 100.0f,
            .warn_threshold = 15.0f,
            .alert_threshold = 50.0f,
            .decimals = 0,
        },
    [SENSOR_TEMP] =
        {
            .id = SENSOR_TEMP,
            .short_name = "Temp",
            .full_name = "Temperature",
            .unit_str = "C",
            .hass_object_id = "temperature",
            .hass_device_class = "temperature",
            .color_hex = 0xFF5252, /* Coral Red */
            .graph_min = 15.0f,
            .graph_max = 35.0f,
            .warn_threshold =
                0.0f, /* Zero alert - strictly environmental telemetry */
            .alert_threshold = 0.0f,
            .decimals = 1,
        },
    [SENSOR_HUMIDITY] =
        {
            .id = SENSOR_HUMIDITY,
            .short_name = "Humid",
            .full_name = "Relative Humidity",
            .unit_str = "%RH",
            .hass_object_id = "humidity",
            .hass_device_class = "humidity",
            .color_hex = 0x40C4FF, /* Sky Blue */
            .graph_min = 20.0f,
            .graph_max = 80.0f,
            .warn_threshold =
                0.0f, /* Zero alert - strictly environmental telemetry */
            .alert_threshold = 0.0f,
            .decimals = 0,
        },
    [SENSOR_PM1_0] =
        {
            .id = SENSOR_PM1_0,
            .short_name = "PM1.0",
            .full_name = "PM <1.0 Ultrafine",
            .unit_str = "ug/m3",
            .hass_object_id = "pm1_0",
            .hass_device_class = "pm1",
            .color_hex = 0xFFEA00, /* Bright Yellow */
            .graph_min = 0.0f,
            .graph_max = 35.0f,
            .warn_threshold = 10.0f,
            .alert_threshold = 25.0f,
            .decimals = 1,
        },
    [SENSOR_PM4_0] =
        {
            .id = SENSOR_PM4_0,
            .short_name = "PM4.0",
            .full_name = "PM <4.0 Respirable",
            .unit_str = "ug/m3",
            .hass_object_id = "pm4_0",
            .hass_device_class = NULL,
            .color_hex = 0x1DE9B6, /* Aqua Teal */
            .graph_min = 0.0f,
            .graph_max = 60.0f,
            .warn_threshold = 25.0f,
            .alert_threshold = 50.0f,
            .decimals = 1,
        },
    [SENSOR_PM10_0] =
        {
            .id = SENSOR_PM10_0,
            .short_name = "PM10",
            .full_name = "PM <10.0 Coarse",
            .unit_str = "ug/m3",
            .hass_object_id = "pm10_0",
            .hass_device_class = "pm10",
            .color_hex = 0xB388FF, /* Soft Lavender */
            .graph_min = 0.0f,
            .graph_max = 100.0f,
            .warn_threshold = 45.0f,
            .alert_threshold = 100.0f,
            .decimals = 1,
        },
};

static const struct device *s_gpio0_dev;
static const struct device *s_gpio1_dev;
K_MUTEX_DEFINE(s_i2c_mutex);
static volatile bool s_maint_in_progress;
static bool s_measurement_started;
static int64_t s_meas_started_at_ms;
static bool s_pins_locked;
static bool s_spi3_used_since_last_i2c;
static int s_spi3_lock_depth;
static gpio_pin_t s_sda_pin = 27;
static gpio_pin_t s_scl_pin = 18;
static bool s_assist_pullup;

/*
 * Sensirion SEN6x / SEN69C I2C Timing (10 kHz ultra-margin timing):
 * - Hold time after SCL falling edge (t_HD;DAT): 15 us (Datasheet min: 0.9 us)
 * - Setup time before SCL rising edge (t_SU;DAT): 35 us (allows 45k internal
 * pull-up full rise)
 * - SCL high period (t_HIGH): 50 us
 */
#define I2C_HOLD_US 15
#define I2C_SETUP_US 35
#define I2C_HIGH_US 50

static void sw_i2c_configure_pins(gpio_pin_t sda, gpio_pin_t scl) {
  /*
   * Passing GPIO_OUTPUT_HIGH is required on ESP32 so gpio_esp32 configures
   * RTC IO MUX pull-ups (GPIO 27 is RTC_GPIO17) and routes SIG_GPIO_OUT_IDX
   * while holding the pin HIGH (glitch-free).
   */
  gpio_pin_configure(s_gpio0_dev, sda,
                     GPIO_INPUT | GPIO_OUTPUT_HIGH | GPIO_PULL_UP);
  gpio_pin_configure(s_gpio0_dev, scl,
                     GPIO_INPUT | GPIO_OUTPUT_HIGH | GPIO_PULL_UP);
  gpio_ll_input_enable(&GPIO, sda);
  gpio_ll_input_enable(&GPIO, scl);
  /* Disable output driver first while latch is still 1, then pre-load 0 into
   * output register */
  gpio_ll_output_disable(&GPIO, sda);
  gpio_ll_output_disable(&GPIO, scl);
  gpio_ll_set_level(&GPIO, sda, 0);
  gpio_ll_set_level(&GPIO, scl, 0);
  k_busy_wait(50);
}

void sen69c_spi3_bus_lock(void) {
  k_mutex_lock(&s_i2c_mutex, K_FOREVER);
  if (s_spi3_lock_depth++ == 0) {
    /* Hold I2C SDA pin (GPIO 27) released HIGH so SEN69C never sees a START
     * condition */
    if (s_gpio0_dev) {
      gpio_pin_configure(s_gpio0_dev, 27, GPIO_INPUT | GPIO_PULL_UP);
      /* Keep GPIO 22 held HIGH (3.3V) so White CYD Plus MHP5050RGBDT LED is
       * never disturbed */
      gpio_pin_configure(s_gpio0_dev, 22, GPIO_OUTPUT_HIGH);
      gpio_pin_set_raw(s_gpio0_dev, 22, 1);
    } else {
      gpio_ll_output_disable(&GPIO, 27);
    }

    /* Connect GPIO 18 to SPI3 (VSPI) hardware clock output (VSPICLK_OUT_IDX =
     * 63) */
    gpio_ll_iomux_func_sel(GPIO_PIN_MUX_REG[18], PIN_FUNC_GPIO);
    gpio_ll_od_disable(&GPIO, 18);
    gpio_ll_output_enable(&GPIO, 18);
    gpio_ll_input_enable(&GPIO, 18);
    esp_rom_gpio_matrix_out(18, VSPICLK_OUT_IDX, false, false);
    s_spi3_used_since_last_i2c = true;
    k_busy_wait(10);
  }
}

void sen69c_spi3_bus_unlock(void) {
  if (--s_spi3_lock_depth <= 0) {
    s_spi3_lock_depth = 0;
    k_busy_wait(10);
    /* Return GPIO 18 to open-drain pull-up HIGH while SD_CS (GPIO 5) is
     * deasserted HIGH */
    if (s_gpio0_dev) {
      gpio_pin_configure(s_gpio0_dev, 18,
                         GPIO_INPUT | GPIO_OUTPUT_HIGH | GPIO_PULL_UP);
    }
    gpio_ll_input_enable(&GPIO, 18);
    gpio_ll_output_disable(&GPIO, 18);
    gpio_ll_set_level(&GPIO, 18, 0);
    esp_rom_gpio_matrix_out(18, SIG_GPIO_OUT_IDX, false, false);
  }
  k_mutex_unlock(&s_i2c_mutex);
}

static inline void sda_high(void) {
  gpio_ll_output_disable(&GPIO,
                         s_sda_pin); /* Hi-Z: 10k resistor pulls to 3.3V */
}

static inline void sda_release(void) {
  gpio_ll_output_disable(&GPIO,
                         s_sda_pin); /* Hi-Z: 10k resistor pulls to 3.3V */
}

static inline void sda_low(void) {
  gpio_ll_set_level(&GPIO, s_sda_pin, 0);
  gpio_ll_output_enable(&GPIO, s_sda_pin); /* Actively drive to GND */
}

static inline int sda_read(void) { return gpio_ll_get_level(&GPIO, s_sda_pin); }

static inline void scl_high(void) {
  gpio_ll_output_disable(&GPIO,
                         s_scl_pin); /* Hi-Z: 10k resistor pulls to 3.3V */
  k_busy_wait(3);
  /* Support I2C slave clock stretching up to 5000 us */
  int timeout = 5000;
  while (gpio_ll_get_level(&GPIO, s_scl_pin) == 0 && timeout-- > 0) {
    k_busy_wait(1);
  }
}

static inline void scl_low(void) {
  gpio_ll_set_level(&GPIO, s_scl_pin, 0);
  gpio_ll_output_enable(&GPIO, s_scl_pin); /* Actively drive to GND */
}

static void sw_i2c_bus_recover(void) {
  sda_release();
  k_busy_wait(I2C_SETUP_US);
  for (int i = 0; i < 9; i++) {
    scl_low();
    k_busy_wait(I2C_HOLD_US + I2C_SETUP_US);
    scl_high();
    k_busy_wait(I2C_HIGH_US);
  }
  /* Generate STOP condition */
  scl_low();
  k_busy_wait(I2C_HOLD_US);
  sda_low();
  k_busy_wait(I2C_SETUP_US);
  scl_high();
  k_busy_wait(I2C_HIGH_US);
  sda_high();
  k_busy_wait(I2C_HIGH_US);
}

static void sw_i2c_start(void) {
  sda_high();
  k_busy_wait(I2C_SETUP_US);
  scl_high();
  k_busy_wait(I2C_HIGH_US);
  sda_low();
  k_busy_wait(I2C_HOLD_US + I2C_SETUP_US);
  scl_low();
  k_busy_wait(I2C_HOLD_US);
}

static void sw_i2c_stop(void) {
  scl_low();
  k_busy_wait(I2C_HOLD_US);
  sda_low();
  k_busy_wait(I2C_SETUP_US);
  scl_high();
  k_busy_wait(I2C_HIGH_US);
  sda_high();
  k_busy_wait(I2C_HIGH_US);
}

static bool sw_i2c_write_byte(uint8_t byte) {
  for (int bit = 7; bit >= 0; bit--) {
    if (byte & (1 << bit)) {
      sda_high();
    } else {
      sda_low();
    }
    k_busy_wait(I2C_SETUP_US);
    scl_high();
    k_busy_wait(I2C_HIGH_US);
    scl_low();
    k_busy_wait(
        I2C_HOLD_US); /* Critical >=0.9us hold time for Sensirion SEN6x */
  }
  /* Release SDA to open-drain high for slave ACK bit */
  sda_release();
  k_busy_wait(I2C_SETUP_US);
  scl_high();
  k_busy_wait(I2C_HIGH_US / 2);
  int ack = (sda_read() == 0);
  k_busy_wait(I2C_HIGH_US / 2);
  scl_low();
  k_busy_wait(I2C_HOLD_US);
  return ack;
}

static uint8_t sw_i2c_read_byte(bool send_ack) {
  uint8_t byte = 0;

  sda_release();
  for (int bit = 7; bit >= 0; bit--) {
    k_busy_wait(I2C_SETUP_US);
    scl_high();
    k_busy_wait(I2C_HIGH_US / 2);
    if (sda_read()) {
      byte |= (1 << bit);
    }
    k_busy_wait(I2C_HIGH_US / 2);
    scl_low();
    k_busy_wait(I2C_HOLD_US);
  }
  if (send_ack) {
    sda_low();
  } else {
    sda_high();
  }
  k_busy_wait(I2C_SETUP_US);
  scl_high();
  k_busy_wait(I2C_HIGH_US);
  scl_low();
  k_busy_wait(I2C_HOLD_US);
  sda_release();
  return byte;
}

static int sw_i2c_write_buf(uint8_t addr, const uint8_t *buf, size_t len) {
  sw_i2c_start();
  if (!sw_i2c_write_byte((uint8_t)((addr << 1) | 0))) {
    sw_i2c_stop();
    return -EFAULT;
  }
  for (size_t i = 0; i < len; i++) {
    if (!sw_i2c_write_byte(buf[i])) {
      sw_i2c_stop();
      return -EFAULT;
    }
  }
  sw_i2c_stop();
  return 0;
}

static int sw_i2c_read_buf(uint8_t addr, uint8_t *buf, size_t len) {
  sw_i2c_start();
  if (!sw_i2c_write_byte((uint8_t)((addr << 1) | 1))) {
    sw_i2c_stop();
    return -EFAULT;
  }
  for (size_t i = 0; i < len; i++) {
    buf[i] = sw_i2c_read_byte(i + 1 < len);
  }
  sw_i2c_stop();
  return 0;
}

/* Sensirion Standard CRC-8 (Polynomial 0x31, Init 0xFF) */
static uint8_t sen69c_crc8(const uint8_t data[2]) {
  uint8_t crc = 0xFF;

  for (int i = 0; i < 2; i++) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; bit++) {
      if (crc & 0x80) {
        crc = (uint8_t)((crc << 1) ^ 0x31);
      } else {
        crc <<= 1;
      }
    }
  }
  return crc;
}

static int sen69c_write_cmd(uint16_t cmd) {
  uint8_t buf[2];

  sys_put_be16(cmd, buf);
  return sw_i2c_write_buf(SEN69C_I2C_ADDR, buf, sizeof(buf));
}

static void sen69c_prepare_i2c_bus(void) {
  sw_i2c_configure_pins(s_sda_pin, s_scl_pin);
  if (s_spi3_used_since_last_i2c) {
    s_spi3_used_since_last_i2c = false;
    sw_i2c_bus_recover();
  }
}

static void sen69c_diagnose_and_autodetect_pins(void) {
  if (s_pins_locked) {
    sen69c_prepare_i2c_bus();
    return;
  }

  /* Keep GPIO 22 strictly held HIGH (3.3V) as push-pull output:
   * On White CYD Plus (E32R28T), GPIO 22 is physically the MHP5050RGBDT RGB LED
   * cathode! Pulling down or bit-banging GPIO 22 causes the rear RGB LED to
   * blink like a heartbeat.
   */
  if (s_gpio0_dev) {
    gpio_pin_configure(s_gpio0_dev, 22, GPIO_OUTPUT_HIGH);
    gpio_pin_set_raw(s_gpio0_dev, 22, 1);
  }

  /* 1. Test electrical pull-up state of primary CN3 I2C pins (GPIO 27 SDA, GPIO
   * 18 SCL) */
  const gpio_pin_t diag_pins[] = {27, 18};
  int pu[2];

  for (int i = 0; i < 2; i++) {
    gpio_pin_configure(s_gpio0_dev, diag_pins[i], GPIO_INPUT | GPIO_PULL_UP);
  }
  k_busy_wait(100);
  for (int i = 0; i < 2; i++) {
    pu[i] = gpio_pin_get_raw(s_gpio0_dev, diag_pins[i]);
  }

  LOG_INF("CN3 I2C Pin Diag: 27(%d) 18(%d) (GPIO22 held HIGH for LED off)",
          pu[0], pu[1]);

  /* 2. Auto-discover SEN69C (0x6B) - Strictly White CYD Plus CN3 (27/18) */
  const gpio_pin_t pairs[][2] = {
      {27, 18},
      {18, 27}, /* White CYD Plus CN3 JST (SDA=IO27, SCL=IO18) */
  };

  for (size_t p = 0; p < ARRAY_SIZE(pairs); p++) {
    s_sda_pin = pairs[p][0];
    s_scl_pin = pairs[p][1];

    sw_i2c_configure_pins(s_sda_pin, s_scl_pin);
    sw_i2c_bus_recover();

    /* Both SDA and SCL must idle HIGH (1) before START to reject
     * grounded/floating pins */
    if (sda_read() == 0 || gpio_ll_get_level(&GPIO, s_scl_pin) == 0) {
      gpio_ll_output_disable(&GPIO, s_sda_pin);
      gpio_ll_output_disable(&GPIO, s_scl_pin);
      continue;
    }

    /* Check if 0x6B ACKs on this pin pair AND bus returns HIGH after STOP */
    sw_i2c_start();
    bool ack = sw_i2c_write_byte((uint8_t)((SEN69C_I2C_ADDR << 1) | 0));
    sw_i2c_stop();
    if (ack && sda_read() != 0) {
      s_pins_locked = true;
      s_spi3_used_since_last_i2c = false;
      LOG_INF("DETECTED SEN69C (0x6B) on SDA=GPIO%d, SCL=GPIO%d!", s_sda_pin,
              s_scl_pin);
      /* Ensure GPIO 22 is restored to 3.3V HIGH if not part of active I2C bus
       */
      if (s_sda_pin != 22 && s_scl_pin != 22 && s_gpio0_dev) {
        gpio_pin_configure(s_gpio0_dev, 22, GPIO_OUTPUT_HIGH);
        gpio_pin_set_raw(s_gpio0_dev, 22, 1);
      }
      return;
    }
    /* Release pins before testing next pair */
    gpio_ll_output_disable(&GPIO, s_sda_pin);
    gpio_ll_output_disable(&GPIO, s_scl_pin);
  }

  /* Default to White CYD Plus CN3 standard SDA=27, SCL=18 */
  s_assist_pullup = true;
  s_sda_pin = 27;
  s_scl_pin = 18;
  sw_i2c_configure_pins(s_sda_pin, s_scl_pin);

  /* Always restore GPIO 22 back to solid 3.3V output HIGH to keep MHP5050RGBDT
   * dark */
  if (s_gpio0_dev) {
    gpio_pin_configure(s_gpio0_dev, 22, GPIO_OUTPUT_HIGH);
    gpio_pin_set_raw(s_gpio0_dev, 22, 1);
  }
}

/* Evaluate Smart Home Automation & Appliance Control Demands with Hysteresis */
static void evaluate_appliance_demands(struct sen69c_sample *s) {
  static bool s_purifier_active;
  static bool s_vent_active;
  static bool s_ac_active;

  float co2 = s->values[SENSOR_CO2];
  float pm1 = s->values[SENSOR_PM1_0];
  float pm25 = s->values[SENSOR_PM2_5];
  float pm4 = s->values[SENSOR_PM4_0];
  float pm10 = s->values[SENSOR_PM10_0];
  float hcho = s->values[SENSOR_HCHO];
  float voc = s->values[SENSOR_VOC_IDX];
  float nox = s->values[SENSOR_NOX_IDX];
  float temp_c = s->values[SENSOR_TEMP];
  float rh = s->values[SENSOR_HUMIDITY];

  /* 1. Air Purifier Demand (Triggered by PM2.5, PM10, VOC, or HCHO) */
  if (pm25 >= 12.0f || pm10 >= 45.0f || voc >= 150.0f || hcho >= 30.0f) {
    s_purifier_active = true;
  } else if (pm25 <= 8.0f && pm10 <= 30.0f && voc <= 120.0f && hcho <= 20.0f) {
    s_purifier_active = false;
  }
  s->purifier_demand = s_purifier_active;

  /* Proportional Purifier Fan Speed (0-100%) */
  float pm_ratio = (pm25 / 35.0f) * 100.0f;
  float voc_ratio = ((voc - 100.0f) / 150.0f) * 100.0f;
  float hcho_ratio = (hcho / 80.0f) * 100.0f;
  float max_purifier = pm_ratio;

  if (voc_ratio > max_purifier) {
    max_purifier = voc_ratio;
  }
  if (hcho_ratio > max_purifier) {
    max_purifier = hcho_ratio;
  }
  if (!s_purifier_active || max_purifier < 0.0f) {
    s->purifier_speed_pct = 0;
  } else if (max_purifier > 100.0f) {
    s->purifier_speed_pct = 100;
  } else if (max_purifier < 25.0f) {
    s->purifier_speed_pct = 25;
  } else {
    s->purifier_speed_pct = (uint8_t)max_purifier;
  }

  /* 2. Fresh-Air Ventilation / Exhaust Fan Demand (Triggered by CO2 or NOx) */
  if (co2 >= 1000.0f || nox >= 15.0f) {
    s_vent_active = true;
  } else if (co2 <= 800.0f && nox <= 8.0f) {
    s_vent_active = false;
  }
  s->ventilation_fan_demand = s_vent_active;

  if (!s_vent_active) {
    s->ventilation_speed_pct = 0;
  } else {
    float co2_pct = ((co2 - 800.0f) / 1000.0f) * 100.0f;
    if (co2_pct < 30.0f) {
      co2_pct = 30.0f;
    } else if (co2_pct > 100.0f) {
      co2_pct = 100.0f;
    }
    s->ventilation_speed_pct = (uint8_t)co2_pct;
  }

  /* 3. AC / Dehumidifier Cooling Demand (Triggered by Temp > 24.5C or RH > 60%)
   */
  if (temp_c >= 24.5f || rh >= 60.0f) {
    s_ac_active = true;
  } else if (temp_c <= 23.2f && rh <= 54.0f) {
    s_ac_active = false;
  }
  s->ac_cooling_demand = s_ac_active;

  /* 4. Overall Air Quality Alert Level based on OSHA, CDC, NIOSH, EPA & WHO
   * standards (Zero Temp/RH Alerts) */
  bool is_toxic = (co2 >= g_sensor_meta[SENSOR_CO2].alert_threshold) ||
                  (pm25 >= g_sensor_meta[SENSOR_PM2_5].alert_threshold) ||
                  (pm10 >= g_sensor_meta[SENSOR_PM10_0].alert_threshold) ||
                  (pm1 >= g_sensor_meta[SENSOR_PM1_0].alert_threshold) ||
                  (pm4 >= g_sensor_meta[SENSOR_PM4_0].alert_threshold) ||
                  (hcho >= g_sensor_meta[SENSOR_HCHO].alert_threshold) ||
                  (voc >= g_sensor_meta[SENSOR_VOC_IDX].alert_threshold) ||
                  (nox >= g_sensor_meta[SENSOR_NOX_IDX].alert_threshold);

  bool is_caution = (co2 >= g_sensor_meta[SENSOR_CO2].warn_threshold) ||
                    (pm25 >= g_sensor_meta[SENSOR_PM2_5].warn_threshold) ||
                    (pm10 >= g_sensor_meta[SENSOR_PM10_0].warn_threshold) ||
                    (pm1 >= g_sensor_meta[SENSOR_PM1_0].warn_threshold) ||
                    (pm4 >= g_sensor_meta[SENSOR_PM4_0].warn_threshold) ||
                    (hcho >= g_sensor_meta[SENSOR_HCHO].warn_threshold) ||
                    (voc >= g_sensor_meta[SENSOR_VOC_IDX].warn_threshold) ||
                    (nox >= g_sensor_meta[SENSOR_NOX_IDX].warn_threshold);

  if (is_toxic) {
    s->alert_level = AQ_LEVEL_HAZARDOUS;
    s->status_text = "Toxic Alert";
  } else if (is_caution) {
    s->alert_level = AQ_LEVEL_MODERATE;
    s->status_text = "Caution";
  } else {
    s->alert_level = AQ_LEVEL_GOOD;
    s->status_text = "Normal";
  }
}

int sen69c_init(int16_t temp_offset_mc) {
  s_gpio0_dev = DEVICE_DT_GET(DT_NODELABEL(gpio0));
  s_gpio1_dev = DEVICE_DT_GET(DT_NODELABEL(gpio1));
  if (!device_is_ready(s_gpio0_dev)) {
    LOG_ERR("GPIO0 device not ready for I2C");
    return -ENODEV;
  }

  k_mutex_lock(&s_i2c_mutex, K_FOREVER);
  sen69c_diagnose_and_autodetect_pins();

  /* Ensure sensor is in Idle mode first (in case ESP32 warm-rebooted while
   * SEN69C was measuring) */
  if (s_pins_locked) {
    (void)sen69c_write_cmd(SEN69C_CMD_STOP_MEASUREMENT);
    k_mutex_unlock(&s_i2c_mutex);
    k_msleep(160);
    k_mutex_lock(&s_i2c_mutex, K_FOREVER);
    sen69c_prepare_i2c_bus();
  }

  /* Issue soft reset and allow 200ms boot time per Sensirion SEN6x datasheet */
  (void)sen69c_write_cmd(SEN69C_CMD_DEVICE_RESET);
  k_mutex_unlock(&s_i2c_mutex);

  k_msleep(200);

  k_mutex_lock(&s_i2c_mutex, K_FOREVER);
  sen69c_prepare_i2c_bus();

  /* Start continuous measurement (PM + Gas + CO2 + HCHO + RHT) */
  int rc = sen69c_write_cmd(SEN69C_CMD_START_CONTINUOUS);
  if (rc < 0) {
    s_measurement_started = false;
    s_pins_locked = false;
    k_mutex_unlock(&s_i2c_mutex);
    LOG_WRN("SEN69C start measurement returned %d (will auto-retry every 5s)",
            rc);
    return rc;
  }

  s_measurement_started = true;
  s_meas_started_at_ms = k_uptime_get();
  s_pins_locked = true;
  k_mutex_unlock(&s_i2c_mutex);
  LOG_INF("Sensirion SEN69C initialized on I2C 0x6B (SDA=GPIO%d, SCL=GPIO%d, "
          "temp_offset=%d mC)",
          s_sda_pin, s_scl_pin, temp_offset_mc);
  return 0;
}

int sen69c_set_measurement_active(bool enable) {
  if (!s_gpio0_dev) {
    return -ENODEV;
  }
  k_mutex_lock(&s_i2c_mutex, K_FOREVER);
  sen69c_prepare_i2c_bus();
  uint16_t cmd =
      enable ? SEN69C_CMD_START_CONTINUOUS : SEN69C_CMD_STOP_MEASUREMENT;
  int rc = sen69c_write_cmd(cmd);
  if (rc == 0) {
    s_measurement_started = enable;
    if (enable) {
      s_meas_started_at_ms = k_uptime_get();
    }
  }
  k_msleep(50);
  k_mutex_unlock(&s_i2c_mutex);
  LOG_INF("SEN69C measurement mode set to %s (rc=%d)",
          enable ? "ACTIVE" : "STANDBY_OFF", rc);
  return rc;
}

int sen69c_start_fan_cleaning(void) {
  if (!s_gpio0_dev) {
    return -ENODEV;
  }
  k_mutex_lock(&s_i2c_mutex, K_FOREVER);
  s_maint_in_progress = true;
  sen69c_prepare_i2c_bus();
  LOG_INF("Triggering SEN69C 10-second fan self-cleaning cycle (0x5607)");
  int rc = sen69c_write_cmd(SEN69C_CMD_START_FAN_CLEANING);
  k_mutex_unlock(&s_i2c_mutex);
  return rc;
}

void sen69c_finish_fan_cleaning(void) {
  k_mutex_lock(&s_i2c_mutex, K_FOREVER);
  s_maint_in_progress = false;
  k_mutex_unlock(&s_i2c_mutex);
  LOG_INF("SEN69C 10-second fan self-cleaning cycle complete");
}

int sen69c_start_sht_heater_pulse(void) {
  if (!s_gpio0_dev) {
    return -ENODEV;
  }

  k_mutex_lock(&s_i2c_mutex, K_FOREVER);
  s_maint_in_progress = true;
  sen69c_prepare_i2c_bus();

  /* Per Sensirion AN D1 (Section 3.1): Heater command 0x6765 is only available
   * in Idle mode */
  int rc = sen69c_write_cmd(SEN69C_CMD_STOP_MEASUREMENT);
  if (rc < 0) {
    s_maint_in_progress = false;
    k_mutex_unlock(&s_i2c_mutex);
    return rc;
  }
  k_msleep(100);

  LOG_INF("Activating SEN69C integrated SHT4x heater (200mW for 1s, 0x6765) to "
          "mitigate RH creep");
  rc = sen69c_write_cmd(SEN69C_CMD_ACTIVATE_SHT_HEATER);
  if (rc < 0) {
    (void)sen69c_write_cmd(SEN69C_CMD_START_CONTINUOUS);
    s_maint_in_progress = false;
  }
  k_mutex_unlock(&s_i2c_mutex);
  return rc;
}

int sen69c_finish_sht_heater_pulse(void) {
  if (!s_gpio0_dev) {
    return -ENODEV;
  }
  k_mutex_lock(&s_i2c_mutex, K_FOREVER);
  sen69c_prepare_i2c_bus();
  int rc = 0;
  if (g_cfg.power_mode != POWER_MODE_OFF) {
    rc = sen69c_write_cmd(SEN69C_CMD_START_CONTINUOUS);
    if (rc == 0) {
      s_measurement_started = true;
    }
  }
  s_maint_in_progress = false;
  k_mutex_unlock(&s_i2c_mutex);
  LOG_INF("SEN69C SHT4x anti-creep heater pulse & cooldown complete (rc=%d)",
          rc);
  return rc;
}

int sen69c_activate_sht_heater(void) {
  int rc = sen69c_start_sht_heater_pulse();
  if (rc < 0) {
    return rc;
  }
  /* Wait 1300ms for heater pulse completion + 20s thermal cooldown per
   * Section 3.1 */
  k_msleep(21300);
  return sen69c_finish_sht_heater_pulse();
}

int sen69c_read_device_status(uint32_t *out_status_flags) {
  if (!s_gpio0_dev || !out_status_flags) {
    return -EINVAL;
  }

  k_mutex_lock(&s_i2c_mutex, K_FOREVER);
  sen69c_prepare_i2c_bus();
  int rc = sen69c_write_cmd(SEN69C_CMD_READ_DEVICE_STATUS);
  if (rc < 0) {
    k_mutex_unlock(&s_i2c_mutex);
    return rc;
  }
  k_msleep(20);

  uint8_t raw[6];
  rc = sw_i2c_read_buf(SEN69C_I2C_ADDR, raw, sizeof(raw));
  k_mutex_unlock(&s_i2c_mutex);
  if (rc < 0) {
    return rc;
  }

  if (sen69c_crc8(&raw[0]) != raw[2] || sen69c_crc8(&raw[3]) != raw[5]) {
    LOG_WRN("SEN69C Device Status CRC mismatch");
    return -EIO;
  }

  uint16_t msb_word = sys_get_be16(&raw[0]);
  uint16_t lsb_word = sys_get_be16(&raw[3]);
  *out_status_flags = ((uint32_t)msb_word << 16) | lsb_word;

  if (*out_status_flags != 0) {
    LOG_WRN("SEN69C Device Status non-zero flag: 0x%08X", *out_status_flags);
  }
  return 0;
}

#define SEN69C_HIL_TEST_MODE 0

int sen69c_read_sample(struct sen69c_sample *out_sample,
                       int16_t temp_offset_mc) {
  if (!s_gpio0_dev || !out_sample) {
    return -EINVAL;
  }
  if (s_maint_in_progress) {
    return -EBUSY;
  }

  k_mutex_lock(&s_i2c_mutex, K_FOREVER);
  if (s_maint_in_progress) {
    k_mutex_unlock(&s_i2c_mutex);
    return -EBUSY;
  }

  /* Auto-hotplug & recovery: rate-limit retries to once every 5 seconds to
   * prevent polling loops */
  static int64_t s_last_init_attempt_ms = 0;
  if (!s_measurement_started) {
    int64_t now_ms = k_uptime_get();
    if (now_ms - s_last_init_attempt_ms < 5000) {
      k_mutex_unlock(&s_i2c_mutex);
      return -EAGAIN;
    }
    s_last_init_attempt_ms = now_ms;

    sen69c_diagnose_and_autodetect_pins();
    if (s_pins_locked) {
      /* Ensure sensor is in Idle mode before issuing Start Continuous (0x0021)
       */
      (void)sen69c_write_cmd(SEN69C_CMD_STOP_MEASUREMENT);
      k_mutex_unlock(&s_i2c_mutex);
      k_msleep(160);
      k_mutex_lock(&s_i2c_mutex, K_FOREVER);
      if (s_maint_in_progress) {
        k_mutex_unlock(&s_i2c_mutex);
        return -EBUSY;
      }
      sen69c_prepare_i2c_bus();
    }
    int init_rc = sen69c_write_cmd(SEN69C_CMD_START_CONTINUOUS);
#if SEN69C_HIL_TEST_MODE
    if (init_rc < 0) {
      LOG_INF("[HIL-TEST] No physical SEN69C on I2C 0x6B -> Injecting "
              "synthetic SEN69C 30-byte I2C frame on SDA=GPIO%d, SCL=GPIO%d",
              s_sda_pin, s_scl_pin);
      init_rc = 0;
    }
#endif
    if (init_rc < 0) {
      s_pins_locked = false;
      k_mutex_unlock(&s_i2c_mutex);
      return init_rc;
    }
    s_measurement_started = true;
    s_meas_started_at_ms = k_uptime_get();
    s_pins_locked = true;
    LOG_INF("SEN69C hot-plug measurement started on SDA=GPIO%d, SCL=GPIO%d! "
            "Waiting 1100ms for first sample...",
            s_sda_pin, s_scl_pin);
  }

  /* Ensure at least 1100ms have elapsed since 0x0021 before first 0x04B5
   * readout */
  int64_t warmup_elapsed_ms = k_uptime_get() - s_meas_started_at_ms;
  if (warmup_elapsed_ms >= 0 && warmup_elapsed_ms < 1100) {
    /* Release bus mutex during warmup so MicroSD/HTTP operations are never
     * stalled */
    k_mutex_unlock(&s_i2c_mutex);
    k_msleep((int32_t)(1100 - warmup_elapsed_ms));
    k_mutex_lock(&s_i2c_mutex, K_FOREVER);
    if (s_maint_in_progress) {
      k_mutex_unlock(&s_i2c_mutex);
      return -EBUSY;
    }
  }

  sen69c_prepare_i2c_bus();

  static uint16_t s_read_cmd = SEN69C_CMD_READ_MEASURED_SEN69C;

  int rc = sen69c_write_cmd(s_read_cmd);
#if !SEN69C_HIL_TEST_MODE
  if (rc < 0) {
    s_measurement_started = false;
    s_pins_locked = false;
    k_mutex_unlock(&s_i2c_mutex);
    return rc;
  }
#endif

  /* Wait 20ms for SEN69C measurement buffer latch */
  k_msleep(20);

  /*
   * SEN69C 10-Channel Readout Frame: 10 words x 3 bytes (MSB, LSB, CRC8) = 30
   * bytes
   */
  uint8_t raw[30];
  rc = sw_i2c_read_buf(SEN69C_I2C_ADDR, raw, sizeof(raw));
  k_mutex_unlock(&s_i2c_mutex);
#if SEN69C_HIL_TEST_MODE
  if (rc < 0) {
    static uint32_t s_hil_step;
    s_hil_step++;
    /* Cycle through 3 realistic test scenarios:
     * Step 1..2: Normal Clean Air (CO2=620ppm, PM2.5=4.2, T=22.4C, RH=46.5%,
     * VOC=98, NOx=1, HCHO=8.5ppb) Step 3:    Caution Advisory (CO2=1280ppm,
     * PM2.5=18.5, VOC=175, NOx=18, HCHO=42.0ppb) Step 4+:   Toxic Hazard
     * (CO2=2350ppm, PM2.5=48.2, VOC=290, NOx=62, HCHO=115.0ppb)
     */
    uint16_t sim_words[10];
    if ((s_hil_step % 4) == 2) {
      /* Caution Frame (HCHO=85.0 ppb tests >= 80 ppb Caution threshold) */
      sim_words[0] = 115;  /* PM1.0 = 11.5 */
      sim_words[1] = 185;  /* PM2.5 = 18.5 */
      sim_words[2] = 240;  /* PM4.0 = 24.0 */
      sim_words[3] = 380;  /* PM10  = 38.0 */
      sim_words[4] = 4850; /* RH    = 48.5% */
      sim_words[5] = 4720; /* Temp  = 23.6C raw (-1.2C offset -> 22.4C) */
      sim_words[6] = 1750; /* VOC   = 175 */
      sim_words[7] = 180;  /* NOx   = 18 */
      sim_words[8] = 850;  /* HCHO  = 85.0 ppb */
      sim_words[9] = 1280; /* CO2   = 1280 ppm */
      LOG_INF("HIL Synthetic SEN69C Frame [CAUTION] (HCHO=85.0 ppb, CO2=1280 ppm)");
    } else if ((s_hil_step % 4) == 3) {
      /* Toxic Alert Frame (HCHO=115.0 ppb tests >= 100 ppb Toxic threshold) */
      sim_words[0] = 310;  /* PM1.0 = 31.0 */
      sim_words[1] = 482;  /* PM2.5 = 48.2 */
      sim_words[2] = 620;  /* PM4.0 = 62.0 */
      sim_words[3] = 1120; /* PM10  = 112.0 */
      sim_words[4] = 5200; /* RH    = 52.0% */
      sim_words[5] = 4840; /* Temp  = 24.2C raw (-1.2C offset -> 23.0C) */
      sim_words[6] = 2900; /* VOC   = 290 */
      sim_words[7] = 620;  /* NOx   = 62 */
      sim_words[8] = 1150; /* HCHO  = 115.0 ppb */
      sim_words[9] = 2350; /* CO2   = 2350 ppm */
      LOG_INF("HIL Synthetic SEN69C Frame [TOXIC] (HCHO=115.0 ppb, CO2=2350 ppm)");
    } else {
      /* Normal Clean Air Frame */
      sim_words[0] = 28 + (uint16_t)(s_hil_step % 5); /* PM1.0 = 2.8 */
      sim_words[1] = 42 + (uint16_t)(s_hil_step % 5); /* PM2.5 = 4.2 */
      sim_words[2] = 65;                              /* PM4.0 = 6.5 */
      sim_words[3] = 98;                              /* PM10  = 9.8 */
      sim_words[4] = 4650;                            /* RH    = 46.5% */
      sim_words[5] = 4680; /* Temp  = 23.4C raw (-1.2C -> 22.2C) */
      sim_words[6] = 980;  /* VOC   = 98 */
      sim_words[7] = 10;   /* NOx   = 1 */
      sim_words[8] = 85;   /* HCHO  = 8.5 ppb */
      sim_words[9] = 620 + (uint16_t)((s_hil_step % 7) * 5); /* CO2 = 620 ppm */
      LOG_INF("HIL Synthetic SEN69C Frame [NORMAL] (HCHO=8.5 ppb, CO2=%u ppm)", sim_words[9]);
    }
    for (int i = 0; i < 10; i++) {
      sys_put_be16(sim_words[i], &raw[i * 3]);
      raw[i * 3 + 2] = sen69c_crc8(&raw[i * 3]);
    }
    rc = 0;
  }
#endif
  if (rc < 0) {
    s_measurement_started = false;
    s_pins_locked = false;
    return rc;
  }

  uint16_t words[10];
  for (int i = 0; i < 10; i++) {
    const uint8_t *w = &raw[i * 3];
    if (sen69c_crc8(w) != w[2]) {
      LOG_WRN("SEN69C CRC mismatch on word %d: [%02X %02X %02X] (calc %02X, "
              "cmd 0x%04X)",
              i, w[0], w[1], w[2], sen69c_crc8(w), s_read_cmd);
      /* Fallback to SEN66 opcode if SEN69C fails, and re-verify pin lock on
       * next cycle */
      s_read_cmd = (s_read_cmd == SEN69C_CMD_READ_MEASURED_SEN69C)
                       ? SEN69C_CMD_READ_MEASURED_SEN66
                       : SEN69C_CMD_READ_MEASURED_SEN69C;
      s_measurement_started = false;
      s_pins_locked = false;
      return -EIO;
    }
    words[i] = sys_get_be16(w);
  }

  /* Guard against unready post-boot readout where RHT and PM words are all
   * 0xFFFF/0x7FFF */
  if ((words[1] == 0xFFFF || words[1] == 0x7FFF) &&
      (words[4] == 0xFFFF || words[4] == 0x7FFF) &&
      (words[5] == 0xFFFF || words[5] == 0x7FFF)) {
    LOG_INF("SEN69C warming up (first measurement frame not latched yet)...");
    return -EAGAIN;
  }

  /* Decode into a temporary buffer and validate before mutating out_sample (TKT-0002) */
  float vals[SENSOR_COUNT];
  vals[SENSOR_PM1_0] =
      (words[0] == 0xFFFF || words[0] == 0x7FFF) ? 0.0f : (words[0] / 10.0f);
  vals[SENSOR_PM2_5] =
      (words[1] == 0xFFFF || words[1] == 0x7FFF) ? 0.0f : (words[1] / 10.0f);
  vals[SENSOR_PM4_0] =
      (words[2] == 0xFFFF || words[2] == 0x7FFF) ? 0.0f : (words[2] / 10.0f);
  vals[SENSOR_PM10_0] =
      (words[3] == 0xFFFF || words[3] == 0x7FFF) ? 0.0f : (words[3] / 10.0f);
  vals[SENSOR_HUMIDITY] =
      (words[4] == 0xFFFF || words[4] == 0x7FFF)
          ? 50.0f
          : (((int16_t)words[4]) / 100.0f);
  vals[SENSOR_TEMP] =
      (words[5] == 0xFFFF || words[5] == 0x7FFF)
          ? 22.0f
          : ((((int16_t)words[5]) / 200.0f) + (temp_offset_mc / 1000.0f));
  vals[SENSOR_VOC_IDX] =
      (words[6] == 0xFFFF || words[6] == 0x7FFF)
          ? 1.0f
          : (((int16_t)words[6]) / 10.0f);
  vals[SENSOR_NOX_IDX] =
      (words[7] == 0xFFFF || words[7] == 0x7FFF)
          ? 1.0f
          : (((int16_t)words[7]) / 10.0f);

  if (s_read_cmd == SEN69C_CMD_READ_MEASURED_SEN69C) {
    /* SEN69C format: Word 8 = HCHO, Word 9 = CO2 */
    vals[SENSOR_HCHO] =
        (words[8] == 0xFFFF || words[8] == 0x7FFF) ? 0.0f : (words[8] / 10.0f);
    vals[SENSOR_CO2] =
        (words[9] == 0xFFFF || words[9] == 0x7FFF) ? 400.0f : (float)words[9];
  } else {
    /* SEN66 format: Word 8 = CO2 */
    vals[SENSOR_CO2] =
        (words[8] == 0xFFFF || words[8] == 0x7FFF) ? 400.0f : (float)words[8];
    vals[SENSOR_HCHO] =
        (words[9] == 0xFFFF || words[9] == 0x7FFF) ? 0.0f : (words[9] / 10.0f);
  }

  /* Defense-in-depth sanity, datasheet range & PM monotonicity validation (TKT-0002) */
  const char *reject_reason = NULL;
  int reject_ch = -1;
  for (int i = 0; i < SENSOR_COUNT; i++) {
    if (!isfinite(vals[i])) {
      reject_reason = "non-finite float";
      reject_ch = i;
      break;
    }
  }
  if (!reject_reason) {
    float pm1 = vals[SENSOR_PM1_0];
    float pm25 = vals[SENSOR_PM2_5];
    float pm4 = vals[SENSOR_PM4_0];
    float pm10 = vals[SENSOR_PM10_0];
    float rh = vals[SENSOR_HUMIDITY];
    float temp_c = vals[SENSOR_TEMP];
    float voc = vals[SENSOR_VOC_IDX];
    float nox = vals[SENSOR_NOX_IDX];
    float hcho = vals[SENSOR_HCHO];
    float co2 = vals[SENSOR_CO2];

    if (pm1 < 0.0f || pm1 > 1050.0f) {
      reject_reason = "PM1.0 out of range"; reject_ch = SENSOR_PM1_0;
    } else if (pm25 < 0.0f || pm25 > 1050.0f) {
      reject_reason = "PM2.5 out of range"; reject_ch = SENSOR_PM2_5;
    } else if (pm4 < 0.0f || pm4 > 1050.0f) {
      reject_reason = "PM4.0 out of range"; reject_ch = SENSOR_PM4_0;
    } else if (pm10 < 0.0f || pm10 > 1050.0f) {
      reject_reason = "PM10 out of range"; reject_ch = SENSOR_PM10_0;
    } else if (rh < 0.0f || rh > 100.0f) {
      reject_reason = "RH out of range"; reject_ch = SENSOR_HUMIDITY;
    } else if (temp_c < -40.0f || temp_c > 125.0f) {
      reject_reason = "Temp out of range"; reject_ch = SENSOR_TEMP;
    } else if (voc < 0.0f || voc > 550.0f) {
      reject_reason = "VOC out of range"; reject_ch = SENSOR_VOC_IDX;
    } else if (nox < 0.0f || nox > 550.0f) {
      reject_reason = "NOx out of range"; reject_ch = SENSOR_NOX_IDX;
    } else if (hcho < 0.0f || hcho > 5500.0f) {
      reject_reason = "HCHO out of range"; reject_ch = SENSOR_HCHO;
    } else if (co2 < 0.0f || co2 > 45000.0f) {
      reject_reason = "CO2 out of range"; reject_ch = SENSOR_CO2;
    } else if (pm1 > pm25 + 2.0f || pm25 > pm4 + 2.0f || pm4 > pm10 + 2.0f) {
      reject_reason = "PM hierarchy violation"; reject_ch = SENSOR_PM1_0;
    }
  }
  if (reject_reason) {
    float bad_val = (reject_ch >= 0 && reject_ch < SENSOR_COUNT) ? vals[reject_ch] : 0.0f;
    LOG_WRN("SEN69C SANITY REJECT (%s, ch=%d val=%.2f): PM=[%.2f, %.2f, %.2f, %.2f] "
            "RAW=[%04X %04X %04X %04X %04X %04X %04X %04X %04X %04X]",
            reject_reason, reject_ch, (double)bad_val,
            (double)vals[SENSOR_PM1_0],
            (double)vals[SENSOR_PM2_5],
            (double)vals[SENSOR_PM4_0],
            (double)vals[SENSOR_PM10_0],
            words[0], words[1], words[2], words[3], words[4],
            words[5], words[6], words[7], words[8], words[9]);
    return -EIO;
  }

  memcpy(out_sample->values, vals, sizeof(vals));

  LOG_INF("SEN69C LIVE DATA: CO2=%.0f ppm, PM1=%.1f, PM2.5=%.1f, PM4=%.1f, PM10=%.1f, "
          "T=%.1f C, RH=%.1f %%, VOC=%.0f, NOx=%.0f, HCHO=%.1f",
          out_sample->values[SENSOR_CO2],
          out_sample->values[SENSOR_PM1_0], out_sample->values[SENSOR_PM2_5],
          out_sample->values[SENSOR_PM4_0], out_sample->values[SENSOR_PM10_0],
          out_sample->values[SENSOR_TEMP], out_sample->values[SENSOR_HUMIDITY],
          out_sample->values[SENSOR_VOC_IDX],
          out_sample->values[SENSOR_NOX_IDX], out_sample->values[SENSOR_HCHO]);

  out_sample->timestamp_ms = k_uptime_get();
  out_sample->valid = true;

  evaluate_appliance_demands(out_sample);
  return 0;
}

void sen69c_history_push(struct sensor_history_ring *ring,
                         const struct sen69c_sample *sample) {
  if (!ring || !sample || !sample->valid) {
    return;
  }

  uint16_t slot = ring->head_idx;
  for (int id = 0; id < SENSOR_COUNT; id++) {
    float v = sample->values[id];
    float gmin = g_sensor_meta[id].graph_min;
    float gmax = g_sensor_meta[id].graph_max;
    float norm = ((v - gmin) / (gmax - gmin)) * 1000.0f;

    if (norm < 0.0f) {
      norm = 0.0f;
    } else if (norm > 1000.0f) {
      norm = 1000.0f;
    }
    ring->norm_series[id][slot] = (int16_t)norm;
  }

  ring->head_idx = (slot + 1) % HISTORY_POINTS;
  if (ring->count < HISTORY_POINTS) {
    ring->count++;
  }
}
