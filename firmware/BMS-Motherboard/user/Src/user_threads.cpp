//
// Created by r3car on 10/25/2026.
//
// Standalone hardware test (no BmsManager):
//   1. ADS1115 current sense (AIN0 low-range, AIN1 high-range) on I2C3
//   2. Contactor close test via IN0/IN1 + BTS71040 OUT register on SPI1
//      (always closes, no CAN needed; set kContactorTest = Cycle to click them repeatedly)
//   3. Daughterboard CAN RX on FDCAN3, decoded by DaughterboardManager
//
// Watch `g_test` in the debugger (Live Watch) to see results.
//

/* For the SOC, this file is basically where everything comes together, and that part is in
 * userLoggingTask. In essence, every 100 ms we read the current sensor through the ADS1115 over
 * I2C, which has a low range and a high range, and currentBlended picks which one to use based on
 * how much current is flowing. The cell voltages come from the daughterboards over CAN. Then we
 * give the current and the daughterboard data to our StateOfCharge class, which runs the Extended
 * Kalman Filter and gives us the SOC, how unsure it is, and if it is valid. We only update the
 * SOC when the current reading worked, since a bad reading would throw off the estimate. The
 * results go into g_test so we can watch them in the debugger, and for now we don't send the SOC
 * over CAN or use it for any protection. */

#include "user_threads.h"

#include "cmsis_os.h"

#include "ADS1115.h"
#include "BTS71040.h"
#include "CanBus.h"
#include "DaughterboardManager.h"
#include "StateOfCharge.h"
#include "main.h"

extern FDCAN_HandleTypeDef hfdcan3;
extern I2C_HandleTypeDef hi2c3;
extern SPI_HandleTypeDef hspi1;

// ========== Test configuration ==========

/** Contactor test mode:
 *  HoldClosed: 1 s open -> IN0 -> 500 ms -> both closed, then stay closed.
 *  Cycle:      same close sequence, hold kCycleClosedMs, open for kCycleOpenMs, repeat
 *              (listen for the clicks / watch g_test.cycle_count). */
enum class ContactorTest : uint8_t
{
    HoldClosed,
    Cycle
};
static constexpr ContactorTest kContactorTest = ContactorTest::HoldClosed;
static constexpr uint32_t kCycleClosedMs = 3000;
static constexpr uint32_t kCycleOpenMs = 2000;

static constexpr uint32_t kContactorBootDelayMs = 1000;
static constexpr uint32_t kContactorStaggerDelayMs = 1000;
static constexpr uint32_t kBtsReadbackPeriodMs = 100;
static constexpr uint32_t kAdcReadPeriodMs = 100;
static constexpr uint32_t kLoopPeriodMs = 10;
static constexpr uint8_t kBtsOutBothMask = 0x03u; /* OUT0 + OUT1 */

// ========== Debugger-visible status ==========

struct TestStatus
{
    float ain0_V;
    float ain1_V;
    float current_low_A;
    float current_high_A;
    float pack_current_A;
    bool adc_ok;
    uint32_t adc_err_count;

    uint32_t can_rx_count;
    uint32_t can_rx_dropped;
    bool daughter_online;
    uint16_t high_cell_mV;
    uint16_t low_cell_mV;
    float high_temp_C;
    uint16_t pack_voltage_cV;

    bool soc_valid;
    float soc_percent;
    float soc_std_percent;

    uint8_t contactor_mask; /* commanded GPIO: bit0 = IN0, bit1 = IN1 */
    bool contactors_closed; /* close sequence finished, both commanded closed */
    uint32_t cycle_count;   /* completed close/open cycles (Cycle mode) */

    /* BTS71040 SPI readback: confirms the driver actually switched its outputs */
    uint8_t
        bts_out_readback; /* OUT register, bit0 = OUT0, bit1 = OUT1; should match contactor_mask */
    uint8_t bts_errdiag;  /* ERRDIAG per channel; nonzero = overcurrent/overtemp/open load */
    bool bts_spi_ok;
    uint32_t bts_spi_err_count;
};
volatile TestStatus g_test{};

// ========== Hardware objects ==========

