#include <SDL2/SDL.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "experiment/Experiment.hpp"
#include "scene/Font.hpp"
#include "utils/SdlTestUtils.hpp"
#include "utils/TempDir.hpp"

namespace {
namespace fs = std::filesystem;

constexpr int           kCanvasWidth  = 240;
constexpr int           kCanvasHeight = 140;
constexpr int           kPixelCount   = kCanvasWidth * kCanvasHeight;
constexpr double        kBoxX         = 40.0;
constexpr double        kBoxY         = 20.0;
constexpr double        kBoxWidth     = 160.0;
constexpr double        kBoxHeight    = 100.0;
constexpr int           kBoxCentreX   = 120;
constexpr int           kBoxCentreY   = 70;
constexpr std::uint32_t kFontSize     = 20;
constexpr int           kTolerance    = 2;
constexpr int           kGlyphSlack   = 10;
constexpr double        kQuarterTurn  = 90.0;
constexpr double        kBeyondInt    = 1e30;
constexpr double        kNarrowBox    = 30.0;
constexpr double        kTinyBox      = 1.0;
// Fits "AAA" but not "AAA BBB" at kFontSize.
constexpr double kOneWordBox  = 60.0;
constexpr double kBlocksInBox = 2.5;
constexpr int    kHugeWrap    = 5000;

constexpr utils::Rgba kBackground{200, 0, 0, 255};
constexpr utils::Rgba kWhite{255, 255, 255, 255};

// U+2588 FULL BLOCK: a solid rectangle, so what is drawn shows exactly where the glyph went.
constexpr std::string_view kBlock       = "\xE2\x96\x88";
constexpr std::string_view kThreeBlocks = "\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88";
constexpr std::string_view kTwoLines    = "\xE2\x96\x88\n\xE2\x96\x88";
constexpr std::string_view kTwoWords    = "\xE2\x96\x88 \xE2\x96\x88";
// Three blocks over one: the line of one block has to be centred under the wider one.
constexpr std::string_view kWideOverNarrow = "\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\n\xE2\x96\x88";
constexpr std::string_view kTwoOverOne     = "\xE2\x96\x88\xE2\x96\x88\n\xE2\x96\x88";
// U+E000, from the private use area, which the built-in font has no glyph for.
constexpr std::string_view kMissingGlyph = "\xEE\x80\x80";

using Canvas = std::vector<utils::Rgba>;

// The rectangle of pixels that differ from the background. `right` and `bottom` are exclusive.
struct Extent {
    int left   = kCanvasWidth;
    int top    = kCanvasHeight;
    int right  = 0;
    int bottom = 0;

    [[nodiscard]] bool empty() const { return right <= left || bottom <= top; }
    [[nodiscard]] int  width() const { return right - left; }
    [[nodiscard]] int  height() const { return bottom - top; }
    [[nodiscard]] int  centreX() const { return (left + right) / 2; }
    [[nodiscard]] int  centreY() const { return (top + bottom) / 2; }
};

const utils::Rgba& at(const Canvas& canvas, int column, int row) {
    const int index = (row * kCanvasWidth) + column;
    return canvas.at(static_cast<std::size_t>(index));
}

Bitmap rendered(std::string_view text, int wrapWidth) {
    const Font            font({}, static_cast<int>(kFontSize));
    std::optional<Bitmap> bitmap = font.render(text, wrapWidth);
    if (!bitmap) {
        throw std::runtime_error("nothing was rendered");
    }
    return std::move(*bitmap);
}

Extent extentOf(const Canvas& canvas) {
    Extent extent;
    for (int row = 0; row < kCanvasHeight; ++row) {
        for (int column = 0; column < kCanvasWidth; ++column) {
            if (at(canvas, column, row) != kBackground) {
                extent.left   = std::min(extent.left, column);
                extent.top    = std::min(extent.top, row);
                extent.right  = std::max(extent.right, column + 1);
                extent.bottom = std::max(extent.bottom, row + 1);
            }
        }
    }
    return extent;
}

// One scene with one text object.
class Label {
   public:
    Label(const experiment::Transform& box, std::string_view content, const fs::path& font = {},
          std::uint32_t fontSize = kFontSize)
        : entity((experiment::setUpScene(scene),
                  experiment::createObject(scene, "Label", true, box))) {
        scene.addComponent(entity, experiment::Text(content, box, font, fontSize));
    }

