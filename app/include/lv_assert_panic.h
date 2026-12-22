/*
 * Custom LVGL Assert Handler Header
 * Ensures LVGL assertions (OOM, NULL) panic into k_sys_fatal_error_handler()
 * for an autonomous clean recovery reboot instead of halting in while(1);.
 */
#ifndef LV_ASSERT_PANIC_H_
#define LV_ASSERT_PANIC_H_

#include <zephyr/kernel.h>

#ifdef LV_ASSERT_HANDLER
#undef LV_ASSERT_HANDLER
#endif
#define LV_ASSERT_HANDLER k_panic();

#endif /* LV_ASSERT_PANIC_H_ */
