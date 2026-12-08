/*
 * bts71040.hpp
 *
 * Driver for the Infineon BTS71040-4ESA 4-channel high-side switch (SPOC+2),
 * used as the contactor driver on the Central BMS MotherBoard.
 *
 * Original author: Ahmed (last year's Central board). Carried into Blaze.
 *
 * ---------------------------------------------------------------------------
 * SPI configuration (must be set up externally, e.g. in CubeMX):
 *   - 8-bit frames, MSB first
 *   - CPOL = 0, CPHA = 1  (SPI mode 1): input (SI) is sampled on the FALLING
 *     edge of SCLK and output (SO) is shifted out on the RISING edge
 *     (datasheet sec. 10, "Serial Peripheral Interface")
 *   - SCLK <= 5 MHz (datasheet maximum)
 *
 * Pipelined protocol:
 *   The device returns the response to a command on the NEXT frame, not the
 *   current one. So every register READ is a two-step sequence: send the read
 *   command (ignore the byte returned), then clock a dummy byte to read back
 *   the response. The read helpers below do this for you.
 *
 * Checksum:
 *   After writing the configuration registers, write a 4-bit checksum to ICS,
 *   then read STDDIAG.CSV to confirm the device accepted the configuration
 *   (CSV = 0 pass, 1 fail). See computeChecksum4().
 * ---------------------------------------------------------------------------
 */

#ifndef INC_BTS71040_HPP_
#define INC_BTS71040_HPP_

#include <cstddef>
#include <cstdint>

#include "stm32g4xx_hal.h"

class Bts71040
{
   public:
    // Pin mapping for one device. ncs is the chip select (active low, idle
    // high); in[0..3] drive channels IN0..IN3 directly as GPIOs.
    struct Pins
    {
        GPIO_TypeDef* ncs_port;
        uint16_t ncs_pin;
        GPIO_TypeDef* in_port[4];
        uint16_t in_pin[4];
    };

    // Parsed diagnostics (subset of the datasheet's STDDIAG/WRNDIAG/ERRDIAG).
    struct StdDiag
    {
        bool TER;     // transmission error (SPI frame not a multiple of 8 bits)
        bool CSV;     // checksum verification failed
        bool LHI;     // limp-home input high
        bool SLP;     // sleep-mode monitor
        bool SBM;     // switch-bypass monitor (for the DCR.MUX-selected channel)
        bool VSMON;   // VS dropped below undervoltage / thermal protection
        uint8_t raw;  // full 6-bit payload (lower 6 bits of the STDDIAG frame)
    };

    struct WrnDiag
    {
        bool WRN[4];  // per-channel warning: overcurrent / overtemp / delta-T
        uint8_t raw;  // lower 4 bits of WRNDIAG
    };

    struct ErrDiag
    {
        bool ERR[4];  // per-channel latched-off error
        uint8_t raw;  // lower 4 bits of ERRDIAG
    };

    // SPI handle lifetime is owned externally; this class does not own it.
    Bts71040(SPI_HandleTypeDef* hspi, const Pins& pins);

    // Optional extra settling delay around CS, in NOPs. 0 by default.
    void setCsDelays(uint16_t setup_nops, uint16_t hold_nops);

    // --- Channel control via the INx GPIOs -------------------------------
    void setChannel(uint8_t ch, bool on);  // ch = 1..4 -> IN0..IN3
    void writeInputsMask(uint8_t mask4);    // bit0..bit3 -> IN0..IN3
    uint8_t readInputsMask() const;         // read back the GPIO output state

    // --- Raw 8-bit SPI transfer ------------------------------------------
    // Returns the byte clocked out during this frame (the response to the
    // PREVIOUS command, due to the pipeline) and stores it in last_rx_.
    HAL_StatusTypeDef xfer8(uint8_t tx, uint8_t& rx);
    // Clock a dummy byte to fetch the previous frame's response.
    HAL_StatusTypeDef fetchPrev(uint8_t& prev_rx) { return xfer8(0x00, prev_rx); }

    // --- High-level commands (handle the one-frame response delay) -------
    // OUT register: switch channels on/off over SPI (independent of the IN
    // pins when HWCR.COL selects AND/combinational mode).
    HAL_StatusTypeDef writeOUT(uint8_t out_mask4, uint8_t* prev_resp = nullptr);
    HAL_StatusTypeDef readOUT(uint8_t& out_mask4);  // two-frame read, done internally

    // Diagnostics: each does the command + dummy sequence and parses the bits.
    HAL_StatusTypeDef readSTDDIAG(StdDiag& d);
    HAL_StatusTypeDef readWRNDIAG(WrnDiag& d);
    HAL_StatusTypeDef readERRDIAG(ErrDiag& d);

