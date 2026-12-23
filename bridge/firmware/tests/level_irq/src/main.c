#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/gpio/gpio_emul.h>
#include <zephyr/ztest.h>

#define EDGE_PIN 27

static const struct gpio_dt_spec irq_pin = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), int_gpios);
static const struct device *const edge_gpio = DEVICE_DT_GET(DT_NODELABEL(edge_gpio));
static struct gpio_callback callback;
static int calls;

/* Same pattern as the MCP251xFD driver: mask the interrupt, a thread does the rest */
static void handler(const struct device *port, struct gpio_callback *cb, uint32_t pins)
{
    zassert_equal(pins, BIT(0));
    zassert_ok(gpio_pin_interrupt_configure_dt(&irq_pin, GPIO_INT_DISABLE));
    calls++;
}

static void set_line(int level)
{
    zassert_ok(gpio_emul_input_set(edge_gpio, EDGE_PIN, level));
}

static void enable(void)
{
    zassert_ok(gpio_pin_interrupt_configure_dt(&irq_pin, GPIO_INT_LEVEL_ACTIVE));
}

static void *setup(void)
{
    zassert_true(gpio_is_ready_dt(&irq_pin));
    zassert_ok(gpio_pin_configure_dt(&irq_pin, GPIO_INPUT));
    gpio_init_callback(&callback, handler, BIT(irq_pin.pin));
    zassert_ok(gpio_add_callback_dt(&irq_pin, &callback));
    return NULL;
}

static void before(void *fixture)
{
    zassert_ok(gpio_pin_interrupt_configure_dt(&irq_pin, GPIO_INT_DISABLE));
    set_line(1);
    calls = 0;
}

/* The reason for this driver */
ZTEST(level_irq, test_parent_has_no_level_interrupt)
{
    zassert_equal(gpio_pin_interrupt_configure(edge_gpio, EDGE_PIN, GPIO_INT_LEVEL_LOW), -ENOTSUP);
}

ZTEST(level_irq, test_active_after_enable)
{
    enable();
    zassert_equal(calls, 0);
    set_line(0);
    zassert_equal(calls, 1);
    zassert_equal(gpio_pin_get_dt(&irq_pin), 1);
}

ZTEST(level_irq, test_active_before_enable)
{
    set_line(0);
    zassert_equal(calls, 0);
    enable();
    zassert_equal(calls, 1);
}

ZTEST(level_irq, test_still_active_when_enabled_again)
{
    enable();
    set_line(0);
    zassert_equal(calls, 1);
    enable();
    zassert_equal(calls, 2, "a new event while the line stayed low must not get lost");
    set_line(1);
    enable();
    zassert_equal(calls, 2);
}

ZTEST(level_irq, test_disabled_is_silent)
{
    set_line(0);
    set_line(1);
    zassert_equal(calls, 0);
}

ZTEST(level_irq, test_active_high)
{
    zassert_ok(gpio_pin_interrupt_configure_dt(&irq_pin, GPIO_INT_LEVEL_HIGH));
    zassert_equal(calls, 1);
}

ZTEST(level_irq, test_unsupported)
{
    zassert_equal(gpio_pin_interrupt_configure_dt(&irq_pin, GPIO_INT_EDGE_BOTH), -ENOTSUP);
    zassert_equal(gpio_pin_configure_dt(&irq_pin, GPIO_OUTPUT), -ENOTSUP);
}

ZTEST_SUITE(level_irq, NULL, setup, before, NULL, NULL);
