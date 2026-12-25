/* This is the cpp file that takes the measurements from the car and turns them into what our
 * Extended Kalman Filter needs. Our filter only models a single cell, so we basically divide the
 * pack current by the number of cells in parallel to get the current in one cell, and for the
 * voltage we take the average cell voltage from all the daughterboards that are online. If a
 * daughterboard is offline or sends 0 mV we just skip it, since that would drag the average down
 * and make the battery look empty. Every time we get a new current reading we run predict, which
 * uses the last current and the actual time that passed, so if we miss a reading we still count
 * the charge that was used. Then we only run correct when a new CAN message came in from the
 * daughterboards, because if we keep using the same voltage over and over, the filter thinks it
 * is getting new information and becomes way too certain. The first good voltage we get is also
 * what sets our starting SOC. There's no CAN or I2C code here, it just uses the values that the
 * drivers already read. */
#include "StateOfCharge.h"

#include "motherboard_config.h"

void StateOfCharge::update(uint32_t now_ms, float pack_amps, const DaughterboardManager& boards)
{
    const float cell_current_A = pack_amps / MotherboardConfig::CELLS_IN_PARALLEL;
    const float cell_voltage_V = readCellVoltage(boards);
    const uint32_t voltage_ms = boards.summary().last_update_ms;
    if (started_)
        ekf_.predict(last_current_A_, (now_ms - last_update_ms_) / 1000.0f);
    if (cell_voltage_V > 0.0f && voltage_ms != last_voltage_ms_)
    {
        if (!started_)
            ekf_.resetFromVoltage(cell_current_A, cell_voltage_V);
        started_ = true;
        ekf_.correct(cell_current_A, cell_voltage_V);
    }
    last_current_A_ = cell_current_A;
    last_update_ms_ = now_ms;
    last_voltage_ms_ = voltage_ms;
}

float StateOfCharge::readCellVoltage(const DaughterboardManager& boards)
{
    float total_mV = 0.0f;
    int cells = 0;
    for (uint8_t i = 0; i < MotherboardConfig::MAX_MODULES; i++)
    {
        const ModuleSummaryData& m = boards.moduleSnapshot(i);
        if (m.valid && m.avg_cell_mV > 0)
        {
            total_mV += m.avg_cell_mV * m.num_cells;
            cells += m.num_cells;
        }
    }
    return cells > 0 ? total_mV / cells / 1000.0f : 0.0f;
}
