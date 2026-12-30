#ifndef EXPERIMENT_TEXT_HPP
#define EXPERIMENT_TEXT_HPP

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "ecs/Scene.hpp"
#include "experiment/components/Appearance.hpp"
#include "experiment/components/Transform.hpp"
#include "scene/Bitmap.hpp"
#include "scene/Font.hpp"

namespace experiment {

inline constexpr std::uint32_t kMaxFontSize = 4096;

// White text centred in the Transform.
struct Text : ecs::Component {
    using Requires = ecs::Requirements<Transform, Appearance>;

    // Renders `content` for a box of `transform`'s size. An empty `fontPath` selects the built-in
    // font. Throws std::invalid_argument for a font size outside 1..kMaxFontSize or a transform
    // that cannot be drawn, std::runtime_error when the font cannot be loaded or the text rendered.
    Text(std::string_view content, const Transform& transform,
         const std::filesystem::path& fontPath, std::uint32_t fontSize);

    std::shared_ptr<Font> font;
    std::string           text;
    int                   wrapWidth = 0;
    std::optional<Bitmap> bitmap;

    // In the Render phase. Above Sprite's, so texts are drawn over sprites.
    static constexpr int kDrawPriority = 100;

    static void initialize(ecs::Scene& scene);
};

// Renders and uploads the new text straight away. On a throw the old text stays.
void setText(ecs::Scene& scene, ecs::Entity entity, std::string_view text);

}  // namespace experiment

#endif  // EXPERIMENT_TEXT_HPP