static Bts71040::Pins makeBts71040Pins()
{
    Bts71040::Pins pins{};
    pins.ncs_port = NCS_GPIO_Port;
    pins.ncs_pin = NCS_Pin;
    pins.in_port[0] = IN1_GPIO_Port;
    pins.in_pin[0] = IN1_Pin;
    pins.in_port[1] = IN2_GPIO_Port;
    pins.in_pin[1] = IN2_Pin;
    pins.in_port[2] = IN3_GPIO_Port;
    pins.in_pin[2] = IN3_Pin;
    pins.in_port[3] = IN0_GPIO_Port;
    pins.in_pin[3] = IN0_Pin;
    return pins;
}

static CanBus daughter_can(hfdcan3);
static DaughterboardManager daughterboards;
static StateOfCharge state_of_charge;

static ADS1115 adc(&hi2c3,
                   ADS1115::Addr7::GND,
                   ADS1115::Pga::FS_4_096V,
                   ADS1115::DataRate::SPS_128);
static Bts71040 bts71040(&hspi1, makeBts71040Pins());

static Bts71040* s_bts71040 = nullptr;
static osMutexId_t s_spi1_mutex{nullptr}; /* unused in single-task test; helpers are null-safe */

// ========== Current conversion (linear fit from bench data, 0-60 A) ==========
// AIN0 (low range, v0):  amps = -36.922 * v0 + 62.207   R^2 = 0.999996, valid 0-~55 A
//   v0 bottoms out near 0.17 V at 60 A, so don't trust it above ~55 A.
// AIN1 (high range, v1): amps = -231.558 * v1 + 527.346 R^2 = 0.99984,  valid 0-60 A

static constexpr float kLowSlope = -36.922f;
static constexpr float kLowIntercept = 62.207f;
static constexpr float kHighSlope = -231.558f;
static constexpr float kHighIntercept = 527.346f;

/** Use low range below this, high range above (A). Hysteresis stops chatter at the edge. */
static constexpr float kRangeSwitchUpA = 50.0f;
static constexpr float kRangeSwitchDownA = 45.0f;

static float currentLow(float v0)
{
    return kLowSlope * v0 + kLowIntercept;
}
static float currentHigh(float v1)
{
    return kHighSlope * v1 + kHighIntercept;
}

/** Pick the more accurate channel: low range is ~6x more sensitive but saturates near 55 A. */
static float currentBlended(float i_low, float i_high)
{
    static bool s_use_high = false;
    if (!s_use_high && i_low > kRangeSwitchUpA)
    {
        s_use_high = true;
    }
    if (s_use_high && i_high < kRangeSwitchDownA)
    {
        s_use_high = false;
    }
    return s_use_high ? i_high : i_low;
}

// ========== Contactors ==========

static void lockSpi1()
{
    if (s_spi1_mutex != nullptr)
    {
        (void) osMutexAcquire(s_spi1_mutex, osWaitForever);
    }
}

static void unlockSpi1()
{
    if (s_spi1_mutex != nullptr)
    {
        (void) osMutexRelease(s_spi1_mutex);
    }
}

