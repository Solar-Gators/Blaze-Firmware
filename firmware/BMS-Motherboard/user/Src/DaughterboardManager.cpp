#include "DaughterboardManager.h"

#include <cmath>

#include "cmsis_os.h"

#include "BmsCanFrames.h"

#include <algorithm>

void ModuleData::clear()
{
    highTemp = -1000.0f;
    avgTemp = 0.0f;
    highTempID = 0;

    highVoltage = 0;
    lowVoltage = 0;
    lowVoltageID = 0;
    highVoltageID = 0;
    avgVoltage = 0.0f;

    num_cells = 0;
    faults = 0;
    last_ms = 0;
    online = false;
}

DaughterboardManager::DaughterboardManager()
{
    for (auto& m : modules_)
    {
        m.clear();
    }
    for (auto& e : idmap_)
    {
        e = {};
    }
}

void DaughterboardManager::online(uint32_t now_ms)
{
    for (auto& m : modules_)
    {
        if (now_ms - m.last_ms > MotherboardConfig::DAUGHTER_STALE_TIMEOUT_MS)
        {
            m.online = false;
        }
    }
}

bool DaughterboardManager::isOnline(uint8_t index)
{
    return modules_[index].online;
}

bool DaughterboardManager::registerDaughter(uint16_t can_id, uint8_t index)
{
    for (auto& e : idmap_)
    {
        if (!e.used)
        {
            e.used = true;
            e.can_id = can_id;
            e.index = index;
            return true;
        }
    }
    return false;
}

ModuleData& DaughterboardManager::module(uint8_t id)
{
    return modules_[id];
}

int DaughterboardManager::daughterSlotForCanId_(const CanBus::Frame& msg) const
{
    if (msg.extended)
    {
        return -1;
    }
    const uint16_t sid = static_cast<uint16_t>(msg.id & 0x7FFu);

    bool any_registered = false;
    for (const auto& e : idmap_)
    {
        if (!e.used)
        {
            continue;
        }
        any_registered = true;
        if (e.can_id == sid && e.index < MotherboardConfig::MAX_MODULES)
        {
            return static_cast<int>(e.index);
        }
    }

    // Assumes convention CAN ID is 0x100 + module index
    if (!any_registered)
    {
        const int legacy = static_cast<int>(sid) - 0x100;
        if (legacy >= 0 && legacy < static_cast<int>(MotherboardConfig::MAX_MODULES))
        {
            return legacy;
        }
    }
    return -1;
}

void DaughterboardManager::handleMessage(const CanBus::Frame& msg, uint32_t now_ms)
{
    if (msg.rtr || msg.len == 0)
    {
        return;
    }

    const int slot = daughterSlotForCanId_(msg);
    if (slot < 0 || slot >= static_cast<int>(MotherboardConfig::MAX_MODULES))
    {
        return;
    }

    ModuleData& M = modules_[static_cast<size_t>(slot)];
    const uint8_t* data = msg.data.data();

    bool decoded = false;
    switch (CanFrames::getType(data))
    {
        case CanFrames::AVERAGES:
        {
            float avg_temp = 0.0f;
            uint16_t avg_voltage = 0;
            uint8_t num_cells = 0;
            if (CanFrames::decodeAverages(data, avg_temp, avg_voltage, num_cells))
            {
                M.avgTemp = avg_temp;
                M.avgVoltage = static_cast<float>(avg_voltage);
                M.num_cells = num_cells;
                decoded = true;
            }
            break;
        }
        case CanFrames::VOLTAGE_EXTREMES:
        {
            uint16_t high_voltage = 0;
            uint16_t low_voltage = 0;
            uint8_t high_index = 0;
            uint8_t low_index = 0;
            uint8_t faults = 0;
            if (CanFrames::decodeVoltageExtremes(
                    data, high_voltage, low_voltage, low_index, high_index, faults))
            {
                M.highVoltage = high_voltage;
                M.lowVoltage = low_voltage;
                M.lowVoltageID = low_index;
                M.highVoltageID = high_index;
                M.faults = faults;
                decoded = true;
            }
            break;
        }
        case CanFrames::HIGH_TEMP:
        {
            float high_temp = 0.0f;
            uint8_t high_index = 0;
            if (CanFrames::decodeHighTemp(data, high_temp, high_index))
            {
                M.highTemp = high_temp;
                M.highTempID = high_index;
                decoded = true;
            }
            break;
        }
        case 3:
        {
            break;
        }
        default:
            break;
    }

    if (decoded)
    {
        M.last_ms = now_ms;
        M.online = true;
    }
}

