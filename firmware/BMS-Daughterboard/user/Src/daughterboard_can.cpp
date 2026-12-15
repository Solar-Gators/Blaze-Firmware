//
// Created by r3car on 11/7/2026.
//

#include "daughterboard_can.h"

#include <cmath>

#include "BmsCanFrames.h"
#include "Daughterboard.h"
#include "main.h"

extern "C" CAN_HandleTypeDef hcan1;

namespace bmsdaughter
{

namespace
{

CanTxStats tx_stats{};

void sendFrame(const CanFrames::Frame& f)
{
    if (HAL_CAN_GetTxMailboxesFreeLevel(&hcan1) == 0)
    {
        tx_stats.no_mailbox++;
        return;
    }

    CAN_TxHeaderTypeDef hdr{};
    hdr.StdId = CanFrames::DAUGHTER_BASE_ID + ModuleIndex;
    hdr.IDE = CAN_ID_STD;
    hdr.RTR = CAN_RTR_DATA;
    hdr.DLC = f.dlc;
    hdr.TransmitGlobalTime = DISABLE;

    uint32_t mailbox = 0;
    if (HAL_CAN_AddTxMessage(&hcan1, &hdr, const_cast<uint8_t*>(f.data.data()), &mailbox) == HAL_OK)
        tx_stats.sent++;
    else
        tx_stats.error++;
}

uint16_t clampMv(int16_t mv)
{
    return mv > 0 ? static_cast<uint16_t>(mv) : 0;
}

float tempOrSentinel(float c)
{
    return std::isfinite(c) ? c : CanFrames::NO_TEMP_C;
}

}  // namespace

bool canInit()
{
    CAN_FilterTypeDef filter{};
    filter.FilterBank = 0;
    filter.FilterMode = CAN_FILTERMODE_IDMASK;
    filter.FilterScale = CAN_FILTERSCALE_32BIT;
    filter.FilterIdHigh = 0;
    filter.FilterIdLow = 0;
    filter.FilterMaskIdHigh = 0;  // mask 0 = accept everything
    filter.FilterMaskIdLow = 0;
    filter.FilterFIFOAssignment = CAN_RX_FIFO0;
    filter.FilterActivation = ENABLE;
    filter.SlaveStartFilterBank = 14;

    if (HAL_CAN_ConfigFilter(&hcan1, &filter) != HAL_OK)
        return false;

    // Automatic bus-off recovery. CubeMX has AutoBusOff = DISABLE, which leaves the controller
    // silent forever after a bus-off. MCR is still in init mode here (before HAL_CAN_Start).
    if (hcan1.State == HAL_CAN_STATE_READY)
        SET_BIT(hcan1.Instance->MCR, CAN_MCR_ABOM);

    return HAL_CAN_Start(&hcan1) == HAL_OK;
}

CanTxStats getCanTxStats()
{
    return tx_stats;
}

namespace
{

// Snapshot the controller's error state into tx_stats for Live Watch.
void updateErrorStats()
{
    const uint32_t esr = hcan1.Instance->ESR;
    const bool bus_off = (esr & CAN_ESR_BOFF) != 0;
    if (bus_off && !tx_stats.bus_off)
        tx_stats.bus_off_count++;
    tx_stats.bus_off = bus_off;
    tx_stats.error_passive = (esr & CAN_ESR_EPVF) != 0;
    tx_stats.tec = static_cast<uint8_t>((esr & CAN_ESR_TEC) >> CAN_ESR_TEC_Pos);
    tx_stats.rec = static_cast<uint8_t>((esr & CAN_ESR_REC) >> CAN_ESR_REC_Pos);
    tx_stats.last_error_code = static_cast<uint8_t>((esr & CAN_ESR_LEC) >> CAN_ESR_LEC_Pos);
}

}  // namespace

// Sends VOLTAGE_EXTREMES, HIGH_TEMP and AVERAGES. Normally nothing is sent until the
// voltage snapshot has been valid at least once, so the motherboard never sees
// this module as online without real cell data. CanTestSkipFaultChecks bypasses
// that and zeroes the fault field (hardware test only).
void sendStatusMessage()
{
    updateErrorStats();

    VoltageSnapshot v{};
    const bool have_voltages = getVoltageSnapshot(v);
    if (!have_voltages && !CanTestSkipFaultChecks)
        return;

    TempSnapshot t{};
    const bool have_temps = getTempSnapshot(t);

    const uint8_t faults = CanTestSkipFaultChecks ? 0u : v.faults;

    sendFrame(CanFrames::encodeVoltageExtremes(clampMv(v.max_mv), clampMv(v.min_mv), v.min_idx,
                                               v.max_idx, faults));

    sendFrame(CanFrames::encodeHighTemp(have_temps ? tempOrSentinel(t.max_c) : CanFrames::NO_TEMP_C,
                                        have_temps ? t.max_idx : 0));

    sendFrame(CanFrames::encodeAverages(have_temps ? tempOrSentinel(t.avg_c) : CanFrames::NO_TEMP_C,
                                        clampMv(v.avg_mv), NumCells));
}

}  // namespace bmsdaughter
