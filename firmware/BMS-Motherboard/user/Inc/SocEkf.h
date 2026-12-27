/* What this file does here is that this is the header file of the Extended Kalman Filter, or all
 * the function definitions and parameters. We basically want to keep track of three states which
 * would be the SOC from 0 to 1 or 0% to 100% and the voltages that are across the two RC circuits
 * in the cell model, which represent a combination of the slow voltage and fast voltage sag,
 * which we model as a state vector. And we have the Pk variable, a matrix which says how unsure
 * about the values it is, and the predict and correct functions that are run. There's no CAN
 * drivers here or current sensor integration over I2C here. */
#ifndef BLAZEFIRMWARE_SOCEKF_H
#define BLAZEFIRMWARE_SOCEKF_H

#include <cmath>

#include "SocParams.h"

#include <algorithm>
#include <array>

class SocEkf
{
   public:
    explicit SocEkf(const SocParams& params = SocParams{}) : params_(params) { reset(0.0f); }
    void reset(float soc);
    void resetFromVoltage(float current_A, float voltage_V);
    void predict(float current_A, float dt_s);
    void correct(float current_A, float voltage_V);
    float modelVoltage(float current_A) const;
    float soc() const { return soc_; }
    float socStdDev() const { return std::sqrt(Pk_[0][0]); }

   private:
    using Matrix = std::array<std::array<float, 3>, 3>;
    static float interp(const SocParams::Table& table, float soc);
    static Matrix multiply(const Matrix& a, const Matrix& b);
    static Matrix transpose(const Matrix& a);
    float ocvSlope() const;

    SocParams params_;
    float soc_ = 0.0f, v1_ = 0.0f, v2_ = 0.0f;
    Matrix Pk_{};
};

#endif
