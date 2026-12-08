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

/** Accept-all filter + start CAN1. Call once from the CAN task. */
bool canInit();

struct CanTxStats
{
    uint32_t sent;
    uint32_t no_mailbox;  // all 3 TX mailboxes busy (bus off / no ACK / not started)
    uint32_t error;
};
CanTxStats getCanTxStats();

}  // namespace bmsdaughter

#endif  //BLAZEFIRMWARE_DAUGHTERBOARD_CAN_H
