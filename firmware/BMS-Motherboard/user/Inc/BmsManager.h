//
// Created by lucas on 11/23/2026.
//

#ifndef BLAZEFIRMWARE_BMSMANAGER_H
#define BLAZEFIRMWARE_BMSMANAGER_H

#include <cstdint>

#include "cmsis_os.h"

#include "stm32g4xx_hal.h"

#include "ADS1115.h"
#include "DaughterboardManager.h"
#include "INA226.h"
#include "daughterboard_summary.h"
#include "motherboard_config.h"

struct Contactors
{
    // Hardware control interfaces
    GPIO_TypeDef* contactor_gpio_port_;  // GPIO port for contactor control
    uint16_t contactor_gpio_pin_;        // GPIO pin for contactor control
    bool contactor_gpio_active_high_;    // Default: high = closed
    GPIO_TypeDef* second_contactor_gpio_port_;
    uint16_t second_contactor_gpio_pin_;
    bool second_contactor_gpio_active_high_;

    // Contactor state
    bool contactors_closed_;

    bool contactor_close_request_;
    bool contactor_open_request_;
    bool contactor_hold_open_;
    uint32_t contactor_stage_start_time_ms_;
    bool contactor_stage_active_;
    uint32_t contactor_close_time_ms_;
};

class BmsManager
{
   public:
    enum class FaultType : uint16_t
    {
        NONE = 0,
        OVERVOLTAGE = 1 << 0,
        UNDERVOLTAGE = 1 << 1,
        // bit 2 reserved (was CELL_IMBALANCE)
        OVERTEMPERATURE = 1 << 3,
        CHARGE_OVERCURRENT = 1 << 4,     // bit 4 (was UNDERTEMPERATURE)
        DISCHARGE_OVERCURRENT = 1 << 5,  // was BATTERY_OVERCURRENT
        // bit 6 reserved (was AUX_OVERCURRENT)
        FLEET_DATA_STALE = 1 << 7,
        EMERGENCY_SHUTDOWN = 1 << 8,
    };

    enum class BmsState
    {
        INIT,
        IDLE,
        OPERATIONAL,
        FAULT,
        SHUTDOWN,
    };

    struct Config
    {
        // Voltage thresholds
        uint16_t cell_overvoltage_mV = MotherboardConfig::CELL_OVERVOLTAGE_MV;
        uint16_t cell_undervoltage_mV = MotherboardConfig::CELL_UNDERVOLTAGE_MV;
        uint16_t cell_imbalance_mV =
            MotherboardConfig::CELL_IMBALANCE_MV;  // Max difference between cells

        // Temperature thresholds
        float overtemp_C = MotherboardConfig::OVERTEMP_C;
        float undertemp_C = MotherboardConfig::UNDERTEMP_C;

        /** Trip when pack current > this (A). Positive current = discharge. */
        float discharge_overcurrent_A = MotherboardConfig::BATTERY_DISCHARGE_OVERCURRENT_A;
        /** Trip when pack current < -this (A). Negative current = charge. */
        float charge_overcurrent_A = MotherboardConfig::BATTERY_CHARGE_OVERCURRENT_A;

        uint16_t voltage_hysteresis_mV = MotherboardConfig::VOLTAGE_HYSTERESIS_MV;
        float temp_hysteresis_C = MotherboardConfig::TEMP_HYSTERESIS_C;
        float current_hysteresis_A = MotherboardConfig::CURRENT_HYSTERESIS_A;

        uint32_t fault_recovery_time_ms = MotherboardConfig::FAULT_RECOVERY_TIME_MS;
        uint32_t data_stale_timeout_ms = MotherboardConfig::MOTHERBOARD_STALE_TIMEOUT_MS;
        uint32_t ads1115_read_period_ms = MotherboardConfig::ADS1115_READ_PERIOD_MS;
        uint32_t ina226_read_period_ms = MotherboardConfig::INA226_READ_PERIOD_MS;

        uint8_t current_adc_channel = MotherboardConfig::CURRENT_ADC_CHANNEL;
        float current_shunt_resistance_ohm =
            MotherboardConfig::CURRENT_SHUNT_RESISTANCE_OHM;   // Shunt resistance
        float current_gain = MotherboardConfig::CURRENT_GAIN;  // Current sense amplifier gain
        float current_offset_V = MotherboardConfig::CURRENT_OFFSET_V;
        /** INA226 aux (buck) zero offset in amps; subtract from raw reading. */
        float aux_current_offset_A = MotherboardConfig::AUX_CURRENT_OFFSET_A;

