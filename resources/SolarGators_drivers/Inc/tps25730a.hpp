/*
* tps25730a.hpp
*
*  Created on: Oct 22, 2026
*  Author: qwright10
*/

#ifndef INC_TPS25730A_HPP_
#define INC_TPS25730A_HPP_

#include <cstdint>

#if defined(STM32G483xx)
#include "stm32g4xx_hal.h"
#elif defined(STM32U5G9xx)
#include "stm32u5xx_hal.h"
#endif

enum TPS25730A_Reg: uint8_t {
    /** Command register */
    CMD1 = 0x08,
    /** Data register */
    DATA1 = 0x09,
    /** Status */
    STATUS = 0x1A,
    /** Power path status */
    POWER_PATH_STATUS = 0x26,
    /** Received source capabilities */
    RX_SOURCE_CAPS = 0x30,
    /** Transmitted sink capabilities */
    TX_SINK_CAPS = 0x33,
    /** Active PDO contract */
    ACTIVE_PDO_CONTRACT = 0x34,
    /** Active RDO contract */
    ACTIVE_RDO_CONTRACT = 0x35,
    /** Autonegotiate sink */
    AUTONEGOTIATE_SINK = 0x37,
    /** PD status */
    PD_STATUS = 0x40
}

/** Status of the plug. */
enum TPS25730A_PlugPresent: uint8_t {
    Disconnected = 0,
    Connected = 1
}

/** Details of a connected plug. */
enum TPS25730A_ConnectionState: uint8_t {
    /** No connection */
    Disconnected = 0,
    /** Port is disabled */
    PortDisabled = 1,
    /** Corrosion mitigation (Ra/Ra) */
    CorrosionMitigation = 2,
    /** Debug connection (Rd/Rd) */
    DebugConnectionRd = 3,
    /** No connection Ra detected (Ra but no Rd) */
    DisconnectedNoRd = 4,
    /** Debug connection (Rp/Rp) */
    DebugConnectionRp = 5,
    /** Connection present no Ra detected */
    ConnectedNoRa = 6,
    /** Connection present Ra detected */
    Connected = 7
}

/** Plug orientation indicator. Indicates port orientation when known (requires connection). */
enum TPS25730A_PlugOrientation: uint8_t {
    /** Upside-up orientation (plug CC on CC1) */
    UpsideUp = 0,
    /** Upside-down orientation (plug CC on CC2) */
    UpsideDown = 1
}

/** Current state of the PD Controller CCx terminations. */
enum TPS25730A_PortRole: uint8_t {
    /** PD Controller is in the Sink role */
    Sink = 0,
    Source = 1 // not in documentation, assumed
}

/** PD controller data role. */
enum TPS25730A_DataRole: uint8_t {
    /** Upward-facing port (UFP) */
    UFP = 0
}

/** Indicates the present state of VBUS */
enum TPS25730A_VBUSStatus: uint8_t {
    /** At vSafe0V (less than 0.8V) */
    VSafe0V = 0,
    /** At vSafe5V (4.75 to 5.5V) */
    VSafe5V = 1,
    /** Within expected limits */
    WithinLimits = 2,
    /** Not within any of the other specified ranges */
    Other = 3
}

/** Indicates when PD Controller has gone into a mode where it is acting like a legacy (non PD) device. */
enum TPS25730A_ActingAsLegacy: uint8_t {
    /** PD Controller is not in a legacy (non PD) mode */
    NonLegacy = 0,
    /** PD Controller is acting like a legacy sink */
    Legacy = 1,
    /** Acting as legacy sink due to dead-battery */
    DeadBatteryLegacy = 3
}

/** Indicates current PD Controller power source. */
enum TPS25730A_PowerSource: uint8_t {
    /** Reserved */
    RESERVED_0 = 0,
    /** PD Controller is powered from VIN_3V3 */
    VIN_3V3 = 1,
    /** PD Controller is powered from VBUS */
    VBUS = 2,
    /** Reserved */
    RESERVED_3 = 3
}

