//
// Created by ahmed on 10/29/2026.
//

#ifndef BLAZEFIRMWARE_DAUGHTERBOARD_H
#define BLAZEFIRMWARE_DAUGHTERBOARD_H

#include "BQ76952.hpp"
#include "BQ769X2_Registers.h"
#include "LTC3300_2.hpp"

namespace bmsdaughter
{
constexpr uint8_t NumCells = 12;
constexpr uint16_t VcellMode = 0xAAFF;
constexpr int16_t CellPlausibleMinMv = 500;
constexpr int16_t CellPlausibleMaxMv = 5000;
constexpr int16_t CellOvMv = 4210;
constexpr int16_t CellUvMv = 2490;

constexpr int32_t StackMismatchMv = 300;

// BQ regulators
constexpr uint8_t Reg2Setting = 0xD0;  // REG2 = 3.3 V, enabled (upper nibble of REG12 Config)

// Task timing / filtering
constexpr uint32_t VoltagePeriodMs = 100;
constexpr uint8_t FaultDebounceSamples = 3;  // 300 ms at 100 ms period
constexpr uint8_t CommFailLimit = 3;         // consecutive failed cycles -> COMM fault
constexpr uint8_t CommReinitLimit = 10;      // consecutive failed cycles -> re-init AFE

// Temperatures
constexpr uint8_t NumTemps = 6;
constexpr uint32_t TempPeriodMs = 250;
constexpr float CellOtC = 60.0f;
constexpr float CellUtC = 0.0f;
constexpr uint16_t NtcCountsMin = 20;    // ADC counts below this = shorted/open thermistor
constexpr uint16_t NtcCountsMax = 4075;  // ADC counts above this = shorted/open thermistor
constexpr float TempPlausibleMinC = -30.0f;
constexpr float TempPlausibleMaxC = 120.0f;
constexpr uint8_t TempDebounceSamples = 3;  // 750 ms at 250 ms period

// Balancing
constexpr uint8_t NumBalancers = 2;             // 2x LTC3300-2, 6 cells each
constexpr uint32_t BalancePeriodMs = 500;       // command is re-sent every period
constexpr uint32_t BalanceCmdTimeoutMs = 2000;  // no new targets for this long -> stop balancing
constexpr uint32_t BalanceMaxDataAgeMs = 500;   // voltage data older than this -> stop balancing
constexpr uint32_t BalanceMaxTempAgeMs = 1000;  // temp data older than this -> stop balancing
enum VoltageFault : uint8_t
{
    VF_NONE = 0,
    VF_CELL_OV = 1u << 0,         // debounced over-voltage on any valid cell
    VF_CELL_UV = 1u << 1,         // debounced under-voltage on any valid cell
    VF_CELL_INVALID = 1u << 2,    // one or more cells outside plausible range
    VF_STACK_MISMATCH = 1u << 3,  // BQ stack voltage disagrees with cell sum
    VF_COMM = 1u << 4,            // I2C to BQ76952 failing; data is stale
    VF_AFE_INIT = 1u << 5,        // BQ76952 never initialised / config failed
};

enum TempFault : uint8_t
{
    TF_NONE = 0,
    TF_OT = 1u << 0,      // debounced over-temperature on any valid sensor
    TF_UT = 1u << 1,      // debounced under-temperature on any valid sensor
    TF_SENSOR = 1u << 2,  // one or more thermistors open, shorted or implausible
    TF_ADC = 1u << 3,     // ADC conversion failed
};

enum BalanceFault : uint8_t
{
    BF_NONE = 0,
    BF_SPI = 1u << 0,            // SPI transfer to an LTC3300 failed
    BF_READBACK = 1u << 1,       // command read back didn't match what was written
    BF_BAD_TARGETS = 1u << 2,    // a cell was set to both charge and discharge
    BF_VOLTAGE_FAULT = 1u << 3,  // blocked because voltage data is faulted or stale
    BF_CMD_TIMEOUT = 1u << 4,    // no new targets within BalanceCmdTimeoutMs
    BF_TEMP_FAULT = 1u << 5,     // blocked because temp data is faulted or stale
};

// Everything the voltage task publishes. Other tasks get a copy.
struct VoltageSnapshot
{
    int16_t cell_mv[NumCells];  // raw readings, logical cell 0 = bottom cell
    uint16_t valid_mask;        // bit i set = cell i passed plausibility check
    int16_t min_mv;             // over valid cells only
    int16_t max_mv;
    uint8_t min_idx;
    uint8_t max_idx;
    int16_t avg_mv;
    int32_t sum_mv;         // sum of valid cells
    int32_t stack_mv;       // BQ76952 stack measurement
    uint8_t faults;         // VoltageFault bits
    uint32_t timestamp_ms;  // osKernelGetTickCount() of last good update
};

// Everything the temp task publishes.
struct TempSnapshot
{
    float temp_c[NumTemps];     // NAN if that sensor is invalid
    uint16_t counts[NumTemps];  // raw 12 bit ADC counts
    uint8_t valid_mask;         // bit i set = TEMPi is valid
    float max_c;                // over valid sensors only
    uint8_t max_idx;
    float min_c;
    float avg_c;
    uint8_t faults;  // TempFault bits
    uint32_t timestamp_ms;
};

struct BalanceState
{
    uint16_t charge_mask;     // cells actually being charged (bit i = cell i)
    uint16_t discharge_mask;  // cells actually being discharged
    bool active;
    uint8_t faults;                       // BalanceFault bits
    uint8_t ltc_status[NumBalancers][2];  // raw balance status from each LTC, for debugging
};

// Voltage task API
bool initAfe();                                 // reset + configure BQ76952
void updateVoltages();                          // one measurement cycle
bool getVoltageSnapshot(VoltageSnapshot &out);  // thread-safe copy; false if never valid

// Temp task API
bool initTemps();                         // ADC calibration, call once VDDA (REG2) is up
void updateTemps();                       // one measurement cycle
bool getTempSnapshot(TempSnapshot &out);  // thread-safe copy; false if never valid

// Balancing API
// bit i = cell i (0 = bottom cell). called by whatever decides balancing (CAN from the motherboard)
void setBalanceTargets(uint16_t charge_mask, uint16_t discharge_mask);
void sendBalancingCommand();  // called every BalancePeriodMs from the default task
BalanceState getBalanceState();

void sendStatusMessage();  // implemented in daughterboard_can.cpp

}  // namespace bmsdaughter
#endif  //BLAZEFIRMWARE_DAUGHTERBOARD_H