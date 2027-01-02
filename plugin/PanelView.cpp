#include "PanelView.h"

#include <HydraAssets.h>

#include "ArtWidgets.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <tuple>

#include "HydraProcessor.h"

namespace {
using Input = hydra::Emulator::PanelInput;
constexpr int kShiftButton = 62, kBrowseButton = 45, kPrevButton = 51, kNextButton = 55;
// A button pressed together with SHIFT goes down this much after SHIFT, and
// SHIFT is let go this much after the button: the firmware scans the buttons
// every 5 ms and must see SHIFT held when the other button arrives.
constexpr int kShiftLeadMs = 20, kShiftTrailMs = 80;

// Buttons: label, keyscan id, LED index (-1: none), centre and size on the canvas.
struct Button {
    const char* label;
    int id, led;
    float x, y, w = 64, h = 40;
};
const Button kButtons[] = {
    // Patch browsing: BROWSE opens and closes the plugin's patch library (the firmware's own bank browser is
    // not used); PREV and NEXT step through it.
    {"BROWSE", kBrowseButton, -1, 936.6f, 129.3f}, {"PREV", kPrevButton, -1, 1045.1f, 480.0f}, {"NEXT", kNextButton, -1, 1153.6f, 480.0f},
    // Arpeggiator
    {"ON", 26, 30, 420.0f, 406.5f}, {"LATCH", 28, 31, 543.2f, 406.5f}, {"TRIPLET", 46, 32, 665.0f, 406.5f}, {"TAP TEMPO", 48, 29, 788.9f, 406.5f},
    // Knob assignment for cutoff and resonance
    {"FILTER 1", 79, 26, 788.9f, 553.5f}, {"FILTER 2", 80, 27, 788.9f, 618.6f},
    // Patch and system
    {"SAVE", 50, 33, 936.6f, 239.2f}, {"SYSTEM", 27, 38, 936.6f, 313.4f}, {"INIT", 44, 35, 936.6f, 413.5f},
    {"RANDOM", 59, 36, 936.6f, 482.1f}, {"SHIFT", kShiftButton, 39, 936.6f, 589.2f}, {"HOME", 49, -1, 1099.0f, 588.5f, 172, 42},
    // Master control
    {"EXIT", 7, 45, 1835.4f, 129.3f}, {"VOICE", 56, 46, 1835.4f, 236.4f}, {"UP", 60, 47, 1835.4f, 315.5f},
    {"DOWN", 61, 48, 1835.4f, 375.0f}, {"MACRO ASSIGN", 57, 49, 1835.4f, 480.0f}, {"MOD MATRIX", 58, 58, 1835.4f, 588.5f},
    // Macro keys (under and over the encoders)
    {"", 33, 50, 1289.4f, 236.4f, 66, 40}, {"", 34, 51, 1428.0f, 236.4f, 66, 40}, {"", 35, 52, 1565.9f, 236.4f, 66, 40},
    {"", 36, 53, 1703.8f, 236.4f, 66, 40}, {"", 37, 54, 1289.4f, 480.0f, 66, 40}, {"", 38, 55, 1428.0f, 480.0f, 66, 40},
    {"", 39, 56, 1565.9f, 480.0f, 66, 40}, {"", 40, 57, 1703.8f, 480.0f, 66, 40},
    // Module select
    {"OSC 1", 11, 0, 126.0f, 754.4f}, {"MUTANT 1", 14, 3, 226.8f, 754.4f}, {"MUTANT 2", 15, 4, 327.6f, 754.4f},
    {"OSC 2", 12, 1, 126.0f, 818.8f}, {"MUTANT 3", 16, 5, 226.8f, 818.8f}, {"MUTANT 4", 3, 6, 327.6f, 818.8f},
    {"OSC 3", 13, 2, 126.0f, 883.2f}, {"RING-NOISE", 17, 7, 327.6f, 883.2f},
    {"MIXER", 0, 8, 429.1f, 818.8f}, {"FILTER 1", 24, 19, 530.6f, 787.3f}, {"FILTER 2", 25, 20, 530.6f, 851.7f},
    {"AMP", 1, 21, 633.5f, 818.8f}, {"PRE-FX", 2, 22, 735.0f, 818.8f}, {"DELAY", 4, 23, 837.2f, 787.3f},
    {"REVERB", 5, 24, 837.2f, 851.7f}, {"POST-FX", 6, 25, 938.0f, 818.8f},
    {"ENV 1", 70, 9, 530.6f, 712.4f}, {"ENV 2", 71, 10, 633.5f, 712.4f}, {"ENV 3", 72, 11, 735.0f, 712.4f},
    {"ENV 4", 73, 12, 837.2f, 712.4f}, {"ENV 5", 18, 13, 938.0f, 712.4f},
    {"LFO 1", 66, 14, 530.6f, 925.9f}, {"LFO 2", 67, 15, 633.5f, 925.9f}, {"LFO 3", 68, 16, 735.0f, 925.9f},
    {"LFO 4", 69, 17, 837.2f, 925.9f}, {"LFO 5", 47, 18, 938.0f, 925.9f},
};

// Legends printed in white on the panel; the rest are orange.
bool isWhiteLegend(int id) {
    for (const int w : {26, 28, 46, 48, 79, 80, 44, 59, 49, 7, 60, 61, kPrevButton, kNextButton})
        if (w == id)
            return true;
    return false;
}

// Secondary functions printed in orange under some buttons (used with SHIFT).
struct Legend {
    int id;
    const char* text;
};
const Legend kShiftLegends[] = {{26, "EDIT"}, {28, "SUSTAIN"}, {kBrowseButton, "FAVORITE"}, {49, "PANIC"}, {kPrevButton, "-10"}, {kNextButton, "+10"}};

// The pads' SHIFT functions, printed under them: scales on the lower two rows,
// octave, pad mode and key on the top row (pad number = row * 8 + column + 1).
const char* const kPadLegends[3][8] = {
    {"Chromatic", "Major", "Maj Pent", "Min Pent", "Blues", "Bebop", "Whole Tone", "Dim Whole"},
    {"Dorian", "Phrygian", "Lydian", "Mixolydian", "Minor", "Locrian", "Harmonic Min", "Melodic Min"},
    {"OCT -", "OCT +", "PAD MODE -", "PAD MODE +", "KEY", "", "", ""},
};

// Section headings, as on the hardware.
struct Heading {
    const char* text;
    float x, y;  // centre
};
const Heading kHeadings[] = {
    {"CV / GATE", 603, 44.5f}, {"ARPEGGIATOR", 603, 213}, {"FILTER CONTROLS", 603, 502},
    {"MODULE SELECT", 203, 690.5f}, {"MAIN SYSTEMS", 1048, 44.5f}, {"MASTER CONTROL", 1550, 44.5f},
};

// The dark frames round the sections, measured from the hardware photo: x, y, width, height, the height of the
// title strip across the top, and its width (0: the whole frame).
struct Frame {
    float x, y, w, h, strip, tab;
};
const Frame kFrames[] = {
    {340, 26, 526, 154, 36, 0},   {340, 194.5f, 526, 273.5f, 37, 0}, {340, 483, 526, 175, 37, 0},
    {876, 26, 1023, 632, 36, 0},  {70, 672, 927, 288, 37, 274},      {1009, 672, 890, 288, 0, 0},
};

// Knobs: master volume (the plugin's output gain), the arpeggiator switches and
// the analog knobs.
struct Knob {
    enum class Kind { Volume, Arp, Analog } kind;
    const char* label;
    int index;  // switch or knob
    float x, y, radius;
};
const Knob kKnobs[] = {
    {Knob::Kind::Volume, "MASTER VOLUME", 0, 175.0f, 399.5f, 30},
    {Knob::Kind::Arp, "MODE", hydra::FrontPanel::kArpMode, 418.6f, 302.9f, 30},
    {Knob::Kind::Arp, "OCTAVE", hydra::FrontPanel::kArpOctave, 541.1f, 302.9f, 30},
    {Knob::Kind::Arp, "DIVISION", hydra::FrontPanel::kArpDivision, 665.0f, 302.9f, 30},
    {Knob::Kind::Arp, "SWING", hydra::FrontPanel::kArpSwing, 788.9f, 302.9f, 30},
    {Knob::Kind::Analog, "CUTOFF", hydra::FrontPanel::kCutoff, 418.6f, 589.2f, 30},
    {Knob::Kind::Analog, "RESONANCE", hydra::FrontPanel::kResonance, 540.4f, 589.2f, 30},
    {Knob::Kind::Analog, "DRIVE / MORPH", hydra::FrontPanel::kDriveMorph, 665.0f, 589.2f, 30},
};

constexpr float kEncoderX[4] = {1289.4f, 1428.0f, 1565.9f, 1703.8f}, kEncoderY[2] = {130.7f, 588.5f};
constexpr float kEncoderRadius = 32, kRingRadius = 42;
constexpr float kDataX = 1101, kDataY = 158, kDataRadius = 81;  // the big PATCH knob

// Displays: main, then the four above the encoders (top-left corner and size), each 2:1 like the panel.
const juce::Rectangle<float> kDisplays[] = {
    {1019, 318, 162, 81}, {1229.4f, 327, 120, 60}, {1368, 327, 120, 60}, {1505.9f, 327, 120, 60}, {1643.8f, 327, 120, 60}};

constexpr float kPadW = 80, kPadH = 62, kPadX = 1037.3f, kPadPitch = 106.3f;
constexpr float kPadY[3] = {900.7f - 31, 809.7f - 31, 718.7f - 31};  // top edges, bottom row first
juce::Rectangle<float> padBounds(int row, int column) { return {kPadX + kPadPitch * static_cast<float>(column), kPadY[row], kPadW, kPadH}; }

juce::Rectangle<float> buttonBounds(const Button& b) { return {b.x - b.w / 2, b.y - b.h / 2, b.w, b.h}; }
juce::Point<float> encoderCentre(int e) { return {kEncoderX[e & 3], kEncoderY[e >> 2]}; }

const juce::Colour kBackground(0xff121417), kLabel(0xffece7dc), kLed(0xffffd27a), kOrange(0xffe8782f), kReadout(0xff9fb0c4);

// The panel artwork (plugin/assets): the hardware as a 3D render in three layers (the panel, what lies on it,
// and what stands up from it), seen from straight above the middle of the panel, each 1960 x 1000 canvas
// px at twice the size. What changes (screens, lights, lettering, pointers) is drawn between them.
struct Sprites {
    juce::Image texture, base, mid, top, skin[3];
    juce::Image padCyan, padPink, padCream;  // lit pads cut out of the base render
    std::unique_ptr<juce::Drawable> logo;
};

constexpr float kTextureTile = 420.0f;  // the texture repeats every 420 canvas px
constexpr float kPadCrop = 4.0f;        // the pad cut-outs reach this far beyond the pad

const Sprites& sprites() {
    static const Sprites s = [] {
        const auto load = [](const char* data, int size) { return juce::ImageFileFormat::loadFrom(data, static_cast<std::size_t>(size)); };
        Sprites r;
        r.texture = load(HydraAssets::panel_texture_png, HydraAssets::panel_texture_pngSize).rescaled(840, 840, juce::Graphics::highResamplingQuality);
        r.base = load(HydraAssets::panel_base_jpg, HydraAssets::panel_base_jpgSize);
        r.mid = load(HydraAssets::panel_mid_png, HydraAssets::panel_mid_pngSize);
        r.top = load(HydraAssets::panel_top_png, HydraAssets::panel_top_pngSize);
        r.skin[0] = load(HydraAssets::big_skin_0_png, HydraAssets::big_skin_0_pngSize);
        r.skin[1] = load(HydraAssets::big_skin_1_png, HydraAssets::big_skin_1_pngSize);
        r.skin[2] = load(HydraAssets::big_skin_2_png, HydraAssets::big_skin_2_pngSize);
        // The render lights its pads in a fixed pattern; one of each colour is cut out to redraw them by the firmware's LEDs.
        const float k = static_cast<float>(r.base.getWidth()) / PanelView::kCanvasWidth;
        const auto cut = [&](int row, int column) {
            const juce::Rectangle<float> a = padBounds(row, column).expanded(kPadCrop);
            return r.base.getClippedImage(juce::Rectangle<int>(juce::roundToInt(a.getX() * k), juce::roundToInt(a.getY() * k), juce::roundToInt(a.getWidth() * k), juce::roundToInt(a.getHeight() * k))).createCopy();
        };
        r.padCyan = cut(2, 0);
        r.padPink = cut(2, 2);
        r.padCream = cut(1, 4);
        r.logo = juce::Drawable::createFromImageData(HydraAssets::logo_svg, static_cast<std::size_t>(HydraAssets::logo_svgSize));
        return r;
    }();
    return s;
}

// The panel's plastic, tiled from (x, y), optionally darkened for the recessed heading bars.
juce::FillType textureFill(float x, float y) {
    return juce::FillType(sprites().texture, juce::AffineTransform::scale(kTextureTile / 840.0f).translated(x, y));
}

// The render's camera: 3000 px above the centre of the panel. A point z px above the panel is drawn further out from the centre.
struct Lifted {
    juce::Point<float> at;
    float scale;
};
Lifted lift(float x, float y, float z) {
    const float s = 3000.0f / (3000.0f - z);
    return {{980.0f + (x - 980.0f) * s, 500.0f + (y - 500.0f) * s}, s};
}

// A knob's cap is in the render; only the notch in it turns, 65 px above the panel.
void drawNotch(juce::Graphics& g, juce::Point<float> knob, float angle) {
    const Lifted c = lift(knob.x, knob.y, 65);
    const float R = 31.0f * c.scale;
    juce::Path disc;
    disc.addEllipse(c.at.x - R, c.at.y - R, 2 * R, 2 * R);
    const juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(disc);
    g.addTransform(juce::AffineTransform::rotation(angle, c.at.x, c.at.y));
    juce::Path notch;
    const auto shape = [&](float dx, float dy) {
        notch.clear();
        notch.addRoundedRectangle(c.at.x - 2.7f + dx, c.at.y - R - 1.0f + dy, 5.4f, 18.0f, 2.7f, 2.7f, false, false, true, true);
        return notch;
    };
    g.setColour(juce::Colours::white.withAlpha(0.5f));
    g.fillPath(shape(0.7f, 0.5f));
    g.setColour(juce::Colours::black.withAlpha(0.25f));
    g.fillPath(shape(-0.7f, 0.0f));
    juce::ColourGradient body(juce::Colour(0xff050506), c.at.x - 2.7f, 0, juce::Colour(0xff2b2d31), c.at.x + 2.7f, 0, false);
    body.addColour(0.55, juce::Colour(0xff17181b));
    g.setGradientFill(body);
    g.fillPath(shape(0, 0));
}

// One lit light of an encoder's ring: a small bright bar with a glow, turned to `degrees` from 12 o'clock.
void drawRingLed(juce::Graphics& g, juce::Point<float> c, float degrees) {
    const juce::Graphics::ScopedSaveState state(g);
    g.addTransform(juce::AffineTransform::rotation(juce::degreesToRadians(degrees), c.x, c.y));
    juce::ColourGradient glow(juce::Colour(0xff96b9ff).withAlpha(0.5f), c, juce::Colour(0xff96b9ff).withAlpha(0.0f), c.translated(0, 11), true);
    g.setGradientFill(glow);
    g.fillEllipse(juce::Rectangle<float>(22, 22).withCentre(c));
    g.setColour(juce::Colour(0xffd6e4ff).withAlpha(0.55f));
    g.fillRoundedRectangle(juce::Rectangle<float>(7.4f, 11.0f).withCentre(c), 2.2f);
    juce::ColourGradient body(juce::Colours::white, c, juce::Colour(0xffdfeaff), c.translated(0, 4.5f), true);
    body.addColour(0.6, juce::Colours::white);
    g.setGradientFill(body);
    g.fillRoundedRectangle(juce::Rectangle<float>(5.4f, 9.0f).withCentre(c), 1.3f);
}

void line(juce::Graphics& g, float x1, float y1, float x2, float y2, float t, juce::Colour colour, bool dashed = false) {
    g.setColour(colour);
    if (dashed) {
        const float pattern[] = {6.0f, 5.0f};
        g.drawDashedLine(juce::Line<float>(x1, y1, x2, y2), pattern, 2, t);
    } else {
        g.drawLine(x1, y1, x2, y2, t);
    }
}

void glowText(juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Colour ink, juce::Colour glow, bool lit, bool fitted) {
    const auto draw = [&](juce::Rectangle<float> at) {
        if (fitted)
            g.drawFittedText(text, at.toNearestInt(), juce::Justification::centred, 2, 1.0f);
        else
            g.drawText(text, at, juce::Justification::centred);
    };
    if (lit) {
        g.setColour(glow.withAlpha(0.28f));
        for (const auto [dx, dy] : {std::pair{-1.5f, 0.0f}, {1.5f, 0.0f}, {0.0f, -1.5f}, {0.0f, 1.5f}})
            draw(r.translated(dx, dy));
    }
    g.setColour(ink);
    draw(r);
}

// The detent of an arp switch position in the shared raster of eight (0 = bottom
// left, clockwise), checked against the firmware's arp edit page.
int arpSlot(int sw, int position) { return sw == hydra::FrontPanel::kArpOctave ? position + 4 : position; }
}  // namespace