/** Indicates current state of PP3 (PP_EXT) */
enum TPS25730A_PP3Switch: uint8_t {
    /** PP3 switch disabled */
    Disabled = 0,
    /** PP3 switch currently disabled due to fault */
    DisabledFault = 1,
    /** PP3 switch enabled (system input) */
    Enabled = 3
}

/** Status bit field for events. */
struct __attribute__((packed)) TPS25730A_Status
{
    /** Status of the plug */
    TPS25730A_PlugPresent plug_present : 1;
    /** Details of a connected plug */
    TPS25730A_ConnectionState connection_state : 3;
    /** Plug orientation indicator. Indicates port orientation whe known (requires connection). */
    TPS25730A_PlugOrientation plug_orientation : 1;
    /** 
     * Current state of PD Controller CCx terminations.
     * This also indicates the PD Controller Power Role,
     * once connected. This bit does not toggle during
     * Unattached state transitions.
     */
    TPS25730A_PortRole port_role : 1;
    /**
     * PD controller data role. This is only valid once there is a connection.
     */
    TPS25730A_DataRole data_role : 1;
    /** Reserved */
    int RESERVED_7 : 13;
    /** Indicates the present state of VBUS. */
    TPS25730A_VBUSStatus vbus_status : 2;
    /** Reserved */
    int RESERVED_22 : 12;
    /**
     * Indicates when the PD Controller has gone into a mode
     * where it is acting like a legacy (non PD) device. It
     * can take approximately 10 seconds for the PD controller
     * to determine that it is attached to a legacy source or sink.
     */
    TPS25730A_ActingAsLegacy acting_as_legacy : 2;
    /** Reserved */
    int RESERVED_26 : 14;
};

/** Power Path Status. This is a hardware dependent register. */
struct __attribute__((packed)) TPS25730A_PowerPathStatus
{
    int RESERVED_0 : 12;
    TPS25730A_PP3Switch pp3_switch : 3;
    int RESERVED_15 : 3;
    int RESERVED_18 : 3;
    int RESERVED_21 : 17;
    TPS25730A_PowerSource power_source : 2;
};

/** Received Source or Transmitted Sink Capabilities */
struct __attribute__((packed)) TPS25730A_Capabilities
{
    /** Number of valid PDOs in this register. */
    int num_valid_pdo : 3;
    /** Reserved */
    int RESERVED_3 : 5;
    uint32_t pdo_1 : 32;
    uint32_t pdo_2 : 32;
    uint32_t pdo_3 : 32;
    uint32_t pdo_4 : 32;
    uint32_t pdo_5 : 32;
    uint32_t pdo_6 : 32;
    uint32_t pdo_7 : 32;
};

/**
 * Power data object for the active contract.
 * This register stores the RDO of the current explicit USB PD contract,
 * or all zeroes if no contract.
 */
struct __attribute__((packed)) TPS25730A_ActiveRDOContract
{
    int max_min_operation_current : 10;
    /** Operating current (10mA per LSB) */
    int operating_current : 10;
    /** Reserved */
    int RESERVED_20 : 3;
    /** When set, the port supports chunked and unchunked messages. */
    bool unchunked_support : 1;
    /** This flag is used to indicate what actions are taken in USB Suspend. */
    bool no_usb_suspend : 1;
    /** When set, the device has USB data lines and is capable of communicating using USB2, USB3, or USB4 protocols */
    bool usb_communication_capable : 1;
    /** Set when Source cannot satisfy the Sink's power or voltage requirements per Source Capabilities */
    bool capability_mismatch : 1;
    /** When set, the device will respond to a GotoMin message by reducing its load to minimum operating current */
    bool give_back_flag : 1;
    /** Corresponding PDO location in the Source_Capabilities Message */
    int object_position : 4;
};

enum TPS25730A_AutoNegRDOPriority: uint8_t {
    HigherVoltage = 0,
    LowerVoltage = 1
}

