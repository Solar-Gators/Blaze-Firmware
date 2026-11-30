#include "Watchdog.h"

osEventFlagsId_t Watchdog::ev_group = NULL;
void (*Watchdog::pet_fn)(void) = NULL;
WD_Task Watchdog::tasks[24] = {0};
uint8_t Watchdog::task_cnt = 0;
uint32_t Watchdog::all_task_mask = 0;

void Watchdog::init(void (*pet_fn)(void))
{
    if (ev_group) return; // called twice
    Watchdog::pet_fn = pet_fn;
    ev_group = osEventFlagsNew(NULL);
}

void Watchdog::new_task(uint32_t timeout_ms)
{
    if (bit) return; // if called twice

    taskENTER_CRITICAL(); //just in case

    if (task_cnt >= 24)
    {
        taskEXIT_CRITICAL();
        return;
    }

    uint32_t mask = (uint32_t)((uint32_t)1 << task_cnt);
    tasks[task_cnt] = {
        timeout_ms*osKernelGetTickFreq()/1000,
        osKernelGetTickCount(),
    };
    all_task_mask |= mask;
    this->bit = mask;
    task_cnt++;

    taskEXIT_CRITICAL();

    if (ev_group != NULL) osEventFlagsSet(ev_group, this->bit);
}

void Watchdog::check_in(void)
{
    if (ev_group == NULL || bit == 0) return; // in case dumb
    osEventFlagsSet(ev_group, bit);
}

void Watchdog::fail(uint8_t task)
{
    // reset board
    // idk how
    // wait for iwdg to reset for now
    for (;;);
}

void Watchdog::start(void)
{
    if (ev_group == NULL || pet_fn == NULL) fail(0xFF); // init not called it is hopeless

    for (;;)
    {
        osDelay(WD_UPDATE_MS*osKernelGetTickFreq()/1000); // periodically checks all tasks

        uint8_t task_cnt_save = task_cnt;
        uint32_t t_curr = osKernelGetTickCount();
        uint32_t flags = osEventFlagsClear(ev_group, all_task_mask); // gets flags, then clears

        bool err = flags & 0x80000000;
        for (uint8_t i = 0; i < task_cnt_save; ++i)
        {
            if (!err && (flags & (1 << i))) tasks[i].last_check_ticks = t_curr;
            else if (t_curr - tasks[i].last_check_ticks > tasks[i].timeout_ticks) fail(i);
        }

        pet_fn();
    }
}