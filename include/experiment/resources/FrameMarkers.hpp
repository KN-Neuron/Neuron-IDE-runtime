#ifndef EXPERIMENT_FRAME_MARKERS_HPP
#define EXPERIMENT_FRAME_MARKERS_HPP

#include <string>
#include <vector>

namespace experiment {

// Markers of the frame being built. The frame loop takes them after presenting it and stamps them
// with that time. One emitted before the first frame waits here for it.
struct FrameMarkers {
    std::vector<std::string> pending;
};

}  // namespace experiment

#endif  // EXPERIMENT_FRAME_MARKERS_HPP
