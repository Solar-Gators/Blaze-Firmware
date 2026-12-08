/*
 * bts71040.cpp
 *
 * Implementation of the Bts71040 driver. See bts71040.hpp for the SPI
 * configuration, the pipelined-response protocol, and the checksum notes.
 *
 * Original author: Ahmed (last year's Central board). Carried into Blaze.
 */

#include "bts71040.hpp"

static inline void spin_nops(uint16_t n)
{
    for (uint16_t i = 0; i < n; ++i)
        __NOP();
}

Bts71040::Bts71040(SPI_HandleTypeDef* hspi, const Pins& pins) : hspi_(hspi), pins_(pins)
{
    // Start with CS de-asserted (idle high) so the bus is in a known state.
    HAL_GPIO_WritePin(pins_.ncs_port, pins_.ncs_pin, GPIO_PIN_SET);
}

void Bts71040::setCsDelays(uint16_t setup_nops, uint16_t hold_nops)
{
    cs_setup_nops_ = setup_nops;
    cs_hold_nops_ = hold_nops;
}

inline void Bts71040::csLow()
{
    HAL_GPIO_WritePin(pins_.ncs_port, pins_.ncs_pin, GPIO_PIN_RESET);
    spin_nops(cs_setup_nops_);
}

inline void Bts71040::csHigh()
{
    spin_nops(cs_hold_nops_);
    HAL_GPIO_WritePin(pins_.ncs_port, pins_.ncs_pin, GPIO_PIN_SET);
}

/* ---------------- GPIO INx helpers ---------------- */

