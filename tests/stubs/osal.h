/* Host stand-in for the SDK osal.h: just enough for the application sources. */
#ifndef OSAL_H_
#define OSAL_H_

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <unistd.h>

/* From config/custom_config_qspi.h, which needs the SDK */
#define CONFIG_RETARGET
#define dg_configUSE_NANO_PRINTF 1

#define OS_ASSERT(x)            assert(x)
#define ASSERT_ERROR(x)         assert(x)

typedef struct fake_timer *OS_TIMER;
typedef void (*fake_timer_cb_t)(OS_TIMER);
typedef void (*fake_task_t)(void *);
typedef const char *OS_TASK;
typedef int OS_BASE_TYPE;

/* One tick is one millisecond */
#define OS_MS_2_TICKS(ms)       (ms)
#define OS_TICKS_2_MS(ticks)    (ticks)
#define OS_TIMER_FOREVER        0
#define pdTRUE                  1
#define pdFALSE                 0

OS_TIMER fake_timer_create(const char *name, uint32_t period, bool reload, fake_timer_cb_t cb);
void fake_timer_start(OS_TIMER timer);
void fake_timer_stop(OS_TIMER timer);
void fake_timer_change_period(OS_TIMER timer, uint32_t period);
bool fake_timer_active(OS_TIMER timer);
uint32_t fake_ticks(void);

#define OS_TIMER_CREATE(name, period, reload, id, cb)   fake_timer_create(name, period, reload, cb)
#define OS_TIMER_RESET(timer, wait)                     fake_timer_start(timer)
#define OS_TIMER_STOP(timer, wait)                      fake_timer_stop(timer)
#define OS_TIMER_CHANGE_PERIOD(timer, period, wait)     fake_timer_change_period(timer, period)
#define OS_TIMER_IS_ACTIVE(timer)                       fake_timer_active(timer)
#define OS_GET_TICK_COUNT()                             fake_ticks()
#define OS_DELAY(ticks)                                 fake_delay(ticks)

void fake_delay(uint32_t ticks);
OS_BASE_TYPE fake_task_create(const char *name, fake_task_t task);
void fake_notify(uint32_t bits);
uint32_t fake_notify_wait(void);
void vTaskStartScheduler(void);

#define OS_OK                       0
#define OS_TASK_CREATE_SUCCESS      1
#define OS_TASK_PRIORITY_NORMAL     1
#define OS_TASK_PRIORITY_HIGHEST    2
#define OS_STACK_WORD_SIZE          4
#define OS_TASK_NOTIFY_ALL_BITS     0xFFFFFFFF
#define OS_TASK_NOTIFY_FOREVER      0
#define configMINIMAL_STACK_SIZE    100

#define OS_TASK_CREATE(name, task, arg, stack, prio, handle) \
        ((handle) = (name), fake_task_create(name, task))
#define OS_TASK_DELETE(handle)                          ((void)(handle))
#define OS_TASK_NOTIFY(task, bits, action)              fake_notify(bits)
#define OS_TASK_NOTIFY_FROM_ISR(task, bits, action)     fake_notify(bits)
#define OS_TASK_NOTIFY_WAIT(clear_in, clear_out, value, wait) \
        (*(value) = fake_notify_wait(), OS_OK)

#endif /* OSAL_H_ */
