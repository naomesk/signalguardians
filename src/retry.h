#ifndef RETRY_H
#define RETRY_H

#include "FreeRTOS.h"
#include "signalguardians/message.h"

typedef Message RetryMsg_t;

BaseType_t Retry_Start(void);
BaseType_t Retry_Report(const RetryMsg_t *msg);

#endif
