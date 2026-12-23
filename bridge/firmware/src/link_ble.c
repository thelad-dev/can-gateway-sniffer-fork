/*
 * BLE link. Nothing works without an encrypted and authenticated connection
 * (LE Secure Connections with passkey). Pairing is only possible for a short
 * time after the button on the board was pressed. The passkey is printed on the
 * console of the board.
 */
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>

#include "bridge.h"

LOG_MODULE_REGISTER(ble, LOG_LEVEL_INF);

BUILD_ASSERT(!IS_ENABLED(CONFIG_TEST_RANDOM_GENERATOR), "pairing needs real random numbers");

#define BRIDGE_UUID(n) BT_UUID_128_ENCODE(0x7c4d0000 + (n), 0x5b1e, 0x4e57, 0x9a55, 0x3f1b6d2c8e90)

static const struct bt_uuid_128 service_uuid = BT_UUID_INIT_128(BRIDGE_UUID(1));
static const struct bt_uuid_128 to_portal_uuid = BT_UUID_INIT_128(BRIDGE_UUID(2));
static const struct bt_uuid_128 to_bridge_uuid = BT_UUID_INIT_128(BRIDGE_UUID(3));

static const struct bt_data adv[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
    BT_DATA_BYTES(BT_DATA_UUID128_ALL, BRIDGE_UUID(1)),
};
static const struct bt_data scan_response[] = {
    BT_DATA(BT_DATA_NAME_COMPLETE, CONFIG_BT_DEVICE_NAME, sizeof(CONFIG_BT_DEVICE_NAME) - 1),
};

static K_MUTEX_DEFINE(conn_mutex);
static struct bt_conn *current;
static atomic_t pairing_until_s;

static int ble_send(const uint8_t *msg, size_t len);
static size_t ble_max_len(void);

static const struct link ble_link = {
    .name = "BLE",
    .send = ble_send,
    .max_len = ble_max_len,
};

static struct bt_conn *get_conn(void)
{
    struct bt_conn *conn;

    k_mutex_lock(&conn_mutex, K_FOREVER);
    conn = current ? bt_conn_ref(current) : NULL;
    k_mutex_unlock(&conn_mutex);
    return conn;
}

static ssize_t on_write(struct bt_conn *conn, const struct bt_gatt_attr *attr, const void *buf,
                        uint16_t len, uint16_t offset, uint8_t flags)
{
    if (offset != 0 || (flags & BT_GATT_WRITE_FLAG_PREPARE)) {
        return BT_GATT_ERR(BT_ATT_ERR_INVALID_OFFSET);
    }
    bridge_link_rx(&ble_link, buf, len);
    return len;
}

BT_GATT_SERVICE_DEFINE(bridge_service,
    BT_GATT_PRIMARY_SERVICE(&service_uuid),
    BT_GATT_CHARACTERISTIC(&to_portal_uuid.uuid, BT_GATT_CHRC_NOTIFY, BT_GATT_PERM_NONE,
                           NULL, NULL, NULL),
    BT_GATT_CCC(NULL, BT_GATT_PERM_READ_LESC | BT_GATT_PERM_WRITE_LESC),
    BT_GATT_CHARACTERISTIC(&to_bridge_uuid.uuid,
                           BT_GATT_CHRC_WRITE | BT_GATT_CHRC_WRITE_WITHOUT_RESP,
                           BT_GATT_PERM_WRITE_LESC, NULL, on_write, NULL),
);

static int ble_send(const uint8_t *msg, size_t len)
{
    struct bt_conn *conn = get_conn();
    int ret = -ENOTCONN;

    if (conn != NULL) {
        if (bt_conn_get_security(conn) >= BT_SECURITY_L4) {
            /* attrs[2] is the value of the first characteristic. Waits for a free buffer. */
            ret = bt_gatt_notify(conn, &bridge_service.attrs[2], msg, len);
        }
        bt_conn_unref(conn);
    }
    return ret;
}

static size_t ble_max_len(void)
{
    struct bt_conn *conn = get_conn();
    size_t len = 0;

    if (conn != NULL) {
        len = bt_gatt_get_mtu(conn) - 3;
        bt_conn_unref(conn);
    }
    return len;
}

static void advertise(struct k_work *work)
{
    int ret = bt_le_adv_start(BT_LE_ADV_CONN_FAST_2, adv, ARRAY_SIZE(adv), scan_response,
                              ARRAY_SIZE(scan_response));

    if (ret != 0 && ret != -EALREADY) {
        LOG_ERR("Advertising failed (%d)", ret);
    }
}
static K_WORK_DEFINE(advertise_work, advertise);

