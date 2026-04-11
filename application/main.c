/******************************************************************************************
Copyright 2020 Konstantinos Zafeiropoulos. All rights reserved.

Redistribution and use in source and binary forms, with or without modification, 
are permitted provided that the following conditions are met:
1. Redistributions of source code must retain the above copyright notice, 
this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice, 
this list of conditions and the following disclaimer in the documentation 
and/or other materials provided with the distribution.
3. Neither the name of the copyright holder nor the names of its contributors 
may be used to endorse or promote products derived from this software without 
specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND 
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES 
OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL 
THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, 
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT 
OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, 
 OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS 
 SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 ****************************************************************************************
 */

#include <string.h>
#include <stdio.h>
#include <stdbool.h>

#include "osal.h"
#include "drv_canfdspi_api.h"
#include "drv_canfdspi_register.h"
#include "runtime_api.h"

int ee_printf(const char *fmt, ...);
#define printf ee_printf

/* Task priorities */
#define mainTEMPLATE_TASK_PRIORITY              ( OS_TASK_PRIORITY_NORMAL )

#define SPI_NOTIF 1<<8
#define PID_NOTIF 1<<7
#define APP_NOTIF 1<<6
#define PRT_NOTIF 1<<5
#define IGL_NOTIF 1<<4

/*
 * Perform any application specific hardware configuration.  The clocks,
 * memory, etc. are configured before main() is called.
 */
static void prvSetupHardware( void );
/*
 * Task functions .
 */
static void prvTemplateTask( void *pvParameters );

static OS_TASK xHandle;
static OS_TASK task_h = NULL;

void APP_CANFDSPI_Init();
void APP_CANFDSPI2_Init();
void handle_spi_interrupt();
void handle_spi2_interrupt();

void pid_timer_cb_exec();
void app_timer_cb_exec();
void print_timer_cb_exec();
void igla_deactivate_cb_exec();

int8_t DRV_SPI_TransferData(uint8_t spiSlaveDeviceIndex, uint8_t *SpiTxData, uint8_t *SpiRxData, uint16_t spiTransferSize)
{
        return runtime_spi_transfer_data(spiSlaveDeviceIndex, SpiTxData, SpiRxData, spiTransferSize);
}
///////////////////////////////////////////////////////////////////////////////////////////////////////////////////

void gpio_cb(){ // ISR triggered either by button press or any MSC2518FD interrupt
        OS_TASK_NOTIFY_FROM_ISR(task_h, SPI_NOTIF, OS_NOTIFY_SET_BITS);
        runtime_wakeup_clear_status();
}

void pid_timer_cb(OS_TIMER pxTime){ // Generic SW timer interrupt
        OS_TASK_NOTIFY(task_h, PID_NOTIF, OS_NOTIFY_SET_BITS);
}

void app_timer_cb(OS_TIMER pxTime){ // Generic SW timer interrupt
        OS_TASK_NOTIFY(task_h, APP_NOTIF, OS_NOTIFY_SET_BITS);
}

void print_timer_cb(OS_TIMER pxTime){ // Generic SW timer interrupt
        OS_TASK_NOTIFY(task_h, PRT_NOTIF, OS_NOTIFY_SET_BITS);
}

void igla_deactivate_cb(OS_TIMER pxTime){ // Generic SW timer interrupt
        OS_TASK_NOTIFY(task_h, IGL_NOTIF, OS_NOTIFY_SET_BITS);
}


///////////////////////////////////////////////////////////////////////////////////////////////////////////////////


static void system_init( void *pvParameters )
{


#if defined CONFIG_RETARGET
        extern void retarget_init(void);
#endif

        runtime_clock_init();

        /* Prepare the hardware to run this demo. */
        prvSetupHardware();

#if defined CONFIG_RETARGET
        retarget_init();
#endif

        /* Start main task here (text menu available via UART1 to control application) */
        OS_TASK_CREATE( "Template",            /* The text name assigned to the task, for
                                                           debug only; not used by the kernel. */
                        prvTemplateTask,                /* The function that implements the task. */
                        NULL,                           /* The parameter passed to the task. */
                        1024 * 8,
                                                        /* The number of bytes to allocate to the
                                                           stack of the task. */
                        mainTEMPLATE_TASK_PRIORITY,     /* The priority assigned to the task. */
                        task_h );                       /* The task handle */
        OS_ASSERT(task_h);

        /* the work of the SysInit task is done */
        OS_TASK_DELETE( xHandle );
}

/**
 * @brief Template main creates a SysInit task, which creates a Template task
 */