/** Configuration for sink power negotiations. */
struct __attribute__((packed)) TPS25730A_AutonegotiateSink
{
    /**
     * Configuration for tie-breaker in PDO selection. The PD controller will
     * find the set of PDOs that fulfill the voltage requirements. From that
     * set of PDOs it will pick the one with higher power. If two acceptable
     * PDOs have the same power, Fixed Supply Type is preferred, and
     * then Variable Supply has second preference. If two PDOs have the
     * same power and the same type, then this bit determines which PDO
     * is selected.
     */
    TPS25730A_AutoNegRDOPriority auto_neg_rdo_priority : 1;
    /** Value used for the NoUSBSusp Flag in the RDO. This is as defined by USB PD. */
    bool no_usb_suspend : 1;
    /**
     * Minimum power sink requires. The minimum sink power is the largest
     * power reported in any valid PDO in the TX_SINK_CAPS (0x33).
     * The power for a particular PDo from the TX_SINK_CAPS follows for
     * each supply type:
     * - Battery Supply: OperatingPower
     * - Variable Supply: MaxVoltage*OperatingCurrent
     * - Fixed Supply: Voltage*OperatingCurrent.
     * However, if the TX_SINK_CAPS register includes Battery
     * supply type PDO(s), then ANSinkMinRequiredPower = maximum
     * OperatingPower in a Battery supply type PDO.
     */
    bool auto_compute_sink_min_power : 1;
    /**
     * Configuration for capability mismatch in RDO. There is one
     * condition that will trigger a capability mismatch:
     * - If the attached source does not offer a PDO whose power is
     *  greater or equal to the ANSinkCapMismatchPower field in this
     *  register.
     * If the condition is true, then the PD controller will assert the capability
     * mismatch bit in its request unless this bit is asserted.
     */
    bool no_capability_mismatch : 1;
    /**
     * Configuration for minimum voltage. The PD controller can
     * automatically compute ANMinVoltage, or allow the host to specify
     * it.
     */
    bool auto_compute_sink_min_voltage : 1;
    /**
     * Configuration for maximum voltage. The PD controller can
     * automatically compute ANMaxVoltage, or allow the host to specify
     * it.
     */
    bool auto_compute_sink_max_voltage : 1;
    /**
     * Sink path and capability mismatch settings. If this bit is asserted,
     * then any time the implicit or explicit power contract would cause
     * the Capability Mismatch bit to be set the PD controller will
     * disable the sinking path. This bit should only be asserted if the
     * NoCapabilityMismatch bit is set to 0.
     */
    bool auto_disable_sink_upon_capability_mismatch : 1;
    /** Reserved */
    int RESERVED_7 : 1;
    /** Reserved */
    int RESERVED_8 : 4;
    /**
     * Maximum current to request. The PD controller will not request more
     * current than indicated by this field. The host should ensure that the
     * max current for all PDOs in the TX_SINK_CAPS register do not
     * exceed this value. (10mA per LSB).
     */
    int auto_neg_max_current : 10;
    /**
     * Minimum operating power required by the Sink. THe PD Controller
     * will always attempt to receive this power level from the Source..
     * (250mW per LSB).
     */
    int auto_neg_sink_min_required_power : 10;
    /**
     * Maximum voltage to request. During PD power contract negotiation,
     * the PD controller will onl select voltages that are less than
     * or equal to the value specified in this field. Not used unless
     * AutoComputeSinkMinVoltage=0. (50mV per LSB). See description in
     * AutoComputeSinkMinPower.
     */
    int auto_neg_max_voltage : 10;
    /**
     * Minimum voltage to request. During PD power contract negotiation,
     * the PD controller will only select voltages that are greater than
     * or equal to the value specified in this field. not used unless
     * AutoComputeMinsinkVoltage=0. (50mV per LSB).
     */
    int auto_neg_min_voltage : 10;
    /**
     * Capabilities Mismatch Power Threshold. If the selected PDO offers
     * less power than what is specified in this register, then the PD
     * controller will assert the Capability Mismatch bit in its Request
     * message unless NoCapabilityMismatch is set to 1. (250mW per LSB).
     */
    int auto_neg_capabilities_mismatch_power : 10;
    /** Reserved */
    int RESERVED_62 : 2;
};

class TPS25730A
{
   public:
    static constexpr uint8_t I2C_ADDR_BASE = 0x20;

    TPS25730A(I2C_HandleTypeDef* hi2c, uint8_t addr = I2C_ADDR_BASE);
};

#endif