juce::FillType panelTextureFill(float x, float y) { return textureFill(x, y); }

PanelView::PanelView(HydraProcessor& processor)
    : processor_(processor), lights_(std::make_unique<hydra::FrontPanel::Lights>()) {
    for (auto& image : displays_)
        image = juce::Image(juce::Image::RGB, hydra::Oled::kWidth, hydra::Oled::kHeight, true);
    setOpaque(true);
    startTimerHz(60);
}

PanelView::~PanelView() = default;

void PanelView::followShiftKey() {
    const bool down = isMouseOver(true) && juce::ModifierKeys::getCurrentModifiersRealtime().isShiftDown();
    if (down == shiftKeyHeld_)
        return;
    shiftKeyHeld_ = down;
    if (!shiftLatched_ && !shiftForGesture_) {
        if (down)
            pressShift();
        else
            releaseShift(kShiftTrailMs);
    }
    repaint();
}

void PanelView::timerCallback() {
    followShiftKey();
    if (!processor_.readPanel(*lights_, generation_))
        return;
    const bool first = !live_;
    live_ = true;
    if (!shown_)
        shown_ = std::make_unique<hydra::FrontPanel::Lights>();
    // Only what changed is repainted: the displays that differ, the buttons
    // whose LED level moved by more than a 32nd (the levels are PWM samples and
    // jitter), the encoder rings and pads that differ. Glows reach past the parts.
    juce::Rectangle<int> dirty;
    const auto mark = [&](juce::Rectangle<float> canvas) {
        const float sx = static_cast<float>(getWidth()) / kCanvasWidth, sy = static_cast<float>(getHeight()) / kCanvasHeight;
        const juce::Rectangle<int> r(static_cast<int>(std::floor(canvas.getX() * sx)) - 1, static_cast<int>(std::floor(canvas.getY() * sy)) - 1,
                                     static_cast<int>(std::ceil(canvas.getWidth() * sx)) + 3, static_cast<int>(std::ceil(canvas.getHeight() * sy)) + 3);
        dirty = dirty.isEmpty() ? r : dirty.getUnion(r);
    };
    for (int d = 0; d < hydra::PanelDisplays::kCount; ++d) {
        const auto i = static_cast<std::size_t>(d);
        const auto& pixels = lights_->displays[i];
        if (!first && pixels == shown_->displays[i])
            continue;
        shown_->displays[i] = pixels;
        juce::Image::BitmapData bitmap(displays_[i], juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < hydra::Oled::kHeight; ++y)
            for (int x = 0; x < hydra::Oled::kWidth; ++x) {
                const std::uint8_t v = pixels[static_cast<std::size_t>(y * hydra::Oled::kWidth + x)];
                bitmap.setPixelColour(x, y, juce::Colour(v, v, v));
            }
        mark(kDisplays[d].expanded(4));
    }
    for (const Button& b : kButtons) {
        if (b.led < 0)
            continue;
        const auto i = static_cast<std::size_t>(b.led);
        if (!first && std::lround(lights_->buttons[i] * 32) == std::lround(shown_->buttons[i] * 32))
            continue;
        shown_->buttons[i] = lights_->buttons[i];
        mark(buttonBounds(b).expanded(10));
    }
    for (int e = 0; e < hydra::FrontPanel::kEncoders; ++e) {
        const auto i = static_cast<std::size_t>(e);
        if (!first && lights_->rings[i] == shown_->rings[i])
            continue;
        shown_->rings[i] = lights_->rings[i];
        const float reach = kRingRadius + 10;
        mark(juce::Rectangle<float>(2 * reach, 2 * reach).withCentre(encoderCentre(e)));
    }
    if (first || lights_->patchRing != shown_->patchRing) {
        shown_->patchRing = lights_->patchRing;
        mark(juce::Rectangle<float>(2 * (kDataRadius + 120), 2 * (kDataRadius + 120)).withCentre({kDataX, kDataY}));
    }
    for (int row = 0; row < hydra::FrontPanel::kPadRows; ++row)
        for (int column = 0; column < hydra::FrontPanel::kPadColumns; ++column) {
            const auto i = static_cast<std::size_t>(row * hydra::FrontPanel::kPadColumns + column);
            if (!first && lights_->pads[i] == shown_->pads[i])
                continue;
            shown_->pads[i] = lights_->pads[i];
            mark(padBounds(row, column).expanded(14));
        }
    if (first)
        repaint();
    else if (!dirty.isEmpty())
        repaint(dirty);
}

