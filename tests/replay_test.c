/*
 * Host replay test: runs the real firmware sources (main.c, app.c, app_pid.c,
 * can_bus_api.c, ee_printf.c and the MCP25xxFD driver) against two simulated
 * MCP2518FD controllers and a simulated clock.
 *
 * The controllers sit below the SPI transfer function, so every frame that
 * reaches a TX FIFO is seen, whichever code path put it there.
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "osal.h"
#include "drv_canfdspi_api.h"
#include "drv_canfdspi_register.h"
#include "can_bus_api.h"
#include "runtime_api.h"

#define CHECK(cond, ...) \
        do { \
                if (!(cond)) { \
                        printf("FAIL %s:%d: ", __FILE__, __LINE__); \
                        printf(__VA_ARGS__); \
                        printf("\n"); \
                        exit(1); \
                } \
        } while (0)

/* ---------------------------------------------------------------- frames -- */

typedef struct {
        uint32_t at; /* ms since boot */
        int bus;
        uint32_t id; /* above 0x7FF: extended */
        uint8_t data[8];
} frame_t;

static frame_t rx_frames[2000];
static int rx_count, rx_next, rx_accepted;

static void add_frame(uint32_t delta, int bus, uint32_t id, const char *hex)
{
        CHECK(rx_count < 2000, "too many frames");
        frame_t *f = &rx_frames[rx_count];
        f->at = (rx_count ? rx_frames[rx_count - 1].at : 0) + delta;
        f->bus = bus;
        f->id = id;
        for (int digits = 0; digits < 16 && (isxdigit((unsigned char)*hex) || *hex == ' '); hex++) {
                if (*hex != ' ') {
                        int v = isdigit((unsigned char)*hex) ? *hex - '0' : toupper((unsigned char)*hex) - 'A' + 10;
                        f->data[digits / 2] |= digits % 2 ? v : v << 4;
                        digits++;
                }
        }
        rx_count++;
}

/* Reads every "<id>#<data>" of the reverse-engineering notes, "<+ms>" is the gap to the previous frame */
static int load_capture(const char *path)
{
        char line[512];
        int before = rx_count;
        FILE *file = fopen(path, "r");
        CHECK(file, "cannot open %s", path);
        while (fgets(line, sizeof(line), file)) {
                char *hash = strchr(line, '#');
                if (!hash)
                        continue;
                char *start = hash;
                while (start > line && isxdigit((unsigned char)start[-1]))
                        start--;
                if (hash - start < 3)
                        continue;
                char *gap = strstr(hash, "<+");
                long delta = gap ? strtol(gap + 2, NULL, 10) : 100;
                add_frame(delta > 0 ? delta : 0, 0, strtoul(start, NULL, 16), hash + 1);
        }
        fclose(file);
        return rx_count - before;
}

/* ---------------------------------------------------- simulated MCP2518FD -- */

#define FIFO_REG(ch)    (cREGADDR_CiFIFOCON + (ch) * CiFIFO_OFFSET)
#define FIFO_SLOT(ch)   ((ch) * 16) /* one 8 byte message object per FIFO is enough here */

static struct {
        uint8_t mem[0x1000];
        int rx_channel; /* FIFO holding an unread frame, 0 if none */
        int requested_mode;
        uint32_t mode_change_at;
} chips[2];

static bool mode_stuck; /* the controllers never leave configuration mode */

static struct {
        int bus, fifo;
        uint32_t at;
        char text[32]; /* <id>#<data> */
} tx_log[20000];
static int tx_count;

