//
// Created by r3car on 11/7/2026.
//
// BMS daughterboard -> motherboard CAN protocol. Shared by both boards so the
// encoder (daughterboard) and decoder (motherboard) can't drift apart.
//
// Classic CAN, standard ID = DAUGHTER_BASE_ID + module index, DLC 8.
// data[0] = MessageType, multi-byte integers are little-endian, floats are IEEE-754 LE.
//
//   HIGH_TEMP        [1..4] float max temp C (-1000 = no valid sensor)  [5] sensor index
//   VOLTAGE_EXTREMES [1..2] high mV  [3..4] low mV  [5] low cell idx  [6] high cell idx  [7] fault bits
//   AVERAGES         [1..4] float avg temp C  [5..6] avg cell mV  [7] number of cells
//

#ifndef BLAZEFIRMWARE_BMS_CAN_FRAMES_H
#define BLAZEFIRMWARE_BMS_CAN_FRAMES_H

#include <cstdint>

#include <array>

namespace CanFrames
{

constexpr uint16_t BMS_CAN_ID = 0x07;
/** Daughterboard N transmits on DAUGHTER_BASE_ID + N. */
constexpr uint16_t DAUGHTER_BASE_ID = 0x100;
/** Temperature value meaning "no valid reading". */
constexpr float NO_TEMP_C = -1000.0f;

enum MessageType : uint8_t
{
    HIGH_TEMP = 0,
    VOLTAGE_EXTREMES = 1,
    AVERAGES = 2
};

struct Frame
{
    std::array<uint8_t, 8> data{};
    uint8_t dlc = 8;
};

Frame encodeHighTemp(float highTemp, uint8_t highIndex);
Frame encodeVoltageExtremes(uint16_t highV,
                            uint16_t lowV,
                            uint8_t lowIdx,
                            uint8_t highIdx,
                            uint8_t faults = 0);
Frame encodeAverages(float avgTemp, uint16_t avgVoltage, uint8_t numCells);

uint8_t getType(const uint8_t* data);
bool decodeHighTemp(const uint8_t* data, float& temp, uint8_t& idx);
bool decodeVoltageExtremes(const uint8_t* data,
                           uint16_t& highV,
                           uint16_t& lowV,
                           uint8_t& lowIdx,
                           uint8_t& highIdx,
                           uint8_t& faults);
bool decodeAverages(const uint8_t* data, float& avgTemp, uint16_t& avgVoltage, uint8_t& numCells);

}  // namespace CanFrames

#endif  //BLAZEFIRMWARE_BMS_CAN_FRAMES_H
