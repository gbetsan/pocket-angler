#pragma once
#include <stdint.h>
typedef struct NotificationApp NotificationApp;
typedef struct {
    int type;
    int delay_ms;
} NotificationMessage;
typedef const NotificationMessage* NotificationSequence[];
void notification_message(NotificationApp* app, const NotificationSequence* seq);