static uint32_t get_word(int bus, uint16_t addr)
{
        uint8_t *p = &chips[bus].mem[addr];
        return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put_word(int bus, uint16_t addr, uint32_t word)
{
        for (int i = 0; i < 4; i++)
                chips[bus].mem[addr + i] = word >> (8 * i);
}

/* A requested mode becomes active a little later, like on a busy bus */
static int op_mode(int bus)
{
        uint8_t *reg = &chips[bus].mem[cREGADDR_CiCON + 2];
        if (fake_ticks() >= chips[bus].mode_change_at && !mode_stuck)
                *reg = (*reg & 0x1F) | chips[bus].requested_mode << 5;
        return *reg >> 5;
}

static void log_transmit(int bus, int fifo)
{
        uint16_t slot = cRAMADDR_START + FIFO_SLOT(fifo);
        uint32_t w0 = get_word(bus, slot);
        bool ext = get_word(bus, slot + 4) & 0x10;
        uint32_t sid = w0 & 0x7FF;
        uint8_t *d = &chips[bus].mem[slot + 8];

        CHECK(tx_count < 20000, "TX log full");
        tx_log[tx_count].bus = bus;
        tx_log[tx_count].fifo = fifo;
        tx_log[tx_count].at = fake_ticks();
        snprintf(tx_log[tx_count].text, sizeof(tx_log[0].text), "%X#%02X%02X%02X%02X%02X%02X%02X%02X",
                 ext ? sid << 18 | (w0 >> 11 & 0x3FFFF) : sid, d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7]);
        tx_count++;
}

static void chip_write(int bus, uint16_t addr, uint8_t value)
{
        uint8_t *mem = chips[bus].mem;

        if (addr == cREGADDR_CiCON + 2) { /* OPMOD is read only */
                mem[addr] = (mem[addr] & 0xE0) | (value & 0x1F);
                return;
        }
        if (addr >= FIFO_REG(0) && addr < FIFO_REG(32) && (addr - FIFO_REG(0)) % CiFIFO_OFFSET == 1) {
                int fifo = (addr - FIFO_REG(0)) / CiFIFO_OFFSET;
                bool is_tx = fifo == 0 || (mem[addr - 1] & 0x80);
                if (is_tx && (value & 0x03)) /* UINC or TXREQ */
                        log_transmit(bus, fifo);
                else if (!is_tx && (value & 0x01) && chips[bus].rx_channel == fifo)
                        chips[bus].rx_channel = 0;
                return;
        }
        mem[addr] = value;
        if (addr == cREGADDR_CiCON + 3) {
                chips[bus].requested_mode = value & 0x07;
                chips[bus].mode_change_at = fake_ticks() + 15;
        }
}

int8_t runtime_spi_transfer_data(uint8_t bus, uint8_t *tx, uint8_t *rx, uint16_t size)
{
        uint16_t addr = (tx[0] & 0x0F) << 8 | tx[1];

        CHECK(bus < 2 && addr + size - 2 <= 0x1000, "SPI access out of range");
        switch (tx[0] >> 4) {
        case cINSTRUCTION_RESET:
                memset(&chips[bus], 0, sizeof(chips[bus]));
                chips[bus].requested_mode = CAN_CONFIGURATION_MODE;
                chips[bus].mem[cREGADDR_CiCON + 2] = CAN_CONFIGURATION_MODE << 5;
                chips[bus].mem[FIFO_REG(0)] = 0x80; /* the TX queue always reads as TX FIFO */
                break;
        case cINSTRUCTION_WRITE:
                for (int i = 2; i < size; i++)
                        chip_write(bus, addr + i - 2, tx[i]);
                chips[bus].mem[FIFO_REG(0)] |= 0x80;
                break;
        case cINSTRUCTION_READ:
                op_mode(bus);
                chips[bus].mem[cREGADDR_CiVEC + 3] = chips[bus].rx_channel;
                for (int ch = 0; ch < 32; ch++) {
                        chips[bus].mem[FIFO_REG(ch) + 4] = ch && chips[bus].rx_channel == ch;
                        put_word(bus, FIFO_REG(ch) + 8, FIFO_SLOT(ch));
                }
                memcpy(rx + 2, &chips[bus].mem[addr], size - 2);
                break;
        default:
                CHECK(false, "unexpected SPI instruction 0x%X", tx[0] >> 4);
        }
        return 0;
}