void DaughterboardManager::processModules()
{
    const uint32_t now_ms = osKernelGetTickCount();
    online(now_ms);

    bool any_online = false;
    for (const auto& m : modules_)
    {
        if (m.online)
        {
            any_online = true;
            break;
        }
    }

    if (!any_online)
    {
        summary_cache_.clear();
        for (auto& s : module_snapshots_)
        {
            s = ModuleSummaryData{};
        }
        return;
    }

    summary_cache_.highest_cell_mV = 0;
    summary_cache_.lowest_cell_mV = 0xFFFF;
    summary_cache_.highest_temp_C = -1000.0f;
    summary_cache_.highest_cell_idx = 0xFF;
    summary_cache_.lowest_cell_idx = 0xFF;
    summary_cache_.highest_temp_idx = 0xFF;

    uint8_t cell_offset = 0;

    uint32_t total_mV = 0;

    for (size_t i = 0; i < modules_.size(); i++)
    {
        auto& m = modules_[i];

        if (!m.online)
        {
            cell_offset += m.num_cells;
            continue;
        }

        total_mV += static_cast<uint32_t>(m.avgVoltage * static_cast<float>(m.num_cells));

        if (m.highVoltage > summary_cache_.highest_cell_mV)
        {
            summary_cache_.highest_cell_mV = m.highVoltage;
            summary_cache_.highest_cell_idx = static_cast<uint8_t>(cell_offset + m.highVoltageID);
        }

        if (m.lowVoltage < summary_cache_.lowest_cell_mV)
        {
            summary_cache_.lowest_cell_mV = m.lowVoltage;
            summary_cache_.lowest_cell_idx = static_cast<uint8_t>(cell_offset + m.lowVoltageID);
        }

        if (m.highTemp > summary_cache_.highest_temp_C)
        {
            summary_cache_.highest_temp_C = m.highTemp;
            summary_cache_.highest_temp_idx = static_cast<uint8_t>(cell_offset + m.highTempID);
        }

        cell_offset += m.num_cells;
    }

    summary_cache_.total_voltage_cV =
        static_cast<uint16_t>(std::min<uint32_t>(total_mV / 10u, 0xFFFFu));

    refreshSummaryCache(now_ms);
}

void DaughterboardManager::refreshSummaryCache(uint32_t now_ms)
{
    /* Data freshness = latest daughter RX among modules still marked online (not aggregation time). */
    uint32_t newest_rx_ms = 0;
    for (const auto& m : modules_)
    {
        if (m.online && m.last_ms > newest_rx_ms)
        {
            newest_rx_ms = m.last_ms;
        }
    }
    summary_cache_.last_update_ms = newest_rx_ms;

    for (size_t i = 0; i < modules_.size(); ++i)
    {
        const auto& src = modules_[i];
        ModuleSummaryData& dst = module_snapshots_[i];
        dst.valid = src.online;
        dst.module_idx = static_cast<uint8_t>(i);
        dst.high_temp_C = src.highTemp;
        dst.high_temp_cell = src.highTempID;
        dst.high_mV = src.highVoltage;
        dst.low_mV = src.lowVoltage;
        dst.low_idx = src.lowVoltageID;
        dst.high_idx = src.highVoltageID;
        dst.avg_temp_C = src.avgTemp;
        dst.avg_cell_mV = static_cast<uint16_t>(std::max(0.0f, std::min(src.avgVoltage, 65535.0f)));
        dst.num_cells = src.num_cells;
        dst.age_ms = src.online ? (now_ms - src.last_ms) : 0;
        dst.last_update_ms = src.last_ms;
    }
}