/** BTS71040 HWCR + OUT off; IN0/IN1 low until contactor sequence runs. */
static void bts71040HwInit()
{
    if (s_bts71040 == nullptr)
    {
        return;
    }

    HAL_GPIO_WritePin(IN0_GPIO_Port, IN0_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(IN1_GPIO_Port, IN1_Pin, GPIO_PIN_RESET);
    s_bts71040->setChannel(4, false); /* IN0 */
    s_bts71040->setChannel(1, false); /* IN1 */

    lockSpi1();
    (void) s_bts71040->writeHWCR(0x01, nullptr);
    (void) s_bts71040->writeHWCR(0x00, nullptr);
    (void) s_bts71040->writeOUT(0x00, nullptr);
    unlockSpi1();
}

static uint8_t readContactorOutMask()
{
    uint8_t mask = 0;
    if (HAL_GPIO_ReadPin(IN0_GPIO_Port, IN0_Pin) == GPIO_PIN_SET)
    {
        mask |= 0x01u;
    }
    if (HAL_GPIO_ReadPin(IN1_GPIO_Port, IN1_Pin) == GPIO_PIN_SET)
    {
        mask |= 0x02u;
    }
    return mask;
}

/** Mirror IN0/IN1 GPIO onto BTS71040 IN/OUT (required on PrimaryV2). */
static void bts71040SyncContactors(uint8_t out_mask)
{
    if (s_bts71040 == nullptr)
    {
        return;
    }

    s_bts71040->setChannel(4, (out_mask & 0x01u) != 0u); /* IN0 / OUT0 */
    s_bts71040->setChannel(1, (out_mask & 0x02u) != 0u); /* IN1 / OUT1 */

    lockSpi1();
    (void) s_bts71040->writeOUT(out_mask & kBtsOutBothMask, nullptr);
    unlockSpi1();
}

/** Drive IN0/IN1 and mirror onto BTS71040 OUT register. */
static void driveContactorMask(uint8_t out_mask)
{
    HAL_GPIO_WritePin(
        IN0_GPIO_Port, IN0_Pin, (out_mask & 0x01u) != 0u ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(
        IN1_GPIO_Port, IN1_Pin, (out_mask & 0x02u) != 0u ? GPIO_PIN_SET : GPIO_PIN_RESET);
    bts71040SyncContactors(out_mask);
}

static uint32_t s_stagger_start_ms = 0;
static uint32_t s_stage1_start_ms = 0;
static uint8_t s_stage = 0;
static bool s_stagger_running = false;

static void resetContactorStagger()
{
    s_stagger_running = false;
    s_stage = 0;
}

/**
 * Contactor bring-up: 1 s all open -> IN0 -> 500 ms -> both closed.
 * Returns whether both contactors are closed.
 */
static bool maintainContactorStagger(uint32_t now_ms)
{
    if (!s_stagger_running)
    {
        s_stagger_running = true;
        s_stagger_start_ms = now_ms;
        s_stage = 0;
    }

    if (s_stage >= 2)
    {
        driveContactorMask(kBtsOutBothMask);
        return true;
    }

    if (s_stage == 0)
    {
        driveContactorMask(0x00u);
        if ((now_ms - s_stagger_start_ms) >= kContactorBootDelayMs)
        {
            s_stage = 1;
            s_stage1_start_ms = now_ms;
            driveContactorMask(0x01u);
        }
        return false;
    }

    driveContactorMask(0x01u);
    if ((now_ms - s_stage1_start_ms) >= kContactorStaggerDelayMs)
    {
        s_stage = 2;
        driveContactorMask(kBtsOutBothMask);
        return true;
    }
    return false;
}

/** Read OUT + ERRDIAG back over SPI so a dead contactor can be split into
 *  "driver never switched" vs "driver switched but contactor/wiring didn't". */
static void readBackBts71040()
{
    if (s_bts71040 == nullptr)
    {
        return;
    }

    uint8_t out = 0;
    Bts71040::ErrDiag err{};
    lockSpi1();
    const bool ok =
        (s_bts71040->readOUT(out) == HAL_OK) && (s_bts71040->readERRDIAG(err) == HAL_OK);
    unlockSpi1();

    g_test.bts_spi_ok = ok;
    if (ok)
    {
        g_test.bts_out_readback = out;
        g_test.bts_errdiag = err.raw;
    }
    else
    {
        g_test.bts_spi_err_count = g_test.bts_spi_err_count + 1;
    }
}

enum class CyclePhase : uint8_t
{
    Closing,
    HoldClosed,
    Open
};
static CyclePhase s_cycle_phase = CyclePhase::Closing;
static uint32_t s_cycle_phase_start_ms = 0;

/** Cycle mode: run the close sequence, hold closed, open, wait, repeat.
 *  The 1 s all-open wait inside the stagger runs again each cycle. */
static bool runContactorCycle(uint32_t now_ms)
{
    switch (s_cycle_phase)
    {
        case CyclePhase::Closing:
            if (maintainContactorStagger(now_ms))
            {
                s_cycle_phase = CyclePhase::HoldClosed;
                s_cycle_phase_start_ms = now_ms;
                return true;
            }
            return false;

        case CyclePhase::HoldClosed:
            driveContactorMask(kBtsOutBothMask);
            if ((now_ms - s_cycle_phase_start_ms) >= kCycleClosedMs)
            {
                driveContactorMask(0x00u);
                s_cycle_phase = CyclePhase::Open;
                s_cycle_phase_start_ms = now_ms;
                g_test.cycle_count = g_test.cycle_count + 1;
                return false;
            }
            return true;

        case CyclePhase::Open:
        default:
            driveContactorMask(0x00u);
            if ((now_ms - s_cycle_phase_start_ms) >= kCycleOpenMs)
            {
                resetContactorStagger();
                s_cycle_phase = CyclePhase::Closing;
            }
            return false;
    }
}

// ========== Setup ==========

static void setup()
{
    (void) daughter_can.configureFilterAcceptAll();
    (void) daughter_can.start();

    daughterboards.registerDaughter(0x100, 0);

    (void) adc.init();

    HAL_GPIO_WritePin(NCS_GPIO_Port, NCS_Pin, GPIO_PIN_SET);
    s_bts71040 = &bts71040;
    bts71040HwInit();
}

// ========== Tasks ==========

/** Heartbeat only (512 B stack). */
void userDefaultTask(void* argument)
{
    (void) argument;
    for (;;)
    {
        HAL_GPIO_WritePin(OK_GPIO_Port, OK_Pin, GPIO_PIN_SET);
        osDelay(500);
    }
}

/** All hardware test work runs here (4 KB stack). */
void userLoggingTask(void* argument)
{
    (void) argument;

    float adcv0 = 0;
    float adcv1 = 0;
    float adc_current_low = 0;
    float adc_current_high = 0;

    setup();

    uint32_t last_adc_ms = 0;
    uint32_t last_bts_ms = 0;

    for (;;)
    {
        const uint32_t now = osKernelGetTickCount();

        // ---- CAN RX from daughterboard ----
        CanBus::Frame rx{};
        while (daughter_can.read(rx))
        {
            daughterboards.handleMessage(rx, now);
            g_test.can_rx_count = g_test.can_rx_count + 1;
        }
        g_test.can_rx_dropped = static_cast<uint32_t>(daughter_can.rx_dropped());

        daughterboards.processModules();
        const DaughterboardSummaryData& s = daughterboards.summary();
        g_test.daughter_online = daughterboards.has_data(now);
        g_test.high_cell_mV = s.highest_cell_mV;
        g_test.low_cell_mV = s.lowest_cell_mV;
        g_test.high_temp_C = s.highest_temp_C;
        g_test.pack_voltage_cV = s.total_voltage_cV;

        // ---- ADS1115 current sense ----
        if ((now - last_adc_ms) >= kAdcReadPeriodMs)
        {
            float v0 = 0.0f;
            float v1 = 0.0f;
            const bool ok =
                (adc.readSingleEnded(0, v0) == HAL_OK) && (adc.readSingleEnded(1, v1) == HAL_OK);
            g_test.adc_ok = ok;
            if (ok)
            {
                adcv0 = v0;
                adcv1 = v1;
                adc_current_low = currentLow(v0);
                adc_current_high = currentHigh(v1);
                const float pack_current = currentBlended(adc_current_low, adc_current_high);
                g_test.pack_current_A = pack_current;
                state_of_charge.update(now, pack_current, daughterboards);
                g_test.soc_valid = state_of_charge.isValid();
                g_test.soc_percent = state_of_charge.percent();
                g_test.soc_std_percent = state_of_charge.stdDevPercent();
            }
            else
            {
                g_test.adc_err_count = g_test.adc_err_count + 1;
            }
            last_adc_ms = now;
        }

        // ---- Contactor test (independent of CAN / daughterboard) ----
        if (kContactorTest == ContactorTest::Cycle)
        {
            g_test.contactors_closed = runContactorCycle(now);
        }
        else
        {
            g_test.contactors_closed = maintainContactorStagger(now);
        }
        g_test.contactor_mask = readContactorOutMask();

        if ((now - last_bts_ms) >= kBtsReadbackPeriodMs)
        {
            readBackBts71040();
            last_bts_ms = now;
        }

        osDelay(kLoopPeriodMs);
    }
}