void Bts71040::setChannel(uint8_t ch, bool on)
{
    // ch is 1-based (1..4) and maps to IN0..IN3.
    if (ch < 1 || ch > 4)
        return;
    HAL_GPIO_WritePin(
        pins_.in_port[ch - 1], pins_.in_pin[ch - 1], on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void Bts71040::writeInputsMask(uint8_t mask4)
{
    for (uint8_t i = 0; i < 4; ++i)
    {
        GPIO_PinState s = (mask4 & (1u << i)) ? GPIO_PIN_SET : GPIO_PIN_RESET;
        HAL_GPIO_WritePin(pins_.in_port[i], pins_.in_pin[i], s);
    }
}

uint8_t Bts71040::readInputsMask() const
{
    uint8_t m = 0;
    for (uint8_t i = 0; i < 4; ++i)
    {
        if (HAL_GPIO_ReadPin(pins_.in_port[i], pins_.in_pin[i]) == GPIO_PIN_SET)
            m |= (1u << i);
    }
    return m;
}

/* ---------------- SPI core ---------------- */

HAL_StatusTypeDef Bts71040::transfer8(uint8_t tx, uint8_t& rx)
{
    // One 8-bit frame: CS low, exchange a byte, CS high. The byte read back is
    // the response to the PREVIOUS command (pipelined protocol, see header).
    csLow();
    HAL_StatusTypeDef st = HAL_SPI_TransmitReceive(hspi_, &tx, &rx, 1, 2);
    csHigh();
    last_rx_ = rx;
    return st;
}

HAL_StatusTypeDef Bts71040::xfer8(uint8_t tx, uint8_t& rx)
{
    return transfer8(tx, rx);
}

/* ---------------- High-level commands ---------------- */

// OUT write: opcode 1000 dddd, lower nibble selects channels ON.
HAL_StatusTypeDef Bts71040::writeOUT(uint8_t out_mask4, uint8_t* prev_resp)
{
    uint8_t rx = 0;
    HAL_StatusTypeDef st = transfer8(static_cast<uint8_t>(WR_OUT | (out_mask4 & 0x0F)), rx);
    // The byte returned is the previous frame's response (pipeline).
    if (st == HAL_OK && prev_resp)
        *prev_resp = rx;
    return st;
}

// OUT read: send the read command, then a dummy byte to clock out the response.
HAL_StatusTypeDef Bts71040::readOUT(uint8_t& out_mask4)
{
    uint8_t rx = 0;
    // Step 1: issue read command (byte returned belongs to the prior frame).
    HAL_StatusTypeDef st = transfer8(RD_OUT, rx);
    if (st != HAL_OK)
        return st;
    // Step 2: dummy frame clocks out the RD_OUT response.
    st = transfer8(0x00, rx);
    if (st != HAL_OK)
        return st;
    // Response (datasheet Table 32): lower nibble carries OUT[3:0].
    out_mask4 = (rx & 0x0F);
    return HAL_OK;
}

HAL_StatusTypeDef Bts71040::readSTDDIAG(StdDiag& d)
{
    uint8_t r = 0;
    HAL_StatusTypeDef st = transfer8(RD_STDDIAG, r);  // prime
    if (st != HAL_OK)
        return st;
    st = transfer8(0x00, r);  // fetch
    if (st != HAL_OK)
        return st;

    // STDDIAG payload is the lower 6 bits: TER/CSV/LHI/SLP/SBM/VSMON.
    uint8_t payload = r & 0x3F;
    d.raw = payload;
    d.TER = (payload >> 5) & 0x1;
    d.CSV = (payload >> 4) & 0x1;
    d.LHI = (payload >> 3) & 0x1;
    d.SLP = (payload >> 2) & 0x1;
    d.SBM = (payload >> 1) & 0x1;
    d.VSMON = (payload >> 0) & 0x1;
    return HAL_OK;
}

HAL_StatusTypeDef Bts71040::readWRNDIAG(WrnDiag& d)
{
    uint8_t r = 0;
    HAL_StatusTypeDef st = transfer8(RD_WRNDIAG, r);
    if (st != HAL_OK)
        return st;
    st = transfer8(0x00, r);
    if (st != HAL_OK)
        return st;
    // WRNDIAG payload: one warning bit per channel in the lower nibble.
    uint8_t payload = r & 0x0F;
    d.raw = payload;
    for (int i = 0; i < 4; ++i)
        d.WRN[i] = (payload >> i) & 0x1;
    return HAL_OK;
}

HAL_StatusTypeDef Bts71040::readERRDIAG(ErrDiag& d)
{
    uint8_t r = 0;
    HAL_StatusTypeDef st = transfer8(RD_ERRDIAG, r);
    if (st != HAL_OK)
        return st;
    st = transfer8(0x00, r);
    if (st != HAL_OK)
        return st;
    // ERRDIAG payload: one error bit per channel in the lower nibble.
    uint8_t payload = r & 0x0F;
    d.raw = payload;
    for (int i = 0; i < 4; ++i)
        d.ERR[i] = (payload >> i) & 0x1;
    return HAL_OK;
}

HAL_StatusTypeDef Bts71040::readRCS(uint8_t& rcs3)
{
    uint8_t r = 0;
    HAL_StatusTypeDef st = transfer8(RD_RCS, r);
    if (st != HAL_OK)
        return st;
    st = transfer8(0x00, r);
    if (st != HAL_OK)
        return st;
    rcs3 = (r & 0x07);
    return HAL_OK;
}

/* ---- Config writes ---- */

HAL_StatusTypeDef Bts71040::writeDCR(uint8_t dcr_low4, uint8_t* prev_resp)
{
    uint8_t rx = 0;
    HAL_StatusTypeDef st = transfer8(static_cast<uint8_t>(WR_DCR | (dcr_low4 & 0x0F)), rx);
    if (st == HAL_OK && prev_resp)
        *prev_resp = rx;
    return st;
}

HAL_StatusTypeDef Bts71040::setSWR(bool swr, uint8_t* prev_resp)
{
    // DCR's low nibble holds SWR (bit 3) + MUX (bits 2:0). Read-modify-write so
    // we flip only SWR and keep the current MUX selection.
    uint8_t cur = 0;
    // Read DCR via the command + dummy sequence. Check both transfers: on a bus
    // error we must not write back a bank bit computed from a garbage read.
    HAL_StatusTypeDef st = transfer8(RD_DCR, cur);
    if (st != HAL_OK)
        return st;
    st = transfer8(0x00, cur);
    if (st != HAL_OK)
        return st;

    uint8_t low4 = cur & 0x0F;
    if (swr)
        low4 |= DCR_SWR_MASK;
    else
        low4 &= ~DCR_SWR_MASK;
    return writeDCR(low4, prev_resp);
}

HAL_StatusTypeDef Bts71040::writeHWCR(uint8_t hwcr_low4, uint8_t* prev_resp)
{
    uint8_t rx = 0;
    HAL_StatusTypeDef st = transfer8(static_cast<uint8_t>(WR_HWCR | (hwcr_low4 & 0x0F)), rx);
    if (st == HAL_OK && prev_resp)
        *prev_resp = rx;
    return st;
}

HAL_StatusTypeDef Bts71040::writePCS(uint8_t pcs_low4, bool setSWRBefore)
{
    if (setSWRBefore)
    {
        // PCS lives in the SWR = 1 register bank.
        HAL_StatusTypeDef st = setSWR(true, nullptr);
        if (st != HAL_OK)
            return st;
    }
    uint8_t rx = 0;
    return transfer8(static_cast<uint8_t>(WR_PCS | (pcs_low4 & 0x0F)), rx);
}

HAL_StatusTypeDef Bts71040::writeOCR(uint8_t ocr_low4, bool setSWRBefore)
{
    if (setSWRBefore)
    {
        // OCR lives in the SWR = 0 register bank.
        HAL_StatusTypeDef st = setSWR(false, nullptr);
        if (st != HAL_OK)
            return st;
    }
    uint8_t rx = 0;
    return transfer8(static_cast<uint8_t>(WR_OCR | (ocr_low4 & 0x0F)), rx);
}

HAL_StatusTypeDef Bts71040::writeKRC(uint8_t krc_low4, bool setSWRBefore)
{
    if (setSWRBefore)
    {
        // KRC lives in the SWR = 0 register bank.
        HAL_StatusTypeDef st = setSWR(false, nullptr);
        if (st != HAL_OK)
            return st;
    }
    uint8_t rx = 0;
    return transfer8(static_cast<uint8_t>(WR_KRC | (krc_low4 & 0x0F)), rx);
}

HAL_StatusTypeDef Bts71040::writeRCD(uint8_t rcd_low4, bool setSWRBefore)
{
    if (setSWRBefore)
    {
        // RCD lives in the SWR = 1 register bank.
        HAL_StatusTypeDef st = setSWR(true, nullptr);
        if (st != HAL_OK)
            return st;
    }
    uint8_t rx = 0;
    return transfer8(static_cast<uint8_t>(WR_RCD | (rcd_low4 & 0x0F)), rx);
}

HAL_StatusTypeDef Bts71040::writeICS(uint8_t csr_low4, bool setSWRBefore)
{
    if (setSWRBefore)
    {
        // ICS lives in the SWR = 1 register bank.
        HAL_StatusTypeDef st = setSWR(true, nullptr);
        if (st != HAL_OK)
            return st;
    }
    uint8_t rx = 0;
    return transfer8(static_cast<uint8_t>(WR_ICS | (csr_low4 & 0x0F)), rx);
}

/* ---------------- Checksum calculation helper ----------------
 * Column-parity checksum over the configuration registers, per the datasheet
 * checksum definition (Table 34/35). Rows = {OCR, RCD, KRC, SRC, HWCR/PCS};
 * columns = bit3..bit0; parity alternates even/odd/even/odd -> CSR[3:0].
 *
 * IMPORTANT: this must reproduce the datasheet's algorithm exactly. Validate on
 * hardware by reading STDDIAG.CSV after writeICS() (0 = pass).
 */
uint8_t Bts71040::computeChecksum4(uint8_t OCR,
                                   uint8_t RCD,
                                   uint8_t KRC,
                                   uint8_t SRC,
                                   bool COL,
                                   uint8_t PCC)
{
    auto parity_even = [](uint8_t col) -> uint8_t
    {
        // 1 if the number of set bits is odd, else 0 (even parity bit).
        uint8_t ones = __builtin_popcount(col & 0x1F);
        return (ones & 1u) ? 1u : 0u;
    };
    auto parity_odd = [&parity_even](uint8_t col) -> uint8_t { return parity_even(col) ? 0u : 1u; };
    // Build one column (bit index `bit`) by stacking the five rows into bits 0..4.
    auto make_col = [&](int bit) -> uint8_t
    {
        uint8_t c = 0;
        c |= ((OCR >> bit) & 1u) << 0;
        c |= ((RCD >> bit) & 1u) << 1;
        c |= ((KRC >> bit) & 1u) << 2;
        c |= ((SRC >> bit) & 1u) << 3;

        // HWCR/PCS row maps (0, COL, PCC1, PCC0) across columns bit3..bit0.
        uint8_t hwpcs_row = 0;
        switch (bit)
        {
            case 3:
                hwpcs_row = 0;
                break;
            case 2:
                hwpcs_row = COL ? 1 : 0;
                break;
            case 1:
                hwpcs_row = (PCC >> 1) & 1u;
                break;
            case 0:
                hwpcs_row = (PCC >> 0) & 1u;
                break;
            default:
                hwpcs_row = 0;
                break;
        }
        c |= (hwpcs_row & 1u) << 4;
        return c;
    };

    uint8_t CSR3 = parity_even(make_col(3));
    uint8_t CSR2 = parity_odd(make_col(2));
    uint8_t CSR1 = parity_even(make_col(1));
    uint8_t CSR0 = parity_odd(make_col(0));

    return static_cast<uint8_t>((CSR3 << 3) | (CSR2 << 2) | (CSR1 << 1) | (CSR0 << 0));
}