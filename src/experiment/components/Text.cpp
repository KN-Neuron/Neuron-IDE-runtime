#include "experiment/components/Text.hpp"

#include <SDL2/SDL.h>

#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

#include "Internal.hpp"
#include "ecs/Query.hpp"
#include "ecs/Resource.hpp"
#include "experiment/resources/RenderContext.hpp"

namespace experiment {
namespace {

constexpr double kHalf = 0.5;

// Keeps the wrap width a valid int, and the centre computed from these within float range.
bool fitsInInt(double value) {
    return std::abs(value) <= static_cast<double>(std::numeric_limits<int>::max());
}

void drawTexts(ecs::Query<Text, Transform, Appearance> texts, ecs::Resource<RenderContext> context,
               ecs::Scene& scene) {
    SDL_Renderer* renderer = context->target.get();
    if (renderer == nullptr) {
        return;
    }
    for (const auto& [entity, text, transform, appearance] : texts) {
        if (!appearance->isDrawn() || !text->bitmap) {
            continue;
        }
        const double width  = text->bitmap->width();
        const double height = text->bitmap->height();
        // Whole pixels, because glyphs drawn between two pixels lose their sharp edges.
        const SDL_FRect destination{
            static_cast<float>(std::round(transform->x + ((transform->width - width) * kHalf))),
            static_cast<float>(std::round(transform->y + ((transform->height - height) * kHalf))),
            static_cast<float>(width), static_cast<float>(height)};
        if (!drawTexture(renderer, text->bitmap->texture(), destination, transform->rotation,
                         appearance->opacity)) {
            throw std::runtime_error("cannot draw the text on '" + nameOf(scene, entity) +
                                     "': " + SDL_GetError());
        }
    }
}

// Throws std::invalid_argument, naming `who`, for a text that cannot be laid out.
void requireValidText(const Transform& transform, std::uint32_t fontSize, const std::string& who) {
    transform.requireDrawable(who);
    for (const double value : {transform.x, transform.y, transform.width, transform.height}) {
        if (!fitsInInt(value)) {
            throw std::invalid_argument(who + ": the transform does not fit in whole pixels");
        }
    }
    // SDL_ttf stops working reliably far above any size a display can show.
    if (fontSize == 0 || fontSize > kMaxFontSize) {
        throw std::invalid_argument(who + ": the font size must be between 1 and " +
                                    std::to_string(kMaxFontSize) + ", got " +
                                    std::to_string(fontSize));
    }
}

}  // namespace

void Text::initialize(ecs::Scene& scene) {
    scene.addSystem(ecs::SystemPhase::Render, kDrawPriority, drawTexts);
}

Text::Text(std::string_view content, const Transform& transform,
           const std::filesystem::path& fontPath, std::uint32_t fontSize)
    : text(content) {
    requireValidText(transform, fontSize, "Text");

    font      = std::make_shared<Font>(fontPath, static_cast<int>(fontSize));
    wrapWidth = static_cast<int>(std::ceil(transform.width));
    bitmap    = font->render(text, wrapWidth);

    if (!bitmap) {
        LOG_WARNING(logger(), "A text is empty and draws nothing");
    } else if (static_cast<double>(bitmap->height()) > std::ceil(transform.height) ||
               font->widestWord(text) > wrapWidth) {
        LOG_WARNING(logger(),
                    "Text '{}' at font size {} does not fit its {}x{} box, so words may be split "
                    "or run past the box",
                    text, fontSize, transform.width, transform.height);
    }
}

void setText(ecs::Scene& scene, ecs::Entity entity, std::string_view text) {
    Text* component = scene.components().get<Text>(entity);
    if (component == nullptr) {
        throw std::runtime_error("'" + nameOf(scene, entity) + "' has no text");
    }
    if (component->text == text) {
        return;
    }
    // Built aside, so a throw leaves the old text in place.
    std::optional<Bitmap> next   = component->font->render(text, component->wrapWidth);
    const auto&           target = scene.resources().get<RenderContext>().target;
    if (next && target) {
        next->upload(target);
    }
    component->bitmap = std::move(next);
    component->text   = text;
}

}  // namespace experiment
