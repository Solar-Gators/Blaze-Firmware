#ifndef BLAZEFIRMWARE_WATCHDOG_H
#define BLAZEFIRMWARE_WATCHDOG_H

#include "cmsis_os2.h"
#include <cstdint>
#include <cstdbool>
#include <FreeRTOS.h>
#include <task.h>

#define WD_UPDATE_MS 100

typedef struct {
    uint32_t timeout_ticks;
    uint32_t last_check_ticks;
} WD_Task;

class Watchdog
{
public:
    static void init(void (*pet_fn)(void));
    void new_task(uint32_t timeout_ms);
    void check_in();
    static void start(void);
    static void fail(uint8_t task);

private:
    static osEventFlagsId_t ev_group;
    static void (*pet_fn)(void);
    static WD_Task tasks[24]; // freertos limit (31 still err)
    static uint8_t task_cnt;
    static uint32_t all_task_mask;

    uint32_t bit = 0;
};




#endif  //BLAZEFIRMWARE_WATCHDOG_H