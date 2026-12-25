/* This is the cpp file of my Extended Kalman Filter, so what this does is it updates the RC
 * voltages based on data and runs the uncertainty feedback loop. Since current drifts over time,
 * the intuitive idea is that it increases the current uncertainty, making it trust the OCV curve,
 * and that slowly makes it drift back to the actual values. So it does a bunch of probabilistic
 * math which is explained in the algo below, and calculates the ideal weights so that we
 * statistically minimize the amount of uncertainty. Basically we calculate the uncertainty,
 * multiply the voltage error (measured minus what the model expects) by the Kalman gain, and add
 * that to each value in the state vector, which gives the new state, and we keep running this in
 * a loop. The Kalman gain is high when it's uncertain and low when it's not, so it converges to
 * certainty. And basically we want the start to be relatively accurate, so we have a
 * resetFromVoltage function which in essence reads the voltage and uses that to look at the OCV
 * curve so we have a relatively accurate starting SOC. The functions at the bottom are algos that
 * do our matrix multiplication and lookup and all. */
#include "SocEkf.h"

void SocEkf::reset(float soc)
{
    soc_ = soc;
    v1_ = v2_ = 0.0f;
    Pk_ = {{{params_.p0_soc, 0, 0}, {0, params_.p0_v1, 0}, {0, 0, params_.p0_v2}}};
}

void SocEkf::resetFromVoltage(float current_A, float voltage_V)
{
    reset(0.0f);
    while (soc_ < 1.0f && modelVoltage(current_A) < voltage_V)
        soc_ += 0.005f;
}

void SocEkf::predict(float current_A, float dt_s)
{
    const float R1 = interp(params_.r1_ohm, soc_), C1 = interp(params_.c1_F, soc_);
    const float R2 = interp(params_.r2_ohm, soc_), C2 = interp(params_.c2_F, soc_);
    const float a1 = std::exp(-dt_s / (R1 * C1)), a2 = std::exp(-dt_s / (R2 * C2));
    const float capacity_As = params_.cell_capacity_Ah * 3600.0f;
    const float eta = current_A < 0.0f ? params_.charge_efficiency : 1.0f;
    soc_ = std::clamp(soc_ - eta * current_A * dt_s / capacity_As, 0.0f, 1.0f);
    v1_ = a1 * v1_ + R1 * (1.0f - a1) * current_A;
    v2_ = a2 * v2_ + R2 * (1.0f - a2) * current_A;
    const Matrix A = {{{1, 0, 0}, {0, a1, 0}, {0, 0, a2}}};
    const float steps = dt_s / params_.q_period_s;
    Pk_ = multiply(multiply(A, Pk_), transpose(A));
    Pk_[0][0] += params_.q_soc * steps;
    Pk_[1][1] += params_.q_v1 * steps;
    Pk_[2][2] += params_.q_v2 * steps;
}

void SocEkf::correct(float current_A, float voltage_V)
{
    const float R = params_.meas_var_V2;
    const float H[3] = {ocvSlope(), -1.0f, -1.0f};
    float PkH[3];
    for (int i = 0; i < 3; i++)
        PkH[i] = Pk_[i][0] * H[0] + Pk_[i][1] * H[1] + Pk_[i][2] * H[2];
    const float S = H[0] * PkH[0] + H[1] * PkH[1] + H[2] * PkH[2] + R;
    const float K[3] = {PkH[0] / S, PkH[1] / S, PkH[2] / S};
    const float error_V = voltage_V - modelVoltage(current_A);
    soc_ = std::clamp(soc_ + K[0] * error_V, 0.0f, 1.0f);
    v1_ += K[1] * error_V;
    v2_ += K[2] * error_V;
    Matrix IKH;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            IKH[i][j] = (i == j ? 1.0f : 0.0f) - K[i] * H[j];
    const Matrix P = multiply(multiply(IKH, Pk_), transpose(IKH));
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            Pk_[i][j] = 0.5f * (P[i][j] + P[j][i]) + K[i] * R * K[j];
}

float SocEkf::modelVoltage(float current_A) const
{
    const float ocv = interp(params_.ocv_V, soc_), R0 = interp(params_.r0_ohm, soc_);
    return ocv - v1_ - v2_ - R0 * current_A;
}

float SocEkf::ocvSlope() const
{
    return (interp(params_.ocv_V, soc_ + 0.01f) - interp(params_.ocv_V, soc_ - 0.01f)) / 0.02f;
}

float SocEkf::interp(const SocParams::Table& table, float soc)
{
    const int last = SocParams::TABLE_POINTS - 1;
    const float position = soc * last;
    const int i = std::min(static_cast<int>(position), last - 1);
    return table[i] + (position - i) * (table[i + 1] - table[i]);
}

SocEkf::Matrix SocEkf::multiply(const Matrix& a, const Matrix& b)
{
    Matrix c;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            c[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
    return c;
}

SocEkf::Matrix SocEkf::transpose(const Matrix& a)
{
    return {
        {{a[0][0], a[1][0], a[2][0]}, {a[0][1], a[1][1], a[2][1]}, {a[0][2], a[1][2], a[2][2]}}};
}