        uint32_t contactor_stagger_delay_ms = MotherboardConfig::CONTACTOR_STAGGER_DELAY_MS;

        struct DebugMode
        {
            bool enabled = false;
            bool force_contactors_closed = false;
            bool disable_fault_detection = false;
        } debug_mode;
    };

    BmsManager(DaughterboardManager* daughterboards,
               ADS1115* battery_current_adc,
               INA226* aux_current_monitor,
               INA226* fan_current_monitor = nullptr);

    void init();
    void update(uint32_t now_ms);

    /** Thread-safe snapshot (copies under fleet mutex when configured). */
    DaughterboardSummaryData getDaughterboardSummary() const;
    ModuleSummaryData getModuleSummary(uint8_t module_idx) const;
    float getBatteryCurrent_A() const;
    float getAuxCurrent_A() const;
    float getFanCurrent_A() const;
    float getPackVoltage_V() const;
    bool hasValidData(uint32_t now_ms) const;

    uint16_t getActiveFaults() const;
    bool hasFault(FaultType fault) const;
    bool hasCriticalFault() const;
    const char* getFaultName(FaultType fault) const;

    BmsState getState() const;
    const char* getStateName() const;
    bool canTransitionTo(BmsState new_state) const;

    void requestContactorsClose();
    void requestContactorsOpen();
    void requestShutdown();
    void clearFaults();

    bool areContactorsClosed() const;
    uint8_t getFanSpeed() const;
    /** Bit N = 1 if module N has valid recent telemetry (daughter CAN). */
    uint8_t getDaughterBoardStatusBitmap(uint32_t now_ms) const;
    float getStateOfCharge() const;

    void setContactorGpio(GPIO_TypeDef* port, uint16_t pin);
    void setSecondContactorGpio(GPIO_TypeDef* port, uint16_t pin);
    void setFanPwmTimer(TIM_HandleTypeDef* tim, uint32_t channel);

    void setConfig(const Config& config);
    const Config& getConfig() const;

    /** Protects BmsFleet reads/writes across CAN RX, fleet aggregate, and manager/vehicle tasks. */
    void setDaughterboardAccessMutex(osMutexId_t mutex_id);

    void setDebugMode(bool enabled, bool force_contactors = false, bool disable_faults = false);
    bool isDebugModeEnabled() const;
    void setFanPwmDuty(uint8_t percent);
    /** When true, updateContactors() does not drive GPIO or clear contactors_closed_. */
    void setExternalContactorControl(bool enabled);
    void setReportedContactorsClosed(bool closed);

   private:
    void updateFaults(uint32_t now_ms);
    void updateStateMachine(uint32_t now_ms);
    void updateContactors(uint32_t now_ms);
    void updateFans(uint32_t now_ms);
    void updateCurrentMeasurements(uint32_t now_ms);

    void enterState(BmsState new_state, uint32_t now_ms);
    void exitState(BmsState old_state);
    void processState(BmsState state, uint32_t now_ms);

    bool checkOvervoltage();
    bool checkUndervoltage();
    bool checkOvertemperature();
    bool checkChargeOvercurrent();
    bool checkDischargeOvercurrent();
    bool checkDataStale(uint32_t now_ms);
    bool hasValidCellVoltageData() const;
    bool hasValidTemperatureData() const;

    float convertAdcToCurrentLow(float x);
    float convertAdcToCurrentHigh(float x);

    void lockDaughterboards_() const;
    void unlockDaughterboards_() const;

    void setContactorGpioState(bool closed);
    void setSecondContactorGpioState(bool closed);

    bool canCloseContactors() const;
    void emergencyShutdown();

    DaughterboardManager* daughterboards_;
    osMutexId_t daughterboards_access_mutex_{nullptr};
    ADS1115* battery_current_adc_;
    INA226* aux_current_monitor_;
    INA226* fan_current_monitor_;

    GPIO_TypeDef* contactor_gpio_port_;
    uint16_t contactor_gpio_pin_;
    bool contactor_gpio_active_high_;
    GPIO_TypeDef* second_contactor_gpio_port_;
    uint16_t second_contactor_gpio_pin_;
    bool second_contactor_gpio_active_high_;
    TIM_HandleTypeDef* fan_pwm_tim_;
    uint32_t fan_pwm_channel_;
    bool fan_pwm_initialized_;