juce::Point<float> PanelView::toCanvas(juce::Point<float> p) const {
    return {p.x * kCanvasWidth / static_cast<float>(getWidth()), p.y * kCanvasHeight / static_cast<float>(getHeight())};
}

namespace {
// A render layer scaled to `w` x `h` device pixels, redone only when the size changes.
void fitLayer(juce::Image& cache, const juce::Image& source, int w, int h) {
    if (!cache.isValid() || cache.getWidth() != w || cache.getHeight() != h)
        cache = source.rescaled(w, h, juce::Graphics::highResamplingQuality);
}
}  // namespace

void PanelView::paint(juce::Graphics& g) {
    // The parts that never change are drawn once per size into an image.
    const float scale = juce::Component::getApproximateScaleFactorForComponent(this);
    const int iw = std::max(1, juce::roundToInt(static_cast<float>(getWidth()) * scale)), ih = std::max(1, juce::roundToInt(static_cast<float>(getHeight()) * scale));
    if (!staticLayer_.isValid() || staticLayer_.getWidth() != iw || staticLayer_.getHeight() != ih) {
        staticLayer_ = juce::Image(juce::Image::RGB, iw, ih, false);
        juce::Graphics layer(staticLayer_);
        layer.addTransform(juce::AffineTransform::scale(static_cast<float>(iw) / kCanvasWidth, static_cast<float>(ih) / kCanvasHeight));
        paintStatic(layer);
    }
    fitLayer(midLayer_, sprites().mid, iw, ih);
    fitLayer(topLayer_, sprites().top, iw, ih);
    g.drawImage(staticLayer_, 0, 0, getWidth(), getHeight(), 0, 0, iw, ih);
    const auto layer = [&](const juce::Image& image) {
        g.drawImage(image, 0, 0, getWidth(), getHeight(), 0, 0, iw, ih);
    };
    g.addTransform(juce::AffineTransform::scale(static_cast<float>(getWidth()) / kCanvasWidth,
                                                static_cast<float>(getHeight()) / kCanvasHeight));
    // Bottom to top, as the render is built: the panel, the screens, keys and pads, the knob shadows and bodies
    // (which carry the encoder bodies too), the encoders' lights, the patch knob's glow, what stands up from the panel, the grips and notches.
    paintRing(g);
    paintDisplays(g);
    paintButtons(g);
    paintPads(g);
    {
        const juce::Graphics::ScopedSaveState state(g);
        g.addTransform(juce::AffineTransform::scale(kCanvasWidth / static_cast<float>(getWidth()), kCanvasHeight / static_cast<float>(getHeight())));
        layer(midLayer_);
    }
    paintEncoders(g);
    paintRingGlow(g);
    {
        const juce::Graphics::ScopedSaveState state(g);
        g.addTransform(juce::AffineTransform::scale(kCanvasWidth / static_cast<float>(getWidth()), kCanvasHeight / static_cast<float>(getHeight())));
        layer(topLayer_);
    }
    paintBigKnob(g);
    paintKnobs(g);
    if (!live_) {
        g.setColour(kLabel);
        g.setFont(juce::FontOptions(28.0f));
        g.drawText("waiting for the emulator...", kDisplays[0].expanded(200, 0).translated(0, 100),
                   juce::Justification::centred);
    }
}

