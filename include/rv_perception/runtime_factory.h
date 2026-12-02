#pragma once

#include "config.h"

namespace rvp {
// Initializes the configured inference backends and runs their existing warmups.
Perception make_perception(const Config& config);
}
