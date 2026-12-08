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
    return HAL_CAN_Start(&hcan1) == HAL_OK;
}

CanTxStats getCanTxStats()
{
    return tx_stats;
}

// Sends VOLTAGE_EXTREMES, HIGH_TEMP and AVERAGES. Nothing is sent until the
// voltage snapshot has been valid at least once, so the motherboard never sees
// this module as online without real cell data.
void sendStatusMessage()
{
    VoltageSnapshot v{};
    if (!getVoltageSnapshot(v))
        return;

    TempSnapshot t{};
    const bool have_temps = getTempSnapshot(t);

    sendFrame(CanFrames::encodeVoltageExtremes(clampMv(v.max_mv), clampMv(v.min_mv), v.min_idx,
                                               v.max_idx, v.faults));

    sendFrame(CanFrames::encodeHighTemp(have_temps ? tempOrSentinel(t.max_c) : CanFrames::NO_TEMP_C,
                                        have_temps ? t.max_idx : 0));

    sendFrame(CanFrames::encodeAverages(have_temps ? tempOrSentinel(t.avg_c) : CanFrames::NO_TEMP_C,
                                        clampMv(v.avg_mv), NumCells));
}

}  // namespace bmsdaughter
