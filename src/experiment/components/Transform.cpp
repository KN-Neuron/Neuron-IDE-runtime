#include "experiment/components/Transform.hpp"

#include <cmath>
#include <limits>
#include <stdexcept>

namespace experiment {
namespace {

// SDL draws in float, and converting a double outside float range is undefined. Also false for
// NaN and infinity.
bool fitsInFloat(double value) {
    return std::abs(value) <= static_cast<double>(std::numeric_limits<float>::max());
}

}  // namespace

void Transform::requireDrawable(const std::string& who) const {
    for (const double value : {x, y, width, height, rotation}) {
        if (!fitsInFloat(value)) {
            throw std::invalid_argument(who +
                                        ": the transform has a non-finite or out-of-range value");
        }
    }
    if (width <= 0.0 || height <= 0.0) {
        throw std::invalid_argument(who + ": the object needs a positive width and height");
    }
}

}  // namespace experiment
