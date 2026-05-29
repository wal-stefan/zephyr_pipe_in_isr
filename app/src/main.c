#include <zephyr/drivers/counter.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>

#define ENABLE_MAIN_RANDOM_WAIT /* increases probability of fault */
static const uint32_t MAIN_RANDOM_WAIT_MAX_US = 100;

static const uint64_t counter_isr_us = 250; /* period of ISR */
static const uint64_t led_toggle_us =
    100000; /* Toggle LED at 100000 us = 5 Hz */

#define PIPE_SIZE (256)
K_PIPE_DEFINE(pipe_isr_to_isr, PIPE_SIZE, 4);
K_PIPE_DEFINE(pipe_feeder_to_main, PIPE_SIZE, 4);

#define COUNTER_NODE_ID DT_ALIAS(app_counter)
#if !DT_NODE_EXISTS(COUNTER_NODE_ID)
#error "No counter node in devicetree"
#endif
const struct device *counter_dev = DEVICE_DT_GET(COUNTER_NODE_ID);

#define LED0_NODE DT_ALIAS(led0)
#if !DT_NODE_EXISTS(LED0_NODE)
#error "No LED0 node in devicetree"
#endif
static const struct gpio_dt_spec led_dev = GPIO_DT_SPEC_GET(LED0_NODE, gpios);

uint64_t isr_led_toggle_counter = 0;

static void counter_isr(const struct device *dev, void *user_data) {
  (void)dev;
  (void)user_data;

  isr_led_toggle_counter++;
  if (isr_led_toggle_counter > (led_toggle_us / counter_isr_us)) {
    isr_led_toggle_counter = 0;
    gpio_pin_toggle_dt(&led_dev);
  }

  char isr_data[6]; /* The data itself is irrelevant. */
  while (k_pipe_read(&pipe_isr_to_isr, isr_data, 1, K_NO_WAIT) == 1) {
    /* drain the pipe */
  }
  k_pipe_write(&pipe_isr_to_isr, isr_data, sizeof(isr_data), K_NO_WAIT);
}

void feeder_thread_function(void *arg1, void *arg2, void *arg3) {
  (void)arg1;
  (void)arg2;
  (void)arg3;

  char feeder_data[4];
  memset(feeder_data, 0, sizeof(feeder_data));

  while (true) {
    k_pipe_write(&pipe_feeder_to_main, feeder_data, sizeof(feeder_data),
                 K_NO_WAIT);
    k_sleep(K_MSEC(5));
  }
}

#define FEEDER_PRIO (7)
#define FEEDER_STARTUP_DELAY (1000)

K_THREAD_DEFINE(feeder, 2048, feeder_thread_function, NULL, NULL, NULL,
                FEEDER_PRIO, 0, FEEDER_STARTUP_DELAY);

int main(void) {
  printk("booting...\n");

  gpio_pin_configure_dt(&led_dev, GPIO_OUTPUT_ACTIVE);

  if (!device_is_ready(counter_dev)) {
    printk("Error: Counter device %s is not ready\n", counter_dev->name);
    return -1;
  }

  struct counter_top_cfg top_cfg;
  top_cfg.ticks = counter_us_to_ticks(counter_dev, counter_isr_us);
  top_cfg.callback = counter_isr;
  top_cfg.user_data = NULL;
  top_cfg.flags = 0;
  counter_set_top_value(counter_dev, &top_cfg);
  counter_start(counter_dev);

  printk("running...\n");

  while (true) {
    char c_get[4];

    int rc = k_pipe_read(&pipe_feeder_to_main, c_get, sizeof(c_get), K_FOREVER);
    if (rc == 0) {
#ifdef ENABLE_MAIN_RANDOM_WAIT
      static uint32_t wait_us = 0;
      k_busy_wait(wait_us);
      wait_us++;
      if (wait_us > MAIN_RANDOM_WAIT_MAX_US) {
        wait_us = 0;
      }
#endif
    }
  }
  return 0;
}
