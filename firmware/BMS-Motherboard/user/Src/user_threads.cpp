//
// Created by r3car on 10/25/2026.
//
// Standalone hardware test (no BmsManager):
//   1. ADS1115 current sense (AIN0 low-range, AIN1 high-range) on I2C3
//   2. Contactor switching via IN0/IN1 + BTS71040 OUT register on SPI1
//   3. Daughterboard CAN RX on FDCAN3, decoded by DaughterboardManager
//
// Watch `g_test` in the debugger (Live Watch) to see results.
//

#include "user_threads.h"

#include "cmsis_os.h"

#include "ADS1115.h"
#include "BTS71040.h"
#include "CanBus.h"
#include "DaughterboardManager.h"
#include "main.h"

extern FDCAN_HandleTypeDef hfdcan3;
extern I2C_HandleTypeDef hi2c3;
extern SPI_HandleTypeDef hspi1;

// ========== Test configuration ==========

/** true: contactors close on the boot timer alone (no daughterboard needed).
 *  false: contactors close only while daughterboard CAN data is fresh. */
static constexpr bool kContactorsIgnoreCan = false;
static constexpr uint32_t kContactorBootDelayMs = 1000;
static constexpr uint32_t kContactorStaggerDelayMs = 500;
static constexpr uint32_t kAdcReadPeriodMs = 100;
static constexpr uint32_t kLoopPeriodMs = 10;
static constexpr uint8_t kBtsOutBothMask = 0x03u;  /* OUT0 + OUT1 */

// ========== Debugger-visible status ==========

struct TestStatus {
    float ain0_V;
    float ain1_V;
    float current_low_A;
    float current_high_A;
    bool adc_ok;
    uint32_t adc_err_count;

    uint32_t can_rx_count;
    uint32_t can_rx_dropped;
    bool daughter_online;
    uint16_t high_cell_mV;
    uint16_t low_cell_mV;
    float high_temp_C;
    uint16_t pack_voltage_cV;

    uint8_t contactor_mask;  /* bit0 = IN0, bit1 = IN1 */
};
volatile TestStatus g_test{};

// ========== Hardware objects ==========

