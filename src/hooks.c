/* ==========================================================================
 * PriorityLink - hooks.c
 * FreeRTOS hook callbacks required by FreeRTOSConfig.h.
 * ========================================================================== */
#include <stdio.h>
#include <stdlib.h>

void vApplicationMallocFailedHook(void)
{
    fprintf(stderr, "FATAL: FreeRTOS heap exhausted\n");
    abort();
}
