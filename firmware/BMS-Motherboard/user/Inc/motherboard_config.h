//
// Created by lucas on 11/23/2026.
//

/* This file has the constants for the BMS motherboard, and the ones our SOC uses are MAX_MODULES
 * and CELLS_IN_PARALLEL. MAX_MODULES is basically the most daughterboards we can have, and
 * CELLS_IN_PARALLEL is how many cells share the pack current. Our Extended Kalman Filter only
 * models a single cell, so we have to divide the pack current by this to get the current in one
 * cell. If this number is wrong, the SOC will go up and down at the wrong speed, so if the pack
 * layout ever changes we have to change this too. */

#ifndef BLAZEFIRMWARE_MOTHERBOARD_CONFIG_H
#define BLAZEFIRMWARE_MOTHERBOARD_CONFIG_H

#include <cstdint>

namespace MotherboardConfig
{

constexpr uint8_t MAX_MODULES = 3;
constexpr uint8_t CELLS_IN_PARALLEL = 8;
constexpr uint32_t PWM_PERIOD_MS = 639;
constexpr float FAN_ON = 25.0f;
constexpr float FAN_MAX = 40.0f;
constexpr uint8_t CURRENT_ADC_CHANNEL = 0;
constexpr float CURRENT_OFFSET_V = 0.0f;
constexpr float AUX_CURRENT_OFFSET_A = 0.0f;
constexpr uint32_t CONTACTOR_STAGGER_DELAY_MS = 500;

// Timing contract values
constexpr uint32_t DAUGHTER_STALE_TIMEOUT_MS = 500;
constexpr uint32_t ADS1115_READ_PERIOD_MS = 100;
constexpr uint32_t VEHICLE_COMMAND_PROCESS_MS = 100;
constexpr uint32_t INA226_READ_PERIOD_MS = 500;
constexpr uint32_t CRITICAL_CAN_TX_MAX_PERIOD_MS = 1000;
constexpr uint32_t CONTACTOR_REACTION_MAX_MS = 500;
constexpr uint32_t DEBUG_CONTACTOR_STARTUP_GRACE_MS = 2000;

constexpr uint32_t FAULT_RECOVERY_TIME_MS = 5000;
constexpr uint32_t MOTHERBOARD_STALE_TIMEOUT_MS = 2000;

// Orchestration tick policy
constexpr uint32_t DEFAULT_TASK_LOOP_DELAY_MS = 10;
constexpr uint32_t FLEET_AGGREGATE_PERIOD_MS = 250;
constexpr uint32_t BMS_MANAGER_PERIOD_MS = 10;
constexpr uint32_t VEHICLE_IFACE_PERIOD_MS = 10;
constexpr uint32_t ADS131M02_SAMPLE_PERIOD_MS = 500;

// Deadline budgets used by the scheduler table for runtime contract checks.
constexpr uint32_t FLEET_AGGREGATE_BUDGET_MS = 10;
constexpr uint32_t BMS_MANAGER_BUDGET_MS = 10;
constexpr uint32_t VEHICLE_IFACE_BUDGET_MS = 10;
constexpr uint32_t ADS131M02_SAMPLE_BUDGET_MS = 10;

// BMS fault configs
constexpr uint16_t CELL_OVERVOLTAGE_MV = 4200;
constexpr uint16_t CELL_UNDERVOLTAGE_MV = 2500;
constexpr uint16_t CELL_IMBALANCE_MV = 100;  // Max difference between cells

constexpr float OVERTEMP_C = 45.0f;
constexpr float UNDERTEMP_C = -10.0f;

// Current thresholds (battery current from ADS1115)
constexpr float BATTERY_CHARGE_OVERCURRENT_A = 50.0f;
constexpr float BATTERY_DISCHARGE_OVERCURRENT_A = 100.0f;

// Auxiliary current thresholds (INA226)
constexpr float AUX_OVERCURRENT_A = 20.0f;  // Max auxiliary system current

// Hysteresis
constexpr uint16_t VOLTAGE_HYSTERESIS_MV = 50;
constexpr float TEMP_HYSTERESIS_C = 2.0f;
constexpr float CURRENT_HYSTERESIS_A = 5.0f;

// Current measurement (ADS1115 to current conversion)
constexpr float CURRENT_SHUNT_RESISTANCE_OHM = 0.001f;  // Shunt resistance
constexpr float CURRENT_GAIN = 1.0f;                    // Current sense amplifier gain
}  // namespace MotherboardConfig

#endif  //BLAZEFIRMWARE_MOTHERBOARD_CONFIG_H