/* A frame on the bus: goes through the configured filters into the linked RX FIFO */
static void chip_receive(const frame_t *f)
{
        int mode = op_mode(f->bus);
        bool ext = f->id > 0x7FF;
        uint32_t w0 = ext ? f->id >> 18 | (f->id & 0x3FFFF) << 11 : f->id;

        if (mode != CAN_NORMAL_MODE && mode != CAN_CLASSIC_MODE && mode != CAN_LISTEN_ONLY_MODE)
                return;
        for (int i = 0; i < 32; i++) {
                uint8_t con = chips[f->bus].mem[cREGADDR_CiFLTCON + i];
                uint32_t obj = get_word(f->bus, cREGADDR_CiFLTOBJ + i * CiFILTER_OFFSET);
                uint32_t mask = get_word(f->bus, cREGADDR_CiMASK + i * CiFILTER_OFFSET);
                if (!(con & 0x80) || ((w0 ^ obj) & mask & 0x1FFFFFFF))
                        continue;
                if ((mask >> 30 & 1) && (obj >> 30 & 1) != ext)
                        continue;
                uint16_t slot = cRAMADDR_START + FIFO_SLOT(con & 0x1F);
                put_word(f->bus, slot, w0);
                put_word(f->bus, slot + 4, 8 | ext << 4);
                memcpy(&chips[f->bus].mem[slot + 8], f->data, 8);
                chips[f->bus].rx_channel = con & 0x1F;
                rx_accepted++;
                return;
        }
}

/* ------------------------------------------------------ runtime and board -- */

static void (*wakeup_cb)(void);

void runtime_clock_init(void) {}
void runtime_peripherals_init(void (*periph_init_cb)(void)) { periph_init_cb(); }
void runtime_wakeup_init(void (*cb)(void)) { wakeup_cb = cb; }
void runtime_wakeup_clear_status(void) {}
void runtime_gpio_init_default(void) {}
bool runtime_k1_button_pressed(void) { return false; }
bool runtime_int_detected(void) { return chips[0].rx_channel; }
bool runtime_int2_detected(void) { return chips[1].rx_channel; }
void runtime_spi_open_handles(void) {}
void retarget_init(void) {}

/* newlib functions used by ee_printf.c that glibc has under another name */
char *ecvtbuf(double value, int digits, int *decpt, int *sign, char *buf)
{
        ecvt_r(value, digits, decpt, sign, buf, 80);
        return buf;
}

char *fcvtbuf(double value, int digits, int *decpt, int *sign, char *buf)
{
        fcvt_r(value, digits, decpt, sign, buf, 80);
        return buf;
}

static char uart[400000];
static size_t uart_len;

int _write(int fd, char *ptr, int len)
{
        (void)fd;
        CHECK(uart_len + len < sizeof(uart), "UART log full");
        memcpy(&uart[uart_len], ptr, len);
        uart_len += len;
        return len;
}

/* -------------------------------------------------------- simulated RTOS -- */

struct fake_timer {
        const char *name;
        uint32_t period, deadline;
        bool reload, active;
        fake_timer_cb_t cb;
        int fired;
};

static struct fake_timer timers[8];
static int timer_count;
static uint32_t now, notifications;
static fake_task_t tasks[4];
static int task_count;

static void check_results(void);

uint32_t fake_ticks(void) { return now; }
void fake_delay(uint32_t ticks) { now += ticks; }
void fake_notify(uint32_t bits) { notifications |= bits; }

OS_TIMER fake_timer_create(const char *name, uint32_t period, bool reload, fake_timer_cb_t cb)
{
        CHECK(timer_count < 8, "too many timers");
        timers[timer_count] = (struct fake_timer){ .name = name, .period = period, .reload = reload, .cb = cb };
        return &timers[timer_count++];
}

void fake_timer_start(OS_TIMER timer)
{
        timer->active = true;
        timer->deadline = now + timer->period;
}

void fake_timer_stop(OS_TIMER timer) { timer->active = false; }
bool fake_timer_active(OS_TIMER timer) { return timer->active; }

void fake_timer_change_period(OS_TIMER timer, uint32_t period)
{
        timer->period = period;
        fake_timer_start(timer);
}

OS_BASE_TYPE fake_task_create(const char *name, fake_task_t task)
{
        (void)name;
        CHECK(task_count < 4, "too many tasks");
        tasks[task_count++] = task;
        return OS_TASK_CREATE_SUCCESS;
}