    void setTarget(const std::shared_ptr<SDL_Renderer>& target) {
        scene.resources().get<experiment::RenderContext>().target = target;
    }
    void upload(const std::shared_ptr<SDL_Renderer>& target) {
        setTarget(target);
        experiment::uploadAssets(scene);
    }
    void render() { scene.runPhase(ecs::SystemPhase::Render); }
    void setText(std::string_view content) { experiment::setText(scene, entity, content); }

   private:
    ecs::Scene  scene;
    ecs::Entity entity;
};

class ExperimentTextTest : public ::testing::Test {
   protected:
    void SetUp() override {
        transform.x      = kBoxX;
        transform.y      = kBoxY;
        transform.width  = kBoxWidth;
        transform.height = kBoxHeight;
        renderTarget     = utils::makeSoftwareTarget(kCanvasWidth, kCanvasHeight);
        utils::clear(renderTarget.get(), kBackground);
    }

    experiment::Transform&               box() { return transform; }
    const std::shared_ptr<SDL_Renderer>& target() const { return renderTarget; }
    const fs::path&                      dir() const { return tempDir.path(); }

    void clearCanvas() const { utils::clear(renderTarget.get(), kBackground); }

    Canvas canvas() const {
        const std::size_t  channels = utils::Rgba{}.size();
        std::vector<Uint8> bytes(static_cast<std::size_t>(kPixelCount) * channels);
        if (SDL_RenderReadPixels(renderTarget.get(), nullptr, SDL_PIXELFORMAT_RGBA32, bytes.data(),
                                 kCanvasWidth * static_cast<int>(channels)) != 0) {
            throw utils::sdlFailure("SDL_RenderReadPixels");
        }

        Canvas pixels;
        pixels.reserve(static_cast<std::size_t>(kPixelCount));
        for (std::size_t offset = 0; offset < bytes.size(); offset += channels) {
            pixels.push_back(
                {bytes[offset], bytes[offset + 1], bytes[offset + 2], bytes[offset + 3]});
        }
        return pixels;
    }

    // What `content` looks like on a freshly cleared canvas.
    Canvas drawn(std::string_view content, const fs::path& font = {}) {
        clearCanvas();
        Label label(transform, content, font);
        label.upload(renderTarget);
        label.render();
        return canvas();
    }

    Extent drawnExtent(std::string_view content) { return extentOf(drawn(content)); }

    void expectRejected(double experiment::Transform::* field, double value) const {
        experiment::Transform bad = transform;
        bad.*field                = value;
        EXPECT_THROW(Label(bad, kBlock), std::invalid_argument);
    }

   private:
    utils::TempDir                tempDir;
    experiment::Transform         transform;
    std::shared_ptr<SDL_Renderer> renderTarget;
};
}  // namespace

TEST_F(ExperimentTextTest, CentresTheTextInTheTransform) {
    const Canvas pixels = drawn(kBlock);
    const Extent extent = extentOf(pixels);

    ASSERT_FALSE(extent.empty());
    EXPECT_NEAR(extent.centreX(), kBoxCentreX, kTolerance);
    EXPECT_NEAR(extent.centreY(), kBoxCentreY, kTolerance);
    EXPECT_EQ(at(pixels, extent.centreX(), extent.centreY()), kWhite);
}