int main( void )
{
        OS_BASE_TYPE status;

        /* Start the two tasks as described in the comments at the top of this
        file. */
        status = OS_TASK_CREATE("SysInit",              /* The text name assigned to the task, for
                                                           debug only; not used by the kernel. */
                        system_init,                    /* The System Initialization task. */
                        ( void * ) 0,                   /* The parameter passed to the task. */
                        configMINIMAL_STACK_SIZE * OS_STACK_WORD_SIZE,
                                                        /* The number of bytes to allocate to the
                                                           stack of the task. */
                        OS_TASK_PRIORITY_HIGHEST,       /* The priority assigned to the task. */
                        xHandle );                      /* The task handle */
        OS_ASSERT(status == OS_TASK_CREATE_SUCCESS);



        /* Start the tasks and timer running. */
        vTaskStartScheduler();

        /* If all is well, the scheduler will now be running, and the following
        line will never be reached.  If the following line does execute, then
        there was insufficient FreeRTOS heap memory available for the idle and/or
        timer tasks to be created.  See the memory management section on the
        FreeRTOS web site for more details. */
        for ( ;; );

}


static void prvTemplateTask( void *pvParameters )
{

        /* Initialise xNextWakeTime - this only needs to be done once. */
       // xNextWakeTime = OS_GET_TICK_COUNT();

        runtime_wakeup_init(gpio_cb);
        runtime_spi_open_handles();

        APP_CANFDSPI_Init();
        APP_CANFDSPI2_Init();

        printf("App started!\r\n");

        for ( ;; ) {
                OS_BASE_TYPE ret;
                uint32_t notif;
                /* Place this task in the blocked state until it is time to run again.
                   The block time is specified in ticks, the constant used converts ticks
                   to ms.  While in the Blocked state this task will not consume any CPU
                   time. */

                ret = OS_TASK_NOTIFY_WAIT(0, OS_TASK_NOTIFY_ALL_BITS, &notif, OS_TASK_NOTIFY_FOREVER);
                             /* Blocks forever waiting for task notification. The return value must be OS_OK */
                OS_ASSERT(ret == OS_OK);


                if (notif & PID_NOTIF) { // Serve SW timer interrupt notification - trigger OBD pid reads
                        pid_timer_cb_exec();
                }
                if (notif & APP_NOTIF) { // Serve SW timer interrupt notification - transmit "drive select" or "start stop" button command
                        app_timer_cb_exec();
                }
                if (notif & PRT_NOTIF) { // Serve SW timer interrupt notification - update virtual cockpit with last printf string
                        print_timer_cb_exec();
                }
                if (notif & IGL_NOTIF) { // Serve SW timer interrupt notification
                        igla_deactivate_cb_exec();
                }
                if (notif & SPI_NOTIF) { // Serve MSC2518FD interrupt notification
                        do{
                                handle_spi_interrupt();
                                handle_spi2_interrupt();
                                if (runtime_k1_button_pressed()) { // Check if more interrupts are still pending, need to serve all in order for
                                                               // the pin get high and trigger again
                                        printf("key\r\n");
                                        while (runtime_k1_button_pressed());
                                }
                        }while(runtime_int2_detected()||runtime_int_detected());
                }

        }
}
/* $code_snippet END */

/**
 * @brief Initialize the peripherals domain after power-up.
 *
 */



static void periph_init(void)
{
        runtime_gpio_init_default();
}

/**
 * @brief Hardware Initialization
 */
static void prvSetupHardware( void )
{

        /* Init hardware */
        runtime_peripherals_init(periph_init);

}

/**
 * @brief Malloc fail hook
 */
void vApplicationMallocFailedHook( void )
{
        /* vApplicationMallocFailedHook() will only be called if
        configUSE_MALLOC_FAILED_HOOK is set to 1 in FreeRTOSConfig.h.  It is a hook
        function that will get called if a call to OS_MALLOC() fails.
        OS_MALLOC() is called internally by the kernel whenever a task, queue,
        timer or semaphore is created.  It is also called by various parts of the
        demo application.  If heap_1.c or heap_2.c are used, then the size of the
        heap available to OS_MALLOC() is defined by configTOTAL_HEAP_SIZE in
        FreeRTOSConfig.h, and the xPortGetFreeHeapSize() API function can be used
        to query the size of free heap space that remains (although it does not
        provide information on how the remaining heap might be fragmented). */
        ASSERT_ERROR(0);
}

/**
 * @brief Application idle task hook
 */
void vApplicationIdleHook( void )
{
        /* vApplicationIdleHook() will only be called if configUSE_IDLE_HOOK is set
        to 1 in FreeRTOSConfig.h.  It will be called on each iteration of the idle
        task.  It is essential that code added to this hook function never attempts
        to block in any way (for example, call OS_QUEUE_GET() with a block time
        specified, or call OS_DELAY()).  If the application makes use of the
        OS_TASK_DELETE() API function (as this demo application does) then it is also
        important that vApplicationIdleHook() is permitted to return to its calling
        function, because it is the responsibility of the idle task to clean up
        memory allocated by the kernel to any task that has since been deleted. */
}

/**
 * @brief Application stack overflow hook
 */
void vApplicationStackOverflowHook( OS_TASK pxTask, char *pcTaskName )
{
        ( void ) pcTaskName;
        ( void ) pxTask;

        /* Run time stack overflow checking is performed if
        configCHECK_FOR_STACK_OVERFLOW is defined to 1 or 2.  This hook
        function is called if a stack overflow is detected. */
        ASSERT_ERROR(0);
}

/**
 * @brief Application tick hook
 */
void vApplicationTickHook( void )
{
}