static void on_connected(struct bt_conn *conn, uint8_t error)
{
    if (error != 0) {
        k_work_submit(&advertise_work);
        return;
    }
    k_mutex_lock(&conn_mutex, K_FOREVER);
    current = bt_conn_ref(conn);
    k_mutex_unlock(&conn_mutex);
    (void)bt_conn_set_security(conn, BT_SECURITY_L4);
}

static void on_disconnected(struct bt_conn *conn, uint8_t reason)
{
    struct bt_conn *old;

    LOG_INF("Disconnected (0x%02x)", reason);
    k_mutex_lock(&conn_mutex, K_FOREVER);
    old = current;
    current = NULL;
    k_mutex_unlock(&conn_mutex);
    if (old != NULL) {
        bt_conn_unref(old);
    }
    bridge_link_down(&ble_link);
}

static void on_recycled(void)
{
    k_work_submit(&advertise_work);
}

static void on_security(struct bt_conn *conn, bt_security_t level, enum bt_security_err error)
{
    if (error != 0 || level < BT_SECURITY_L4) {
        LOG_WRN("No secure connection (level %d, error %d)", level, error);
        (void)bt_conn_disconnect(conn, BT_HCI_ERR_AUTH_FAIL);
        return;
    }
    LOG_INF("Encrypted and authenticated");
}

BT_CONN_CB_DEFINE(conn_callbacks) = {
    .connected = on_connected,
    .disconnected = on_disconnected,
    .recycled = on_recycled,
    .security_changed = on_security,
};

static bool pairing_open(void)
{
    return k_uptime_seconds() < atomic_get(&pairing_until_s);
}

static enum bt_security_err on_pairing_request(struct bt_conn *conn,
                                               const struct bt_conn_pairing_feat *const feat)
{
    if (!pairing_open()) {
        LOG_WRN("Pairing refused, press the button first");
        return BT_SECURITY_ERR_PAIR_NOT_ALLOWED;
    }
    return BT_SECURITY_ERR_SUCCESS;
}

static void on_passkey(struct bt_conn *conn, unsigned int passkey)
{
    printk("Passkey: %06u\n", passkey);
}

static void on_pairing_cancel(struct bt_conn *conn)
{
    LOG_WRN("Pairing cancelled");
}

static const struct bt_conn_auth_cb auth_callbacks = {
    .pairing_accept = on_pairing_request,
    .passkey_display = on_passkey,
    .cancel = on_pairing_cancel,
};

static void on_paired(struct bt_conn *conn, bool bonded)
{
    atomic_set(&pairing_until_s, 0);
    LOG_INF("Paired");
}

static struct bt_conn_auth_info_cb auth_info = {
    .pairing_complete = on_paired,
};

static void on_button(struct input_event *event, void *user_data)
{
    if (event->type == INPUT_EV_KEY && event->value != 0) {
        atomic_set(&pairing_until_s, k_uptime_seconds() + CONFIG_BRIDGE_PAIRING_WINDOW_S);
        LOG_INF("Pairing possible for %d s", CONFIG_BRIDGE_PAIRING_WINDOW_S);
    }
}
INPUT_CALLBACK_DEFINE(DEVICE_DT_GET(DT_PARENT(DT_ALIAS(sw0))), on_button, NULL);

/*
 * Zephyr would take a new random address at every start and not store it. A paired
 * portal could not find the board again, so the address comes from the chip ID.
 */
static int set_address(void)
{
    bt_addr_le_t address = {.type = BT_ADDR_LE_RANDOM};
    uint8_t id[16];
    ssize_t len = hwinfo_get_device_id(id, sizeof(id));
    int ret;

    if (len <= 0) {
        return len < 0 ? len : -ENODATA;
    }
    sys_put_le32(crc32_ieee(id, len), &address.a.val[0]);
    sys_put_le16(crc16_itu_t(0xffff, id, len), &address.a.val[4]);
    BT_ADDR_SET_STATIC(&address.a);
    ret = bt_id_create(&address, NULL);
    return ret < 0 ? ret : 0;
}

int link_ble_start(void)
{
    int ret = bt_conn_auth_cb_register(&auth_callbacks);

    ret = ret ? ret : bt_conn_auth_info_cb_register(&auth_info);
    ret = ret ? ret : set_address();
    ret = ret ? ret : bt_enable(NULL);
    ret = ret ? ret : settings_load();
    if (ret == 0) {
        k_work_submit(&advertise_work);
    }
    return ret;
}
