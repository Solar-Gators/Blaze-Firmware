/* In essence, what this file does is provide all the characterization information that our SOC
 * needs, and it is based upon a single cell that WE have to characterize on the battery pack or
 * with a battery characterizer. The first major thing here would be the cell capacity, how
 * efficiently it charges, and the values in our Extended Kalman Filter that we end up tuning in
 * MATLAB. We also have the OCV table which shows our open circuit voltage relative to our SOC,
 * again which we have to characterize. We also have a table of the resistor and capacitor values
 * which we again get by characterizing, and the reason we use a table is that due to chemistry
 * reasons the battery's properties change, requiring different resistor and capacitor values. For
 * now, I used the Molicel P50B as the cell we are modelling since that is what is used on the
 * battery, however these are theoretical values, not the actual values. */
#ifndef BLAZEFIRMWARE_SOCPARAMS_H
#define BLAZEFIRMWARE_SOCPARAMS_H

#include <array>

struct SocParams
{
    static constexpr int TABLE_POINTS = 21;
    using Table = std::array<float, TABLE_POINTS>;
    float cell_capacity_Ah = 5.0f;
    float charge_efficiency = 0.99f;
    float meas_var_V2 = 1.0e-4f;
    float q_soc = 1.0e-9f;
    float q_v1 = 1.0e-7f;
    float q_v2 = 1.0e-7f;
    float q_period_s = 0.1f;
    float p0_soc = 0.09f;
    float p0_v1 = 1.0e-4f;
    float p0_v2 = 1.0e-4f;
    Table ocv_V{{2.6882f, 2.8309f, 2.9736f, 3.1071f, 3.2162f, 3.3120f, 3.4024f,
                 3.4755f, 3.5427f, 3.5984f, 3.6714f, 3.7413f, 3.7929f, 3.8340f,
                 3.8726f, 3.9373f, 3.9992f, 4.0497f, 4.0740f, 4.0980f, 4.1858f}};
    Table r0_ohm{{0.03840f, 0.03782f, 0.02450f, 0.01518f, 0.01120f, 0.00991f, 0.00971f,
                  0.00995f, 0.01016f, 0.01062f, 0.01107f, 0.01152f, 0.01178f, 0.01129f,
                  0.01092f, 0.01152f, 0.01178f, 0.01150f, 0.01096f, 0.01108f, 0.01102f}};
    Table r1_ohm{{0.00713f, 0.00702f, 0.00455f, 0.00282f, 0.00208f, 0.00184f, 0.00180f,
                  0.00185f, 0.00189f, 0.00197f, 0.00206f, 0.00214f, 0.00219f, 0.00210f,
                  0.00203f, 0.00214f, 0.00219f, 0.00214f, 0.00204f, 0.00206f, 0.00205f}};
    Table c1_F{{3926.0f,  3987.0f,  6155.0f,  9932.0f,  13462.0f, 15220.0f, 15532.0f,
                15154.0f, 14842.0f, 14197.0f, 13616.0f, 13092.0f, 12798.0f, 13356.0f,
                13811.0f, 13087.0f, 12796.0f, 13107.0f, 13759.0f, 13613.0f, 13678.0f}};
    Table r2_ohm{{0.00933f, 0.00918f, 0.00595f, 0.00369f, 0.00272f, 0.00241f, 0.00236f,
                  0.00242f, 0.00247f, 0.00258f, 0.00269f, 0.00280f, 0.00286f, 0.00274f,
                  0.00265f, 0.00280f, 0.00286f, 0.00279f, 0.00266f, 0.00269f, 0.00268f}};
    Table c2_F{{67555.0f,  68594.0f,  105904.0f, 170888.0f, 231632.0f, 261881.0f, 267245.0f,
                260739.0f, 255367.0f, 244274.0f, 234268.0f, 225254.0f, 220208.0f, 229794.0f,
                237633.0f, 225172.0f, 220169.0f, 225515.0f, 236737.0f, 234223.0f, 235339.0f}};
};

#endif