// ---- The fixed layer -------------------------------------------------------------------------

void PanelView::paintStatic(juce::Graphics& g) {
    paintBackground(g);
    paintHeadings(g);
    paintModuleLines(g);
    paintJacks(g);
    // The buttons' legends and numbers (the keys themselves are in the render).
    for (const Button& b : kButtons) {
        const juce::Rectangle<float> r = buttonBounds(b);
        if (b.id == kShiftButton) {  // ringed in orange, square
            juce::Path ring;
            ring.setUsingNonZeroWinding(false);
            ring.addRectangle(r.expanded(8.5f));
            ring.addRectangle(r.expanded(3.5f));
            g.setColour(juce::Colour(0xffee6a26));
            g.fillPath(ring);
            ring.clear();
            ring.setUsingNonZeroWinding(false);
            ring.addRectangle(r.expanded(3.5f));
            ring.addRectangle(r);
            g.setColour(juce::Colour(0xff08080a));
            g.fillPath(ring);
        }
        for (const Legend& legend : kShiftLegends)
            if (legend.id == b.id) {
                g.setColour(kOrange);
                g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
                g.drawText(legend.text, juce::Rectangle<float>(r.getX() - 20, r.getBottom() + (b.id == 49 ? 11.0f : 14.0f), r.getWidth() + 40, 14),
                           juce::Justification::centred);
            }
        // The macro keys' numbers: under the upper row, above the lower one.
        if (b.id >= 33 && b.id <= 40) {
            const int number = b.id - 32;
            g.setColour(kLabel);
            g.setFont(juce::FontOptions(12.5f, juce::Font::bold));
            g.drawText(juce::String(number), juce::Rectangle<float>(r.getX(), number <= 4 ? r.getBottom() + 12 : r.getY() - 24, r.getWidth(), 14),
                       juce::Justification::centred);
        }
        if (b.id == 61) {  // DOWN: the pair is labelled PAGE
            g.setColour(kLabel);
            g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
            g.drawText("PAGE", juce::Rectangle<float>(r.getX() - 10, r.getBottom() + 14, r.getWidth() + 20, 14), juce::Justification::centred);
        }
    }
    // Knob names and the arpeggiator switches' position legends.
    for (const Knob& k : kKnobs) {
        g.setColour(kLabel);
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText(k.label, juce::Rectangle<float>(k.x - 70, k.y + k.radius + 11, 140, 16), juce::Justification::centred);
        if (k.kind != Knob::Kind::Arp)
            continue;
        static const char* const kArpLegends[hydra::FrontPanel::kArpSwitches][8] = {
            {"UP", "DOWN", "UP / DN", "UP & DN", "ORDER", "RANDOM", "CHORD", "PHRASE"},
            {"", "", "", "", "1", "2", "3", "4"},
            {"1/4", "1/8", "1/16", "1/32", "", "", "", ""},
            {"OFF", "52%", "54%", "58%", "62%", "66%", "70%", "75%"},
        };
        static const float kReachLeft[4] = {70, 0, 60, 60}, kReachRight[4] = {76, 47, 0, 58};
        for (int slot = 0; slot < 8; ++slot) {
            const char* text = kArpLegends[k.index][slot];
            if (!*text)
                continue;
            // Each legend sits on a rule that ends at its switch position; the top pair bends down to the knob.
            const bool left = slot < 4, top = slot == 3 || slot == 4;
            const float side = left ? -1.0f : 1.0f;
            const float sa = juce::degreesToRadians(-105.0f + 30.0f * static_cast<float>(slot)), reach = k.radius + 6;
            const juce::Point<float> from(k.x + reach * std::sin(sa), k.y - reach * std::cos(sa));
            const float y = top ? from.y - 7 : from.y;
            const juce::Point<float> elbow(top ? from.x + side * 7 : from.x, y);
            const float outer = k.x + side * (left ? kReachLeft[k.index] : kReachRight[k.index]);
            if (top)
                line(g, from.x, from.y, elbow.x, elbow.y, 1.5f, juce::Colour(0xffcfccc4));
            line(g, std::min(elbow.x, outer), y, std::max(elbow.x, outer), y, 1.5f, juce::Colour(0xffcfccc4));
            g.setColour(kLabel);
            g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
            g.drawText(text, juce::Rectangle<float>(left ? outer : outer - 60, y - 13, 60, 12), left ? juce::Justification::centredLeft : juce::Justification::centredRight);
        }
    }
    // The pads' legends.
    for (int row = 0; row < hydra::FrontPanel::kPadRows; ++row)
        for (int column = 0; column < hydra::FrontPanel::kPadColumns; ++column) {
            const char* legend = kPadLegends[row][column];
            if (!*legend)
                continue;
            const juce::Rectangle<float> r = padBounds(row, column), label(r.getX() - 12, r.getBottom() + 7, r.getWidth() + 24, 14);
            g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
            if (std::strcmp(legend, "KEY") == 0) {  // printed on an orange field
                const juce::Rectangle<float> box = label.withSizeKeepingCentre(36, 14);
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xfff29a4e), box.getX(), box.getY(), juce::Colour(0xffc75d1c), box.getX(), box.getBottom(), false));
                g.fillRoundedRectangle(box, 2);
                g.setColour(juce::Colour(0xff1b1d21));
                g.drawText(legend, box, juce::Justification::centred);
            } else {
                g.setColour(kOrange);
                g.drawText(legend, label, juce::Justification::centred);
            }
        }
}