TEST_F(ExperimentTextTest, FontSizeSetsTheSizeOnScreenWhateverTheBox) {
    const Extent inLargeBox = drawnExtent(kBlock);

    box().x += kBoxWidth / 4;
    box().width /= 2;
    const Extent inSmallBox = drawnExtent(kBlock);

    EXPECT_EQ(inLargeBox.width(), inSmallBox.width());
    EXPECT_EQ(inLargeBox.height(), inSmallBox.height());
    EXPECT_NEAR(inLargeBox.height(), kFontSize, kGlyphSlack);
}

TEST_F(ExperimentTextTest, RotatesClockwiseAboutTheCentreOfTheBox) {
    const Extent flat = drawnExtent(kThreeBlocks);
    ASSERT_GT(flat.width(), flat.height());

    box().rotation      = kQuarterTurn;
    const Extent turned = drawnExtent(kThreeBlocks);

    EXPECT_NEAR(turned.height(), flat.width(), kTolerance);
    EXPECT_NEAR(turned.width(), flat.height(), kTolerance);
    EXPECT_NEAR(turned.centreX(), kBoxCentreX, kTolerance);
    EXPECT_NEAR(turned.centreY(), kBoxCentreY, kTolerance);
}

TEST_F(ExperimentTextTest, LeavesTheBackgroundVisibleBetweenGlyphStrokes) {
    const Canvas pixels = drawn("O");
    const Extent extent = extentOf(pixels);

    ASSERT_FALSE(extent.empty());
    EXPECT_EQ(at(pixels, extent.centreX(), extent.centreY()), kBackground);
}

TEST_F(ExperimentTextTest, BreaksLinesAtNewlines) {
    const Extent oneLine  = drawnExtent(kBlock);
    const Extent twoLines = drawnExtent(kTwoLines);

    EXPECT_GT(twoLines.height(), oneLine.height() + (oneLine.height() / 2));
    EXPECT_EQ(twoLines.width(), oneLine.width());
}

TEST_F(ExperimentTextTest, WrapsAtTheWidthOfTheBox) {
    const Extent wide = drawnExtent(kTwoWords);

    box().width         = kNarrowBox;
    const Extent narrow = drawnExtent(kTwoWords);

    EXPECT_GT(wide.width(), narrow.width());
    EXPECT_GT(narrow.height(), wide.height() + (wide.height() / 2));
}

TEST_F(ExperimentTextTest, CentresLinesAgainstEachOther) {
    const Canvas pixels = drawn(kWideOverNarrow);
    const Extent extent = extentOf(pixels);
    ASSERT_FALSE(extent.empty());

    int left  = kCanvasWidth;
    int right = 0;
    for (int column = 0; column < kCanvasWidth; ++column) {
        if (at(pixels, column, extent.bottom - 1) != kBackground) {
            left  = std::min(left, column);
            right = std::max(right, column + 1);
        }
    }

    const int lastLineCentre = (left + right) / 2;
    EXPECT_LT(right - left, extent.width());
    EXPECT_NEAR(lastLineCentre, kBoxCentreX, kTolerance);
}

// SDL_ttf keeps the spaces at a break on the line and centres them with it.
TEST_F(ExperimentTextTest, SpacesAtALineBreakDoNotMoveTheText) {
    box().width               = kOneWordBox;
    const Canvas brokenByHand = drawn("AAA\nBBB");

    EXPECT_EQ(drawn("AAA BBB"), brokenByHand);
    EXPECT_EQ(drawn("AAA      BBB"), brokenByHand);
    EXPECT_EQ(drawn("AAA      \nBBB"), brokenByHand);
    EXPECT_EQ(drawn("AAA\n      BBB"), brokenByHand);
}

TEST_F(ExperimentTextTest, KeepsTheSpacesBetweenWordsOnALine) {
    EXPECT_GT(drawnExtent("A   B").width(), drawnExtent("A B").width());
}

TEST_F(ExperimentTextTest, SplitsAWordWiderThanTheBoxBetweenCharacters) {
    box().width = kBlocksInBox * drawnExtent(kBlock).width();

    EXPECT_EQ(drawn(kThreeBlocks), drawn(kTwoOverOne));
}

