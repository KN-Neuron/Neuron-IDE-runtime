#ifndef EXPERIMENT_TIME_HPP
#define EXPERIMENT_TIME_HPP

namespace experiment {

// Set by the frame loop before the Update phase.
struct Time {
    double deltaSeconds = 0.0;
};

}  // namespace experiment

#endif  // EXPERIMENT_TIME_HPP
