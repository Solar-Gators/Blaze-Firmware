//
// Created by r3car on 11/7/2026.
//
// Daughterboard -> motherboard CAN (protocol in resources/.../BmsCanFrames.h).
//

#ifndef BLAZEFIRMWARE_DAUGHTERBOARD_CAN_H
#define BLAZEFIRMWARE_DAUGHTERBOARD_CAN_H

#include <cstdint>

namespace bmsdaughter
{

/** This board's module index; transmits on CanFrames::DAUGHTER_BASE_ID + ModuleIndex. */
constexpr uint8_t ModuleIndex = 0;
/** All three status frames are sent every period (motherboard marks us stale after 500 ms). */
constexpr uint32_t CanTxPeriodMs = 100;

/** HARDWARE TEST ONLY. true: send every period even before the AFE has produced valid
 *  data (zeros until then), and always report faults = 0 so the motherboard never sees
 *  a fault from this module. Set false for normal operation. */
constexpr bool CanTestSkipFaultChecks = true;

/** Accept-all filter + start CAN1. Call once from the CAN task. */
bool canInit();

struct CanTxStats
{
    uint32_t sent;
    uint32_t no_mailbox;  // all 3 TX mailboxes busy (bus off / no ACK / not started)
    uint32_t error;

    // Controller error state (CAN_ESR), refreshed every TX period
    uint32_t bus_off_count;   // times the controller went bus-off (auto-recovers now)
    bool bus_off;
    bool error_passive;
    uint8_t tec;              // transmit error counter: climbs if nobody ACKs / bit errors
    uint8_t rec;              // receive error counter
    uint8_t last_error_code;  // 0 none, 1 stuff, 2 form, 3 ACK, 4 bit-recessive, 5 bit-dominant, 6 CRC
};
CanTxStats getCanTxStats();

}  // namespace bmsdaughter

#endif  //BLAZEFIRMWARE_DAUGHTERBOARD_CAN_H