    // Restart Counter Status (RCS) of the DCR.MUX-selected channel (0..7).
    HAL_StatusTypeDef readRCS(uint8_t& rcs3);

    // DCR: sets the current-sense MUX and the SWR (register-bank) bit; 4-bit.
    HAL_StatusTypeDef writeDCR(uint8_t dcr_low4, uint8_t* prev_resp = nullptr);

    // HWCR: CLC (clear counters/latches), RST, SLP (read-only), COL.
    HAL_StatusTypeDef writeHWCR(uint8_t hwcr_low4, uint8_t* prev_resp = nullptr);

    // PCS: per MUX-selected channel - slew rate, clear, parallel config.
    HAL_StatusTypeDef writePCS(uint8_t pcs_low4, bool setSWRBefore = true);

    // OCR/KRC/RCD writes. setSWRBefore selects the correct register bank
    // (DCR.SWR) per the datasheet register-access table.
    HAL_StatusTypeDef writeOCR(uint8_t ocr_low4, bool setSWRBefore = false);
    HAL_StatusTypeDef writeKRC(uint8_t krc_low4, bool setSWRBefore = false);
    HAL_StatusTypeDef writeRCD(uint8_t rcd_low4, bool setSWRBefore = true);

    // ICS checksum input (4-bit). Call after configuring registers, then read
    // STDDIAG.CSV to confirm the configuration was accepted.
    HAL_StatusTypeDef writeICS(uint8_t csr_low4, bool setSWRBefore = true);

    // Compute the 4-bit configuration checksum from the fields you programmed.
    // NOTE: this must match the datasheet's parity definition exactly; always
    // validate the result at runtime via STDDIAG.CSV after writeICS().
    static uint8_t computeChecksum4(uint8_t OCR,
                                    uint8_t RCD,
                                    uint8_t KRC,
                                    uint8_t SRC,
                                    bool COL,
                                    uint8_t PCC);

   private:
    SPI_HandleTypeDef* hspi_;
    Pins pins_{};
    uint16_t cs_setup_nops_ = 0;
    uint16_t cs_hold_nops_ = 0;
    uint8_t last_rx_ = 0x00;  // last byte clocked in (for debugging/inspection)

    // --- Wire-protocol constants (8-bit command opcodes) -----------------
    // Read commands (0 x x x A A A A)
    static constexpr uint8_t RD_OUT = 0x00;
    static constexpr uint8_t RD_RCS = 0x08;
    static constexpr uint8_t RD_SRC = 0x09;
    static constexpr uint8_t RD_OCR = 0x04;
    static constexpr uint8_t RD_RCD = 0x0C;
    static constexpr uint8_t RD_KRC = 0x05;
    static constexpr uint8_t RD_PCS = 0x0D;
    static constexpr uint8_t RD_HWCR = 0x06;
    static constexpr uint8_t RD_ICS = 0x0E;
    static constexpr uint8_t RD_DCR = 0x07;
    static constexpr uint8_t RD_WRNDIAG = 0x01;
    static constexpr uint8_t RD_STDDIAG = 0x02;
    static constexpr uint8_t RD_ERRDIAG = 0x03;

    // Write commands (upper bits select the register; lower nibble is data)
    static constexpr uint8_t WR_OUT = 0x80;   // 1000 dddd
    static constexpr uint8_t WR_OCR = 0xC0;   // 1100 dddd (SWR = 0)
    static constexpr uint8_t WR_RCD = 0xC0;   // 1100 dddd (SWR = 1)
    static constexpr uint8_t WR_KRC = 0xD0;   // 1101 dddd (SWR = 0)
    static constexpr uint8_t WR_PCS = 0xD0;   // 1101 dddd (SWR = 1)
    static constexpr uint8_t WR_HWCR = 0xE0;  // 1110 dddd (SWR = 0)
    static constexpr uint8_t WR_ICS = 0xE0;   // 1110 dddd (SWR = 1)
    static constexpr uint8_t WR_DCR = 0xF0;   // 1111 dddd

    // DCR bit fields
    static constexpr uint8_t DCR_SWR_MASK = 0x08;  // bit 3: register-bank select
    static constexpr uint8_t DCR_MUX_MASK = 0x07;  // bits 2:0: current-sense MUX

    // CS control
    inline void csLow();
    inline void csHigh();

    // One 8-bit TX/RX transaction with CS handling.
    HAL_StatusTypeDef transfer8(uint8_t tx, uint8_t& rx);

    // Set/clear DCR.SWR without disturbing DCR.MUX (read-modify-write).
    HAL_StatusTypeDef setSWR(bool swr, uint8_t* prev_resp = nullptr);
};

#endif /* INC_BTS71040_HPP_ */