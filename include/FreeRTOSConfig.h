/* ==========================================================================
 * PriorityLink - FreeRTOSConfig.h
 * Configuration for the official FreeRTOS POSIX (Linux) port
 * (portable/ThirdParty/GCC/Posix in freertos-kernel).
 *
 * 1 tick = 1 ms (configTICK_RATE_HZ = 1000), matching the team's demo
 * convention where delays and backoff values are expressed in ms.
 * ========================================================================== */
#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include <stdio.h>
#include <stdlib.h>

/* ------------------------------------------------------------------ */
/* Scheduling                                                          */
/* ------------------------------------------------------------------ */
#define configUSE_PREEMPTION                     1
#define configUSE_TIME_SLICING                   1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION  0
#define configUSE_TICKLESS_IDLE                  0
#define configIDLE_SHOULD_YIELD                  1
#define configMAX_PRIORITIES                     8   /* tasks use 1..6    */
#define configTICK_RATE_HZ                       1000
#define configCPU_CLOCK_HZ                       1000000

/* ------------------------------------------------------------------ */
/* Memory                                                              */
/* ------------------------------------------------------------------ */
#define configSUPPORT_DYNAMIC_ALLOCATION         1
#define configSUPPORT_STATIC_ALLOCATION          0
#define configTOTAL_HEAP_SIZE                    ( ( size_t ) ( 1024u * 1024u ) )
#define configAPPLICATION_ALLOCATED_HEAP         0
#define configMINIMAL_STACK_SIZE                 ( ( uint16_t ) 128 )
#define configSTACK_DEPTH_TYPE                   uint32_t
#define configSTACK_OVERFLOW_CHECK_METHOD        0

/* ------------------------------------------------------------------ */
/* Kernel features                                                     */
/* ------------------------------------------------------------------ */
/* Tick type (required by the MSVC-MingW port; supersedes the old
 * configUSE_16_BIT_TICKS - only ONE of the two may be defined). */
#define configTICK_TYPE_WIDTH_IN_BITS            TICK_TYPE_WIDTH_32_BITS
#define configUSE_MUTEXES                        1
#define configUSE_RECURSIVE_MUTEXES              0
#define configUSE_COUNTING_SEMAPHORES            1
#define configUSE_QUEUE_SETS                     0
#define configQUEUE_REGISTRY_SIZE                8
#define configUSE_TASK_NOTIFICATIONS             1
#define configTASK_NOTIFICATION_ARRAY_ENTRIES    1
#define configUSE_TIMERS                         0
#define configUSE_NEWLIB_REENTRANT               0
#define configNUM_THREAD_LOCAL_STORAGE_POINTERS  0
#define configMAX_TASK_NAME_LEN                  24
#define configMESSAGE_BUFFER_LENGTH_TYPE         size_t
#define configENABLE_BACKWARD_COMPATIBILITY      0
#define configUSE_TRACE_FACILITY                 1  /* for eTaskGetState() */

/* Optional API functions used by the application. */
#define INCLUDE_vTaskDelay                       1
#define INCLUDE_vTaskDelete                      1
#define INCLUDE_eTaskGetState                    1
#define INCLUDE_xTaskGetCurrentTaskHandle        1

/* ------------------------------------------------------------------ */
/* Hooks                                                               */
/* ------------------------------------------------------------------ */
#define configUSE_IDLE_HOOK                      0
#define configUSE_TICK_HOOK                      0
#define configCHECK_FOR_STACK_OVERFLOW           0
#define configUSE_MALLOC_FAILED_HOOK             1

#define configASSERT( x )                                                       \
    do {                                                                        \
        if( ( x ) == 0 )                                                        \
        {                                                                       \
            fprintf( stderr, "FreeRTOS ASSERT failed at %s:%d\n",               \
                     __FILE__, __LINE__ );                                      \
            abort();                                                            \
        }                                                                       \
    } while( 0 )

/* Hook implementations live in src/hooks.c. */
void vApplicationMallocFailedHook( void );

#endif /* FREERTOS_CONFIG_H */
