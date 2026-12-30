#include "rejoin_on_press.h"
#include "hal/printf_selector.h"
#include "hal/tasks.h"
#include "hal/zigbee.h"
#include <stdbool.h>
#include <stddef.h>

// The scan needs the radio for a while. Let the relay pulse of the same press
// finish first, switches without neutral can not supply both at once.
#define REJOIN_ON_PRESS_DELAY_MS    300

static hal_task_t rejoin_task;

static bool out_of_reach(void) {
    return hal_zigbee_get_network_status() != HAL_ZIGBEE_NETWORK_JOINED &&
           hal_zigbee_has_network_data();
}

static void rejoin_handler(void *arg) {
    (void)arg;
    if (out_of_reach()) {
        printf("Button pressed without a parent, rejoining now\r\n");
        hal_zigbee_retry_rejoin();
    }
}

void rejoin_on_press(void) {
    static bool initialized = false;

    if (!out_of_reach()) {
        return;
    }
    if (!initialized) {
        initialized         = true;
        rejoin_task.handler = rejoin_handler;
        rejoin_task.arg     = NULL;
        hal_tasks_init(&rejoin_task);
    }
    hal_tasks_schedule(&rejoin_task, REJOIN_ON_PRESS_DELAY_MS);
}
