#pragma once

#include "dataType.h"

namespace byte_kalman {
class KalmanFilter {
public:
    static const double chi2inv95[10];
    KalmanFilter();
    KAL_DATA initiate(const DETECTBOX& measurement) const;
    void predict(KAL_MEAN& mean, KAL_COVA& covariance, float step) const;
    KAL_HDATA project(const KAL_MEAN& mean, const KAL_COVA& covariance) const;
    KAL_DATA update(const KAL_MEAN& mean, const KAL_COVA& covariance,
                    const DETECTBOX& measurement) const;
    float gating_distance(const KAL_HDATA& projection, const DETECTBOX& measurement) const;

private:
    Eigen::Matrix<float, 4, 8, Eigen::RowMajor> _update_mat;
    float _std_weight_position;
    float _std_weight_velocity;
};
}
