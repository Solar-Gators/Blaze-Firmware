//
// Created by r3car on 10/25/2026.
//

#include "user_threads.h"

#include "cmsis_os.h"

#include "Daughterboard.h"
#include "daughterboard_can.h"

void userStartVoltagesCheck(void* argument)
{
    (void) argument;

    // Bring up the AFE. Keep retrying; updateVoltages() reports VF_AFE_INIT meanwhile.
    while (!bmsdaughter::initAfe())
    {
        bmsdaughter::updateVoltages();  // publishes the init fault
        osDelay(500);
    }

    const uint32_t period_ticks = (bmsdaughter::VoltagePeriodMs * osKernelGetTickFreq()) / 1000u;
    uint32_t next_wake = osKernelGetTickCount();

    for (;;)
    {
        bmsdaughter::updateVoltages();

        // Fixed-rate loop: period doesn't drift with I2C read time
        next_wake += period_ticks;
        osDelayUntil(next_wake);
    }
}

void userStartTempsCheck(void* argument)
{
    (void) argument;

    // VDDA and the thermistor dividers run off the BQ's REG2, so wait until the AFE is up
    bmsdaughter::VoltageSnapshot v{};
    while (!bmsdaughter::getVoltageSnapshot(v) || (v.faults & bmsdaughter::VF_AFE_INIT))
        osDelay(100);

    while (!bmsdaughter::initTemps())
        osDelay(100);

    const uint32_t period_ticks = (bmsdaughter::TempPeriodMs * osKernelGetTickFreq()) / 1000u;
    uint32_t next_wake = osKernelGetTickCount();

    for (;;)
    {
        bmsdaughter::updateTemps();

        next_wake += period_ticks;
        osDelayUntil(next_wake);
    }
}

void userStartCANMessages(void* argument)
{
    (void) argument;

    while (!bmsdaughter::canInit())
        osDelay(100);

    const uint32_t period_ticks = (bmsdaughter::CanTxPeriodMs * osKernelGetTickFreq()) / 1000u;
    uint32_t next_wake = osKernelGetTickCount();

    for (;;)
    {
        bmsdaughter::sendStatusMessage();

        next_wake += period_ticks;
        osDelayUntil(next_wake);
    }
}

void userStartDefaultTask(void* argument)
{
    (void) argument;

    const uint32_t period_ticks = (bmsdaughter::BalancePeriodMs * osKernelGetTickFreq()) / 1000u;
    uint32_t next_wake = osKernelGetTickCount();

    for (;;)
    {
        // balancing stays off until something calls setBalanceTargets()
        bmsdaughter::sendBalancingCommand();

        next_wake += period_ticks;
        osDelayUntil(next_wake);
    }
}