TEST_F(ExperimentTextTest, WhitespaceAroundTheTextDrawsNothingExtra) {
    const Canvas plain = drawn("A");

    for (const std::string_view padded : {"A\n", "A\r\n", "A  ", "  A", "\nA", " \n A \n "}) {
        EXPECT_EQ(drawn(padded), plain) << "'" << padded << "'";
    }
}

TEST_F(ExperimentTextTest, AnyLineEndingBreaksTheLine) {
    const Canvas twoLines = drawn("A\nB");

    EXPECT_EQ(drawn("A\r\nB"), twoLines);
    EXPECT_EQ(drawn("A\rB"), twoLines);
}

TEST_F(ExperimentTextTest, OtherControlCharactersAreDrawnAsSpaces) {
    using namespace std::string_view_literals;
    const Canvas spaced = drawn("A B");

    for (const std::string_view control :
         {"\t"sv, "\v"sv, "\f"sv, "\x01"sv, "\x1F"sv, "\x7F"sv, "\0"sv}) {
        EXPECT_EQ(drawn("A" + std::string(control) + "B"), spaced)
            << "byte " << static_cast<int>(control.front());
    }
}

TEST_F(ExperimentTextTest, TextWithNothingToDrawLeavesTheCanvasAlone) {
    for (const std::string_view blank : {"", "   ", "\n\n", "\t \r\n", "\xE2\x80\x8B"}) {
        EXPECT_TRUE(drawnExtent(blank).empty()) << "'" << blank << "'";
    }
}

TEST_F(ExperimentTextTest, BuiltInFontHasEveryPolishLetter) {
    const Canvas missing = drawn(kMissingGlyph);

    for (const std::string_view letter : {"ą", "ć", "ę", "ł", "ń", "ó", "ś", "ź", "ż", "Ą", "Ć",
                                          "Ę", "Ł", "Ń", "Ó", "Ś", "Ź", "Ż"}) {
        EXPECT_NE(drawn(letter), missing) << letter;
    }
}

TEST_F(ExperimentTextTest, LoadsAFontFromANonAsciiPath) {
    const fs::path font = dir() / fs::path(u8"czcionka_ż.ttf");
    utils::writeFontFile(font);

    EXPECT_EQ(drawn("A", font), drawn("A"));
}

TEST_F(ExperimentTextTest, DrawsNothingWithoutARenderTarget) {
    Label label(box(), kBlock);

    label.render();

    EXPECT_TRUE(extentOf(canvas()).empty());
}

// A frame must not be presented, and marked as shown, without its stimulus.
TEST_F(ExperimentTextTest, ThrowsWhenDrawingATextThatWasNeverUploaded) {
    Label label(box(), kBlock);
    label.setTarget(target());

    EXPECT_THROW(label.render(), std::runtime_error);
}

// A device reset uploads a second time, with the old textures gone.
TEST_F(ExperimentTextTest, UploadsAgain) {
    Label label(box(), kBlock);
    label.upload(target());
    EXPECT_NO_THROW(label.upload(target()));

    label.render();

    EXPECT_FALSE(extentOf(canvas()).empty());
}

TEST_F(ExperimentTextTest, SetTextReplacesWhatIsDrawn) {
    Label label(box(), kBlock);
    label.upload(target());
    label.render();
    const Extent before = extentOf(canvas());

    label.setText(kThreeBlocks);
    clearCanvas();
    label.render();

    EXPECT_GT(extentOf(canvas()).width(), before.width());
}

TEST_F(ExperimentTextTest, SetTextBeforeTheRenderTargetIsDrawnOnceUploaded) {
    Label label(box(), "");
    label.setText(kBlock);

    label.upload(target());
    label.render();

    EXPECT_FALSE(extentOf(canvas()).empty());
}

TEST_F(ExperimentTextTest, SetTextToNothingStopsDrawing) {
    Label label(box(), kBlock);
    label.upload(target());

    label.setText("");
    label.render();

    EXPECT_TRUE(extentOf(canvas()).empty());
}