void vTaskStartScheduler(void)
{
        for (int i = 0; i < task_count; i++)
                tasks[i](NULL);
}

/* The application task blocks here: move time to the next timer or frame */
uint32_t fake_notify_wait(void)
{
        while (!notifications) {
                struct fake_timer *due = NULL;

                CHECK(!chips[0].rx_channel && !chips[1].rx_channel, "received frame not read");
                if (rx_next == rx_count) {
                        check_results();
                        exit(0);
                }
                for (int i = 0; i < timer_count; i++) {
                        if (timers[i].active && (!due || timers[i].deadline < due->deadline))
                                due = &timers[i];
                }
                if (due && due->deadline <= rx_frames[rx_next].at) {
                        now = due->deadline > now ? due->deadline : now;
                        due->fired++;
                        due->active = due->reload;
                        due->deadline = now + due->period;
                        due->cb(due);
                } else {
                        const frame_t *f = &rx_frames[rx_next++];
                        now = f->at > now ? f->at : now;
                        chip_receive(f);
                        if (chips[f->bus].rx_channel)
                                wakeup_cb();
                }
        }
        uint32_t bits = notifications;
        notifications = 0;
        return bits;
}

/* -------------------------------------------------------------- scenario -- */

static uint32_t scenario_end;

static void load_scenario(void)
{
        /* The car writes the cockpit text field once, from then on the firmware may use it */
        add_frame(1000, 0, 0x17333211, "80083C93076F6666");
        /* Asterisk on the wheel: start/stop bit is set in the next console button frame */
        add_frame(1000, 0, 0x65A, "0000021000803D00");
        add_frame(1000, 0, 0x5BF, "2100013100000000");
        add_frame(1000, 0, 0x65A, "0000021000803D00");
        /* Mirror knob up in "Efficiency": three clicks to "Dynamic" */
        add_frame(1000, 0, 0x65A, "0000021000803D00");
        add_frame(500, 0, 0x386, "0000002500005000");
        add_frame(1500, 0, 0x6AE, "0000010000000000");
        add_frame(1000, 0, 0x65A, "0000021000803D00");
        add_frame(1000, 0, 0x65A, "0000021000803D00");
        /* Oil temperature 90, then the OBD answers: 50 and 20 degrees, 50 %, 12.5 V */
        add_frame(1500, 0, 0x640, "0000960000000000");
        add_frame(100, 1, 0x7E8, "0341055A00000000");
        add_frame(100, 1, 0x7E8, "0341463C00000000");
        add_frame(100, 1, 0x7E8, "03412F8000000000");
        add_frame(100, 1, 0x7E8, "04414230D4000000");
        /* The car overwrites the text field, the firmware puts its own text back */
        add_frame(1000, 0, 0x17333211, "80083C93076F6666");
        /* OK on the wheel stops the OBD requests, the next OK starts them again */
        add_frame(3100, 0, 0x5BF, "0800013100000000");
        add_frame(30000, 0, 0x5BF, "0800013100000000");
        add_frame(15000, 0, 0x5BF, "0000003100000000");
        scenario_end = rx_frames[rx_count - 1].at;
}

static int timer_fired(const char *name)
{
        for (int i = 0; i < timer_count; i++) {
                if (!strcmp(timers[i].name, name))
                        return timers[i].fired;
        }
        CHECK(false, "no timer %s", name);
}

/* Default build: nothing may reach a TX FIFO, whatever was received, printed or timed */
static void check_silent(void)
{
        CHECK(tx_count == 0, "%d frames in TX FIFOs, first %s", tx_count, tx_log[0].text);
        for (int bus = 0; bus < 2; bus++) {
                CHECK(op_mode(bus) == CAN_LISTEN_ONLY_MODE, "bus %d in mode %d", bus, op_mode(bus));
                for (int fifo = 0; fifo < 3; fifo++) {
                        for (int i = 0; i < 16; i++)
                                CHECK(chips[bus].mem[cRAMADDR_START + FIFO_SLOT(fifo) + i] == 0xFF, "bus %d: RAM of TX FIFO %d written", bus, fifo);
                }
        }
        CHECK(!timer_fired("pid"), "OBD request timer ran");
}