void PanelView::paintBackground(juce::Graphics& g) {
    g.setColour(kBackground);
    g.fillAll();
    g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
    const juce::Image& base = sprites().base;
    g.drawImage(base, 0, 0, static_cast<int>(kCanvasWidth), static_cast<int>(kCanvasHeight), 0, 0, base.getWidth(), base.getHeight());
    // The section frames: a dark border and the title strip.
    const juce::Colour dark = juce::Colour(0xe6040405);
    for (const Frame& f : kFrames) {
        const juce::Rectangle<float> outer(f.x, f.y, f.w, f.h), inner = outer.reduced(3);
        g.setColour(juce::Colours::white.withAlpha(0.025f));
        g.drawRoundedRectangle(outer.expanded(0.5f), 8, 1);
        juce::Path border;
        border.setUsingNonZeroWinding(false);
        border.addRoundedRectangle(outer, 8);
        border.addRoundedRectangle(inner, 5);
        g.setColour(dark);
        g.fillPath(border);
        g.setColour(juce::Colours::white.withAlpha(0.025f));
        g.drawRoundedRectangle(inner.reduced(0.5f), 5, 1);
        if (f.strip > 3) {
            juce::Path clip;
            clip.addRoundedRectangle(inner, 5);
            juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(clip);
            g.setColour(dark);
            const juce::Rectangle<float> strip(inner.getX(), inner.getY(), f.tab > 0 ? f.tab - 3 : inner.getWidth(), f.strip - 3);
            if (f.tab > 0) {
                juce::Path tabShape;
                tabShape.addRoundedRectangle(strip.getX(), strip.getY(), strip.getWidth(), strip.getHeight(), 7, 7, false, false, true, false);
                g.fillPath(tabShape);
            } else
                g.fillRect(strip);
        }
    }
    if (const auto& logo = sprites().logo)
        logo->drawWithin(g, juce::Rectangle<float>(50, 44, 250, 306), juce::RectanglePlacement::centred, 1.0f);
}

void PanelView::paintHeadings(juce::Graphics& g) {
    g.setFont(juce::FontOptions(20.0f, juce::Font::bold).withKerningFactor(0.05f));
    g.setColour(kOrange);
    for (const Heading& h : kHeadings)
        g.drawText(h.text, juce::Rectangle<float>(300, 26).withCentre({h.x, h.y}), juce::Justification::centred);
}

void PanelView::paintJacks(juce::Graphics& g) {
    // The patch bay is for show: nothing plugs in (the jacks are in the render).
    static constexpr float kJackX[] = {382.9f, 454.3f, 529.2f, 601.3f, 674.1f, 747.6f, 820.4f};
    static const char* const kJackNames[] = {"MOD 1", "MOD 2", "PITCH", "GATE", "MOD 1", "MOD 2", "CLOCK"};
    g.setColour(kLabel);
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    for (int i = 0; i < 7; ++i)
        g.drawText(kJackNames[i], juce::Rectangle<float>(kJackX[i] - 45, 146.5f, 90, 16), juce::Justification::centred);
    g.setFont(juce::FontOptions(14.0f, juce::Font::bold).withKerningFactor(0.036f));
    g.drawText("INPUTS", juce::Rectangle<float>(419.3f - 45, 71.0f, 90, 16), juce::Justification::centred);
    g.drawText("OUTPUTS", juce::Rectangle<float>(674.1f - 45, 71.0f, 90, 16), juce::Justification::centred);
}

// The signal-flow lines of the Module Select section, drawn behind its buttons, and the printed dividers.
void PanelView::paintModuleLines(juce::Graphics& g) {
    const auto box = [](int id) {
        for (const Button& b : kButtons)
            if (b.id == id && b.y > 700)  // the module buttons (FILTER 1/2 also exist in the filter section)
                return buttonBounds(b);
        return juce::Rectangle<float>();
    };
    const juce::Colour grey(0xff8e939b);
    const auto L = [&](float x1, float y1, float x2, float y2, float t = 2, juce::Colour c = juce::Colour(0xff8e939b), bool dashed = false) {
        line(g, x1, y1, x2, y2, t, c, dashed);
    };
    // The ENV and LFO rows: orange runs that stop just short of each key's well.
    for (const std::array<int, 5>& row : {std::array<int, 5>{70, 71, 72, 73, 18}, std::array<int, 5>{66, 67, 68, 69, 47}}) {
        const float y = box(row[0]).getCentreY();
        L(box(row[0]).getX() - 3 - 15, y, box(row[0]).getX() - 3, y, 7, kOrange);
        for (std::size_t i = 0; i < row.size(); ++i) {
            const juce::Rectangle<float> b = box(row[i]);
            L(b.getRight() + 3, y, i + 1 < row.size() ? box(row[i + 1]).getX() - 3 : b.getRight() + 3 + 15, y, 7, kOrange);
        }
    }
    for (const auto& [a, c] : {std::pair{11, 14}, {14, 15}, {12, 16}, {16, 3}})
        L(box(a).getRight(), box(a).getCentreY(), box(c).getX(), box(a).getCentreY());
    const float mixBus = (box(15).getRight() + box(0).getX()) / 2;
    for (const int id : {15, 3, 17})
        L(box(id).getRight(), box(id).getCentreY(), mixBus, box(id).getCentreY());
    // OSC 3 drops below RING-NOISE and joins the mixer bus.
    const float oscDrop = box(14).getCentreX(), oscLow = box(66).getCentreY();
    L(box(13).getRight(), box(13).getCentreY(), oscDrop, box(13).getCentreY());
    L(oscDrop, box(13).getCentreY(), oscDrop, oscLow);
    L(oscDrop, oscLow, mixBus, oscLow);
    L(mixBus, box(15).getCentreY(), mixBus, oscLow);
    L(mixBus, box(0).getCentreY(), box(0).getX(), box(0).getCentreY());
    // Mixer to the filters (series or parallel) and on to the amp.
    const float inBus = (box(0).getRight() + box(24).getX()) / 2, outBus = (box(24).getRight() + box(1).getX()) / 2;
    L(box(0).getRight(), box(0).getCentreY(), inBus, box(0).getCentreY());
    L(outBus, box(1).getCentreY(), box(1).getX(), box(1).getCentreY());
    for (const float bus : {inBus, outBus}) {
        L(bus, box(24).getCentreY(), bus, box(25).getCentreY());
        for (const int id : {24, 25})
            L(bus, box(id).getCentreY(), bus == inBus ? box(id).getX() : box(id).getRight(), box(id).getCentreY());
    }
    L(box(24).getCentreX(), box(24).getBottom(), box(24).getCentreX(), box(25).getY());
    // The pre-wired modulators: ENV 1 / LFO 1 to the filters, ENV 2 / LFO 2 to the amp.
    for (const auto& [top, mt, mb, bottom] : {std::tuple{70, 24, 25, 66}, std::tuple{71, 1, 1, 67}}) {
        const float x = box(mt).getCentreX();
        L(x, box(top).getBottom(), x, box(mt).getY(), 2, grey, true);
        L(x, box(mb).getBottom(), x, box(bottom).getY(), 2, grey, true);
    }
    // Amp, pre-FX, delay and reverb (in series or parallel), post-FX.
    L(box(1).getRight(), box(1).getCentreY(), box(2).getX(), box(2).getCentreY());
    const float fxIn = (box(2).getRight() + box(4).getX()) / 2, fxOut = (box(4).getRight() + box(6).getX()) / 2;
    L(box(2).getRight(), box(2).getCentreY(), fxIn, box(2).getCentreY());
    L(fxOut, box(6).getCentreY(), box(6).getX(), box(6).getCentreY());
    L(fxIn, box(2).getCentreY(), fxIn, box(4).getCentreY());
    L(fxIn, box(4).getCentreY(), box(4).getX(), box(4).getCentreY());
    L(box(5).getRight(), box(5).getCentreY(), fxOut, box(5).getCentreY());
    L(fxOut, box(5).getCentreY(), fxOut, box(6).getCentreY());
    L(box(4).getCentreX(), box(4).getBottom(), box(4).getCentreX(), box(5).getY());
    // Printed dividers either side of the main screen, and by the patch bay.
    const juce::Colour print(0xffcfccc4);
    for (const float x : {993.3f, 1202.6f})
        L(x, 77.5f, x, 635.4f, 1.5f, print, true);
    L(492.1f, 77.5f, 492.1f, 159.4f, 1.5f, print, true);
}

// ---- The moving layer --------------------------------------------------------------------------

void PanelView::paintDisplays(juce::Graphics& g) {
    const juce::Graphics::ScopedSaveState state(g);
    g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
    for (int d = 0; d < hydra::PanelDisplays::kCount; ++d) {
        const juce::Rectangle<float> r = kDisplays[d];
        g.setColour(juce::Colours::black);
        g.fillRect(r.expanded(2));
        g.setOpacity(1.0f);
        g.drawImage(displays_[static_cast<std::size_t>(d)], r, juce::RectanglePlacement::stretchToFit);
    }
}