TEST_F(ExperimentTextTest, TextThatDoesNotFitItsBoxRunsPastItWhole) {
    const Extent inBox = drawnExtent(kBlock);

    box().width          = kTinyBox;
    box().height         = kTinyBox;
    const Extent pastBox = drawnExtent(kBlock);

    EXPECT_EQ(pastBox.width(), inBox.width());
    EXPECT_EQ(pastBox.height(), inBox.height());
}

TEST_F(ExperimentTextTest, TextureIsAsWideAsTheTextNotTheBox) {
    const int inBox     = rendered("A", static_cast<int>(kBoxWidth)).width();
    const int inHugeBox = rendered("A", kHugeWrap).width();

    EXPECT_LT(inBox, kBoxWidth);
    EXPECT_EQ(inHugeBox, inBox);
}

// Nearest-neighbour sampling would turn the antialiased edges of rotated text into steps.
TEST_F(ExperimentTextTest, TextureIsSampledSmoothly) {
    Bitmap bitmap = rendered(kBlock, static_cast<int>(kBoxWidth));
    bitmap.upload(target());

    SDL_ScaleMode mode = SDL_ScaleModeNearest;
    ASSERT_EQ(SDL_GetTextureScaleMode(bitmap.texture(), &mode), 0) << SDL_GetError();
    EXPECT_EQ(mode, SDL_ScaleModeLinear);
}

TEST_F(ExperimentTextTest, ThrowsWhenDrawingFails) {
    Label label(box(), kBlock);
    label.upload(target());

    // SDL refuses to copy a texture onto a renderer it was not created on.
    label.setTarget(utils::makeSoftwareTarget(kCanvasWidth, kCanvasHeight));

    EXPECT_THROW(label.render(), std::runtime_error);
}

TEST_F(ExperimentTextTest, ThrowsWhenTheBoxHasNoArea) {
    expectRejected(&experiment::Transform::width, 0.0);
    expectRejected(&experiment::Transform::height, 0.0);
}

TEST_F(ExperimentTextTest, ThrowsWhenTransformIsNotDrawable) {
    using experiment::Transform;
    for (const auto field : {&Transform::x, &Transform::y, &Transform::width, &Transform::height,
                             &Transform::rotation}) {
        expectRejected(field, std::numeric_limits<double>::infinity());
        expectRejected(field, std::numeric_limits<double>::quiet_NaN());
    }
    for (const auto field : {&Transform::x, &Transform::y, &Transform::width, &Transform::height}) {
        expectRejected(field, kBeyondInt);
    }
}

TEST_F(ExperimentTextTest, ThrowsWhenFontSizeIsOutOfRange) {
    EXPECT_THROW(Label(box(), kBlock, {}, 0U), std::invalid_argument);
    EXPECT_THROW(Label(box(), kBlock, {}, experiment::kMaxFontSize + 1), std::invalid_argument);
    EXPECT_THROW(Label(box(), kBlock, {}, std::numeric_limits<std::uint32_t>::max()),
                 std::invalid_argument);
    EXPECT_NO_THROW(Label(box(), "", {}, experiment::kMaxFontSize));
}

TEST_F(ExperimentTextTest, ThrowsWhenFontFileIsMissing) {
    EXPECT_THROW(Label(box(), kBlock, dir() / "missing.ttf"), std::runtime_error);
}

TEST_F(ExperimentTextTest, ThrowsWhenFontFileIsNotAFont) {
    const fs::path font = dir() / "broken.ttf";
    std::ofstream(font) << "not a font";

    EXPECT_THROW(Label(box(), kBlock, font), std::runtime_error);
}

// The font is what a later setText needs, so a bad one fails now rather than during the run.
TEST_F(ExperimentTextTest, ThrowsForAMissingFontEvenWithoutText) {
    EXPECT_THROW(Label(box(), "", dir() / "missing.ttf"), std::runtime_error);
}
