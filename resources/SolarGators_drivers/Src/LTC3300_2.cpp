//
// Created by ahmed on 12/1/2026.
//
//
// LTC3300-2 active balancer driver
//

#include "LTC3300_2.hpp"

#if LTC3300_2_AVAILABLE

namespace
{

// one shared CRC table for every device, built on the first Init()
uint8_t crc_lut[256];
bool crc_lut_ready = false;

// returns 1 if the byte has an odd number of 1s (so setting the parity bit makes it even)
bool checkParity(uint8_t byte)
{
    byte ^= byte >> 4;
    byte ^= byte >> 2;
    byte ^= byte >> 1;
    return (byte & 1) != 0;
}

void genCRC4LUT(uint8_t lut[256], uint8_t polynomial)
{
    const uint8_t top_bit = 1u << 7;
    const auto trunc_poly = static_cast<uint8_t>(polynomial << 4);

    for (int dividend = 0; dividend < 256; ++dividend)
    {
        auto remainder = static_cast<uint8_t>(dividend);

        for (uint8_t i = 8; i > 0; --i)
        {
            if (remainder & top_bit)
                remainder = static_cast<uint8_t>((remainder << 1) ^ trunc_poly);
            else
                remainder = static_cast<uint8_t>(remainder << 1);
        }

        // keep the remainder in the lower nibble
        lut[dividend] = (remainder >> 4) & 0x0F;
    }
}

uint8_t calcCRC4Remainder(const uint8_t message[], uint8_t msg_size, const uint8_t lut[256])
{
    uint8_t remainder = 0;

    for (uint8_t i = 0; i < msg_size; ++i)
    {
        const auto data = static_cast<uint8_t>(message[i] ^ (remainder << 4));
        remainder = lut[data];
    }

    return remainder & 0x0F;
}

// builds the 12 bit balance command + inverted 4 bit CRC into cmd[0..1]
bool generateBalCmd(uint8_t cmd[2],
                    uint8_t charge_mask,
                    uint8_t discharge_sync_mask,
                    uint8_t discharge_non_mask)
{
    const uint8_t charge_code = 0b11;
    const uint8_t discharge_sync_code = 0b10;
    const uint8_t discharge_non_code = 0b01;

    cmd[0] = 0;
    cmd[1] = 0;

    // only 6 cells per device
    if ((charge_mask | discharge_sync_mask | discharge_non_mask) & 0xC0)
        return false;

    // a cell can't be in more than one mask
    if ((charge_mask & discharge_sync_mask) | (charge_mask & discharge_non_mask) |
        (discharge_sync_mask & discharge_non_mask))
        return false;

    const uint8_t masks[3] = {charge_mask, discharge_sync_mask, discharge_non_mask};
    const uint8_t codes[3] = {charge_code, discharge_sync_code, discharge_non_code};

    uint16_t long_cmd = 0;
    for (uint8_t op = 0; op < 3; ++op)
    {
        for (uint8_t i = 0; i < 6; ++i)
        {
            if (masks[op] & (1u << (5 - i)))
                long_cmd |= static_cast<uint16_t>(codes[op] << (i * 2));
        }
    }

    // CRC is calculated on the 12 bit message
    cmd[0] = static_cast<uint8_t>(long_cmd >> 8);
    cmd[1] = static_cast<uint8_t>(long_cmd & 0xFF);

    const auto crc = static_cast<uint8_t>(~calcCRC4Remainder(cmd, 2, crc_lut));

    // shift the 12 bit message up and put the 4 CRC bits at the bottom
    cmd[0] = static_cast<uint8_t>((cmd[0] << 4) | (cmd[1] >> 4));
    cmd[1] = static_cast<uint8_t>((cmd[1] << 4) | (crc & 0x0F));

    return true;
}

}  // namespace

LTC3300_2::LTC3300_2() = default;

void LTC3300_2::Init(SPI_HandleTypeDef *hspi,
                     GPIO_TypeDef *cs_port,
                     uint16_t cs_pin,
                     uint8_t address)
{
    hspi_ = hspi;
    cs_port_ = cs_port;
    cs_pin_ = cs_pin;
    address_ = address & 0x1F;

    if (!crc_lut_ready)
    {
        genCRC4LUT(crc_lut, LTC3300_CRC4_POLY);
        crc_lut_ready = true;
    }

    HAL_GPIO_WritePin(cs_port_, cs_pin_, GPIO_PIN_SET);  // CS is active low
}

