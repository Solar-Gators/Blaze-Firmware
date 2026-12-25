//
// Created by lucas on 11/23/2026.
//

#ifndef BLAZEFIRMWARE_DAUGHTERBOARDMANAGER_H
#define BLAZEFIRMWARE_DAUGHTERBOARDMANAGER_H

#include <cstddef>
#include <cstdint>

#include "CanBus.h"
#include "daughterboard_summary.h"
#include "motherboard_config.h"

#include <array>

struct ModuleData
{
    float highTemp = -1000.0f;
    float avgTemp = 0.0f;
    uint8_t highTempID = 0;

    uint16_t highVoltage = 0;
    uint16_t lowVoltage = 0;
    uint8_t lowVoltageID = 0;
    uint8_t highVoltageID = 0;

    float avgVoltage = 0.0f;

    uint8_t num_cells = 0;
    uint8_t faults = 0;

    uint32_t last_ms = 0;
    bool online = false;

    void clear();
};

struct IdMapElement
{
    uint16_t can_id = 0;
    uint8_t index = 0;
    bool used = false;
};

class DaughterboardManager
{
   public:
    DaughterboardManager();

    bool registerDaughter(uint16_t can_id, uint8_t index);
    void handleMessage(const CanBus::Frame& msg, uint32_t now_ms);

    void processModules();
    void online(uint32_t now_ms);
    bool isOnline(uint8_t index);

    ModuleData& module(uint8_t id);

    /** Filled at end of processModules() for BmsManager (legacy FleetSummaryData shape). */
    const DaughterboardSummaryData& summary() const { return summary_cache_; }
    const ModuleSummaryData& moduleSnapshot(uint8_t idx) const { return module_snapshots_[idx]; }
    bool has_data(uint32_t now_ms) const { return summary_cache_.is_online(now_ms); }

   private:
    void refreshSummaryCache(uint32_t now_ms);
    /** Map RX frame to modules_[] index using registerDaughter(); -1 if unknown. Classic CAN only. */
    int daughterSlotForCanId_(const CanBus::Frame& msg) const;

    std::array<ModuleData, MotherboardConfig::MAX_MODULES> modules_{};
    std::array<IdMapElement, MotherboardConfig::MAX_MODULES> idmap_{};

    DaughterboardSummaryData summary_cache_{};
    std::array<ModuleSummaryData, MotherboardConfig::MAX_MODULES> module_snapshots_{};
};

#endif  //BLAZEFIRMWARE_DAUGHTERBOARDMANAGER_H