    Config config_;
    BmsState state_;
    uint16_t active_faults_;

    uint32_t state_entry_time_ms_;
    uint32_t fault_recovery_start_time_ms_;

    /** Low-range current sensor (precise, saturates ~50 A). */
    float battery_current_low;
    /** High-range current sensor (used above the crossover threshold). */
    float battery_current_high;
    /** Selected current used for telemetry and over/under-current checks. */
    float battery_current_A_;
    float aux_current_A_;
    float fan_current_A_;
    float pack_voltage_V_;
    uint32_t last_battery_current_update_ms_;
    uint32_t last_aux_current_update_ms_;
    uint32_t last_fan_current_update_ms_;

    bool contactors_closed_;
    bool external_contactor_control_{false};
    bool contactor_close_request_;
    bool contactor_open_request_;
    /** When true, stay open in IDLE even if canCloseContactors() (set by open cmd). */
    bool contactor_hold_open_;
    uint32_t contactor_stage_start_time_ms_;
    bool contactor_stage_active_;
    uint32_t contactor_close_time_ms_;

    /** Earliest tick when debug force-close may engage (allows CAN kill at boot). */
    uint32_t debug_contactor_enable_ms_ = 0;

    uint8_t fan_speed_percent_;
};

#endif  //BLAZEFIRMWARE_BMSMANAGER_H