static Bts71040::Pins makeBts71040Pins() {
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

static ADS1115 adc(&hi2c3, ADS1115::Addr7::GND, ADS1115::Pga::FS_4_096V, ADS1115::DataRate::SPS_128);
static Bts71040 bts71040(&hspi1, makeBts71040Pins());

static Bts71040* s_bts71040 = nullptr;
static osMutexId_t s_spi1_mutex{nullptr};  /* unused in single-task test; helpers are null-safe */

// ========== Current conversion (copied from BmsManager calibration) ==========

static float currentLow(float x) {
    return (((((3.96652f * x
                - 28.7536f) * x
                + 78.1917f) * x
                - 98.0655f) * x
                + 92.6744f) * x
                - 72.9240f);
}

static float currentHigh(float x) {
    return 150.63f * x - 250.41f;
}

// ========== Contactors ==========

static void lockSpi1() {
    if (s_spi1_mutex != nullptr) {
        (void)osMutexAcquire(s_spi1_mutex, osWaitForever);
    }
}

static void unlockSpi1() {
    if (s_spi1_mutex != nullptr) {
        (void)osMutexRelease(s_spi1_mutex);
    }
}

/** BTS71040 HWCR + OUT off; IN0/IN1 low until contactor sequence runs. */
static void bts71040HwInit() {
    if (s_bts71040 == nullptr) {
        return;
    }

    HAL_GPIO_WritePin(IN0_GPIO_Port, IN0_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(IN1_GPIO_Port, IN1_Pin, GPIO_PIN_RESET);
    s_bts71040->setChannel(4, false);  /* IN0 */
    s_bts71040->setChannel(1, false);  /* IN1 */

    lockSpi1();
    (void)s_bts71040->writeHWCR(0x01, nullptr);
    (void)s_bts71040->writeHWCR(0x00, nullptr);
    (void)s_bts71040->writeOUT(0x00, nullptr);
    unlockSpi1();
}

static uint8_t readContactorOutMask() {
    uint8_t mask = 0;
    if (HAL_GPIO_ReadPin(IN0_GPIO_Port, IN0_Pin) == GPIO_PIN_SET) {
        mask |= 0x01u;
    }
    if (HAL_GPIO_ReadPin(IN1_GPIO_Port, IN1_Pin) == GPIO_PIN_SET) {
        mask |= 0x02u;
    }
    return mask;
}

/** Mirror IN0/IN1 GPIO onto BTS71040 IN/OUT (required on PrimaryV2). */
static void bts71040SyncContactors(uint8_t out_mask) {
    if (s_bts71040 == nullptr) {
        return;
    }

    s_bts71040->setChannel(4, (out_mask & 0x01u) != 0u);  /* IN0 / OUT0 */
    s_bts71040->setChannel(1, (out_mask & 0x02u) != 0u);  /* IN1 / OUT1 */

    lockSpi1();
    (void)s_bts71040->writeOUT(out_mask & kBtsOutBothMask, nullptr);
    unlockSpi1();
}

/** Drive IN0/IN1 and mirror onto BTS71040 OUT register. */
static void driveContactorMask(uint8_t out_mask) {
    HAL_GPIO_WritePin(IN0_GPIO_Port, IN0_Pin,
                      (out_mask & 0x01u) != 0u ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(IN1_GPIO_Port, IN1_Pin,
                      (out_mask & 0x02u) != 0u ? GPIO_PIN_SET : GPIO_PIN_RESET);
    bts71040SyncContactors(out_mask);
}

static uint32_t s_stagger_start_ms = 0;
static uint32_t s_stage1_start_ms = 0;
static uint8_t s_stage = 0;
static bool s_stagger_running = false;

static void resetContactorStagger() {
    s_stagger_running = false;
    s_stage = 0;
}

/**
 * Contactor bring-up: 1 s all open -> IN0 -> 500 ms -> both closed.
 * Returns whether both contactors are closed.
 */
static bool maintainContactorStagger(uint32_t now_ms) {
    if (!s_stagger_running) {
        s_stagger_running = true;
        s_stagger_start_ms = now_ms;
        s_stage = 0;
    }

    if (s_stage >= 2) {
        driveContactorMask(kBtsOutBothMask);
        return true;
    }

    if (s_stage == 0) {
        driveContactorMask(0x00u);
        if ((now_ms - s_stagger_start_ms) >= kContactorBootDelayMs) {
            s_stage = 1;
            s_stage1_start_ms = now_ms;
            driveContactorMask(0x01u);
        }
        return false;
    }

    driveContactorMask(0x01u);
    if ((now_ms - s_stage1_start_ms) >= kContactorStaggerDelayMs) {
        s_stage = 2;
        driveContactorMask(kBtsOutBothMask);
        return true;
    }
    return false;
}

// ========== Setup ==========

static void setup() {
    (void)daughter_can.configureFilterAcceptAll();
    (void)daughter_can.start();

    daughterboards.registerDaughter(0x100, 0);

    (void)adc.init();

    HAL_GPIO_WritePin(NCS_GPIO_Port, NCS_Pin, GPIO_PIN_SET);
    s_bts71040 = &bts71040;
    bts71040HwInit();
}

// ========== Tasks ==========

/** Heartbeat only (512 B stack). */
void userDefaultTask(void* argument)
{
    (void)argument;
    for (;;) {
        HAL_GPIO_TogglePin(OK_GPIO_Port, OK_Pin);
        osDelay(500);
    }
}

/** All hardware test work runs here (4 KB stack). */
void userLoggingTask(void* argument)
{
    (void)argument;

    setup();

    uint32_t last_adc_ms = 0;

    for (;;) {
        const uint32_t now = osKernelGetTickCount();

        // ---- CAN RX from daughterboard ----
        CanBus::Frame rx{};
        while (daughter_can.read(rx)) {
            daughterboards.handleMessage(rx, now);
            g_test.can_rx_count = g_test.can_rx_count + 1;
            HAL_GPIO_TogglePin(ERROR_GPIO_Port, ERROR_Pin);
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
        if ((now - last_adc_ms) >= kAdcReadPeriodMs) {
            float v0 = 0.0f;
            float v1 = 0.0f;
            const bool ok = (adc.readSingleEnded(0, v0) == HAL_OK) &&
                            (adc.readSingleEnded(1, v1) == HAL_OK);
            g_test.adc_ok = ok;
            if (ok) {
                g_test.ain0_V = v0;
                g_test.ain1_V = v1;
                g_test.current_low_A = currentLow(v0);
                g_test.current_high_A = currentHigh(v1);
            } else {
                g_test.adc_err_count = g_test.adc_err_count + 1;
            }
            last_adc_ms = now;
        }

        // ---- Contactors ----
        if (kContactorsIgnoreCan || g_test.daughter_online) {
            (void)maintainContactorStagger(now);
        } else {
            resetContactorStagger();
            driveContactorMask(0x00u);
        }
        g_test.contactor_mask = readContactorOutMask();

        osDelay(kLoopPeriodMs);
    }
}
