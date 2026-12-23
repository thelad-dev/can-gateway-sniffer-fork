/*
 * Level interrupts on top of an edge-only GPIO controller.
 *
 * Enabling the interrupt arms the edge first and then reads the pin. A pin that
 * is already active is reported right away, one that becomes active later raises
 * the edge. As with a real level interrupt, the handler has to disable the
 * interrupt or clear the source; enabling it again reports a pin that is still
 * active.
 */
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/gpio/gpio_utils.h>
#include <zephyr/irq.h>

#define DT_DRV_COMPAT bridge_gpio_level_irq

struct level_irq_config {
    struct gpio_driver_config common; /* must be first */
    const struct gpio_dt_spec *parents;
    uint8_t count;
};

struct level_irq_parent_cb {
    struct gpio_callback cb;
    const struct device *dev;
    uint8_t pin;
};

struct level_irq_data {
    struct gpio_driver_data common; /* must be first */
    sys_slist_t callbacks;
    struct level_irq_parent_cb *parent_cbs;
    gpio_port_pins_t enabled;
};

static void level_irq_fire(const struct device *dev, gpio_pin_t pin)
{
    struct level_irq_data *data = dev->data;
    unsigned int key = irq_lock();

    if (data->enabled & BIT(pin)) {
        gpio_fire_callbacks(&data->callbacks, dev, BIT(pin));
    }
    irq_unlock(key);
}

static void level_irq_edge(const struct device *port, struct gpio_callback *cb, uint32_t pins)
{
    struct level_irq_parent_cb *parent = CONTAINER_OF(cb, struct level_irq_parent_cb, cb);

    ARG_UNUSED(port);
    ARG_UNUSED(pins);
    level_irq_fire(parent->dev, parent->pin);
}

static int level_irq_pin_configure(const struct device *dev, gpio_pin_t pin, gpio_flags_t flags)
{
    const struct level_irq_config *config = dev->config;

    if (pin >= config->count) {
        return -EINVAL;
    }
    if (flags & GPIO_OUTPUT) {
        return -ENOTSUP;
    }
    return gpio_pin_configure(config->parents[pin].port, config->parents[pin].pin, flags);
}

static int level_irq_port_get_raw(const struct device *dev, gpio_port_value_t *value)
{
    const struct level_irq_config *config = dev->config;

    *value = 0;
    for (uint8_t i = 0; i < config->count; i++) {
        int level = gpio_pin_get_raw(config->parents[i].port, config->parents[i].pin);

        if (level < 0) {
            return level;
        }
        *value |= level ? BIT(i) : 0;
    }
    return 0;
}

static int level_irq_no_masked_output(const struct device *dev, gpio_port_pins_t mask,
                                      gpio_port_value_t value)
{
    return -ENOTSUP;
}

static int level_irq_no_output(const struct device *dev, gpio_port_pins_t pins)
{
    return -ENOTSUP;
}

static int level_irq_pin_interrupt_configure(const struct device *dev, gpio_pin_t pin,
                                             enum gpio_int_mode mode, enum gpio_int_trig trig)
{
    const struct level_irq_config *config = dev->config;
    struct level_irq_data *data = dev->data;
    const struct gpio_dt_spec *parent;
    bool active_high = trig == GPIO_INT_TRIG_HIGH;
    unsigned int key;
    int ret;

    if (pin >= config->count) {
        return -EINVAL;
    }
    parent = &config->parents[pin];

    if (mode == GPIO_INT_MODE_DISABLED) {
        key = irq_lock();
        data->enabled &= ~BIT(pin);
        irq_unlock(key);
        return gpio_pin_interrupt_configure(parent->port, parent->pin, GPIO_INT_DISABLE);
    }
    if (mode != GPIO_INT_MODE_LEVEL || (!active_high && trig != GPIO_INT_TRIG_LOW)) {
        return -ENOTSUP;
    }

    key = irq_lock();
    data->enabled |= BIT(pin);
    irq_unlock(key);
    ret = gpio_pin_interrupt_configure(parent->port, parent->pin,
                                       active_high ? GPIO_INT_EDGE_RISING : GPIO_INT_EDGE_FALLING);
    if (ret == 0) {
        ret = gpio_pin_get_raw(parent->port, parent->pin);
    }
    if (ret < 0) {
        return ret;
    }
    if ((ret != 0) == active_high) {
        level_irq_fire(dev, pin);
    }
    return 0;
}

static int level_irq_manage_callback(const struct device *dev, struct gpio_callback *cb, bool set)
{
    struct level_irq_data *data = dev->data;

    return gpio_manage_callback(&data->callbacks, cb, set);
}

static int level_irq_init(const struct device *dev)
{
    const struct level_irq_config *config = dev->config;
    struct level_irq_data *data = dev->data;

    for (uint8_t i = 0; i < config->count; i++) {
        struct level_irq_parent_cb *parent = &data->parent_cbs[i];
        int ret;

        if (!gpio_is_ready_dt(&config->parents[i])) {
            return -ENODEV;
        }
        parent->dev = dev;
        parent->pin = i;
        gpio_init_callback(&parent->cb, level_irq_edge, BIT(config->parents[i].pin));
        ret = gpio_add_callback(config->parents[i].port, &parent->cb);
        if (ret < 0) {
            return ret;
        }
    }
    return 0;
}

static DEVICE_API(gpio, level_irq_api) = {
    .pin_configure = level_irq_pin_configure,
    .port_get_raw = level_irq_port_get_raw,
    .port_set_masked_raw = level_irq_no_masked_output,
    .port_set_bits_raw = level_irq_no_output,
    .port_clear_bits_raw = level_irq_no_output,
    .port_toggle_bits = level_irq_no_output,
    .pin_interrupt_configure = level_irq_pin_interrupt_configure,
    .manage_callback = level_irq_manage_callback,
};

#define LEVEL_IRQ_PARENT(node, prop, idx) GPIO_DT_SPEC_GET_BY_IDX(node, prop, idx)

/* After the parent controller, before any SPI device that uses the pin */
#define LEVEL_IRQ_DEVICE(n)                                                                        \
    static const struct gpio_dt_spec level_irq_parents_##n[] = {                                   \
        DT_INST_FOREACH_PROP_ELEM_SEP(n, parent_gpios, LEVEL_IRQ_PARENT, (,))};                    \
    static struct level_irq_parent_cb level_irq_cbs_##n[ARRAY_SIZE(level_irq_parents_##n)];        \
    static const struct level_irq_config level_irq_config_##n = {                                  \
        .common = {.port_pin_mask = BIT_MASK(ARRAY_SIZE(level_irq_parents_##n))},                  \
        .parents = level_irq_parents_##n,                                                          \
        .count = ARRAY_SIZE(level_irq_parents_##n),                                                \
    };                                                                                             \
    static struct level_irq_data level_irq_data_##n = {.parent_cbs = level_irq_cbs_##n};           \
    DEVICE_DT_INST_DEFINE(n, level_irq_init, NULL, &level_irq_data_##n, &level_irq_config_##n,     \
                          POST_KERNEL, 45, &level_irq_api);

DT_INST_FOREACH_STATUS_OKAY(LEVEL_IRQ_DEVICE)