/*
class BmsManager {
public:
    // ========== Initialization ==========
    BmsManager(DaughterboardManager* daughterboards,
               ADS1115* battery_current_adc,  // For battery current measurement
               INA226* aux_current_monitor, // For auxiliary system current
               INA226* fan_current_monitor);  // For fan current

    void init();
    void update(uint32_t now_ms);  // Main update function

    // ========== Data Access ==========
    const DaughterboardSummaryData& getDaughterboardSummary() const;
    float getBatteryCurrent_A() const;      // From ADS1115 (battery current)
    float getAuxCurrent_A() const;         // From INA226 (auxiliary systems)
    float getPackVoltage_V() const;
    bool hasValidData(uint32_t now_ms) const;

    // ========== Fault Management ==========
    enum class FaultType : uint16_t {
        NONE = 0,
        // Voltage faults
        OVERVOLTAGE = 1 << 0,
        UNDERVOLTAGE = 1 << 1,
        CELL_IMBALANCE = 1 << 2,
        // Temperature faults
        OVERTEMPERATURE = 1 << 3,
        UNDERTEMPERATURE = 1 << 4,
        // Current faults
        OVERCURRENT_CHARGE = 1 << 5,
        OVERCURRENT_DISCHARGE = 1 << 6,
        // Communication faults
        FLEET_DATA_STALE = 1 << 7,
        // Critical faults
        EMERGENCY_SHUTDOWN = 1 << 8,
        // ... more as needed
    };

    uint16_t getActiveFaults() const;
    bool hasFault(FaultType fault) const;
    bool hasCriticalFault() const;
    const char* getFaultName(FaultType fault) const;

    // ========== State Machine ==========
    enum class BmsState {
        INIT,           // Initialization
        IDLE,           // No load, contactors open
        OPERATIONAL,    // Contactors closed, system operational
        FAULT,          // Fault detected, contactors open
        SHUTDOWN,       // Emergency shutdown
    };

    BmsState getState() const;
    const char* getStateName() const;
    bool canTransitionTo(BmsState new_state) const;

    // ========== Control ==========
    void requestContactorsClose();  // Request contactors to close
    void requestContactorsOpen();   // Request contactors to open
    void requestShutdown();         // Emergency shutdown
    void clearFaults();             // Clear non-critical faults

    // ========== Status ==========
    bool areContactorsClosed() const;
    uint8_t getFanSpeed() const;  // 0-100% (PWM duty cycle)
    float getStateOfCharge() const;  // 0-100% (if implemented)

    // ========== Hardware Control ==========
    // Note: Contactor control via GPIO (set by BmsManager, user provides GPIO pins)
    // Note: Fan control via PWM (set by BmsManager, user provides TIM handle)
    void setContactorGpio(GPIO_TypeDef* port, uint16_t pin);  // Set GPIO for contactor control
    void setFanPwmTimer(TIM_HandleTypeDef* htim, uint32_t channel);  // Set PWM timer for fans

    // ========== Configuration ==========
    struct Config {
        // Voltage thresholds
        uint16_t cell_overvoltage_mV = MotherboardConfig::CELL_OVERVOLTAGE_MV;
        uint16_t cell_undervoltage_mV = MotherboardConfig::CELL_UNDERVOLTAGE_MV;
        uint16_t cell_imbalance_mV = MotherboardConfig::CELL_IMBALANCE_MV;  // Max difference between cells

        // Temperature thresholds
        float overtemp_C = MotherboardConfig::OVERTEMP_C;
        float undertemp_C = MotherboardConfig::UNDERTEMP_C;

        // Current thresholds (battery current from ADS1115)
        float overcurrent_A = MotherboardConfig::BATTERY_OVERCURRENT_A;  // Absolute value (charge/discharge)

        // Auxiliary current thresholds (INA226)
        float aux_overcurrent_A = MotherboardConfig::AUX_OVERCURRENT_A;  // Max auxiliary system current

        // Hysteresis
        uint16_t voltage_hysteresis_mV = MotherboardConfig::VOLTAGE_HYSTERESIS_MV;
        float temp_hysteresis_C = MotherboardConfig::TEMP_HYSTERESIS_C;
        float current_hysteresis_A = MotherboardConfig::CURRENT_HYSTERESIS_A;

        // Timing
        uint32_t fault_recovery_time_ms = MotherboardConfig::FAULT_RECOVERY_TIME_MS;
        uint32_t data_stale_timeout_ms = MotherboardConfig::MOTHERBOARD_STALE_TIMEOUT_MS;

        // Current measurement (ADS1115 to current conversion)
        float current_shunt_resistance_ohm = MotherboardConfig::CURRENT_SHUNT_RESISTANCE_OHM;  // Shunt resistance
        float current_gain = MotherboardConfig::CURRENT_GAIN;  // Current sense amplifier gain

        // Fan control
        float fan_on_temp_C = MotherboardConfig::FAN_ON;
        float fan_max_temp_C = MotherboardConfig::FAN_MAX;
    };

    void setConfig(const Config& config);
    const Config& getConfig() const;

private:
    // Internal methods
    void updateFaults(uint32_t now_ms);
    void updateStateMachine(uint32_t now_ms);
    void updateContactors(uint32_t now_ms);  // Controls GPIO pins
    void updateFans(uint32_t now_ms);        // Controls PWM duty cycle
    void updateLEDs();

    // State machine handlers
    void enterState(BmsState new_state, uint32_t now_ms);
    void exitState(BmsState old_state);
    void processState(BmsState state, uint32_t now_ms);

    // Fault detection
    bool checkOvervoltage();
    bool checkUndervoltage();
    bool checkCellImbalance();
    bool checkOvertemperature();
    bool checkUndertemperature();
    bool checkBatteryOvercurrent();  // From ADS1115
    bool checkAuxOvercurrent();     // From INA226
    bool checkDataStale(uint32_t now_ms);

    // Current measurement
    float convertAdcToCurrent(float adc_voltage_V);  // Convert ADS1115 reading to current

    // Hardware control helpers
    void setContactorGpioState(bool closed);  // Set GPIO pin for contactor
    void setFanPwmDuty(uint8_t percent);     // Set PWM duty cycle (0-100%)

    // Safety checks
    bool canCloseContactors() const;  // Check all safety conditions
    void emergencyShutdown();

    // Members
    DaughterboardManager* daughterboards_;
    ADS1115* battery_current_adc_;  // Battery current measurement
    INA226* aux_current_monitor_;   // Auxiliary system current
    INA226* fan_current_monitor_;

    Contactors contactors_;

    TIM_HandleTypeDef* fan_pwm_tim_;     // PWM timer for fan control
    uint32_t fan_pwm_channel_;           // PWM channel for fan control
    bool fan_pwm_initialized_;

    Config config_;
    BmsState state_;
    uint16_t active_faults_;

    // State machine timing
    uint32_t state_entry_time_ms_;

    // Current measurements
    float battery_current_A_;      // Battery current (from ADS1115)
    float aux_current_A_;          // Auxiliary current (from INA226)
    float pack_voltage_V_;
    uint32_t last_current_update_ms_;

    // Fan control
    uint8_t fan_speed_percent_;  // 0-100% PWM duty cycle
};
*/