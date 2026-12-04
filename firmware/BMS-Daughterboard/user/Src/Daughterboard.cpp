//
// Created by ahmed on 10/29/2026.
//
#include "Daughterboard.h"

#include <cmath>
#include <cstdint>

#include "cmsis_os.h"

#include "BQ76952.hpp"
#include "BQ769X2_Registers.h"
#include "LTC3300_2.hpp"
#include "main.h"

extern "C" I2C_HandleTypeDef hi2c2;
extern "C" SPI_HandleTypeDef hspi3;
extern "C" ADC_HandleTypeDef hadc1;

namespace bmsdaughter
{

namespace
{

BQ76952 bq;

VoltageSnapshot snapshot{};
bool snapshot_valid = false;

bool afe_ready = false;
uint8_t comm_fail_count = 0;
uint8_t ov_count = 0;
uint8_t uv_count = 0;
uint8_t latched_faults = VF_NONE;  // debounced OV/UV state

// TEMP0..TEMP5 (main.h) -> ADC1 channel
// TEMP0 PB1, TEMP1 PB0, TEMP2 PA7, TEMP3 PA6, TEMP4 PA5, TEMP5 PA4
const uint32_t temp_channel[NumTemps] =
    {ADC_CHANNEL_16, ADC_CHANNEL_15, ADC_CHANNEL_12, ADC_CHANNEL_11, ADC_CHANNEL_10, ADC_CHANNEL_9};

TempSnapshot temp_snapshot{};
bool temp_snapshot_valid = false;
uint8_t ot_count = 0;
uint8_t ut_count = 0;
uint8_t temp_latched_faults = TF_NONE;  // debounced OT/UT state

// balancer 0 = cells 1-6 (bottom), balancer 1 = cells 7-12
LTC3300_2 balancers[NumBalancers];
GPIO_TypeDef *const balancer_cs_port[NumBalancers] = {CS1_GPIO_Port, CS2_GPIO_Port};
const uint16_t balancer_cs_pin[NumBalancers] = {CS1_Pin, CS2_Pin};
const uint8_t balancer_address[NumBalancers] = {0, 0};

bool balancers_ready = false;
bool balancing_active = false;

// targets from setBalanceTargets(), shared with whichever task calls it
uint16_t target_charge = 0;
uint16_t target_discharge = 0;
uint32_t target_time_ms = 0;

BalanceState balance_state{};

uint32_t nowMs()
{
    const uint64_t ticks = osKernelGetTickCount();
    return static_cast<uint32_t>(ticks * 1000u / osKernelGetTickFreq());
}

void publish(const VoltageSnapshot &s)
{
    taskENTER_CRITICAL();
    snapshot = s;
    snapshot_valid = true;
    taskEXIT_CRITICAL();
}

// keeps the last readings but updates the fault bits
void publishFaultsOnly(uint8_t faults)
{
    taskENTER_CRITICAL();
    snapshot.faults = faults;
    taskEXIT_CRITICAL();
}

// fault bit only flips after `samples` samples in a row disagree with it
void debounce(bool condition, uint8_t &count, uint8_t &latched_bits, uint8_t bit, uint8_t samples)
{
    const bool latched = (latched_bits & bit) != 0;
    if (condition != latched)
    {
        if (++count >= samples)
        {
            latched_bits ^= bit;
            count = 0;
        }
    }
    else
    {
        count = 0;
    }
}

void publishTemps(const TempSnapshot &s)
{
    taskENTER_CRITICAL();
    temp_snapshot = s;
    temp_snapshot_valid = true;
    taskEXIT_CRITICAL();
}

// same conversion as last year's BMS::ntc_to_C (NTC on top, 10k to GND)
float ntcToC(uint16_t adc)
{
    if (adc == 0 || adc >= 4095)
        return NAN;

    constexpr float r_bottom = 10000.0f;
    const float r_ntc = r_bottom * (4095.0f / static_cast<float>(adc) - 1.0f);

    // Steinhart-Hart
    constexpr float a = 0.0008929776265041391f;
    constexpr float b = 0.000250374123231943f;
    constexpr float c = 1.980949711932094e-07f;

    const float ln_r = logf(r_ntc);
    const float inv_t = a + b * ln_r + c * ln_r * ln_r * ln_r;

    return 1.0f / inv_t - 273.15f;
}

// one conversion on one channel, polling with a timeout (no DMA, can't hang)
bool readTempChannel(uint32_t channel, uint16_t &counts)
{
    ADC_ChannelConfTypeDef config{};
    config.Channel = channel;
    config.Rank = ADC_REGULAR_RANK_1;
    config.SamplingTime =
        ADC_SAMPLETIME_247CYCLES_5;  // long sample time for the 10k divider + 10k series
    config.SingleDiff = ADC_SINGLE_ENDED;
    config.OffsetNumber = ADC_OFFSET_NONE;
    config.Offset = 0;

    if (HAL_ADC_ConfigChannel(&hadc1, &config) != HAL_OK)
        return false;
    if (HAL_ADC_Start(&hadc1) != HAL_OK)
        return false;

    if (HAL_ADC_PollForConversion(&hadc1, 5) != HAL_OK)
    {
        HAL_ADC_Stop(&hadc1);
        return false;
    }

    counts = static_cast<uint16_t>(HAL_ADC_GetValue(&hadc1));
    HAL_ADC_Stop(&hadc1);
    return true;
}

// turns on REG0 and sets REG2 to 3.3 V, leaving the REG1 bits alone
bool configureRegulators()
{
    // REG0 has to be on for REG1/REG2 to work
    uint8_t reg0 = 0;
    if (bq.SubcmdReadU1(BQ769X2_SET_CONF_REG0, &reg0) != HAL_OK)
        return false;
    if (bq.WriteConfigU1(BQ769X2_SET_CONF_REG0, static_cast<uint8_t>(reg0 | 0x01)) != HAL_OK)
        return false;

    uint8_t reg12 = 0;
    if (bq.SubcmdReadU1(BQ769X2_SET_CONF_REG12, &reg12) != HAL_OK)
        return false;
    if (bq.WriteConfigU1(BQ769X2_SET_CONF_REG12,
                         static_cast<uint8_t>((reg12 & 0x0F) | Reg2Setting)) != HAL_OK)
        return false;

    return true;
}

void haltAllBalancers()
{
    for (auto &b : balancers)
        b.HaltBalanceCommand();
    balancing_active = false;
}

// writes a zero command to each LTC and reads it back to check SPI works
bool initBalancers()
{
    for (uint8_t i = 0; i < NumBalancers; i++)
    {
        balancers[i].Init(&hspi3, balancer_cs_port[i], balancer_cs_pin[i], balancer_address[i]);
        balancers[i].HaltBalanceCommand();

        if (balancers[i].WriteBalCommand(0, 0) != HAL_OK || !balancers[i].VerifyBalCommand())
            return false;
    }
    return true;
}

void publishBalanceState(uint16_t charge,
                         uint16_t discharge,
                         uint8_t faults,
                         const uint8_t status[NumBalancers][2])
{
    taskENTER_CRITICAL();
    balance_state.charge_mask = charge;
    balance_state.discharge_mask = discharge;
    balance_state.active = balancing_active;
    balance_state.faults = faults;
    for (uint8_t i = 0; i < NumBalancers; i++)
    {
        balance_state.ltc_status[i][0] = status[i][0];
        balance_state.ltc_status[i][1] = status[i][1];
    }
    taskEXIT_CRITICAL();
}

// stops both LTCs and publishes why
void stopBalancing(uint8_t faults)
{
    const uint8_t no_status[NumBalancers][2] = {};
    haltAllBalancers();
    publishBalanceState(0, 0, faults, no_status);
}

}  // namespace

bool initAfe()
{
    afe_ready = false;

    // reset wipes the BQ's RAM config so everything below has to be set every init
    if (bq.Init(&hi2c2) != HAL_OK)
        return false;

    if (bq.SetVcellMode(VcellMode) != HAL_OK)
        return false;

    if (bq.GetNumCells() != NumCells)
        return false;

    if (!configureRegulators())
        return false;

    afe_ready = true;
    comm_fail_count = 0;
    return true;
}

void updateVoltages()
{
    if (!afe_ready)
    {
        publishFaultsOnly(VF_AFE_INIT | VF_COMM);
        return;
    }

    if (bq.ReadVoltages() != HAL_OK)
    {
        if (comm_fail_count < 255)
            comm_fail_count++;

        if (comm_fail_count >= CommReinitLimit)
        {
            initAfe();
            comm_fail_count = CommFailLimit;  // stay faulted until a good read
        }

        if (comm_fail_count >= CommFailLimit)
            publishFaultsOnly(latched_faults | VF_COMM);
        return;  // don't publish a failed read
    }
    comm_fail_count = 0;

    VoltageSnapshot s{};
    for (uint8_t i = 0; i < NumCells; i++)
        s.cell_mv[i] = bq.GetCellVoltage(i);
    s.stack_mv = bq.GetStackVoltage();

    // invalid cells keep their raw value, get flagged, and are left out of min/max/avg
    s.min_mv = INT16_MAX;
    s.max_mv = INT16_MIN;
    uint8_t n_valid = 0;
    bool any_ov = false;
    bool any_uv = false;

    for (uint8_t i = 0; i < NumCells; i++)
    {
        const int16_t v = s.cell_mv[i];
        if (v < CellPlausibleMinMv || v > CellPlausibleMaxMv)
            continue;

        s.valid_mask |= static_cast<uint16_t>(1u << i);
        n_valid++;
        s.sum_mv += v;

        if (v > s.max_mv)
        {
            s.max_mv = v;
            s.max_idx = i;
        }
        if (v < s.min_mv)
        {
            s.min_mv = v;
            s.min_idx = i;
        }

        if (v > CellOvMv)
            any_ov = true;
        if (v < CellUvMv)
            any_uv = true;
    }

    uint8_t faults = VF_NONE;

    if (n_valid < NumCells)
        faults |= VF_CELL_INVALID;

    if (n_valid > 0)
    {
        s.avg_mv = static_cast<int16_t>(s.sum_mv / n_valid);
    }
    else
    {
        s.min_mv = 0;
        s.max_mv = 0;
        s.avg_mv = 0;
    }

    // only compare stack vs cell sum when every cell is valid
    if (n_valid == NumCells)
    {
        int32_t diff = s.stack_mv - s.sum_mv;
        if (diff < 0)
            diff = -diff;
        if (diff > StackMismatchMv)
            faults |= VF_STACK_MISMATCH;
    }

    debounce(any_ov, ov_count, latched_faults, VF_CELL_OV, FaultDebounceSamples);
    debounce(any_uv, uv_count, latched_faults, VF_CELL_UV, FaultDebounceSamples);

    s.faults = faults | latched_faults;
    s.timestamp_ms = nowMs();

    publish(s);
}

bool getVoltageSnapshot(VoltageSnapshot &out)
{
    taskENTER_CRITICAL();
    out = snapshot;
    const bool valid = snapshot_valid;
    taskEXIT_CRITICAL();
    return valid;
}

bool initTemps()
{
    // has to run with VDDA up, i.e. after the BQ has turned on REG2
    return HAL_ADCEx_Calibration_Start(&hadc1, ADC_SINGLE_ENDED) == HAL_OK;
}

void updateTemps()
{
    TempSnapshot s{};
    s.max_c = -1000.0f;
    s.min_c = 1000.0f;

    float sum = 0.0f;
    uint8_t n_valid = 0;
    bool adc_ok = true;
    bool any_ot = false;
    bool any_ut = false;

    for (uint8_t i = 0; i < NumTemps; i++)
    {
        s.temp_c[i] = NAN;

        uint16_t counts = 0;
        if (!readTempChannel(temp_channel[i], counts))
        {
            adc_ok = false;
            continue;
        }
        s.counts[i] = counts;

        // open or shorted thermistor, don't convert
        if (counts < NtcCountsMin || counts > NtcCountsMax)
            continue;

        const float t = ntcToC(counts);
        s.temp_c[i] = t;
        if (!std::isfinite(t) || t < TempPlausibleMinC || t > TempPlausibleMaxC)
            continue;

        s.valid_mask |= static_cast<uint8_t>(1u << i);
        n_valid++;
        sum += t;

        if (t > s.max_c)
        {
            s.max_c = t;
            s.max_idx = i;
        }
        if (t < s.min_c)
            s.min_c = t;

        if (t > CellOtC)
            any_ot = true;
        if (t < CellUtC)
            any_ut = true;
    }

    uint8_t faults = TF_NONE;
    if (!adc_ok)
        faults |= TF_ADC;
    if (n_valid < NumTemps)
        faults |= TF_SENSOR;

    if (n_valid > 0)
    {
        s.avg_c = sum / static_cast<float>(n_valid);
    }
    else
    {
        s.max_c = NAN;
        s.min_c = NAN;
        s.avg_c = NAN;
    }

    debounce(any_ot, ot_count, temp_latched_faults, TF_OT, TempDebounceSamples);
    debounce(any_ut, ut_count, temp_latched_faults, TF_UT, TempDebounceSamples);

    s.faults = faults | temp_latched_faults;
    s.timestamp_ms = nowMs();

    publishTemps(s);
}

bool getTempSnapshot(TempSnapshot &out)
{
    taskENTER_CRITICAL();
    out = temp_snapshot;
    const bool valid = temp_snapshot_valid;
    taskEXIT_CRITICAL();
    return valid;
}

void setBalanceTargets(uint16_t charge_mask, uint16_t discharge_mask)
{
    taskENTER_CRITICAL();
    target_charge = charge_mask;
    target_discharge = discharge_mask;
    target_time_ms = nowMs();
    taskEXIT_CRITICAL();
}

void sendBalancingCommand()
{
    if (!balancers_ready)
    {
        balancers_ready = initBalancers();
        if (!balancers_ready)
        {
            stopBalancing(BF_SPI | BF_READBACK);
            return;
        }
    }

    taskENTER_CRITICAL();
    const uint16_t charge = target_charge;
    const uint16_t discharge = target_discharge;
    const uint32_t target_age = nowMs() - target_time_ms;
    taskEXIT_CRITICAL();

    uint8_t faults = BF_NONE;
    const auto cell_bits = static_cast<uint16_t>((1u << NumCells) - 1);

    if (target_age > BalanceCmdTimeoutMs)
        faults |= BF_CMD_TIMEOUT;

    if ((charge & discharge) || ((charge | discharge) & ~cell_bits))
        faults |= BF_BAD_TARGETS;

    // only balance on fresh, fault-free voltage data
    VoltageSnapshot v{};
    const bool have_data = getVoltageSnapshot(v);
    const uint8_t blocking =
        VF_CELL_OV | VF_CELL_UV | VF_CELL_INVALID | VF_STACK_MISMATCH | VF_COMM | VF_AFE_INIT;
    if (!have_data || (v.faults & blocking) || nowMs() - v.timestamp_ms > BalanceMaxDataAgeMs)
        faults |= BF_VOLTAGE_FAULT;

    // and on fresh temp data with no over-temp or sensor faults
    TempSnapshot t{};
    const bool have_temps = getTempSnapshot(t);
    const uint8_t temp_blocking = TF_OT | TF_SENSOR | TF_ADC;
    if (!have_temps || (t.faults & temp_blocking) || nowMs() - t.timestamp_ms > BalanceMaxTempAgeMs)
        faults |= BF_TEMP_FAULT;

    if (faults != BF_NONE || (charge == 0 && discharge == 0))
    {
        stopBalancing(faults);
        return;
    }

    // re-send the full command every period so the LTCs never run on an old one
    for (uint8_t i = 0; i < NumBalancers; i++)
    {
        const auto shift = static_cast<uint8_t>(i * LTC3300_2::CellsPerDevice);
        const auto c = static_cast<uint8_t>((charge >> shift) & 0x3F);
        const auto d = static_cast<uint8_t>((discharge >> shift) & 0x3F);

        if (balancers[i].WriteBalCommand(c, d) != HAL_OK)
        {
            faults |= BF_SPI;
            break;
        }
        if (!balancers[i].VerifyBalCommand())
        {
            faults |= BF_READBACK;
            break;
        }
    }

    if (faults != BF_NONE)
    {
        balancers_ready = false;  // re-check SPI next cycle
        stopBalancing(faults);
        return;
    }

    // only start once both commands are confirmed
    for (auto &b : balancers)
    {
        if (b.ExecuteBalanceCommand() != HAL_OK)
            faults |= BF_SPI;
    }

    uint8_t status[NumBalancers][2] = {};
    for (uint8_t i = 0; i < NumBalancers && faults == BF_NONE; i++)
    {
        if (balancers[i].ReadBalanceStatus(status[i]) != HAL_OK)
            faults |= BF_SPI;
    }

    if (faults != BF_NONE)
    {
        balancers_ready = false;
        stopBalancing(faults);
        return;
    }

    balancing_active = true;
    publishBalanceState(charge, discharge, BF_NONE, status);
}

BalanceState getBalanceState()
{
    taskENTER_CRITICAL();
    const BalanceState out = balance_state;
    taskEXIT_CRITICAL();
    return out;
}

void sendStatusMessage() {}

}  // namespace bmsdaughter