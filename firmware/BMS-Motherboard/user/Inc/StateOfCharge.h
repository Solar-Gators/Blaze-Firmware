/* This is the header file which connects the SOC stuff to the actual car peripherals themselves.
 * So we just run everything in a class, and it basically has an update function which gets called
 * with each new current reading from the ADC driver, and we have a stdDevPercent function which
 * shows how unsure the estimate is. isValid() is basically self explanatory, it just checks that
 * we have received a valid cell voltage from the daughterboards. */
#ifndef BLAZEFIRMWARE_STATEOFCHARGE_H
#define BLAZEFIRMWARE_STATEOFCHARGE_H

#include <cstdint>

#include "DaughterboardManager.h"
#include "SocEkf.h"

class StateOfCharge
{
   public:
    void update(uint32_t now_ms, float pack_amps, const DaughterboardManager& boards);
    bool isValid() const { return started_; }
    float percent() const { return ekf_.soc() * 100.0f; }
    float stdDevPercent() const { return ekf_.socStdDev() * 100.0f; }

   private:
    static float readCellVoltage(const DaughterboardManager& boards);

    SocEkf ekf_;
    bool started_ = false;
    float last_current_A_ = 0.0f;
    uint32_t last_update_ms_ = 0, last_voltage_ms_ = 0;
};

#endif