/* Counter-check with CAN_TX_ENABLED=1: exactly the expected frames, in order */
static void check_transmitted(void)
{
        static const struct {
                int bus, fifo;
                const char *text;
        } expected[] = {
                /* Console button: start/stop, then three drive select clicks */
                { 0, 0, "65A#0000021100803D00" },
                { 0, 0, "65A#0000021002803D00" }, { 0, 0, "65A#0000021002803D00" }, { 0, 0, "65A#0000021002803D00" },
                /* OBD requests */
                { 1, 2, "7E0#0201050000000000" }, { 1, 2, "7E0#0201460000000000" },
                { 1, 2, "7E0#02012F0000000000" }, { 1, 2, "7E0#0201420000000000" },
                /* Cockpit text "12.5V 20/50/90C 50%", again after the car has overwritten it */
                { 0, 1, "17333211#80163C931531322E" }, { 0, 1, "17333211#C035562032302F35" },
                { 0, 1, "17333211#C1302F3930432035" }, { 0, 1, "17333211#C230252020202020" },
                { 0, 1, "17333211#80163C931531322E" }, { 0, 1, "17333211#C035562032302F35" },
                { 0, 1, "17333211#C1302F3930432035" }, { 0, 1, "17333211#C230252020202020" },
                /* OBD requests, stopped and started again with the OK button */
                { 1, 2, "7E0#0201050000000000" }, { 1, 2, "7E0#0201460000000000" },
                { 1, 2, "7E0#02012F0000000000" }, { 1, 2, "7E0#0201420000000000" },
        };
        const int count = sizeof(expected) / sizeof(expected[0]);
        int sent = 0;

        while (sent < tx_count && tx_log[sent].at <= scenario_end) {
                CHECK(sent < count, "unexpected frame %s", tx_log[sent].text);
                CHECK(!strcmp(tx_log[sent].text, expected[sent].text), "frame %d is %s, expected %s", sent, tx_log[sent].text, expected[sent].text);
                CHECK(tx_log[sent].bus == expected[sent].bus && tx_log[sent].fifo == expected[sent].fifo, "%s in wrong FIFO", tx_log[sent].text);
                sent++;
        }
        CHECK(sent == count, "only %d of %d expected frames sent", sent, count);
        for (int bus = 0; bus < 2; bus++)
                CHECK(op_mode(bus) == CAN_CLASSIC_MODE, "bus %d in mode %d", bus, op_mode(bus));
}

static void check_results(void)
{
        if (mode_stuck) {
                for (int bus = 0; bus < 2; bus++)
                        CHECK(chips[bus].requested_mode == CAN_CONFIGURATION_MODE, "bus %d not taken off the bus", bus);
                CHECK(strstr(uart, "CAN0 mode change failed") && strstr(uart, "CAN1 mode change failed"), "mode failure not reported");
                printf("PASS: failed mode change detected\n");
                return;
        }

        if (CAN_TX_ENABLED)
                check_transmitted();
        else
                check_silent();

        /* Both builds must have gone through the paths that used to transmit */
        CHECK(timer_fired("tmr") && timer_fired("prt"), "button and cockpit timers never ran");
        CHECK(strstr(uart, "12.5V 20/50/90C 50%"), "vehicle values missing on the UART");
        printf("PASS: CAN_TX_ENABLED=%d, %d frames replayed (%d past the filters), %d in TX FIFOs\n",
               CAN_TX_ENABLED, rx_count, rx_accepted, tx_count);
}

int firmware_main(void);

int main(int argc, char **argv)
{
        CHECK(argc == 2 || argc == 3, "usage: %s <capture file> [stuck]", argv[0]);
        mode_stuck = argc == 3;
        load_scenario();
        int capture_frames = load_capture(argv[1]);
        CHECK(capture_frames > 700, "only %d frames found in %s", capture_frames, argv[1]);
        firmware_main();
        CHECK(false, "firmware returned");
}