void PanelView::paintButtons(juce::Graphics& g) {
    for (const Button& b : kButtons) {
        const juce::Rectangle<float> r = buttonBounds(b);
        const bool held = (active_.kind == Target::Kind::Button && &kButtons[active_.index] == &b) ||
                          (b.id == kShiftButton && (shiftLatched_ || shiftForGesture_ || shiftKeyHeld_));
        const float level = b.led >= 0 ? lights_->buttons[static_cast<std::size_t>(b.led)] : 0.0f;
        // the firmware backlights an unlit key at about 0.2 and drives a lit one up to 1.0
        const bool lit = level > 0.5f || (b.id == kShiftButton && held);
        const bool macro = b.id >= 33 && b.id <= 40, white = isWhiteLegend(b.id);
        const juce::Colour ink = white ? (lit ? juce::Colours::white : juce::Colour(0xffd9dadb)) : (lit ? juce::Colour(0xffffd796) : kOrange);
        const juce::Colour glow = white ? juce::Colour(0xffe1eeff) : juce::Colour(0xffff6b1e);
        const juce::Rectangle<float> plate = r.reduced(5, 6);
        // The macro windows are lit white in the render. Unlit (the firmware idles them near 0.05) they stay a dull white, and they brighten
        // with the firmware's level up to full white at 1.0. Other keys glow behind their lettering when lit.
        if (macro) {
            const float brightness = 0.7f + 0.3f * juce::jlimit(0.0f, 1.0f, (level - 0.05f) / 0.95f);
            g.setColour(juce::Colour(0xff101214).withAlpha(1.0f - brightness));
            g.fillRoundedRectangle(r.reduced(6), 1.5f);
        } else if (lit) {
            const juce::Colour tint = white ? juce::Colour(190, 205, 225) : juce::Colour(255, 96, 20);
            g.setGradientFill(juce::ColourGradient(tint.withAlpha(white ? 0.30f : 0.34f), plate.getCentreX(), plate.getCentreY(), tint.withAlpha(0.0f),
                                                   plate.getRight() - plate.getWidth() * 0.13f, plate.getCentreY(), true));
            g.fillRoundedRectangle(plate, 2);
        }
        // The lettering sits on the label plate, 11 px up inside the clear cap.
        const Lifted up = lift(b.x, b.y, 11);
        const juce::Point<float> shift(up.at.x - b.x, up.at.y - b.y);
        const juce::Point<float> c = r.getCentre() + shift;
        if (b.id == 60 || b.id == 61 || b.id == kPrevButton || b.id == kNextButton) {
            juce::Path arrow;
            if (b.id == kPrevButton)
                arrow.addTriangle(c.x - 7, c.y, c.x + 7, c.y - 6, c.x + 7, c.y + 6);
            else if (b.id == kNextButton)
                arrow.addTriangle(c.x - 7, c.y - 6, c.x + 7, c.y, c.x - 7, c.y + 6);
            else if (b.id == 60)
                arrow.addTriangle(c.x, c.y - 6, c.x + 7, c.y + 6, c.x - 7, c.y + 6);
            else
                arrow.addTriangle(c.x - 7, c.y - 6, c.x + 7, c.y - 6, c.x, c.y + 6);
            g.setColour(ink);
            g.fillPath(arrow);
        } else if (*b.label) {
            juce::String text = b.label;
            const int space = text.indexOfChar(' ');
            if (space >= 0)
                text = text.replaceSection(space, 1, "\n");
            text = text.replace("-N", "-\nN");
            g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
            glowText(g, text, juce::Rectangle<float>(r.getX() + 2 + shift.x, r.getY() + 4 + shift.y, r.getWidth() - 4, r.getHeight() - 8), ink, glow, lit, true);
        }
        // The sheen across the cap; a pressed key darkens.
        if (held) {
            g.setColour(juce::Colours::black.withAlpha(0.35f));
            g.fillRoundedRectangle(plate, 2);
        } else {
            juce::Path sheen;  // a 170 degree split: lit above the line, clear below
            sheen.startNewSubPath(plate.getX(), plate.getY());
            sheen.lineTo(plate.getRight(), plate.getY());
            sheen.lineTo(plate.getRight(), plate.getY() + plate.getHeight() * 0.43f - plate.getWidth() * 0.09f);
            sheen.lineTo(plate.getX(), plate.getY() + plate.getHeight() * 0.43f + plate.getWidth() * 0.09f);
            sheen.closeSubPath();
            g.setColour(juce::Colour(235, 244, 255).withAlpha(0.07f));
            g.fillPath(sheen);
        }
    }
}

void PanelView::paintKnobs(juce::Graphics& g) {
    g.setOpacity(1.0f);
    for (const Knob& k : kKnobs) {
        float angle = 0;
        switch (k.kind) {
        case Knob::Kind::Volume:
            angle = juce::MathConstants<float>::pi * (-0.75f + 1.5f * processor_.outputGain().convertTo0to1(processor_.outputGain().get()));
            break;
        case Knob::Kind::Arp:
            // The arp switches are 8-way: 30 degree steps from -105 to +105. OCTAVE uses the right four detents, DIVISION the left four.
            angle = juce::degreesToRadians(-105.0f + 30.0f * static_cast<float>(arpSlot(k.index, arpPositions_[static_cast<std::size_t>(k.index)])));
            break;
        case Knob::Kind::Analog: angle = juce::MathConstants<float>::pi * (-0.75f + 1.5f * knobValues_[static_cast<std::size_t>(k.index)]); break;
        }
        drawNotch(g, {k.x, k.y}, angle);
        if (k.kind == Knob::Kind::Volume) {
            g.setColour(kReadout);
            g.setFont(juce::FontOptions(12.0f));
            g.drawText(juce::String(processor_.outputGain().get(), 1) + " dB", juce::Rectangle<float>(k.x - 70, k.y + k.radius + 28, 140, 16),
                       juce::Justification::centred);
        }
    }
}

void PanelView::paintEncoders(juce::Graphics& g) {
    // Fifteen lights over 270 degrees, one for each step of the value; the encoder bodies are in the render.
    for (int e = 0; e < hydra::FrontPanel::kEncoders; ++e) {
        const juce::Point<float> c = encoderCentre(e);
        for (int l = 0; l < hydra::FrontPanel::kRingLeds; ++l) {
            if (!lights_->rings[static_cast<std::size_t>(e)][static_cast<std::size_t>(l)])
                continue;
            const float degrees = -135.0f + 270.0f * static_cast<float>(l) / static_cast<float>(hydra::FrontPanel::kRingLeds - 1);
            drawRingLed(g, c + juce::Point<float>(45.0f * std::sin(juce::degreesToRadians(degrees)), -45.0f * std::cos(juce::degreesToRadians(degrees))), degrees);
        }
    }
}

namespace {
// The patch knob's colour from the firmware (0: it sends none, a dark ring), as a colour at full level.
juce::Colour ringColour(std::uint32_t rgb, bool& lit) {
    const int peak = std::max({static_cast<int>(rgb >> 16 & 0xFF), static_cast<int>(rgb >> 8 & 0xFF), static_cast<int>(rgb & 0xFF)});
    lit = peak != 0;
    return lit ? juce::Colour(static_cast<std::uint8_t>((rgb >> 16 & 0xFF) * 255 / peak), static_cast<std::uint8_t>((rgb >> 8 & 0xFF) * 255 / peak), static_cast<std::uint8_t>((rgb & 0xFF) * 255 / peak))
               : juce::Colour(0xff2a2f38);
}
}  // namespace