HAL_StatusTypeDef LTC3300_2::Transfer(bool read)
{
    HAL_GPIO_WritePin(cs_port_, cs_pin_, GPIO_PIN_RESET);

    HAL_StatusTypeDef status;
    if (read)
        status = HAL_SPI_TransmitReceive(hspi_, tx_buff_, rx_buff_, 3, SpiTimeoutMs);
    else
        status = HAL_SPI_Transmit(hspi_, tx_buff_, 3, SpiTimeoutMs);

    // always release CS, even if the transfer failed
    HAL_GPIO_WritePin(cs_port_, cs_pin_, GPIO_PIN_SET);
    return status;
}

HAL_StatusTypeDef LTC3300_2::WriteBalCommand(uint8_t charge_mask,
                                             uint8_t discharge_sync_mask,
                                             uint8_t discharge_non_mask)
{
    uint8_t cmd[2];
    if (!generateBalCmd(cmd, charge_mask, discharge_sync_mask, discharge_non_mask))
        return HAL_ERROR;

    tx_buff_[0] = static_cast<uint8_t>((address_ << 3) | LTC3300_CMD_WRITE);
    tx_buff_[0] |= checkParity(tx_buff_[0]);
    tx_buff_[1] = cmd[0];
    tx_buff_[2] = cmd[1];

    const HAL_StatusTypeDef status = Transfer(false);
    if (status == HAL_OK)
    {
        last_cmd_[0] = cmd[0];
        last_cmd_[1] = cmd[1];
    }
    return status;
}

HAL_StatusTypeDef LTC3300_2::ReadbackBalCommand(uint8_t data[2])
{
    // filler bytes clock the data back out
    tx_buff_[0] = static_cast<uint8_t>((address_ << 3) | LTC3300_CMD_READBACK);
    tx_buff_[0] |= checkParity(tx_buff_[0]);
    tx_buff_[1] = 0x01;
    tx_buff_[2] = 0x01;

    const HAL_StatusTypeDef status = Transfer(true);
    if (status != HAL_OK)
        return status;

    data[0] = rx_buff_[1];
    data[1] = rx_buff_[2];
    return HAL_OK;
}

HAL_StatusTypeDef LTC3300_2::ReadBalanceStatus(uint8_t data[2])
{
    tx_buff_[0] = static_cast<uint8_t>((address_ << 3) | LTC3300_CMD_READ_STATUS);
    tx_buff_[0] |= checkParity(tx_buff_[0]);
    tx_buff_[1] = 0x02;
    tx_buff_[2] = 0x02;

    const HAL_StatusTypeDef status = Transfer(true);
    if (status != HAL_OK)
        return status;

    data[0] = rx_buff_[1];
    data[1] = rx_buff_[2];
    return HAL_OK;
}

bool LTC3300_2::VerifyBalCommand()
{
    uint8_t data[2];
    if (ReadbackBalCommand(data) != HAL_OK)
        return false;

    return data[0] == last_cmd_[0] && data[1] == last_cmd_[1];
}

HAL_StatusTypeDef LTC3300_2::ExecuteBalanceCommand()
{
    tx_buff_[0] = static_cast<uint8_t>((address_ << 3) | LTC3300_CMD_EXECUTE);
    tx_buff_[0] |= checkParity(tx_buff_[0]);
    tx_buff_[1] = 0x03;
    tx_buff_[2] = 0x03;

    return Transfer(false);
}

HAL_StatusTypeDef LTC3300_2::HaltBalanceCommand()
{
    // execute command with odd parity pauses balancing
    tx_buff_[0] = static_cast<uint8_t>((address_ << 3) | LTC3300_CMD_EXECUTE);
    tx_buff_[0] |= !checkParity(tx_buff_[0]);
    tx_buff_[1] = 0x04;
    tx_buff_[2] = 0x04;

    return Transfer(false);
}

uint8_t LTC3300_2::GetAddress() const
{
    return address_;
}

#endif