namespace {
// Turns the blue of a picture of the patch knob's ring to `hue` (or to dark grey when `lit` is false); greys and whites stay.
juce::Image recoloured(const juce::Image& source, float hue, bool lit) {
    juce::Image image = source.convertedToFormat(juce::Image::ARGB);
    juce::Image::BitmapData data(image, juce::Image::BitmapData::readWrite);
    for (int y = 0; y < data.height; ++y) {
        auto* p = reinterpret_cast<juce::PixelARGB*>(data.getLinePointer(y));
        for (int x = 0; x < data.width; ++x, ++p) {
            if (p->getAlpha() == 0)
                continue;
            const juce::Colour c = juce::Colour(*p).withAlpha(1.0f);
            if (c.getSaturation() < 0.25f || c.getHue() < 0.45f || c.getHue() > 0.72f)  // only the blue
                continue;
            const juce::Colour shifted = juce::Colour::fromHSV(hue, lit ? c.getSaturation() : 0.0f, lit ? c.getBrightness() : c.getBrightness() * 0.4f, 1.0f);
            const juce::PixelARGB original = *p;
            p->setARGB(original.getAlpha(), shifted.getRed(), shifted.getGreen(), shifted.getBlue());
            p->premultiply();
        }
    }
    return image;
}
}  // namespace

void PanelView::paintRing(juce::Graphics& g) {
    // The render has a blue ring round the patch knob. Its blue is turned to the patch's colour (or to dark grey when the firmware sends none).
    const std::uint32_t rgb = lights_->patchRing;
    if (!ringImage_.isValid() || ringRgb_ != rgb) {
        bool lit = false;
        const float hue = ringColour(rgb, lit).getHue();
        const juce::Image& base = sprites().base;
        const float k = static_cast<float>(base.getWidth()) / kCanvasWidth;
        ringImage_ = recoloured(base.getClippedImage(juce::Rectangle<int>(juce::roundToInt(1000 * k), juce::roundToInt(60 * k), juce::roundToInt(200 * k), juce::roundToInt(200 * k))), hue, lit);
        for (int i = 0; i < 3; ++i)
            skinImages_[static_cast<std::size_t>(i)] = recoloured(sprites().skin[i], hue, lit);
        ringRgb_ = rgb;
    }
    const juce::Graphics::ScopedSaveState state(g);
    juce::Path disc;
    disc.addEllipse(1099 - 84, 159.5f - 84, 168, 168);
    g.reduceClipRegion(disc);
    g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
    g.drawImage(ringImage_, juce::Rectangle<float>(1000, 60, 200, 200));
}

void PanelView::paintRingGlow(juce::Graphics& g) {
    bool lit = false;
    const juce::Colour ring = ringColour(lights_->patchRing, lit);
    if (!lit)
        return;
    // Three soft shadows round the ring's edge (blur, spread, strength): 10 / 1 / 0.7, 34 / 8 / 0.38, 90 / 20 / 0.14.
    const juce::Point<float> c(1099.0f, 159.5f);
    const float R = 81;
    for (const auto& [blur, spread, alpha] : {std::tuple{90.0f, 20.0f, 0.14f}, {34.0f, 8.0f, 0.38f}, {10.0f, 1.0f, 0.7f}}) {
        const float outer = R + spread + blur, edge = R + spread;
        juce::ColourGradient halo(ring.withAlpha(alpha), c, ring.withAlpha(0.0f), c.translated(outer, 0), true);
        halo.clearColours();
        halo.addColour(0.0, ring.withAlpha(alpha));
        halo.addColour((edge - blur) / outer, ring.withAlpha(alpha));
        halo.addColour(edge / outer, ring.withAlpha(alpha * 0.5f));
        halo.addColour(1.0, ring.withAlpha(0.0f));
        g.setGradientFill(halo);
        g.fillEllipse(juce::Rectangle<float>(2 * outer, 2 * outer).withCentre(c));
    }
}

void PanelView::paintBigKnob(juce::Graphics& g) {
    // The patch knob's grip: three pictures a third of a rib apart make it turn.
    const int frame = ((juce::roundToInt(bigKnobTurn_ / 15.0f) % 3) + 3) % 3;
    g.setOpacity(1.0f);
    g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
    g.drawImage(skinImages_[static_cast<std::size_t>(frame)].isValid() ? skinImages_[static_cast<std::size_t>(frame)] : sprites().skin[frame], juce::Rectangle<float>(1000, 60, 200, 200));
}

void PanelView::paintPads(juce::Graphics& g) {
    g.setOpacity(1.0f);  // drawImage takes its opacity from the current colour
    for (int row = 0; row < hydra::FrontPanel::kPadRows; ++row)
        for (int column = 0; column < hydra::FrontPanel::kPadColumns; ++column) {
            const juce::Rectangle<float> r = padBounds(row, column);
            const std::uint32_t rgb = lights_->pads[static_cast<std::size_t>(row * hydra::FrontPanel::kPadColumns + column)];
            // The render lights its pads in a fixed pattern. The firmware's LED hue picks the matching cut-out (pink, cream, cyan or blue for cyan);
            // an unlit pad is the cyan one, darkened.
            const Sprites& art = sprites();
            const juce::Rectangle<float> box = r.expanded(kPadCrop);
            const juce::Graphics::ScopedSaveState state(g);
            juce::Path clip;
            clip.addRoundedRectangle(r.expanded(1.5f), 8.0f);
            g.reduceClipRegion(clip);
            if (rgb == 0) {
                g.drawImage(art.padCyan, box);
                g.setColour(juce::Colour(0xff0a0e14).withAlpha(0.86f));
                g.fillRoundedRectangle(r.expanded(2), 8.0f);
            } else {
                const float hue = juce::Colour(static_cast<std::uint8_t>(rgb >> 16 & 0xFF), static_cast<std::uint8_t>(rgb >> 8 & 0xFF), static_cast<std::uint8_t>(rgb & 0xFF)).getHue() * 360.0f;
                g.drawImage(hue < 20 || hue > 320 ? art.padPink : hue < 100 ? art.padCream : art.padCyan, box);
            }
            const bool held = active_.kind == Target::Kind::Pad && active_.index == row * hydra::FrontPanel::kPadColumns + column;
            if (held) {
                g.setColour(juce::Colours::white);
                g.drawRoundedRectangle(r, 8, 3.0f);
            }
        }
}

// ---- Input -------------------------------------------------------------------------------------

PanelView::Target PanelView::targetAt(juce::Point<float> p) const {
    if (p.getDistanceFrom({kDataX, kDataY}) <= kDataRadius)
        return {Target::Kind::DataEncoder, 0};
    for (std::size_t i = 0; i < std::size(kButtons); ++i)
        if (buttonBounds(kButtons[i]).contains(p))
            return {Target::Kind::Button, static_cast<int>(i)};
    for (std::size_t i = 0; i < std::size(kKnobs); ++i)
        if (p.getDistanceFrom({kKnobs[i].x, kKnobs[i].y}) <= kKnobs[i].radius + 4)
            return {Target::Kind::Knob, static_cast<int>(i)};
    for (int e = 0; e < hydra::FrontPanel::kEncoders; ++e)
        if (p.getDistanceFrom(encoderCentre(e)) <= kEncoderRadius + 4)
            return {Target::Kind::Encoder, e};
    for (int row = 0; row < hydra::FrontPanel::kPadRows; ++row)
        for (int column = 0; column < hydra::FrontPanel::kPadColumns; ++column)
            if (padBounds(row, column).contains(p))
                return {Target::Kind::Pad, row * hydra::FrontPanel::kPadColumns + column};
    return {};
}

void PanelView::setKnob(int index, float value) {
    const Knob& k = kKnobs[index];
    value = juce::jlimit(0.0f, 1.0f, value);
    switch (k.kind) {
    case Knob::Kind::Volume: processor_.outputGain().setValueNotifyingHost(value); break;
    case Knob::Kind::Arp: {
        const int positions = hydra::FrontPanel::kArpPositions[static_cast<std::size_t>(k.index)];
        const int position = juce::roundToInt(value * static_cast<float>(positions - 1));
        if (position != arpPositions_[static_cast<std::size_t>(k.index)]) {
            arpPositions_[static_cast<std::size_t>(k.index)] = position;
            processor_.panelInput({Input::Kind::ArpSwitch, k.index, position, 0});
        }
        break;
    }
    case Knob::Kind::Analog:
        knobValues_[static_cast<std::size_t>(k.index)] = value;
        processor_.panelInput({Input::Kind::Knob, k.index, 0, value});
        break;
    }
    repaint();
}

void PanelView::turn(const Target& target, int detents) {
    if (detents == 0)
        return;
    switch (target.kind) {
    case Target::Kind::Encoder: processor_.panelInput({Input::Kind::Encoder, target.index, detents, 0}); break;
    case Target::Kind::DataEncoder:
        bigKnobTurn_ = std::fmod(bigKnobTurn_ + 15.0f * static_cast<float>(detents), 360.0f);
        if (onBrowse)
            onBrowse(detents);
        repaint();
        break;
    case Target::Kind::Knob: {
        const Knob& k = kKnobs[target.index];
        if (k.kind == Knob::Kind::Arp) {
            const int positions = hydra::FrontPanel::kArpPositions[static_cast<std::size_t>(k.index)];
            const int position = arpPositions_[static_cast<std::size_t>(k.index)] + detents;
            setKnob(target.index, static_cast<float>(position) / static_cast<float>(positions - 1));
        } else {
            const float value = k.kind == Knob::Kind::Volume ? processor_.outputGain().convertTo0to1(processor_.outputGain().get())
                                                             : knobValues_[static_cast<std::size_t>(k.index)];
            setKnob(target.index, value + 0.02f * static_cast<float>(detents));
        }
        break;
    }
    default: break;
    }
}

void PanelView::mouseDown(const juce::MouseEvent& e) {
    active_ = targetAt(toCanvas(e.position));
    dragStartY_ = e.position.y;
    dragAccumulator_ = 0;
    switch (active_.kind) {
    case Target::Kind::Button: {
        const int id = kButtons[active_.index].id;
        if (id == kBrowseButton) {
            // BROWSE opens and closes the patch library (the firmware's own bank browser is not used); with SHIFT
            // (the key is labelled FAVORITE) it stars the selected patch there. A SHIFT the panel latched is let go
            // again so the firmware does not stay in it.
            const bool shifted = shiftLatched_ || shiftKeyHeld_ || e.mods.isShiftDown();
            if (shifted ? onToggleFavourite != nullptr : onToggleLibrary != nullptr)
                (shifted ? onToggleFavourite : onToggleLibrary)();
            if (shiftLatched_) {
                releaseShift(0);
                shiftLatched_ = false;
            }
            active_ = {};
            repaint();
            return;
        }
        if (id == kPrevButton || id == kNextButton) {
            // These step the patch library (10 at a time with SHIFT), not the firmware: a SHIFT the
            // panel latched is let go again so the firmware does not stay in it.
            const bool tenAtATime = shiftLatched_ || shiftKeyHeld_ || e.mods.isShiftDown();
            if (onBrowse)
                onBrowse((id == kNextButton ? 1 : -1) * (tenAtATime ? 10 : 1));
            if (shiftLatched_) {
                releaseShift(0);
                shiftLatched_ = false;
            }
            active_ = {};
            repaint();
            return;
        }
        if (id == kShiftButton) {
            if (shiftLatched_)
                releaseShift(0);
            else
                pressShift();
            shiftLatched_ = !shiftLatched_;
            break;
        }
        int delay = 0;
        if (shiftKeyHeld_) {
            delay = kShiftLeadMs;  // SHIFT is down already; keep the order safe
        } else if (!shiftLatched_ && e.mods.isShiftDown()) {
            pressShift();
            shiftForGesture_ = true;
            delay = kShiftLeadMs;
        }
        processor_.panelInput({Input::Kind::Button, id, 1, 0, delay});
        break;
    }
    case Target::Kind::DataEncoder: break;
    case Target::Kind::Encoder:
        if (!shiftLatched_ && !shiftKeyHeld_ && e.mods.isShiftDown()) {
            pressShift();
            shiftForGesture_ = true;
        }
        break;
    case Target::Kind::Pad: {
        // Pressure from where the pad is hit: harder towards its top.
        const int row = active_.index / hydra::FrontPanel::kPadColumns, column = active_.index % hydra::FrontPanel::kPadColumns;
        const juce::Rectangle<float> r = padBounds(row, column);
        const float pressure = juce::jlimit(0.2f, 1.0f, 1.0f - (toCanvas(e.position).y - r.getY()) / r.getHeight() * 0.8f);
        processor_.panelInput({Input::Kind::Pad, active_.index, 0, pressure});
        break;
    }
    case Target::Kind::Knob: {
        const Knob& k = kKnobs[active_.index];
        dragValue_ = k.kind == Knob::Kind::Volume ? processor_.outputGain().convertTo0to1(processor_.outputGain().get())
                     : k.kind == Knob::Kind::Arp
                         ? static_cast<float>(arpPositions_[static_cast<std::size_t>(k.index)]) /
                               static_cast<float>(hydra::FrontPanel::kArpPositions[static_cast<std::size_t>(k.index)] - 1)
                         : knobValues_[static_cast<std::size_t>(k.index)];
        break;
    }
    default: break;
    }
    repaint();
}

void PanelView::mouseDrag(const juce::MouseEvent& e) {
    const float dy = dragStartY_ - e.position.y;  // up is positive
    switch (active_.kind) {
    case Target::Kind::Knob: setKnob(active_.index, dragValue_ + dy / 200.0f); break;
    case Target::Kind::Encoder:
    case Target::Kind::DataEncoder: {
        // One detent per 8 pixels of vertical movement.
        const float total = dy / 8.0f;
        const int detents = static_cast<int>(total - dragAccumulator_);
        dragAccumulator_ += static_cast<float>(detents);
        turn(active_, detents);
        break;
    }
    default: break;
    }
}

void PanelView::mouseUp(const juce::MouseEvent&) {
    switch (active_.kind) {
    case Target::Kind::Button: {
        const int id = kButtons[active_.index].id;
        if (id == kShiftButton)
            break;  // latched or released by the click itself
        const int delay = shiftForGesture_ || shiftKeyHeld_ ? kShiftLeadMs : 0;
        processor_.panelInput({Input::Kind::Button, id, 0, 0, delay});
        if (shiftLatched_ || shiftForGesture_) {
            releaseShift(delay + kShiftTrailMs);
            shiftLatched_ = shiftForGesture_ = false;
        }
        break;
    }
    case Target::Kind::Encoder:
    case Target::Kind::DataEncoder:
        if (shiftForGesture_) {
            releaseShift(kShiftTrailMs + 100);  // after the last detents
            shiftForGesture_ = false;
        }
        break;
    case Target::Kind::Pad: processor_.panelInput({Input::Kind::Pad, active_.index, 0, 0.0f}); break;
    default: break;
    }
    active_ = {};
    repaint();
}

void PanelView::pressShift() { processor_.panelInput({Input::Kind::Button, kShiftButton, 1, 0, 0}); }

void PanelView::releaseShift(int delayMs) { processor_.panelInput({Input::Kind::Button, kShiftButton, 0, 0, delayMs}); }

void PanelView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    // A wheel notch (0.1-0.25 per notch, depending on the platform) is one detent.
    wheelAccumulator_ += wheel.deltaY * 8.0f;
    const int detents = static_cast<int>(wheelAccumulator_);
    wheelAccumulator_ -= static_cast<float>(detents);
    const Target target = targetAt(toCanvas(e.position));
    turn(target, target.kind == Target::Kind::DataEncoder ? -detents : detents);  // scrolling down: later patches
}
