// Long Ascent — in-engine instrument HUD.
//
// The HUD is painted with Pookoo's Canvas2D API into an offscreen bitmap. The
// renderer composites that bitmap over the finished HDR frame. All interaction
// is driven by rectangles recorded while the HUD is painted; the page shell
// only forwards pointer coordinates.

#include "game/ui/hud.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "game/flight/navball.hpp"
#include "game/scenes/orbit/orbit_controller.hpp"
#include "pookoo/canvas2d.hpp"

namespace game {

using namespace pookoo;

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTau = 6.2831853071795864769f;

// Shared geometry for the desktop flight cockpit. The abort key, orbit map key
// and map panel are anchored from these metrics so a panel resize moves the
// controls with its bank instead of leaving them behind.
constexpr float kClockW = 252.0f;
constexpr float kClockH = 54.0f;
constexpr float kStageGap = 8.0f;
constexpr float kStageW = 240.0f;
constexpr float kStageH = 140.0f;
constexpr float kDeckW = 440.0f;
constexpr float kDeckH = 180.0f;
constexpr float kNavW = 200.0f;
constexpr float kDeckBottom = 10.0f;
constexpr float kDataW = 360.0f;
constexpr float kSmallDeckH = 184.0f;
constexpr float kSmallNavW = 148.0f;

struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

struct ButtonRect {
    Rect rect;
    HudAction action = HudAction::None;
    int param = -1;
};

std::string rgba(int r, int g, int b, float a) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "rgba(%d, %d, %d, %.3f)", r, g, b, a);
    return std::string(buf);
}

bool hitRect(const Rect& r, float x, float y) {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

float clampf(float v, float lo, float hi) {
    return std::max(lo, std::min(v, hi));
}

std::string trim(const std::string& in) {
    size_t a = 0;
    size_t b = in.size();
    while (a < b && (in[a] == ' ' || in[a] == '\t' || in[a] == '\n' || in[a] == '\r')) a++;
    while (b > a && (in[b - 1] == ' ' || in[b - 1] == '\t' || in[b - 1] == '\n' || in[b - 1] == '\r')) b--;
    return in.substr(a, b - a);
}

std::string upper(std::string value) {
    for (char& c : value) {
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    }
    return value;
}

void roundedPath(Canvas2D& c, const Rect& r, float radius) {
    const float rad = std::min(radius, std::min(r.w, r.h) * 0.5f);
    c.beginPath();
    c.moveTo(r.x + rad, r.y);
    c.lineTo(r.x + r.w - rad, r.y);
    c.arcTo(r.x + r.w, r.y, r.x + r.w, r.y + rad, rad);
    c.lineTo(r.x + r.w, r.y + r.h - rad);
    c.arcTo(r.x + r.w, r.y + r.h, r.x + r.w - rad, r.y + r.h, rad);
    c.lineTo(r.x + rad, r.y + r.h);
    c.arcTo(r.x, r.y + r.h, r.x, r.y + r.h - rad, rad);
    c.lineTo(r.x, r.y + rad);
    c.arcTo(r.x, r.y, r.x + rad, r.y, rad);
    c.closePath();
}

void fillRound(Canvas2D& c, const Rect& r, float radius, const std::string& style) {
    roundedPath(c, r, radius);
    c.setFillStyle(style);
    c.fill();
}

void fillRoundGrad(Canvas2D& c, const Rect& r, float radius, const CanvasGradient& grad) {
    roundedPath(c, r, radius);
    c.setFillStyle(grad);
    c.fill();
}

void strokeRound(Canvas2D& c, const Rect& r, float radius, const std::string& style, float width) {
    roundedPath(c, r, radius);
    c.setStrokeStyle(style);
    c.setLineWidth(width);
    c.stroke();
}

void inset(Rect& r, float d) {
    r.x += d;
    r.y += d;
    r.w -= d * 2.0f;
    r.h -= d * 2.0f;
}

std::string fontFor(const char* family, float pixels, int weight) {
    char buf[96];
    std::snprintf(buf, sizeof(buf), "%d %.2fpx \"%s\"", weight, pixels, family);
    return std::string(buf);
}

void setFont(Canvas2D& c, const char* family, float pixels, int weight = 500) {
    c.setFont(fontFor(family, pixels, weight));
}

void drawText(Canvas2D& c, const std::string& text, float x, float y, const char* family,
              float pixels, int weight, const std::string& color, const char* align = "left",
              const char* baseline = "alphabetic", float letterSpacing = 0.0f) {
    setFont(c, family, pixels, weight);
    c.setFillStyle(color);
    c.setTextAlign(align);
    c.setTextBaseline(baseline);
    c.setLetterSpacing(letterSpacing);
    c.fillText(text, x, y);
    c.setLetterSpacing(0.0f);
}

float textWidth(Canvas2D& c, const std::string& text, const char* family, float pixels,
                int weight = 500, float letterSpacing = 0.0f) {
    setFont(c, family, pixels, weight);
    c.setLetterSpacing(letterSpacing);
    const float w = c.measureTextWidth(text);
    c.setLetterSpacing(0.0f);
    return w;
}

std::string fitText(Canvas2D& c, const std::string& text, const char* family, float pixels,
                    int weight, float maxWidth, float letterSpacing = 0.0f) {
    if (textWidth(c, text, family, pixels, weight, letterSpacing) <= maxWidth) return text;
    std::string out = text;
    while (out.size() > 1) {
        out.pop_back();
        const std::string probe = out + "\xE2\x80\xA6";
        if (textWidth(c, probe, family, pixels, weight, letterSpacing) <= maxWidth) return probe;
    }
    return out;
}

std::vector<std::string> wrapText(Canvas2D& c, const std::string& text, const char* family,
                                  float pixels, int weight, float maxWidth, int maxLines) {
    std::vector<std::string> lines;
    if (text.empty()) return lines;
    std::string word;
    std::string line;
    auto pushLine = [&]() {
        if (!line.empty()) lines.push_back(line);
        line.clear();
    };
    for (size_t i = 0; i <= text.size(); ++i) {
        const char ch = i < text.size() ? text[i] : ' ';
        if (ch == ' ' || ch == '\n') {
            if (!word.empty()) {
                const std::string candidate = line.empty() ? word : (line + " " + word);
                if (textWidth(c, candidate, family, pixels, weight) <= maxWidth || line.empty()) {
                    line = candidate;
                } else {
                    pushLine();
                    line = word;
                }
                word.clear();
            }
            if (ch == '\n') pushLine();
        } else {
            word.push_back(ch);
        }
    }
    if (!line.empty()) lines.push_back(line);
    if (maxLines > 0 && int(lines.size()) > maxLines) {
        lines.resize(size_t(maxLines));
        if (!lines.empty()) {
            lines.back() = fitText(c, lines.back() + "\xE2\x80\xA6", family, pixels, weight, maxWidth);
        }
    }
    return lines;
}

void drawLine(Canvas2D& c, float x0, float y0, float x1, float y1, const std::string& color, float width) {
    c.beginPath();
    c.moveTo(x0, y0);
    c.lineTo(x1, y1);
    c.setStrokeStyle(color);
    c.setLineWidth(width);
    c.stroke();
}

void drawCircle(Canvas2D& c, float x, float y, float r, const std::string& color) {
    c.beginPath();
    c.arc(x, y, r, 0.0f, kTau);
    c.setFillStyle(color);
    c.fill();
}

void drawScrew(Canvas2D& c, float x, float y, float r) {
    CanvasGradient g = c.createRadialGradient(x - r * 0.3f, y - r * 0.35f, r * 0.15f, x, y, r);
    g.addColorStop(0.0f, "#c9cdcd");
    g.addColorStop(0.42f, "#8e9494");
    g.addColorStop(1.0f, "#3d4244");
    c.beginPath();
    c.arc(x, y, r, 0.0f, kTau);
    c.setFillStyle(g);
    c.fill();
    c.setStrokeStyle("rgba(0,0,0,0.55)");
    c.setLineWidth(std::max(0.8f, r * 0.18f));
    c.beginPath();
    c.moveTo(x - r * 0.72f, y - r * 0.38f);
    c.lineTo(x + r * 0.72f, y + r * 0.38f);
    c.stroke();
}

std::string formatFixed(double value, int digits) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", digits, value);
    return std::string(buf);
}

long roundLong(double value) {
    return static_cast<long>(std::floor(value + 0.5));
}

std::string formatAlt(double meters) {
    const double v = std::max(0.0, meters);
    if (v >= 1000.0) return formatFixed(v / 1000.0, v >= 100000.0 ? 1 : 2) + " km";
    return std::to_string(roundLong(v)) + " m";
}

std::string formatSpeed(double value) {
    const double a = std::abs(value);
    if (a >= 1000.0) return formatFixed(value / 1000.0, 2) + " km/s";
    return std::to_string(roundLong(value)) + " m/s";
}

std::string formatDeltaV(double value) {
    return std::to_string(roundLong(std::max(0.0, value))) + " m/s";
}

std::string formatClock(double seconds) {
    const long s = static_cast<long>(std::floor(std::max(0.0, seconds)));
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%02ld:%02ld", s / 60, s % 60);
    return std::string(buf);
}

std::string formatSigned(double value, int digits = 0) {
    const std::string sign = value >= 0.0 ? "+" : "\xE2\x88\x92";
    if (digits > 0) return sign + formatFixed(std::abs(value), digits);
    return sign + std::to_string(static_cast<long>(std::llabs(static_cast<long long>(std::floor(value + 0.5)))));
}

std::string formatHeading(bool hasHeading, double degrees) {
    if (!hasHeading) return "\xE2\x80\x94";
    const long r = static_cast<long>(std::fmod(std::floor(degrees + 0.5), 360.0));
    std::string s = std::to_string(r);
    if (s.size() < 3) s = std::string(3 - s.size(), '0') + s;
    return s + "\xC2\xB0";
}

std::string formatCount(double n) {
    if (n >= 1e6) return formatFixed(n / 1e6, n >= 1e7 ? 0 : 1) + "M";
    if (n >= 1e3) return std::to_string(roundLong(n / 1e3)) + "K";
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%g", n);
    return std::string(buf);
}

// ---------------------------------------------------------------------------
// Nixie readings
// ---------------------------------------------------------------------------

struct NixieToken {
    enum class Kind { Digit, Colon, Dot };
    Kind kind = Kind::Digit;
    char value = '0';
};

struct NixieReading {
    std::string lead;
    std::string sign;
    std::string suffix;
    std::vector<NixieToken> tokens;
    int digits = 0;
    int width = 0;
};

bool parseNixie(const std::string& raw, const std::string& fixedPrefix, NixieReading& out) {
    out = NixieReading{};
    std::string source = trim(raw);
    if (source.empty()) return false;
    for (size_t i = 0; i < source.size(); ++i) {
        if (source[i] == ',') source.erase(i--, 1);
    }
    std::string body = source;
    if (!fixedPrefix.empty() && body.rfind(fixedPrefix, 0) == 0) {
        out.lead = fixedPrefix;
        body = body.substr(fixedPrefix.size());
    }
    size_t digitAt = std::string::npos;
    for (size_t i = 0; i < body.size(); ++i) {
        if (body[i] >= '0' && body[i] <= '9') {
            digitAt = i;
            break;
        }
    }
    if (digitAt == std::string::npos) return false;
    size_t begin = digitAt;
    if (!body.empty() && begin > 0) {
        const char prev = body[begin - 1];
        if (prev == '+' || prev == '-') {
            out.sign = prev == '-' ? "\xE2\x88\x92" : "+";
            begin -= 1;
        }
    }
    if (out.lead.empty()) out.lead = trim(body.substr(0, begin));
    size_t pos = digitAt;
    while (pos < body.size()) {
        const char ch = body[pos];
        if (ch >= '0' && ch <= '9') out.tokens.push_back({NixieToken::Kind::Digit, ch});
        else if (ch == ':') out.tokens.push_back({NixieToken::Kind::Colon, ':'});
        else if (ch == '.') out.tokens.push_back({NixieToken::Kind::Dot, '.'});
        else break;
        ++pos;
    }
    out.suffix = trim(body.substr(pos));
    for (const NixieToken& t : out.tokens) {
        if (t.kind == NixieToken::Kind::Digit) out.digits++;
    }
    return out.digits > 0;
}

void padNixie(NixieReading& reading, int width) {
    if (width <= 0) width = reading.digits;
    reading.width = width;
    if (reading.digits >= width) return;
    const int pad = width - reading.digits;
    size_t at = 0;
    while (at < reading.tokens.size() && reading.tokens[at].kind != NixieToken::Kind::Digit) ++at;
    NixieReading padded = reading;
    padded.tokens.clear();
    padded.tokens.insert(padded.tokens.end(), reading.tokens.begin(), reading.tokens.begin() + long(at));
    for (int i = 0; i < pad; ++i) padded.tokens.push_back({NixieToken::Kind::Digit, '0'});
    padded.tokens.insert(padded.tokens.end(), reading.tokens.begin() + long(at), reading.tokens.end());
    padded.digits = width;
    reading.tokens = std::move(padded.tokens);
}

void tubePath(Canvas2D& c, const Rect& r) {
    const float rad = r.w * 0.48f;
    c.beginPath();
    c.moveTo(r.x, r.y + r.h - rad * 0.2f);
    c.lineTo(r.x, r.y + rad);
    c.arc(r.x + rad, r.y + rad, rad, kPi, 0.0f, false);
    c.lineTo(r.x + r.w, r.y + r.h - rad * 0.2f);
    c.closePath();
}

struct NixieMetrics {
    float digitFont = 0.0f;
    float prefixFont = 0.0f;
    float suffixFont = 0.0f;
    float gap = 0.0f;
    float suffixGap = 0.0f;
    float colonW = 0.0f;
    float dotW = 0.0f;
    float leadW = 0.0f;
    float signW = 0.0f;
    float prefixW = 0.0f;
    float tokensW = 0.0f;
    float suffixW = 0.0f;
    float totalW = 0.0f;
};

NixieMetrics measureNixie(Canvas2D& c, const NixieReading& reading, float tubeW, float tubeH, float s) {
    NixieMetrics m;
    m.digitFont = std::max(10.0f, tubeH * 0.71f);
    m.prefixFont = std::max(8.0f, tubeH * 0.28f);
    m.suffixFont = std::max(7.0f, tubeH * 0.25f);
    m.gap = std::max(1.0f, tubeW * 0.13f);
    m.suffixGap = m.gap * 1.8f;
    m.colonW = tubeW * 0.34f;
    m.dotW = tubeW * 0.26f;
    m.leadW = reading.lead.empty() ? 0.0f
        : textWidth(c, reading.lead, "IBM Plex Mono", m.prefixFont, 500, 0.06f * m.prefixFont) + m.gap;
    m.signW = reading.sign.empty() ? 0.0f
        : textWidth(c, reading.sign, "Barlow Condensed", m.prefixFont * 1.3f, 600) + m.gap;
    m.prefixW = m.leadW + m.signW;
    for (const NixieToken& t : reading.tokens) {
        if (t.kind == NixieToken::Kind::Digit) m.tokensW += tubeW;
        else if (t.kind == NixieToken::Kind::Colon) m.tokensW += m.colonW;
        else m.tokensW += m.dotW;
    }
    m.tokensW += m.gap * std::max(0.0f, float(reading.tokens.size()) - 1.0f);
    m.suffixW = reading.suffix.empty() ? 0.0f
        : m.suffixGap + textWidth(c, reading.suffix, "IBM Plex Mono", m.suffixFont, 500, 0.04f * m.suffixFont);
    m.totalW = m.prefixW + m.tokensW + m.suffixW;
    (void)s;
    return m;
}

// Width of a Nixie bank before it is painted. Used to shrink a bank into the
// space a label leaves, so no cell has to leave a gutter beside its value.
float nixieBankWidth(Canvas2D& c, const std::string& raw, int width, float tubeW, float tubeH,
                     float s, const std::string& fixedPrefix = std::string()) {
    NixieReading reading;
    if (!parseNixie(raw, fixedPrefix, reading)) {
        const float fallbackPx = std::max(12.0f, tubeH * 0.43f);
        const std::string fallback = upper(raw.empty() ? std::string("\xE2\x80\x94") : raw);
        const float tw = textWidth(c, fallback, "Barlow Condensed", fallbackPx, 600, 1.0f * s);
        return std::max(tubeW * float(std::max(width, 2)), tw + 16.0f * s);
    }
    padNixie(reading, width);
    return measureNixie(c, reading, tubeW, tubeH, s).totalW;
}

// Draws a bank of glass Nixie tubes. Returns the occupied width.
float drawNixieBank(Canvas2D& c, float rightOrLeftX, float y, float tubeW, float tubeH,
                    const std::string& raw, int width, bool rightAligned, float s,
                    const std::string& fixedPrefix = std::string()) {
    NixieReading reading;
    if (!parseNixie(raw, fixedPrefix, reading)) {
        // Fallback word unit, used for ESCAPE and placeholders.
        const float fallbackPx = std::max(12.0f, tubeH * 0.43f);
        const std::string fallback = upper(raw.empty() ? std::string("\xE2\x80\x94") : raw);
        const float tw = textWidth(c, fallback, "Barlow Condensed", fallbackPx, 600, 1.0f * s);
        const float boxW = std::max(tubeW * float(std::max(width, 2)), tw + 16.0f * s);
        const float x = rightAligned ? rightOrLeftX - boxW : rightOrLeftX;
        Rect box{x, y + tubeH * 0.15f, boxW, tubeH * 0.62f};
        fillRound(c, box, boxW * 0.18f, "rgba(6, 9, 11, 0.78)");
        strokeRound(c, box, boxW * 0.18f, "rgba(255, 167, 90, 0.24)", 1.0f * s);
        drawText(c, fallback, box.x + box.w * 0.5f, box.y + box.h * 0.5f, "Barlow Condensed",
                 fallbackPx, 600, "#f0a55a", "center", "middle", 1.0f * s);
        return boxW;
    }
    padNixie(reading, width);
    const NixieMetrics m = measureNixie(c, reading, tubeW, tubeH, s);
    const float digitFont = m.digitFont;
    const float prefixFont = m.prefixFont;
    const float suffixFont = m.suffixFont;
    const float gap = m.gap;
    const float suffixGap = m.suffixGap;
    const float colonW = m.colonW;
    const float dotW = m.dotW;
    const float leadW = m.leadW;
    const float signW = m.signW;
    const float tokensW = m.tokensW;
    const float totalW = m.totalW;
    const float startX = rightAligned ? rightOrLeftX - totalW : rightOrLeftX;
    float x = startX;
    if (!reading.lead.empty()) {
        drawText(c, reading.lead, x, y + tubeH * 0.56f, "IBM Plex Mono", prefixFont, 500,
                 "#b9ae99", "left", "middle", 0.06f * prefixFont);
        x += leadW;
    }
    if (!reading.sign.empty()) {
        drawText(c, reading.sign, x, y + tubeH * 0.56f, "Barlow Condensed", prefixFont * 1.3f, 600,
                 "#f0a45a", "left", "middle");
        x += signW;
    }
    const float tokensX = x;
    for (size_t i = 0; i < reading.tokens.size(); ++i) {
        const NixieToken& t = reading.tokens[i];
        const float tokenW = t.kind == NixieToken::Kind::Digit ? tubeW
                           : (t.kind == NixieToken::Kind::Colon ? colonW : dotW);
        if (t.kind == NixieToken::Kind::Digit) {
            Rect tube{x, y, tubeW, tubeH};
            CanvasGradient glass = c.createLinearGradient(tube.x, tube.y,
                                                          tube.x + tube.w * 0.35f, tube.y + tube.h);
            glass.addColorStop(0.0f, "#31383b");
            glass.addColorStop(0.22f, "#171c1f");
            glass.addColorStop(0.6f, "#090c0e");
            glass.addColorStop(1.0f, "#050708");
            tubePath(c, tube);
            c.setFillStyle(glass);
            c.fill();
            c.save();
            setFont(c, "AkiNixieNumber", digitFont, 400);
            c.setFillStyle("rgba(224, 185, 137, 0.075)");
            c.setTextAlign("center");
            c.setTextBaseline("middle");
            c.fillText("8", tube.x + tube.w * 0.5f, tube.y + tube.h * 0.50f);
            c.restore();
            c.save();
            setFont(c, "AkiNixieNumber", digitFont, 400);
            c.setTextAlign("center");
            c.setTextBaseline("middle");
            c.setShadowColor("rgba(255, 117, 32, 0.85)");
            c.setShadowBlur(tubeH * 0.13f);
            c.setFillStyle("#ff9d3e");
            c.fillText(std::string(1, t.value), tube.x + tube.w * 0.5f, tube.y + tube.h * 0.50f);
            c.setShadowBlur(0.0f);
            c.setFillStyle("#ffd39a");
            c.fillText(std::string(1, t.value), tube.x + tube.w * 0.5f, tube.y + tube.h * 0.50f);
            c.restore();
            drawLine(c, tube.x + tube.w * 0.18f, tube.y + tube.h * 0.18f,
                     tube.x + tube.w * 0.18f, tube.y + tube.h * 0.62f,
                     "rgba(255, 255, 255, 0.13)", 0.8f);
            Rect base{tube.x - gap * 0.15f, tube.y + tube.h * 0.82f,
                      tube.w + gap * 0.3f, tube.h * 0.20f};
            CanvasGradient socket = c.createLinearGradient(base.x, base.y, base.x, base.y + base.h);
            socket.addColorStop(0.0f, "#4c4f50");
            socket.addColorStop(0.28f, "#1b1d1e");
            socket.addColorStop(1.0f, "#070808");
            fillRoundGrad(c, base, 1.2f * s, socket);
            drawLine(c, base.x, base.y + 0.5f, base.x + base.w, base.y + 0.5f,
                     "rgba(255, 255, 255, 0.16)", 0.8f);
        } else {
            const float w = tokenW;
            const float cx = x + w * 0.5f;
            const std::string glow = "rgba(255, 142, 48, 0.9)";
            c.save();
            c.setShadowColor("rgba(255, 122, 28, 0.85)");
            c.setShadowBlur(tubeH * 0.14f);
            if (t.kind == NixieToken::Kind::Colon) {
                drawCircle(c, cx, y + tubeH * 0.36f, tubeH * 0.026f, glow);
                drawCircle(c, cx, y + tubeH * 0.64f, tubeH * 0.026f, glow);
            } else {
                drawCircle(c, cx, y + tubeH * 0.82f, tubeH * 0.024f, glow);
            }
            c.restore();
        }
        x += tokenW;
        if (i + 1 < reading.tokens.size()) x += gap;
    }
    if (!reading.suffix.empty()) {
        drawText(c, reading.suffix, tokensX + tokensW + suffixGap, y + tubeH * 0.56f, "IBM Plex Mono",
                 suffixFont, 500, "#c2b8a3", "left", "middle", 0.04f * suffixFont);
    }
    return totalW;
}

// A bank of one label and one Nixie reading fills a single cell. The label
// sits to the left of the value on the same optical centre line, and the bank
// shrinks only as far as it must so a long reading still fits.
void drawReadoutCell(Canvas2D& c, const Rect& cell, const char* label, const std::string& raw, int digits,
                     const std::string& labelColor, float s, float labelPx = 11.5f,
                     float tubeH = 28.0f, float tubeW = 12.0f) {
    const float lp = labelPx * s;
    const float pad = 6.0f * s;
    const float labelW = textWidth(c, label, "Barlow Condensed", lp, 600, 0.55f * s);
    const float avail = cell.w - pad * 2.0f - labelW - 6.0f * s;
    float th = tubeH * s;
    float tw = tubeW * s;
    const float full = nixieBankWidth(c, raw, digits, tw, th, s);
    if (avail > 0.0f && full > avail) {
        const float k = avail / full;
        tw *= k;
        th *= k;
    }
    const float cy = cell.y + cell.h * 0.5f;
    drawText(c, label, cell.x + pad, cy + 0.5f * s, "Barlow Condensed", lp, 600, labelColor,
             "left", "middle", 0.55f * s);
    drawNixieBank(c, cell.x + cell.w - pad, cy - th * 0.5f, tw, th, raw, digits, true, s);
}

void drawBallisticProfile(Canvas2D& ctx, const FlightHudState& state) {
    const float W = float(ctx.width());
    const float H = float(ctx.height());
    ctx.clearRect(0, 0, W, H);

    CanvasGradient bg = ctx.createLinearGradient(0, 0, 0, H);
    bg.addColorStop(0.0f, "#0a1629");
    bg.addColorStop(0.58f, "#050b16");
    bg.addColorStop(1.0f, "#03060c");
    ctx.setFillStyle(bg);
    ctx.fillRect(0, 0, W, H);

    // Sparse, deterministic stars behind the profile.
    auto frac = [](double x) {
        double r = std::fmod(x, 1.0);
        if (r < 0.0) r += 1.0;
        return r;
    };
    ctx.setFillStyle("rgb(200, 220, 255)");
    for (int i = 0; i < 42; i++) {
        const float sx = float(frac(std::sin(i * 91.7 + 3.1) * 43758.5453) * W);
        const float sy = float(frac(std::sin(i * 17.3 + 9.2) * 24634.6345) * H * 0.72);
        ctx.setGlobalAlpha(0.12f + float((i * 7) % 11) / 45.0f);
        ctx.beginPath();
        ctx.arc(sx, sy, 0.7f + float(i % 3) * 0.35f, 0.0f, kTau);
        ctx.fill();
    }
    ctx.setGlobalAlpha(1.0f);

    const float left = 74.0f;
    const float right = W - 22.0f;
    const float top = 48.0f;
    const float base = H - 58.0f;
    const float plotW = right - left;
    const float plotH = base - top;
    const bool escape = state.apexEscape || !std::isfinite(state.apoapsis);
    float topAlt = std::max({200000.0f, state.target * 1.25f, state.altitude * 1.15f});
    if (escape) topAlt = std::max(topAlt, 600000.0f);
    else topAlt = std::max(topAlt, state.apoapsis * 1.12f);
    topAlt = std::max(200000.0f, std::min(900000.0f, std::ceil(topAlt / 50000.0f) * 50000.0f));
    auto yOf = [&](float alt) {
        return base - clampf(alt / topAlt, 0.0f, 1.0f) * plotH;
    };

    // Planet limb and its 70 km atmosphere band.
    ctx.save();
    ctx.beginPath();
    ctx.rect(left, 0.0f, plotW, H);
    ctx.clip();
    const float pcx = (left + right) / 2.0f;
    const float planetR = 1700.0f;
    const float pcy = base + planetR;
    const float arcHalf = std::asin(clampf((plotW / 2.0f + 16.0f) / planetR, 0.0f, 1.0f));
    const float arcStart = -kPi / 2.0f - arcHalf;
    const float arcEnd = -kPi / 2.0f + arcHalf;
    const float atmoPx = (70000.0f / topAlt) * plotH;

    ctx.beginPath();
    ctx.arc(pcx, pcy, planetR, arcStart, arcEnd, false);
    ctx.lineTo(right, H);
    ctx.lineTo(left, H);
    ctx.closePath();
    CanvasGradient planetFill = ctx.createLinearGradient(0.0f, base - 20.0f, 0.0f, H);
    planetFill.addColorStop(0.0f, "#1c4b54");
    planetFill.addColorStop(0.35f, "#0d2f3b");
    planetFill.addColorStop(1.0f, "#041018");
    ctx.setFillStyle(planetFill);
    ctx.fill();

    ctx.beginPath();
    ctx.arc(pcx, pcy, planetR, arcStart, arcEnd, false);
    ctx.arc(pcx, pcy, planetR + atmoPx, arcEnd, arcStart, true);
    ctx.closePath();
    CanvasGradient airFill = ctx.createLinearGradient(0.0f, base - atmoPx, 0.0f, base);
    airFill.addColorStop(0.0f, "rgba(80, 140, 255, 0)");
    airFill.addColorStop(0.55f, "rgba(80, 145, 255, 0.20)");
    airFill.addColorStop(1.0f, "rgba(110, 175, 255, 0.42)");
    ctx.setFillStyle(airFill);
    ctx.fill();

    ctx.beginPath();
    ctx.arc(pcx, pcy, planetR, arcStart, arcEnd, false);
    ctx.setStrokeStyle("rgba(150, 220, 255, 0.55)");
    ctx.setLineWidth(2.2f);
    ctx.stroke();
    ctx.restore();

    // Altitude grid.
    ctx.setFont("600 26px \"IBM Plex Mono\"");
    ctx.setTextBaseline("middle");
    ctx.setTextAlign("right");
    const float step = topAlt <= 200000.0f ? 50000.0f : (topAlt <= 500000.0f ? 100000.0f : 200000.0f);
    for (float a = step; a <= topAlt; a += step) {
        const float y = yOf(a);
        ctx.setStrokeStyle("rgba(167, 214, 255, 0.10)");
        ctx.setLineWidth(1.2f);
        ctx.beginPath();
        ctx.moveTo(left, y);
        ctx.lineTo(right, y);
        ctx.stroke();
        ctx.setFillStyle("rgba(210, 225, 245, 0.55)");
        ctx.fillText(std::to_string(roundLong(a / 1000.0)), left - 12.0f, y);
    }
    ctx.setFillStyle("rgba(210, 225, 245, 0.42)");
    ctx.fillText("KM", left - 12.0f, top - 26.0f);

    // Vertical ballistic line.
    const float rocketX = left + plotW * 0.55f;
    const float yNow = yOf(state.altitude);
    const float apexAlt = escape ? topAlt : std::min(topAlt, std::max(state.apoapsis, state.altitude));
    const float yApex = yOf(apexAlt);

    ctx.setStrokeStyle("rgba(167, 214, 255, 0.5)");
    ctx.setLineWidth(2.4f);
    ctx.setLineDash({5.0f, 10.0f});
    ctx.beginPath();
    ctx.moveTo(rocketX, base);
    ctx.lineTo(rocketX, yApex);
    ctx.stroke();
    ctx.setLineDash({});

    ctx.setStrokeStyle("rgba(167, 214, 255, 0.36)");
    ctx.setLineWidth(1.6f);
    ctx.setLineDash({4.0f, 9.0f});
    ctx.beginPath();
    ctx.moveTo(rocketX, yApex);
    ctx.lineTo(right, yApex);
    ctx.stroke();
    ctx.setLineDash({});

    // Target line.
    const float yTarget = yOf(state.target);
    ctx.setStrokeStyle("rgba(255, 173, 102, 0.86)");
    ctx.setLineWidth(2.2f);
    ctx.setLineDash({12.0f, 9.0f});
    ctx.beginPath();
    ctx.moveTo(left, yTarget);
    ctx.lineTo(right, yTarget);
    ctx.stroke();
    ctx.setLineDash({});
    ctx.setFillStyle("rgba(255, 197, 145, 0.94)");
    ctx.setTextAlign("right");
    ctx.fillText("100 KM", right - 6.0f, yTarget - 16.0f);

    // Current altitude tick.
    ctx.setStrokeStyle("rgba(244, 239, 230, 0.22)");
    ctx.setLineWidth(1.2f);
    ctx.beginPath();
    ctx.moveTo(left, yNow);
    ctx.lineTo(rocketX - 12.0f, yNow);
    ctx.stroke();

    // Apex marker.
    ctx.setFillStyle("#a7d6ff");
    ctx.beginPath();
    ctx.moveTo(rocketX, yApex - 12.0f);
    ctx.lineTo(rocketX + 10.0f, yApex);
    ctx.lineTo(rocketX, yApex + 12.0f);
    ctx.lineTo(rocketX - 10.0f, yApex);
    ctx.closePath();
    ctx.fill();
    ctx.setFillStyle("rgba(198, 229, 255, 0.94)");
    ctx.setTextAlign("left");
    ctx.setFont("700 26px \"IBM Plex Mono\"");
    const std::string apexLabel = escape ? std::string("ESCAPE")
        : "APEX " + std::to_string(roundLong(state.apoapsis / 1000.0)) + " KM";
    ctx.fillText(apexLabel, rocketX + 20.0f, yApex < top + 32.0f ? yApex + 28.0f : yApex - 22.0f);

    // Rocket silhouette with throttle glow.
    const float flameLength = state.engineOn ? 14.0f + state.throttle * 18.0f : 0.0f;
    ctx.save();
    ctx.translate(rocketX, yNow);
    if (flameLength > 0.0f) {
        CanvasGradient glow = ctx.createRadialGradient(0.0f, 12.0f, 2.0f, 0.0f, 12.0f, 34.0f);
        glow.addColorStop(0.0f, "rgba(255, 160, 72, 0.55)");
        glow.addColorStop(1.0f, "rgba(255, 120, 45, 0)");
        ctx.setFillStyle(glow);
        ctx.beginPath();
        ctx.arc(0.0f, 12.0f, 34.0f, 0.0f, kTau);
        ctx.fill();
        ctx.setFillStyle("rgba(255, 154, 66, 0.96)");
        ctx.beginPath();
        ctx.moveTo(-5.0f, 13.0f);
        ctx.lineTo(0.0f, 13.0f + flameLength);
        ctx.lineTo(5.0f, 13.0f);
        ctx.closePath();
        ctx.fill();
        ctx.setFillStyle("rgba(255, 232, 175, 0.95)");
        ctx.beginPath();
        ctx.moveTo(-2.5f, 13.0f);
        ctx.lineTo(0.0f, 13.0f + flameLength * 0.58f);
        ctx.lineTo(2.5f, 13.0f);
        ctx.closePath();
        ctx.fill();
    }
    ctx.setFillStyle("#f4efe6");
    ctx.beginPath();
    ctx.moveTo(0.0f, -23.0f);
    ctx.lineTo(6.0f, -8.0f);
    ctx.lineTo(6.0f, 11.0f);
    ctx.lineTo(-6.0f, 11.0f);
    ctx.lineTo(-6.0f, -8.0f);
    ctx.closePath();
    ctx.fill();
    ctx.setFillStyle("#ff8a36");
    ctx.fillRect(-6.0f, -3.0f, 12.0f, 5.0f);
    ctx.setFillStyle("#293036");
    ctx.fillRect(-7.0f, 10.0f, 14.0f, 4.0f);
    ctx.restore();
    ctx.setFillStyle("rgba(244, 239, 230, 0.7)");
    ctx.setTextAlign("left");
    ctx.setFont("600 20px \"IBM Plex Mono\"");
    ctx.fillText("AS-07", rocketX - 48.0f, yNow - 22.0f);
}

// ---------------------------------------------------------------------------
// Hardware surfaces
// ---------------------------------------------------------------------------

void glassPanel(Canvas2D& c, const Rect& r, float radius, bool lightFrame, float rim, float s, bool screws) {
    // Minimal HUD surface: a translucent tint and a hairline edge. The heavy
    // metal frame and screws stay out of the way of the scene.
    (void)rim;
    (void)screws;
    c.save();
    c.setShadowColor("rgba(0, 0, 0, 0.16)");
    c.setShadowBlur(6.0f * s);
    c.setShadowOffset(0.0f, 2.0f * s);
    fillRound(c, r, radius, lightFrame ? "rgba(5, 9, 11, 0.26)" : "rgba(5, 9, 11, 0.32)");
    c.restore();
    strokeRound(c, r, radius, lightFrame ? "rgba(255, 255, 255, 0.15)" : "rgba(255, 255, 255, 0.08)",
                1.0f * s);
}

void drawGlassWindow(Canvas2D& c, const Rect& r, float radius, float s, bool aluminumBezel = true) {
    // Recessed readout glass without a chunky metal bezel.
    (void)aluminumBezel;
    c.save();
    c.setShadowColor("rgba(0, 0, 0, 0.18)");
    c.setShadowBlur(4.0f * s);
    c.setShadowOffset(0.0f, 1.5f * s);
    fillRound(c, r, radius, "rgba(2, 5, 7, 0.44)");
    c.restore();
    strokeRound(c, r, radius, "rgba(255, 255, 255, 0.14)", 1.0f * s);
}

void drawButtonFace(Canvas2D& c, const Rect& r, float radius, bool active, bool hover, bool pressed,
                    bool blue, float s) {
    Rect face = r;
    if (pressed) {
        face.y += 1.2f * s;
        face.h -= 0.6f * s;
    }
    c.save();
    c.setShadowColor("rgba(0, 0, 0, 0.55)");
    c.setShadowBlur((pressed ? 5.0f : 7.0f) * s);
    c.setShadowOffset(0.0f, (pressed ? 2.0f : 3.5f) * s);
    CanvasGradient g = c.createLinearGradient(0.0f, face.y, 0.0f, face.y + face.h);
    if (active || blue) {
        if (blue) {
            g.addColorStop(0.0f, hover ? "#c5ebff" : "#9dd9fb");
            g.addColorStop(0.38f, hover ? "#79c8f4" : "#5eb5e7");
            g.addColorStop(1.0f, hover ? "#3c83ae" : "#2f7099");
        } else {
            g.addColorStop(0.0f, hover ? "#ffd08f" : "#ffbf76");
            g.addColorStop(0.36f, hover ? "#ffa34b" : "#ff9234");
            g.addColorStop(1.0f, hover ? "#d66515" : "#c85b0f");
        }
    } else {
        g.addColorStop(0.0f, hover ? "#ffffff" : "#f7f3ea");
        g.addColorStop(0.36f, hover ? "#f1ece0" : "#e8e2d5");
        g.addColorStop(1.0f, hover ? "#c9c1b2" : "#bdb4a5");
    }
    fillRoundGrad(c, face, radius, g);
    c.restore();
    strokeRound(c, face, radius, "rgba(8, 9, 9, 0.74)", 1.0f * s);
    Rect inner{face.x + 1.5f * s, face.y + 1.2f * s, face.w - 3.0f * s, face.h - 2.4f * s};
    strokeRound(c, inner, std::max(1.0f, radius - 1.5f * s),
                active || blue ? "rgba(255, 255, 255, 0.42)" : "rgba(255, 255, 255, 0.62)", 0.8f * s);
    if (active || blue) {
        c.save();
        c.setShadowColor(blue ? "rgba(70, 169, 232, 0.5)" : "rgba(255, 112, 22, 0.55)");
        c.setShadowBlur(9.0f * s);
        c.setShadowOffset(0.0f, 0.0f);
        strokeRound(c, face, radius, blue ? "rgba(138, 212, 255, 0.48)" : "rgba(255, 171, 78, 0.52)", 1.4f * s);
        c.restore();
    }
}

void drawBottomLip(Canvas2D& c, const Rect& r, float radius, float s) {
    (void)c;
    (void)r;
    (void)radius;
    (void)s;
}

// ---------------------------------------------------------------------------
// Icons
// ---------------------------------------------------------------------------

void drawPauseIcon(Canvas2D& c, float cx, float cy, float size, bool playing, const std::string& color) {
    if (playing) {
        c.beginPath();
        c.moveTo(cx - size * 0.34f, cy - size * 0.42f);
        c.lineTo(cx + size * 0.42f, cy);
        c.lineTo(cx - size * 0.34f, cy + size * 0.42f);
        c.closePath();
        c.setFillStyle(color);
        c.fill();
    } else {
        const float w = size * 0.20f;
        const float h = size * 0.72f;
        fillRound(c, Rect{cx - size * 0.34f, cy - h * 0.5f, w, h}, w * 0.25f, color);
        fillRound(c, Rect{cx + size * 0.14f, cy - h * 0.5f, w, h}, w * 0.25f, color);
    }
}

void drawFullscreenIcon(Canvas2D& c, float cx, float cy, float size, const std::string& color) {
    const float s2 = size * 0.5f;
    const float a = size * 0.36f;
    c.setStrokeStyle(color);
    c.setLineWidth(std::max(1.0f, size * 0.13f));
    c.setLineCap("round");
    c.setLineJoin("round");
    const float p = size * 0.18f;
    c.beginPath();
    c.moveTo(cx - s2 + p, cy - a);
    c.lineTo(cx - s2 + p, cy - s2 + p);
    c.lineTo(cx - a, cy - s2 + p);
    c.moveTo(cx + s2 - p, cy - a);
    c.lineTo(cx + s2 - p, cy - s2 + p);
    c.lineTo(cx + a, cy - s2 + p);
    c.moveTo(cx - s2 + p, cy + a);
    c.lineTo(cx - s2 + p, cy + s2 - p);
    c.lineTo(cx - a, cy + s2 - p);
    c.moveTo(cx + s2 - p, cy + a);
    c.lineTo(cx + s2 - p, cy + s2 - p);
    c.lineTo(cx + a, cy + s2 - p);
    c.stroke();
    c.setLineCap("butt");
    c.setLineJoin("miter");
}

void drawEyeIcon(Canvas2D& c, float cx, float cy, float size, const std::string& color) {
    c.setStrokeStyle(color);
    c.setLineWidth(std::max(1.0f, size * 0.13f));
    c.beginPath();
    c.moveTo(cx - size * 0.48f, cy);
    c.quadraticCurveTo(cx, cy - size * 0.54f, cx + size * 0.48f, cy);
    c.quadraticCurveTo(cx, cy + size * 0.54f, cx - size * 0.48f, cy);
    c.stroke();
    drawCircle(c, cx, cy, size * 0.14f, color);
}

void drawRocketIcon(Canvas2D& c, float cx, float cy, float size, const std::string& color) {
    c.setStrokeStyle(color);
    c.setLineWidth(std::max(1.1f, size * 0.13f));
    c.setLineJoin("round");
    c.setLineCap("round");
    c.beginPath();
    c.moveTo(cx, cy - size * 0.46f);
    c.quadraticCurveTo(cx + size * 0.32f, cy - size * 0.1f, cx + size * 0.25f, cy + size * 0.25f);
    c.lineTo(cx + size * 0.08f, cy + size * 0.16f);
    c.lineTo(cx - size * 0.08f, cy + size * 0.16f);
    c.lineTo(cx - size * 0.25f, cy + size * 0.25f);
    c.quadraticCurveTo(cx - size * 0.32f, cy - size * 0.1f, cx, cy - size * 0.46f);
    c.closePath();
    c.stroke();
    c.beginPath();
    c.moveTo(cx - size * 0.19f, cy + size * 0.25f);
    c.lineTo(cx - size * 0.32f, cy + size * 0.44f);
    c.moveTo(cx + size * 0.19f, cy + size * 0.25f);
    c.lineTo(cx + size * 0.32f, cy + size * 0.44f);
    c.stroke();
    c.setLineCap("butt");
    c.setLineJoin("miter");
}

void drawOrbitIcon(Canvas2D& c, float cx, float cy, float size, const std::string& color) {
    c.setStrokeStyle(color);
    c.setLineWidth(std::max(1.1f, size * 0.13f));
    c.beginPath();
    c.ellipse(cx, cy, size * 0.46f, size * 0.21f, -0.42f, 0.0f, kTau);
    c.stroke();
    c.beginPath();
    c.arc(cx, cy, size * 0.15f, 0.0f, kTau);
    c.stroke();
    c.setFillStyle(color);
    c.beginPath();
    c.arc(cx + size * 0.34f, cy - size * 0.28f, size * 0.07f, 0.0f, kTau);
    c.fill();
}

void drawBrandMark(Canvas2D& c, float cx, float cy, float r, float s) {
    c.save();
    c.setShadowColor("rgba(255, 122, 34, 0.26)");
    c.setShadowBlur(10.0f * s);
    drawCircle(c, cx, cy, r, "rgba(7, 9, 10, 0.78)");
    c.restore();
    c.setStrokeStyle("rgba(243, 238, 228, 0.22)");
    c.setLineWidth(1.0f * s);
    c.beginPath();
    c.arc(cx, cy, r * 0.92f, 0.0f, kTau);
    c.stroke();
    c.save();
    c.translate(cx, cy);
    c.rotate(-0.48f);
    c.setStrokeStyle("#ff9646");
    c.setLineWidth(std::max(1.3f, r * 0.11f));
    c.beginPath();
    c.ellipse(0.0f, 0.0f, r * 0.95f, r * 0.37f, 0.0f, 0.0f, kTau);
    c.stroke();
    c.rotate(1.18f);
    c.setStrokeStyle("rgba(154, 205, 243, 0.78)");
    c.setLineWidth(std::max(0.9f, r * 0.075f));
    c.beginPath();
    c.ellipse(0.0f, 0.0f, r * 0.82f, r * 0.30f, 0.0f, 0.0f, kTau);
    c.stroke();
    c.restore();
    drawCircle(c, cx, cy, r * 0.20f, "#f2ede3");
    drawCircle(c, cx + r * 0.86f, cy - r * 0.58f, r * 0.115f, "#ffb46b");
    c.save();
    c.setShadowColor("rgba(255, 183, 110, 0.28)");
    c.setShadowBlur(6.0f * s);
    drawCircle(c, cx + r * 0.86f, cy - r * 0.58f, r * 0.05f, "#ffce93");
    c.restore();
}

void drawTuningEye(Canvas2D& c, float cx, float cy, float r, bool green, bool alive) {
    const float glow = alive ? 1.0f : 0.45f;
    c.save();
    c.setShadowColor(green ? rgba(113, 249, 151, int(0.65f * glow * 255.0f)) : "rgba(255, 178, 86, 0.5)");
    c.setShadowBlur(r * 0.9f);
    drawCircle(c, cx, cy, r, "rgba(3, 5, 5, 0.95)");
    c.restore();
    CanvasGradient g = c.createRadialGradient(cx - r * 0.22f, cy - r * 0.28f, r * 0.12f, cx, cy, r);
    if (green) {
        g.addColorStop(0.0f, rgba(205, 255, 217, 0.95f * glow));
        g.addColorStop(0.30f, rgba(106, 242, 145, 0.85f * glow));
        g.addColorStop(0.74f, rgba(22, 116, 55, 0.62f * glow));
        g.addColorStop(1.0f, rgba(4, 18, 8, 0.95f));
    } else {
        g.addColorStop(0.0f, rgba(255, 235, 193, 0.95f * glow));
        g.addColorStop(0.42f, rgba(255, 170, 69, 0.80f * glow));
        g.addColorStop(1.0f, rgba(41, 18, 2, 0.96f));
    }
    c.beginPath();
    c.arc(cx, cy, r * 0.78f, 0.0f, kTau);
    c.setFillStyle(g);
    c.fill();
    // The dark shadow vane of a tuning indicator.
    c.beginPath();
    c.moveTo(cx, cy);
    c.arc(cx, cy, r * 0.83f, -1.15f, -0.14f);
    c.closePath();
    c.setFillStyle(rgba(2, 7, 4, 0.62f));
    c.fill();
    c.beginPath();
    c.arc(cx, cy, r * 0.78f, 0.0f, kTau);
    c.setStrokeStyle("rgba(4, 7, 6, 0.85)");
    c.setLineWidth(std::max(1.0f, r * 0.12f));
    c.stroke();
    drawLine(c, cx - r * 0.78f, cy - r * 0.16f, cx - r * 1.02f, cy - r * 0.16f, "rgba(255,255,255,0.16)", 0.8f);
}

// ---------------------------------------------------------------------------
// HUD implementation
// ---------------------------------------------------------------------------

} // namespace

struct Hud::Impl {
    int cssW = 1;
    int cssH = 1;
    float pixelScale = 1.0f;
    int texW = 2;
    int texH = 2;
    std::unique_ptr<Canvas2D> canvas;
    std::unique_ptr<Canvas2D> navball;
    std::unique_ptr<Canvas2D> profile;
    std::vector<uint8_t> pixels;
    std::vector<ButtonRect> buttons;
    std::vector<Rect> blocks;

    HudAction hoverAction = HudAction::None;
    int hoverParam = -1;
    HudAction pressedAction = HudAction::None;
    int pressedParam = -1;
    bool pointerDown = false;
    bool pointerOnUi = false;

    double nextDrawMs = 0.0;
    bool dirty = true;

    bool compact = false;
    float scale = 1.0f;
    double lastDrawMs = 0.0;

    void resize(int w, int h, float s);
    float interval(const HudFrame& f) const;
    void draw(const HudFrame& f);
    void drawChrome(const HudFrame& f);
    void drawBrand(const HudFrame& f, Rect r);
    void drawRack(const HudFrame& f, Rect r, bool compactRack);
    void drawExplore(const HudFrame& f);
    void drawDock(const HudFrame& f);
    void drawRestore(const HudFrame& f);
    void drawBoot(const HudFrame& f);
    void drawFlight(const HudFrame& f);
    void drawOrbit(const HudFrame& f);
    void drawMissionClock(const HudFrame& f, bool orbit);
    void drawStageStack(const HudFrame& f);
    void drawDataPanel(const HudFrame& f, bool orbit);
    void drawSpacePanel(const HudFrame& f);
    void drawLowerDeck(const HudFrame& f, bool orbit);
    void drawCompactDeck(const HudFrame& f, bool orbit);
    void drawDangerKey(const Rect& r, HudAction action, const std::string& label, bool orbit, bool compactKey);
    void drawResult(const HudFrame& f);
    void drawEvent(const HudFrame& f, float alpha, const std::string& title,
                   const std::string& detail, const std::string& type, bool orbitStyle);
    void drawToast(const HudFrame& f);

    bool isHover(HudAction action, int param) const {
        return hoverAction == action && hoverParam == param;
    }
    bool isPressed(HudAction action, int param) const {
        return pointerDown && pressedAction == action && pressedParam == param;
    }
    void invalidate() { dirty = true; }
    HudHit hit(float x, float y) const;
    void addBlock(const Rect& r);
    void addButton(const Rect& r, HudAction action, int param = -1);
    void addButtonIfEnabled(const Rect& r, HudAction action, int param, bool enabled);
};

void Hud::Impl::resize(int w, int h, float s) {
    cssW = std::max(2, w);
    cssH = std::max(2, h);
    pixelScale = std::max(0.5f, s);
    const int nw = std::max(2, int(std::lround(float(cssW) * pixelScale)));
    const int nh = std::max(2, int(std::lround(float(cssH) * pixelScale)));
    if (canvas && texW == nw && texH == nh) return;
    texW = nw;
    texH = nh;
    canvas = std::make_unique<Canvas2D>(texW, texH, true);
    if (!navball) navball = std::make_unique<Canvas2D>(360, 360);
    if (!profile) profile = std::make_unique<Canvas2D>(640, 360);
    buttons.clear();
    blocks.clear();
    hoverAction = HudAction::None;
    hoverParam = -1;
    pressedAction = HudAction::None;
    pressedParam = -1;
    pointerDown = false;
    pointerOnUi = false;
    dirty = true;
    nextDrawMs = 0.0;
}

float Hud::Impl::interval(const HudFrame& f) const {
    if (f.booting) return 1000.0f / 30.0f;
    if (f.flightMode || f.orbitControlMode) return 1000.0f / 30.0f;
    if (f.resultOpen) return 1000.0f / 20.0f;
    if (f.flightEventAlpha > 0.0f || f.orbitEventAlpha > 0.0f || f.toastAlpha > 0.0f) return 1000.0f / 20.0f;
    if (f.hudHidden) return 1000.0f / 2.0f;
    // Explore is mostly a static instrument plate; only the range clock
    // advances. A slower cadence avoids repainting a native-resolution HUD
    // at the old rate for no visual gain. Input and state changes still
    // invalidate immediately.
    return 1000.0f / 2.0f;
}

void Hud::Impl::addBlock(const Rect& r) { blocks.push_back(r); }

void Hud::Impl::addButton(const Rect& r, HudAction action, int param) {
    buttons.push_back(ButtonRect{r, action, param});
}

void Hud::Impl::addButtonIfEnabled(const Rect& r, HudAction action, int param, bool enabled) {
    if (enabled) addButton(r, action, param);
}

HudHit Hud::Impl::hit(float x, float y) const {
    for (auto it = buttons.rbegin(); it != buttons.rend(); ++it) {
        if (hitRect(it->rect, x, y)) {
            return HudHit{it->action, it->param, true};
        }
    }
    for (auto it = blocks.rbegin(); it != blocks.rend(); ++it) {
        if (hitRect(*it, x, y)) return HudHit{HudAction::None, -1, true};
    }
    return HudHit{};
}

void Hud::Impl::draw(const HudFrame& f) {
    if (!canvas) return;
    Canvas2D& c = *canvas;
    c.resetTransform();
    c.setGlobalAlpha(1.0f);
    c.setShadowBlur(0.0f);
    c.setShadowOffset(0.0f, 0.0f);
    c.setTextAlign("left");
    c.setTextBaseline("alphabetic");
    c.setLetterSpacing(0.0f);
    c.clearRect(0.0f, 0.0f, float(texW), float(texH));

    c.save();
    c.scale(pixelScale, pixelScale);

    buttons.clear();
    blocks.clear();

    compact = cssW < 900;
    if (compact) {
        scale = clampf(float(cssW) / 390.0f, 0.72f, 1.35f);
        if (cssH < 620) scale *= clampf(float(cssH) / 620.0f, 0.68f, 1.0f);
    } else {
        // Keep the cockpit out of the scene's way, but give instrument labels
        // a real physical size: 1440-wide displays land at 0.857 rather than
        // the old 0.758, and large displays cap at 1.15 instead of 1.0.
        scale = clampf(std::min(float(cssW) / 1680.0f, float(cssH) / 1050.0f), 0.72f, 1.15f);
    }

    if (f.booting) {
        drawBoot(f);
    } else if (f.hudHidden) {
        drawRestore(f);
    } else if (f.resultOpen) {
        drawChrome(f);
        if (f.flightMode) drawFlight(f);
        drawResult(f);
    } else if (f.flightMode) {
        drawChrome(f);
        drawFlight(f);
    } else if (f.orbitControlMode) {
        drawChrome(f);
        drawOrbit(f);
    } else {
        drawChrome(f);
        drawExplore(f);
        drawDock(f);
    }

    if (f.toastAlpha > 0.0f) drawToast(f);

    c.restore();
    pixels = c.getPixels();
    lastDrawMs = f.nowMs;
    dirty = false;
    nextDrawMs = f.nowMs + double(interval(f));
}

void Hud::Impl::drawChrome(const HudFrame& f) {
    const float s = scale;
    const bool compactMode = compact;
    const float pad = (compactMode ? 8.0f : 16.0f) * s;
    const float top = (compactMode ? 8.0f : 14.0f) * s;
    const bool flightish = f.flightMode || f.orbitControlMode;
    if (!flightish) {
        const Rect brand{pad, top, (compactMode ? 130.0f : 210.0f) * s, (compactMode ? 34.0f : 44.0f) * s};
        drawBrand(f, brand);
    }
    const float rackW = flightish ? ((compactMode ? 105.0f : 150.0f) * s)
                                  : (compactMode ? 186.0f : 510.0f) * s;
    const float rackH = flightish ? (compactMode ? 34.0f : 34.0f) * s
                                  : (compactMode ? 34.0f : 58.0f) * s;
    const Rect rack{cssW - pad - rackW, top, rackW, rackH};
    drawRack(f, rack, flightish || compactMode);
}

void Hud::Impl::drawBrand(const HudFrame& f, Rect r) {
    const float s = scale;
    glassPanel(*canvas, r, 6.0f * s, false, 2.0f * s, s, false);
    const float markR = (compact ? 10.0f : 14.0f) * s;
    drawBrandMark(*canvas, r.x + markR + 9.0f * s, r.y + r.h * 0.5f, markR, s);
    const float tx = r.x + (compact ? 26.0f : 38.0f) * s;
    const float namePx = (compact ? 11.5f : 16.5f) * s;
    drawText(*canvas, "LONG ASCENT", tx, r.y + r.h * 0.46f, "Barlow Condensed", namePx, 700,
             "#f0eadf", "left", "middle", 1.0f * s);
    if (!compact) {
        const bool orbit = f.sceneId == "orbit";
        drawText(*canvas, orbit ? "ROCKET POD \xC2\xB7 EARTH ORBIT" : "MERIDIAN LAUNCH COMPLEX",
                 tx, r.y + r.h * 0.74f, "IBM Plex Mono", 7.2f * s, 500, "rgba(205, 198, 183, 0.72)",
                 "left", "middle", 0.7f * s);
    } else {
        // Compact mode keeps a tiny live indicator beside the name.
        drawCircle(*canvas, r.x + r.w - 9.0f * s, r.y + r.h * 0.53f, 1.8f * s,
                   f.paused ? "#ffb04a" : "#7df09a");
    }
    addBlock(r);
}

void Hud::Impl::drawRack(const HudFrame& f, Rect r, bool compactRack) {
    const float s = scale;
    Canvas2D& c = *canvas;
    const bool flightish = f.flightMode || f.orbitControlMode;
    if (flightish && !compact) {
        // Flight chrome is only a live signal and three small icon keys.
        fillRound(c, r, 7.0f * s, "rgba(5, 9, 11, 0.26)");
        strokeRound(c, r, 7.0f * s, "rgba(255, 255, 255, 0.09)", 0.9f * s);
        addBlock(r);
        const float pad = 8.0f * s;
        const float cy = r.y + r.h * 0.5f;
        const float keyH = r.h - 8.0f * s;
        const float keyGap = 4.0f * s;
        const float live = !f.paused;
        drawCircle(c, r.x + pad + 3.0f * s, cy, 2.0f * s,
                   f.paused ? "#ffb04a" : (f.orbitControlMode ? "#87ccfa" : "#ff9a45"));
        drawText(c, f.paused ? "HELD" : upper(f.statusLabel), r.x + pad + 9.0f * s, cy,
                 "Barlow Condensed", 11.5f * s, 600,
                 live ? "#eee7d9" : "#ffb45f", "left", "middle", 0.5f * s);
        const HudAction actions[3] = {HudAction::Pause, HudAction::Fullscreen, HudAction::HideHud};
        const float x0 = r.x + r.w - pad - (3.0f * keyH + 2.0f * keyGap);
        for (int i = 0; i < 3; ++i) {
            Rect kr{x0 + float(i) * (keyH + keyGap), r.y + 4.0f * s, keyH, keyH};
            const bool hover = isHover(actions[i], -1);
            const bool pressed = isPressed(actions[i], -1);
            drawButtonFace(c, kr, 3.0f * s, false, hover, pressed, false, s);
            const float cx = kr.x + kr.w * 0.5f;
            if (actions[i] == HudAction::Pause) drawPauseIcon(c, cx, cy, 7.0f * s, f.paused, "#2b261d");
            else if (actions[i] == HudAction::Fullscreen) drawFullscreenIcon(c, cx, cy, 8.0f * s, "#2b261d");
            else drawEyeIcon(c, cx, cy, 8.0f * s, "#2b261d");
            addButton(kr, actions[i]);
        }
        return;
    }
    glassPanel(c, r, 8.0f * s, false, 2.0f * s, s, false);
    addBlock(r);
    (void)compactRack;

    if (compact) {
        // Tiny rack: scene keys (explore) or live indicator (flight), then the
        // three round mechanical keys.
        const float keyH = r.h - 12.0f * s;
        const float y = r.y + 6.0f * s;
        float x = r.x + 9.0f * s;
        if (!flightish) {
            const float kw = 39.0f * s;
            const bool sphere = f.sceneId == "orbit";
            Rect mer{x, y, kw, keyH};
            Rect orb{x + kw + 3.0f * s, y, kw, keyH};
            for (int i = 0; i < 2; ++i) {
                Rect kr = i == 0 ? mer : orb;
                const bool active = (i == 0) != sphere;
                const HudAction action = i == 0 ? HudAction::SceneMeridian : HudAction::SceneOrbit;
                const bool hover = isHover(action, -1);
                const bool pressed = isPressed(action, -1);
                drawButtonFace(c, kr, 4.0f * s, active, hover, pressed, false, s);
                drawText(c, i == 0 ? "MER" : "ORB", kr.x + kr.w * 0.5f, kr.y + kr.h * 0.52f,
                         "Barlow Condensed", 10.2f * s, 600, active ? "#3a1802" : "#28241c",
                         "center", "middle", 0.8f * s);
                addButton(kr, action);
            }
            x += kw * 2.0f + 3.0f * s + 6.0f * s;
        } else {
            drawCircle(c, x + 5.0f * s, r.y + r.h * 0.5f, 2.6f * s,
                       f.paused ? "#ffb04a" : (f.orbitControlMode ? "#87ccfa" : "#ff9a45"));
            x += 14.0f * s;
        }
        const HudAction actions[3] = {HudAction::Pause, HudAction::Fullscreen, HudAction::HideHud};
        for (int i = 0; i < 3; ++i) {
            const float kw = (r.x + r.w - 6.0f * s - x - 4.0f * s) / 3.0f;
            Rect kr{x + i * (kw + 2.0f * s), y, kw, keyH};
            const bool hover = isHover(actions[i], -1);
            const bool pressed = isPressed(actions[i], -1);
            drawButtonFace(c, kr, 4.0f * s, false, hover, pressed, false, s);
            const float cx = kr.x + kr.w * 0.5f;
            const float cy = kr.y + kr.h * 0.5f;
            if (actions[i] == HudAction::Pause) {
                drawPauseIcon(c, cx, cy, 9.0f * s, f.paused, "#2b261d");
            } else if (actions[i] == HudAction::Fullscreen) {
                drawFullscreenIcon(c, cx, cy, 10.0f * s, "#2b261d");
            } else {
                drawEyeIcon(c, cx, cy, 10.0f * s, "#2b261d");
            }
            addButton(kr, actions[i]);
        }
        return;
    }

    // Full rack layout. Each group has a tiny caption and one physical control.
    const float pad = 8.0f * s;
    const float gap = 8.0f * s;
    const float labelY = r.y + 14.0f * s;
    const float controlY = r.y + 21.0f * s;
    const float controlH = r.h - 29.0f * s;
    const float labelPx = 8.2f * s;
    const std::string labelColor = "rgba(197, 190, 176, 0.72)";

    float x = r.x + pad;
    const float sceneW = 104.0f * s;
    if (!flightish) {
        drawText(c, "SCENE", x, labelY, "IBM Plex Mono", labelPx, 500, labelColor, "left", "alphabetic", 1.0f * s);
        const float keyW = (sceneW - 4.0f * s) * 0.5f;
        for (int i = 0; i < 2; ++i) {
            Rect kr{x + i * (keyW + 4.0f * s), controlY, keyW, controlH};
            const bool active = (i == 0) != (f.sceneId == "orbit");
            const HudAction action = i == 0 ? HudAction::SceneMeridian : HudAction::SceneOrbit;
            const bool hover = isHover(action, -1);
            const bool pressed = isPressed(action, -1);
            drawButtonFace(c, kr, 3.0f * s, active, hover, pressed, false, s);
            drawText(c, i == 0 ? "MERIDIAN" : "ORBIT", kr.x + kr.w * 0.5f, kr.y + kr.h * 0.52f,
                     "Barlow Condensed", 10.2f * s, 600, active ? "#381602" : "#29241b",
                     "center", "middle", 0.4f * s);
            addButton(kr, action);
        }
        x += sceneW + gap;
    }

    {
        // Signal / status window.
        const float statusW = 100.0f * s;
        drawText(c, "SIGNAL", x, labelY, "IBM Plex Mono", labelPx, 500, labelColor, "left", "alphabetic", 1.0f * s);
        Rect sr{x, controlY, statusW, controlH};
        const bool live = !f.paused;
        drawTuningEye(c, sr.x + 11.0f * s, sr.y + sr.h * 0.5f, 8.0f * s, live, live);
        drawText(c, fitText(c, f.paused ? "HELD" : upper(f.statusLabel), "Barlow Condensed",
                            12.5f * s, 600, statusW - 26.0f * s, 0.6f * s),
                 sr.x + 23.0f * s, sr.y + sr.h * 0.5f, "Barlow Condensed", 12.5f * s, 600,
                 live ? "#e9e2d4" : "#ffb45f", "left", "middle", 0.6f * s);
        x += statusW + gap;
    }
    if (!flightish) {
        // Drift toggle.
        const float driftW = 68.0f * s;
        drawText(c, "DRIFT", x, labelY, "IBM Plex Mono", labelPx, 500, labelColor, "left", "alphabetic", 1.0f * s);
        Rect tr{x, controlY, driftW, controlH};
        const float slotW = 26.0f * s;
        const float slotH = 12.0f * s;
        const float sx = tr.x + 4.0f * s;
        const float sy = tr.y + (tr.h - slotH) * 0.5f;
        fillRound(c, Rect{sx, sy, slotW, slotH}, slotH * 0.5f, "rgba(0, 0, 0, 0.78)");
        strokeRound(c, Rect{sx, sy, slotW, slotH}, slotH * 0.5f, "rgba(255, 255, 255, 0.16)", 0.8f * s);
        const float lx = f.autoCamera ? sx + slotW - 2.5f * s : sx + 2.5f * s;
        c.save();
        c.setShadowColor("rgba(0, 0, 0, 0.55)");
        c.setShadowBlur(4.0f * s);
        c.setShadowOffset(0.0f, 1.5f * s);
        drawCircle(c, lx, sy + slotH * 0.5f, 7.0f * s, "#f3eee4");
        c.restore();
        drawCircle(c, lx, sy + slotH * 0.5f, 3.0f * s, f.autoCamera ? "#ff9a3e" : "#39342b");
        drawText(c, f.autoCamera ? "ON" : "OFF", tr.x + 37.0f * s, tr.y + tr.h * 0.52f,
                  "IBM Plex Mono", 8.2f * s, 500, "rgba(219, 211, 195, 0.82)", "left", "middle");
        addButton(tr, HudAction::Auto);
        x += driftW + gap;

        // Graphics knob.
        const float qualityW = 94.0f * s;
        drawText(c, "GRAPHICS", x, labelY, "IBM Plex Mono", labelPx, 500, labelColor, "left", "alphabetic", 1.0f * s);
        const float kr = 11.0f * s;
        const float kx = x + kr + 6.0f * s;
        const float ky = controlY + controlH * 0.5f;
        const int order = f.qualityLabel == "High" ? 0 : (f.qualityLabel == "Balanced" ? 1 :
                           (f.qualityLabel == "Performance" ? 2 : 3));
        const float angle = -2.2f + float(order) * 1.42f;
        c.save();
        c.setShadowColor("rgba(0, 0, 0, 0.5)");
        c.setShadowBlur(4.0f * s);
        c.setShadowOffset(0.0f, 2.0f * s);
        CanvasGradient knob = c.createRadialGradient(kx - kr * 0.35f, ky - kr * 0.35f, kr * 0.1f, kx, ky, kr);
        knob.addColorStop(0.0f, "#fcf8ef");
        knob.addColorStop(0.55f, "#dcd5c8");
        knob.addColorStop(1.0f, "#8b857b");
        c.beginPath();
        c.arc(kx, ky, kr, 0.0f, kTau);
        c.setFillStyle(knob);
        c.fill();
        c.restore();
        c.setStrokeStyle("rgba(8, 9, 9, 0.7)");
        c.setLineWidth(1.0f * s);
        c.beginPath();
        c.arc(kx, ky, kr, 0.0f, kTau);
        c.stroke();
        c.save();
        c.translate(kx, ky);
        c.rotate(angle);
        drawLine(c, 0.0f, -kr * 0.72f, 0.0f, -kr * 0.15f, "#2d2922", 2.0f * s);
        c.restore();
        drawText(c, upper(f.qualityLabel), x + 2.0f * kr + 9.0f * s, ky, "Barlow Condensed", 11.5f * s, 600,
                 "#eee7d9", "left", "middle", 0.5f * s);
        addButton(Rect{x, controlY, qualityW, controlH}, HudAction::Quality);
        x += qualityW + gap;
    }

    // Pause / fullscreen / hide key bank.
    const float keyGap = 6.0f * s;
    const float keyW = 28.0f * s;
    const HudAction actions[3] = {HudAction::Pause, HudAction::Fullscreen, HudAction::HideHud};
    const char* captions[3] = {"HOLD", "FULL", "HIDE"};
    for (int i = 0; i < 3; ++i) {
        Rect kr{x + i * (keyW + keyGap), controlY, keyW, controlH};
        const bool hover = isHover(actions[i], -1);
        const bool pressed = isPressed(actions[i], -1);
        drawButtonFace(c, kr, 3.0f * s, false, hover, pressed, false, s);
        const float cx = kr.x + kr.w * 0.5f;
        const float cy = kr.y + kr.h * 0.5f;
        if (actions[i] == HudAction::Pause) drawPauseIcon(c, cx, cy, 8.0f * s, f.paused, "#2b261d");
        else if (actions[i] == HudAction::Fullscreen) drawFullscreenIcon(c, cx, cy, 9.0f * s, "#2b261d");
        else drawEyeIcon(c, cx, cy, 9.0f * s, "#2b261d");
        addButton(kr, actions[i]);
    }
    (void)captions;
}

void Hud::Impl::drawExplore(const HudFrame& f) {
    if (!f.currentPreset) return;
    const float s = scale;
    Canvas2D& c = *canvas;
    const float pad = (compact ? 8.0f : 16.0f) * s;
    const float top = (compact ? 8.0f : 14.0f) * s;
    const bool orbit = f.sceneId == "orbit";
    const float rim = 2.0f * s;
    const float innerPad = (compact ? 8.0f : 10.0f) * s;
    const Rect card{pad, top + (compact ? 40.0f : 50.0f) * s,
                    (compact ? float(cssW) - pad * 2.0f : 360.0f * s), 10.0f * s};

    // Compute the height from the wrapped copy so both explore plates breathe.
    const float availableW = card.w - rim * 2.0f - innerPad * 2.0f;
    const std::string title = upper(f.currentPreset->title);
    const float titlePx = (compact ? 26.0f : 32.0f) * s;
    const float subPx = (compact ? 10.5f : 11.5f) * s;
    const float tunerH = (compact ? 78.0f : 84.0f) * s;
    const float buttonH = (compact ? 42.0f : 48.0f) * s;
    const bool hasCredit = orbit && !f.currentPreset->subtitle.empty();
    const std::vector<std::string> subLines = wrapText(c, f.currentPreset->subtitle, "Barlow", subPx, 500,
                                                       availableW, 2);
    const std::vector<std::string> creditLines = hasCredit
        ? wrapText(c, "Earth imagery: NASA Blue Marble & Black Marble \xC2\xB7 clouds: Solar System Scope (CC BY 4.0)",
                   "IBM Plex Mono", (compact ? 6.2f : 6.8f) * s, 500, availableW, 2)
        : std::vector<std::string>();

    const float lineHSub = subPx * 1.32f;
    const float creditPx = (compact ? 6.2f : 6.8f) * s;
    const float lineHCredit = creditPx * 1.35f;
    const float titleH = titlePx * 1.04f;
    const float titleGap = (compact ? 5.0f : 7.0f) * s;
    const float buttonGap = (compact ? 8.0f : 10.0f) * s;
    const float creditGap = (compact ? 5.0f : 6.0f) * s;
    const float cardH = rim * 2.0f + innerPad * 2.0f + tunerH + (compact ? 10.0f : 12.0f) * s +
                        titleH + titleGap + subLines.size() * lineHSub +
                        (creditLines.empty() ? 0.0f : creditGap + creditLines.size() * lineHCredit) +
                        buttonGap + buttonH + (compact ? 2.0f : 2.0f) * s;
    Rect body = card;
    body.h = cardH;

    glassPanel(c, body, 8.0f * s, true, rim, s, false);
    addBlock(body);

    float y = body.y + rim + innerPad;
    Rect tuner{body.x + rim + innerPad, y, body.w - rim * 2.0f - innerPad * 2.0f, tunerH};
    drawGlassWindow(c, tuner, 4.0f * s, s, false);
    addBlock(tuner);
    // Kicker row.
    const float kickerX = tuner.x + 8.0f * s;
    const float kickerY = tuner.y + (compact ? 9.0f : 10.0f) * s;
    drawLine(c, kickerX, kickerY, kickerX + (compact ? 11.0f : 14.0f) * s, kickerY, "#ff8f3f", 1.4f * s);
    const float kickerPx = (compact ? 6.8f : 7.6f) * s;
    const float badgeTextPx = (compact ? 4.8f : 6.8f) * s;
    const float badgeW = compact ? 0.0f : std::min(120.0f * s,
        textWidth(c, upper(f.currentPreset->badge), "IBM Plex Mono", badgeTextPx, 500, 0.05f * badgeTextPx) + 16.0f * s);
    const bool showBadge = !compact;
    const float kickerMax = tuner.w - 18.0f * s - (showBadge ? badgeW + 8.0f * s : 0.0f);
    const std::string kicker = fitText(c, upper(f.currentPreset->kicker), "IBM Plex Mono", kickerPx, 500,
                                      kickerMax, 0.1f * kickerPx);
    drawText(c, kicker, kickerX + 8.0f * s, kickerY + 0.2f * s, "IBM Plex Mono", kickerPx, 500,
             "#c1b9a9", "left", "middle", 0.08f * kickerPx);
    if (showBadge) {
        Rect badge{tuner.x + tuner.w - badgeW - 7.0f * s, tuner.y + 5.0f * s, badgeW, 18.0f * s};
        drawButtonFace(c, badge, 1.5f * s, true, false, false, orbit, s);
        drawCircle(c, badge.x + 6.0f * s, badge.y + badge.h * 0.5f, 1.5f * s, "rgba(27, 14, 3, 0.8)");
        drawText(c, upper(f.currentPreset->badge), badge.x + 11.0f * s, badge.y + badge.h * 0.52f,
                 "IBM Plex Mono", badgeTextPx, 500, "#251505", "left", "middle", 0.05f * badgeTextPx);
    }
    // Main readout label/meta.
    const float tubeW = (compact ? 16.0f : 16.0f) * s;
    const float tubeH = (compact ? 26.0f : 26.0f) * s;
    const float tubeY = tuner.y + (compact ? 22.0f : 24.0f) * s;
    const float metaX = tuner.x + 8.0f * s;
    drawText(c, orbit ? "ORBIT CLOCK" : "RANGE CLOCK", metaX, tubeY + tubeH * 0.28f,
             "IBM Plex Mono", (compact ? 6.4f : 7.4f) * s, 500, "#c5bdac", "left", "middle",
             0.08f * (compact ? 6.4f : 7.4f) * s);
    drawText(c, "SER. 07 \xC2\xB7 NEON 180 V", metaX, tubeY + tubeH * 0.68f, "IBM Plex Mono",
             (compact ? 5.6f : 6.2f) * s, 500, "rgba(166, 157, 141, 0.8)", "left", "middle",
             0.04f * (compact ? 5.6f : 6.2f) * s);
    if (!compact) {
        drawText(c, "RANGE", tuner.x + tuner.w * 0.50f, tubeY + tubeH * 0.28f, "IBM Plex Mono", 6.0f * s, 500,
                 "rgba(161, 153, 138, 0.7)", "left", "middle");
    }
    const std::string range = "T+" + formatClock(double(f.sceneTime));
    drawNixieBank(c, tuner.x + tuner.w - 9.0f * s, tubeY, tubeW, tubeH, range, 4, true, s, "T+");
    // Instrument scale under the tubes.
    const float scaleY = tuner.y + tuner.h - (compact ? 11.0f : 12.0f) * s;
    const float scaleX0 = tuner.x + 8.0f * s;
    const float scaleX1 = tuner.x + tuner.w - 8.0f * s;
    drawLine(c, scaleX0, scaleY, scaleX1, scaleY, "rgba(211, 202, 184, 0.16)", 0.8f * s);
    for (int i = 0; i <= 12; ++i) {
        const float sx = scaleX0 + (scaleX1 - scaleX0) * float(i) / 12.0f;
        const float tickH = (i % 3 == 0 ? 3.4f : 1.8f) * s;
        drawLine(c, sx, scaleY, sx, scaleY - tickH, "rgba(211, 202, 184, 0.44)", 0.8f * s);
    }
    const char* scaleLabels[5] = {"00", "15", "30", "45", "60"};
    for (int i = 0; i < 5; ++i) {
        drawText(c, scaleLabels[i], scaleX0 + (scaleX1 - scaleX0) * float(i) / 4.0f, scaleY + 6.0f * s,
                  "IBM Plex Mono", (compact ? 6.0f : 6.4f) * s, 500, "rgba(161, 152, 136, 0.84)",
                  "center", "middle");
    }

    y += tunerH + (compact ? 10.0f : 12.0f) * s;
    // Headline.
    drawText(c, title, body.x + rim + innerPad, y + titlePx * 0.06f, "Barlow Condensed", titlePx, 600,
             "#f1ebdf", "left", "top", -0.3f * s);
    y += titleH + titleGap;

    // Body copy.
    for (size_t i = 0; i < subLines.size(); ++i) {
        drawText(c, subLines[i], body.x + rim + innerPad, y + subPx * 0.5f, "Barlow", subPx, 500,
                 "rgba(228, 220, 205, 0.70)", "left", "middle", 0.0f);
        y += lineHSub;
    }
    if (!creditLines.empty()) {
        y += creditGap;
        for (size_t i = 0; i < creditLines.size(); ++i) {
            drawText(c, creditLines[i], body.x + rim + innerPad, y + creditPx * 0.5f, "IBM Plex Mono", creditPx, 500,
                     "rgba(163, 154, 138, 0.60)", "left", "middle", 0.02f * creditPx);
            y += lineHCredit;
        }
    }
    // Launch key.
    Rect button{body.x + rim + innerPad, body.y + body.h - rim - innerPad - buttonH,
                availableW, buttonH};
    const bool hover = isHover(orbit ? HudAction::OrbitPilot : HudAction::Launch, -1);
    const bool pressed = isPressed(orbit ? HudAction::OrbitPilot : HudAction::Launch, -1);
    Rect key{button.x + 2.0f * s, button.y + 2.0f * s, button.w - 4.0f * s, button.h - 4.0f * s};
    drawButtonFace(c, key, 3.0f * s, true, hover, pressed, orbit, s);
    const std::string label = orbit ? "PILOT RP-01" : "LAUNCH LONG ASCENT 07";
    const std::string sub = orbit ? "ORBITAL CONTROL \xC2\xB7 TAKE THE STICK" : "MANUAL FLIGHT \xC2\xB7 SPACE TO IGNITE";
    const float cx = key.x + 24.0f * s;
    drawCircle(c, cx, key.y + key.h * 0.5f, 12.0f * s, "rgba(45, 20, 3, 0.18)");
    if (orbit) drawOrbitIcon(c, cx, key.y + key.h * 0.5f, 20.0f * s, "rgba(9, 28, 42, 0.82)");
    else drawRocketIcon(c, cx, key.y + key.h * 0.5f, 20.0f * s, "rgba(45, 20, 3, 0.86)");
    drawText(c, label, key.x + 44.0f * s, key.y + key.h * 0.44f, "Barlow Condensed", (compact ? 14.5f : 16.5f) * s, 600,
             orbit ? "#071a29" : "#261303", "left", "middle", 0.6f * s);
    drawText(c, sub, key.x + 44.0f * s, key.y + key.h * 0.75f, "IBM Plex Mono", (compact ? 6.2f : 7.2f) * s, 500,
             orbit ? "rgba(12, 44, 64, 0.72)" : "rgba(64, 28, 4, 0.68)", "left", "middle", 0.02f * 5.0f * s);
    drawText(c, "\xE2\x86\x92", key.x + key.w - 16.0f * s, key.y + key.h * 0.5f, "Barlow Condensed",
             18.0f * s, 600, orbit ? "#0b2c43" : "#271403", "center", "middle");
    addButtonIfEnabled(button, orbit ? HudAction::OrbitPilot : HudAction::Launch, -1, true);
}

void Hud::Impl::drawDock(const HudFrame& f) {
    if (!f.presets || f.presets->empty()) return;
    const float s = scale;
    Canvas2D& c = *canvas;
    const float pad = (compact ? 8.0f : 16.0f) * s;
    const float bottom = (compact ? 8.0f : 10.0f) * s;
    const int count = int(f.presets->size());
    const float keyW = (compact ? 36.0f : 54.0f) * s;
    const float keyGap = (compact ? 3.0f : 4.0f) * s;
    const float buttonH = (compact ? 26.0f : 28.0f) * s;
    const float dockW = float(count) * keyW + float(count - 1) * keyGap + (compact ? 8.0f : 12.0f) * s;
    const float dockH = buttonH + (compact ? 8.0f : 12.0f) * s;
    Rect dock{pad, cssH - bottom - dockH, dockW, dockH};
    glassPanel(c, dock, 5.0f * s, false, 2.0f * s, s, false);
    addBlock(dock);
    const float y = dock.y + (dock.h - buttonH) * 0.5f;
    for (int i = 0; i < count; ++i) {
        const CameraPreset& preset = (*f.presets)[size_t(i)];
        Rect key{dock.x + (compact ? 4.0f : 6.0f) * s + float(i) * (keyW + keyGap), y, keyW, buttonH};
        const bool active = f.currentPreset && f.currentPreset->id == preset.id;
        const bool isCamera = !f.orbitControlMode;
        const HudAction action = HudAction::CameraPreset;
        const bool hover = isHover(action, i);
        const bool pressed = isPressed(action, i);
        drawButtonFace(c, key, 3.0f * s, active, hover, pressed, false, s);
        char num[2] = {char('1' + i), '\0'};
        if (compact) {
            drawText(c, num, key.x + key.w * 0.5f, key.y + key.h * 0.5f, "IBM Plex Mono", 9.2f * s, 500,
                     active ? "#351502" : "#3a3327", "center", "middle");
        } else {
            drawText(c, num, key.x + 6.0f * s, key.y + key.h * 0.52f, "IBM Plex Mono", 6.2f * s, 500,
                     active ? "#351502" : "#655b49", "left", "middle");
            drawText(c, fitText(c, preset.label, "Barlow Condensed", 11.5f * s, 600, keyW - 12.0f * s, 0.25f * s),
                     key.x + key.w * 0.5f + 4.0f * s, key.y + key.h * 0.52f,
                     "Barlow Condensed", 11.5f * s, 600, active ? "#311302" : "#2b251b", "center", "middle", 0.25f * s);
        }
        addButton(key, action, i);
        (void)isCamera;
    }

    // Meridian explore can open the projected-ascent map without entering
    // flight control. Orbit explore already has the dedicated Map camera tab.
    if (f.sceneId != "orbit") {
        const float mapGap = (compact ? 4.0f : 8.0f) * s;
        const float mapW = (compact ? 64.0f : 92.0f) * s;
        Rect mapKey{dock.x + dock.w + mapGap, y, mapW, buttonH};
        if (mapKey.x + mapKey.w <= float(cssW) - pad) {
            const bool hover = isHover(HudAction::OrbitMap, -1);
            const bool pressed = isPressed(HudAction::OrbitMap, -1);
            drawButtonFace(c, mapKey, 3.0f * s, f.orbitMapMode, hover, pressed, false, s);
            drawText(c, compact ? "M MAP" : "M  ORBIT MAP", mapKey.x + mapKey.w * 0.5f,
                     mapKey.y + mapKey.h * 0.52f, "Barlow Condensed", (compact ? 9.2f : 11.0f) * s,
                     600, "#241f17", "center", "middle", 0.3f * s);
            addButton(mapKey, HudAction::OrbitMap);
        }
    }

}

void Hud::Impl::drawRestore(const HudFrame& f) {
    const float s = scale;
    Canvas2D& c = *canvas;
    Rect key{cssW - (compact ? 30.0f : 42.0f) * s, (compact ? 8.0f : 14.0f) * s,
             (compact ? 22.0f : 26.0f) * s, (compact ? 22.0f : 26.0f) * s};
    glassPanel(c, key, 4.0f * s, false, 2.0f * s, s, false);
    addBlock(key);
    const bool hover = isHover(HudAction::RestoreHud, -1);
    const bool pressed = isPressed(HudAction::RestoreHud, -1);
    drawButtonFace(c, key, 2.5f * s, false, hover, pressed, false, s);
    drawEyeIcon(c, key.x + key.w * 0.5f, key.y + key.h * 0.5f, 9.0f * s, "#2b261d");
    addButton(key, HudAction::RestoreHud);
    drawText(c, "H", key.x - 6.0f * s, key.y + key.h * 0.52f, "IBM Plex Mono", 5.4f * s, 500,
             "rgba(221, 213, 197, 0.62)", "right", "middle");
    (void)f;
}

void Hud::Impl::drawMissionClock(const HudFrame& f, bool orbit) {
    const float s = scale;
    Canvas2D& c = *canvas;
    const float pad = (compact ? 8.0f : 16.0f) * s;
    const float top = (compact ? 8.0f : 14.0f) * s;
    const float panelW = compact ? std::min(float(cssW) - pad * 2.0f, 220.0f * s) : kClockW * s;
    const float panelH = (compact ? 42.0f : kClockH) * s;
    Rect r{pad, top, panelW, panelH};
    glassPanel(c, r, 5.0f * s, false, 2.0f * s, s, false);
    addBlock(r);
    const std::string tag = orbit ? "ORBIT \xC2\xB7 MET" : "MET";
    drawText(c, tag, r.x + (compact ? 8.0f : 10.0f) * s, r.y + (compact ? 9.0f : 10.5f) * s,
             "IBM Plex Mono", (compact ? 6.8f : 8.0f) * s, 500,
             "rgba(198, 190, 175, 0.72)", "left", "middle", 0.7f * s);
    const double mission = orbit ? (f.orbit ? double(f.orbit->missionTime()) : 0.0) : double(f.flight.missionTime);
    const float tubeW = (compact ? 10.5f : 13.0f) * s;
    const float tubeH = (compact ? 22.0f : 28.0f) * s;
    const float bankY = r.y + (compact ? 14.0f : 19.0f) * s;
    drawNixieBank(c, r.x + (compact ? 8.0f : 10.0f) * s, bankY, tubeW, tubeH,
                  "T+" + formatClock(mission), 4, false, s, "T+");
    std::string phase;
    if (orbit) {
        phase = f.orbit && f.orbit->engineOn() && f.orbit->throttle() > 0.002f
                    ? std::string("BURN")
                    : (f.orbit && f.orbit->timeWarp() > 1.001f ? std::string("WARP")
                                                                : std::string("COAST"));
    } else if (f.flight.timeWarp > 1.001f) {
        phase = "WARP \xC3\x97" + std::to_string(roundLong(f.flight.timeWarp));
    } else {
        phase = f.flight.phase;
    }
    phase = upper(phase);
    const float phaseW = (compact ? 78.0f : 100.0f) * s;
    const float phaseH = (compact ? 22.0f : 28.0f) * s;
    Rect pr{r.x + r.w - phaseW - 6.0f * s, r.y + (r.h - phaseH) * 0.5f, phaseW, phaseH};
    const float phasePx = (compact ? 6.8f : 8.2f) * s;
    fillRound(c, pr, 3.0f * s, "rgba(4, 7, 9, 0.62)");
    strokeRound(c, pr, 3.0f * s, orbit ? "rgba(117, 191, 242, 0.42)" : "rgba(255, 149, 58, 0.55)", 1.0f * s);
    if (!f.paused) {
        c.save();
        c.setShadowColor(orbit ? "rgba(72, 163, 230, 0.42)" : "rgba(255, 112, 22, 0.4)");
        c.setShadowBlur(4.0f * s);
        strokeRound(c, pr, 3.0f * s, orbit ? "rgba(125, 198, 247, 0.42)" : "rgba(255, 162, 76, 0.42)", 1.4f * s);
        c.restore();
    }
    const std::string phaseLabel = fitText(c, phase, "IBM Plex Mono", phasePx, 500, pr.w - 10.0f * s, 0.08f * phasePx);
    drawText(c, phaseLabel, pr.x + pr.w * 0.5f, pr.y + pr.h * 0.52f, "IBM Plex Mono", phasePx, 500,
             f.paused ? "#e7ab61" : (orbit ? "#b9e2ff" : "#ffc482"), "center", "middle", 0.08f * phasePx);
}

void Hud::Impl::drawStageStack(const HudFrame& f) {
    if (compact || !f.hasFlight) return;
    const float s = scale;
    Canvas2D& c = *canvas;
    const float pad = 16.0f * s;
    const float top = 14.0f * s;
    Rect r{pad, top + (kClockH + kStageGap) * s, kStageW * s, kStageH * s};
    glassPanel(c, r, 6.0f * s, false, 2.0f * s, s, false);
    addBlock(r);
    // Header.
    drawText(c, "STAGING", r.x + 10.0f * s, r.y + 13.0f * s, "IBM Plex Mono", 8.0f * s, 500,
             "rgba(198, 190, 175, 0.75)", "left", "middle", 0.7f * s);
    const std::string total = "\xCE\x94V " + formatDeltaV(f.flight.deltaVTotal);
    drawText(c, total, r.x + r.w - 10.0f * s, r.y + 13.0f * s, "Barlow Condensed", 13.5f * s, 600,
             "#ec9448", "right", "middle", 0.5f * s);
    const StageDeltaV* parts = f.flight.stageParts.data();
    const char* names[3] = {"BOOSTERS", "CORE", "UPPER"};
    const float rowH = 32.0f * s;
    const float gap = 4.0f * s;
    float y = r.y + 24.0f * s;
    for (int i = 0; i < 3; ++i) {
        Rect row{r.x + 7.0f * s, y, r.w - 14.0f * s, rowH};
        const bool spent = !parts[i].attached;
        const bool active = parts[i].active;
        c.save();
        if (spent) c.setGlobalAlpha(0.46f);
        CanvasGradient g = c.createLinearGradient(0.0f, row.y, 0.0f, row.y + row.h);
        g.addColorStop(0.0f, active ? "rgba(36, 43, 46, 0.72)" : "rgba(26, 31, 34, 0.62)");
        g.addColorStop(1.0f, "rgba(8, 10, 11, 0.72)");
        fillRoundGrad(c, row, 3.0f * s, g);
        strokeRound(c, row, 3.0f * s, active ? "rgba(255, 145, 53, 0.56)" : "rgba(255, 255, 255, 0.08)", 0.9f * s);
        if (active) {
            c.setShadowColor("rgba(255, 112, 22, 0.4)");
            c.setShadowBlur(4.0f * s);
            strokeRound(c, row, 3.0f * s, "rgba(255, 157, 67, 0.34)", 1.1f * s);
        }
        char ord[3] = {char('0' + (i + 1) / 10), char('0' + (i + 1) % 10), '\0'};
        drawText(c, ord, row.x + 8.0f * s, row.y + 11.0f * s, "Barlow Condensed", 13.0f * s, 600,
                 active ? "#ff9c4a" : "#948c7d", "left", "middle", 0.5f * s);
        drawText(c, names[i], row.x + 27.0f * s, row.y + 11.0f * s, "Barlow", 10.5f * s, 500,
                 "#e4ddcf", "left", "middle", 0.2f * s);
        drawText(c, formatDeltaV(parts[i].deltaV), row.x + row.w - 8.0f * s, row.y + 11.0f * s,
                 "Barlow Condensed", 12.5f * s, 600, active ? "#ffd093" : "#d6cebf", "right", "middle");
        const float fraction = parts[i].attached ? clampf(parts[i].propellant, 0.0f, 1.0f) : 0.0f;
        Rect bar{row.x + 8.0f * s, row.y + 24.0f * s, row.w - 16.0f * s, 4.0f * s};
        fillRound(c, bar, 1.5f * s, "rgba(0, 0, 0, 0.6)");
        Rect fill{bar.x, bar.y, bar.w * fraction, bar.h};
        if (fraction > 0.0f) {
            CanvasGradient fg = c.createLinearGradient(bar.x, bar.y, bar.x + bar.w, bar.y);
            fg.addColorStop(0.0f, active ? "#ffb055" : "#d7d1c2");
            fg.addColorStop(1.0f, active ? "#ff7e29" : "#8e8778");
            fillRound(c, fill, 1.5f * s, active ? "#ff8f38" : "#aaa293");
        }
        c.restore();
        y += rowH + gap;
    }
}

void Hud::Impl::drawDataPanel(const HudFrame& f, bool orbit) {
    if (compact) return;
    const float s = scale;
    Canvas2D& c = *canvas;
    const float pad = 16.0f * s;
    const float top = 14.0f * s;
    const float panelW = kDataW * s;
    const float h = (orbit ? 232.0f : 202.0f) * s;
    Rect r{cssW - pad - panelW, top + 40.0f * s, panelW, h};
    glassPanel(c, r, 6.0f * s, false, 2.0f * s, s, false);
    addBlock(r);

    std::string kicker;
    std::string title = "FLIGHT DATA";
    struct Cell { const char* label; std::string raw; int width; };
    Cell cells[6];
    if (!orbit) {
        kicker = f.spaceMode ? "AS-07 \xC2\xB7 EXOATMOSPHERIC" : "AS-07 \xC2\xB7 MERIDIAN";
        cells[0] = {"ALTITUDE", formatAlt(f.flight.altitude), 5};
        cells[1] = {"VERT SPEED", formatSigned(f.flight.verticalSpeed) + " m/s", 5};
        cells[2] = {"DOWNRANGE", formatAlt(f.flight.downrange), 5};
        cells[3] = {"TWR", formatFixed(f.flight.twr, 2), 5};
        cells[4] = {"MASS", std::to_string(roundLong(f.flight.mass)) + " t", 5};
        cells[5] = {"MAX Q", formatFixed(f.flight.maxQPeak / 1000.0, 1) + " kPa", 5};
    } else {
        kicker = "RP-01 \xC2\xB7 ORBITAL CONTROL";
        const bool bound = f.orbit && f.orbit->orbitBound();
        cells[0] = {"ALTITUDE", formatAlt(f.orbit ? double(f.orbit->altitude()) : 0.0), 5};
        cells[1] = {"VELOCITY", formatSpeed(f.orbit ? double(f.orbit->speed()) : 0.0), 5};
        cells[2] = {"APOAPSIS", bound ? formatAlt(f.orbit->apoapsisAltitude()) : std::string("ESCAPE"), 5};
        cells[3] = {"PERIAPSIS", bound ? formatAlt(f.orbit->periapsisAltitude()) : std::string("\xE2\x80\x94"), 5};
        cells[4] = {"PERIOD", bound ? formatClock(f.orbit->orbitalPeriod()) : std::string("\xE2\x80\x94"), 4};
        cells[5] = {"MASS", formatFixed(f.orbit ? double(f.orbit->mass()) / 1000.0 : 0.0, 2) + " t", 4};
    }

    drawText(c, kicker, r.x + 10.0f * s, r.y + 11.0f * s, "IBM Plex Mono", 7.8f * s, 500,
             "rgba(197, 189, 174, 0.72)", "left", "middle", 0.5f * s);
    drawText(c, title, r.x + 10.0f * s, r.y + 30.0f * s, "Barlow Condensed", 19.0f * s, 600,
             "#efe8da", "left", "middle", 0.3f * s);
    if ((orbit && f.orbit) || (!orbit && f.hasFlight)) {
        const float warpValue = orbit ? f.orbit->timeWarp() : f.flight.timeWarp;
        const std::string warp = "WARP \xC3\x97" + std::to_string(roundLong(warpValue));
        const float warpPx = 7.8f * s;
        const float warpW = textWidth(c, warp, "IBM Plex Mono", warpPx, 500, 0.04f * warpPx) + 14.0f * s;
        Rect wr{r.x + r.w - 10.0f * s - warpW, r.y + 4.0f * s, warpW, 20.0f * s};
        fillRound(c, wr, 2.0f * s, orbit ? "rgba(6, 23, 35, 0.55)" : "rgba(35, 18, 6, 0.55)");
        strokeRound(c, wr, 2.0f * s, orbit ? "rgba(128, 199, 245, 0.26)" : "rgba(255, 158, 76, 0.26)",
                    0.8f * s);
        drawText(c, warp, wr.x + wr.w * 0.5f, wr.y + wr.h * 0.52f, "IBM Plex Mono", warpPx, 500,
                 orbit ? "#a9d8fa" : "#ffd0a1", "center", "middle", 0.05f * warpPx);
    }

    Rect display{r.x + 10.0f * s, r.y + 42.0f * s, r.w - 20.0f * s, 126.0f * s};
    drawGlassWindow(c, display, 4.0f * s, s, false);
    Rect inner = display;
    inset(inner, 5.0f * s);
    // The value column needs more room than the label column: five Nixie
    // digits, a sign and a unit all share this side of the cell.
    const float splitX = inner.w * 0.48f;
    const float colW[2] = {splitX, inner.w - splitX};
    const float cellH = inner.h / 3.0f;
    // Faint ruled divisions make the six readings a bank of instruments.
    drawLine(c, inner.x + splitX, inner.y + 2.0f * s, inner.x + splitX, inner.y + inner.h - 2.0f * s,
             "rgba(255, 255, 255, 0.07)", 0.8f * s);
    for (int i = 1; i < 3; ++i) {
        const float yy = inner.y + cellH * float(i);
        drawLine(c, inner.x, yy, inner.x + inner.w, yy, "rgba(255, 255, 255, 0.07)", 0.8f * s);
    }
    const std::string labelColor = orbit ? "rgba(191, 211, 224, 0.82)" : "rgba(206, 198, 183, 0.82)";
    for (int i = 0; i < 6; ++i) {
        const int col = i % 2;
        const int row = i / 2;
        const Rect cell{col == 0 ? inner.x : inner.x + splitX, inner.y + float(row) * cellH,
                        colW[col], cellH};
        drawReadoutCell(c, cell, cells[i].label, cells[i].raw, cells[i].width, labelColor, s);
    }

    // Objective / propellant strip.
    const float objY = display.y + display.h + 10.0f * s;
    const float barW = display.w;
    const float objLabelPx = 11.2f * s;
    if (!orbit) {
        const float progress = f.flight.target > 0.0f ? clampf(f.flight.altitude / f.flight.target, 0.0f, 1.0f) : 0.0f;
        const float labelW = textWidth(c, "OBJECTIVE", "Barlow Condensed", objLabelPx, 600, 0.55f * s);
        drawText(c, "OBJECTIVE", display.x, objY, "Barlow Condensed", objLabelPx, 600,
                 "rgba(196, 188, 172, 0.8)", "left", "middle", 0.55f * s);
        drawText(c, "REACH 100 KM", display.x + labelW + 12.0f * s, objY, "Barlow Condensed", 12.5f * s,
                 600, "#e6ded0", "left", "middle", 0.4f * s);
        const std::string pct = std::to_string(roundLong(progress * 100.0)) + "%";
        drawText(c, pct, display.x + display.w, objY, "IBM Plex Mono", 8.6f * s, 500,
                 "#d5cbb9", "right", "middle");
        Rect bar{display.x, objY + 11.0f * s, barW, 5.0f * s};
        fillRound(c, bar, 2.5f * s, "rgba(0, 0, 0, 0.6)");
        if (progress > 0.0f) {
            Rect fill{bar.x, bar.y, bar.w * progress, bar.h};
            CanvasGradient g = c.createLinearGradient(bar.x, 0.0f, bar.x + bar.w, 0.0f);
            g.addColorStop(0.0f, "#ffb258");
            g.addColorStop(1.0f, "#ff7e28");
            fillRoundGrad(c, fill, 2.5f * s, g);
        }
    } else {
        const float frac = f.orbit ? clampf(f.orbit->propellantFraction(), 0.0f, 1.0f) : 0.0f;
        const float labelW = textWidth(c, "PROPELLANT", "Barlow Condensed", objLabelPx, 600, 0.55f * s);
        drawText(c, "PROPELLANT", display.x, objY, "Barlow Condensed", objLabelPx, 600,
                 "rgba(187, 205, 217, 0.8)", "left", "middle", 0.55f * s);
        const std::string kg = std::to_string(roundLong(f.orbit ? f.orbit->propellant() : 0.0)) + " kg";
        drawText(c, kg, display.x + labelW + 12.0f * s, objY, "Barlow Condensed", 12.5f * s, 600,
                 "#dceffb", "left", "middle", 0.4f * s);
        const std::string pct = std::to_string(roundLong(frac * 100.0)) + "%";
        drawText(c, pct, display.x + display.w, objY, "IBM Plex Mono", 8.6f * s, 500,
                 "#c6dce9", "right", "middle");
        Rect bar{display.x, objY + 11.0f * s, barW, 5.0f * s};
        fillRound(c, bar, 2.5f * s, "rgba(0, 0, 0, 0.6)");
        if (frac > 0.0f) {
            Rect fill{bar.x, bar.y, bar.w * frac, bar.h};
            CanvasGradient g = c.createLinearGradient(bar.x, 0.0f, bar.x + bar.w, 0.0f);
            g.addColorStop(0.0f, "#a9dcff");
            g.addColorStop(1.0f, "#4e9dcd");
            fillRoundGrad(c, fill, 2.5f * s, g);
        }
        Rect mapKey{display.x, r.y + r.h - 32.0f * s, display.w, 24.0f * s};
        const bool hover = isHover(HudAction::OrbitMap, -1);
        const bool pressed = isPressed(HudAction::OrbitMap, -1);
        drawButtonFace(c, mapKey, 2.0f * s, f.orbitMapMode, hover, pressed, f.orbitMapMode, s);
        drawText(c, "M", mapKey.x + 11.0f * s, mapKey.y + mapKey.h * 0.52f, "IBM Plex Mono", 8.2f * s, 500,
                 f.orbitMapMode ? "#0a1e2c" : "#4b4234", "left", "middle");
        drawText(c, "ORBIT MAP", mapKey.x + mapKey.w * 0.5f, mapKey.y + mapKey.h * 0.52f,
                 "Barlow Condensed", 12.5f * s, 600, "#231f18", "center", "middle", 0.4f * s);
        addButton(mapKey, HudAction::OrbitMap);
    }
}

void Hud::Impl::drawSpacePanel(const HudFrame& f) {
    if (compact) { drawDataPanel(f, false); return; }
    const float s = scale;
    Canvas2D& c = *canvas;
    const float pad = 16.0f * s;
    const float top = 14.0f * s;
    const float panelW = kDataW * s;
    // The profile bitmap is 16:9. Keep that ratio instead of squeezing the
    // chart into a letterbox; its axis labels are part of the readout.
    const float chartH = (kDataW - 20.0f) * 0.5625f * s;
    const float h = (42.0f + (kDataW - 20.0f) * 0.5625f + 6.0f + 76.0f + 10.0f + 16.0f + 10.0f) * s;
    Rect r{cssW - pad - panelW, top + 40.0f * s, panelW, h};
    glassPanel(c, r, 6.0f * s, false, 2.0f * s, s, false);
    addBlock(r);
    const FlightHudState& st = f.flight;

    drawText(c, "AS-07 \xC2\xB7 EXOATMOSPHERIC", r.x + 10.0f * s, r.y + 11.0f * s, "IBM Plex Mono",
             7.8f * s, 500, "rgba(197, 189, 174, 0.72)", "left", "middle", 0.5f * s);
    drawText(c, "TRAJECTORY", r.x + 10.0f * s, r.y + 30.0f * s, "Barlow Condensed", 19.0f * s, 600,
             "#efe8da", "left", "middle", 0.3f * s);
    const std::string badge = st.apexEscape ? "ESCAPE" : "SUBORBITAL";
    const float badgePx = 7.8f * s;
    const float badgeW = textWidth(c, badge, "IBM Plex Mono", badgePx, 500, 0.04f * badgePx) + 14.0f * s;
    Rect br{r.x + r.w - 10.0f * s - badgeW, r.y + 4.0f * s, badgeW, 20.0f * s};
    fillRound(c, br, 2.0f * s, "rgba(4, 14, 24, 0.55)");
    strokeRound(c, br, 2.0f * s, "rgba(127, 195, 241, 0.26)", 0.8f * s);
    drawText(c, badge, br.x + br.w * 0.5f, br.y + br.h * 0.52f, "IBM Plex Mono", badgePx, 500,
             "#acdbfb", "center", "middle", 0.04f * badgePx);
    {
        const std::string warp = "WARP \xC3\x97" + std::to_string(roundLong(st.timeWarp));
        const float warpPx = 7.8f * s;
        const float warpW =
            textWidth(c, warp, "IBM Plex Mono", warpPx, 500, 0.04f * warpPx) + 14.0f * s;
        Rect wr{br.x - 4.0f * s - warpW, br.y, warpW, 20.0f * s};
        fillRound(c, wr, 2.0f * s, "rgba(35, 18, 6, 0.55)");
        strokeRound(c, wr, 2.0f * s, "rgba(255, 158, 76, 0.26)", 0.8f * s);
        drawText(c, warp, wr.x + wr.w * 0.5f, wr.y + wr.h * 0.52f, "IBM Plex Mono", warpPx, 500,
                 "#ffd0a1", "center", "middle", 0.05f * warpPx);
    }

    Rect chart{r.x + 10.0f * s, r.y + 42.0f * s, r.w - 20.0f * s, chartH};
    drawGlassWindow(c, chart, 4.0f * s, s, false);
    Rect chartInner = chart;
    inset(chartInner, 2.0f * s);
    drawBallisticProfile(*profile, st);
    c.drawImage(*profile, chartInner.x, chartInner.y, chartInner.w, chartInner.h);

    struct Cell { const char* label; std::string raw; int width; };
    Cell cells[4] = {
        {"ALTITUDE", formatAlt(st.altitude), 5},
        {"VERT SPEED", formatSigned(st.verticalSpeed) + " m/s", 5},
        {"APOAPSIS", st.apexEscape ? std::string("ESCAPE") : formatAlt(st.apoapsis), 5},
        {"TIME TO APEX", (st.apexEscape || !(st.timeToApoapsis > 0.5f)) ? std::string("\xE2\x80\x94") : formatClock(st.timeToApoapsis), 4},
    };
    const float gridTop = chart.y + chart.h + 6.0f * s;
    const float gridW = r.w - 20.0f * s;
    const float splitX = gridW * 0.48f;
    const float colW[2] = {splitX, gridW - splitX};
    const float cellH = 38.0f * s;
    for (int i = 0; i < 4; ++i) {
        const int col = i % 2;
        const int row = i / 2;
        const Rect cell{col == 0 ? r.x + 10.0f * s : r.x + 10.0f * s + splitX,
                        gridTop + float(row) * cellH, colW[col], cellH};
        drawReadoutCell(c, cell, cells[i].label, cells[i].raw, cells[i].width,
                        "rgba(202, 196, 183, 0.82)", s);
    }

    const float progress = st.target > 0.0f ? clampf(st.altitude / st.target, 0.0f, 1.0f) : 0.0f;
    const float objY = gridTop + 2.0f * cellH + 10.0f * s;
    const float objLabelPx = 11.2f * s;
    const float labelW = textWidth(c, "OBJECTIVE", "Barlow Condensed", objLabelPx, 600, 0.55f * s);
    drawText(c, "OBJECTIVE", r.x + 10.0f * s, objY, "Barlow Condensed", objLabelPx, 600,
             "rgba(196, 188, 172, 0.8)", "left", "middle", 0.55f * s);
    drawText(c, st.spaceReached ? "SPACE LINE CROSSED" : "REACH 100 KM",
             r.x + 10.0f * s + labelW + 12.0f * s, objY, "Barlow Condensed", 12.5f * s, 600,
             "#e6ded0", "left", "middle", 0.4f * s);
    const std::string pct = std::to_string(roundLong(progress * 100.0)) + "%";
    drawText(c, pct, r.x + r.w - 10.0f * s, objY, "IBM Plex Mono", 8.6f * s, 500, "#d5cbb9",
             "right", "middle");
    Rect bar{r.x + 10.0f * s, objY + 11.0f * s, r.w - 20.0f * s, 5.0f * s};
    fillRound(c, bar, 2.5f * s, "rgba(0, 0, 0, 0.7)");
    if (progress > 0.0f) {
        Rect fill{bar.x, bar.y, bar.w * progress, bar.h};
        CanvasGradient g = c.createLinearGradient(bar.x, 0.0f, bar.x + bar.w, 0.0f);
        g.addColorStop(0.0f, "#a9dcff");
        g.addColorStop(1.0f, "#4e9dcd");
        fillRoundGrad(c, fill, 2.5f * s, g);
    }
}

void Hud::Impl::drawLowerDeck(const HudFrame& f, bool orbit) {
    if (compact) { drawCompactDeck(f, orbit); return; }
    if (orbit && !f.orbit) return;
    if (!orbit && !f.hasFlight) return;
    const float s = scale;
    Canvas2D& c = *canvas;
    const float H = kDeckH * s;
    const float deckBottom = kDeckBottom * s;
    // Keep the bottom centre clear: controls and their readouts live in a
    // left-hand console, while the navball gets its own right-hand panel.
    const float controlsW = kDeckW * s;
    const float navW = kNavW * s;
    const float left = 16.0f * s;
    Rect deck{left, cssH - deckBottom - H, controlsW, H};
    Rect navDeck{cssW - left - navW, cssH - deckBottom - H, navW, H};
    glassPanel(c, deck, 8.0f * s, true, 3.0f * s, s, false);
    addBlock(deck);
    glassPanel(c, navDeck, 8.0f * s, true, 3.0f * s, s, false);
    addBlock(navDeck);

    // Gather the deck's instrument values once, then paint the same physical
    // console for both launch flight and orbital control.
    double throttle = 0.0;
    double speed = 0.0;
    double gaugeValue = 0.0;
    double gaugeNorm = 0.0;
    bool sasOn = false;
    bool rcsOn = false;
    bool blue = orbit;
    std::string speedMode;
    std::string gaugeLabel;
    std::string gaugeUnit;
    std::string gaugeText;
    std::string stageLabel;
    std::string stageAction;
    std::string stageHint;
    std::string stageButton;
    std::string sasMode;
    bool stageEnabled = true;
    NavballState nav;
    FlightAttitude attitude;
    if (orbit) {
        const OrbitPodController* oc = f.orbit;
        throttle = oc->throttle();
        speed = oc->speed();
        gaugeValue = oc->thrustAcceleration();
        gaugeNorm = clampf(float(gaugeValue / 0.8), 0.0f, 1.0f);
        sasOn = oc->sasOn();
        rcsOn = oc->rcsOn();
        speedMode = "ORBITAL";
        gaugeLabel = "THRUST";
        gaugeUnit = "m/s\xC2\xB2";
        gaugeText = formatFixed(gaugeValue, 2);
        stageLabel = "MAIN ENGINE";
        const bool burning = oc->engineOn() && oc->throttle() > 0.002f && oc->propellant() > 0.0f;
        stageAction = burning ? "ENGINE BURN" : (oc->engineOn() ? "ENGINE ARMED" : "ENGINE OFF");
        stageHint = oc->engineOn() ? "SPACE \xC2\xB7 CUT ENGINE" : "SPACE \xC2\xB7 IGNITE";
        stageButton = oc->engineOn() ? "CUT" : "IGNITE";
        sasMode = oc->sasModeLabel();
        nav = oc->navballState();
        attitude = oc->attitudeInfo();
    } else {
        const FlightHudState& st = f.flight;
        throttle = st.throttle;
        speed = st.speed;
        gaugeValue = st.gForce;
        gaugeNorm = clampf(float(st.gForce / 6.0), 0.0f, 1.0f);
        sasOn = st.sasOn;
        rcsOn = st.rcsOn;
        speedMode = f.spaceMode ? "INERTIAL" : "SURFACE";
        gaugeLabel = "ACCEL";
        gaugeUnit = "G";
        gaugeText = formatFixed(st.gForce, 1);
        const bool hasNext = !st.stage.nextId.empty();
        stageLabel = hasNext ? ("STAGE " + std::to_string(st.stage.number) + " / " + std::to_string(st.stage.total))
                             : std::string("FINAL STAGE");
        stageAction = st.stage.shortName.empty() ? st.stage.label : st.stage.shortName;
        stageHint = st.stage.hint;
        stageButton = st.stage.nextId == "ignition" ? "IGNITE" : (hasNext ? "STAGE" : "DONE");
        stageEnabled = st.stage.canStage;
        sasMode = st.sasModeLabel;
        nav = f.navball;
        attitude = f.attitude;
    }

    const float throttleCx = deck.x + 48.0f * s;
    const float gaugeCx = deck.x + 157.0f * s;
    const float stageCx = deck.x + deck.w - 111.0f * s;
    const float navCx = navDeck.x + navDeck.w * 0.5f;

    // Very fine engraved dividers.
    for (float dx : {96.0f, 218.0f}) {
        drawLine(c, deck.x + dx * s, deck.y + 12.0f * s, deck.x + dx * s, deck.y + 168.0f * s,
                 "rgba(20, 25, 28, 0.45)", 1.0f * s);
    }

    // Nav speed display above the ball.
    Rect speedRect{navCx - 76.0f * s, navDeck.y + 10.0f * s, 152.0f * s, 28.0f * s};
    drawGlassWindow(c, speedRect, 3.0f * s, s, false);
    drawCircle(c, speedRect.x + 9.0f * s, speedRect.y + speedRect.h * 0.5f, 2.2f * s,
               orbit ? "#8cd0fb" : (f.spaceMode ? "#c9e8ff" : "#ff9d47"));
    drawText(c, speedMode, speedRect.x + 16.0f * s, speedRect.y + speedRect.h * 0.53f, "IBM Plex Mono",
             6.8f * s, 500, "rgba(196, 188, 173, 0.75)", "left", "middle", 0.3f * s);
    const std::string speedText = formatSpeed(speed);
    drawText(c, fitText(c, speedText, "Barlow Condensed", 16.5f * s, 600, 86.0f * s),
             speedRect.x + speedRect.w - 8.0f * s, speedRect.y + speedRect.h * 0.52f,
             "Barlow Condensed", 16.5f * s, 600, "#ede7da", "right", "middle", 0.2f * s);

    // Navball and its bezel.
    const float ballSize = 116.0f * s;
    Rect ball{navCx - ballSize * 0.5f, navDeck.y + 42.0f * s, ballSize, ballSize};
    {
        drawNavball(*navball, nav);
        const float ccx = navCx;
        const float ccy = ball.y + ball.h * 0.5f;
        const float br = ball.w * 0.5f + 5.0f * s;
        c.save();
        c.setShadowColor("rgba(0, 0, 0, 0.55)");
        c.setShadowBlur(5.0f * s);
        c.setShadowOffset(0.0f, 2.5f * s);
        drawCircle(c, ccx, ccy, br + 2.0f * s, "rgba(2, 4, 5, 0.95)");
        c.restore();
        CanvasGradient ring = c.createLinearGradient(ccx - br, ccy - br, ccx + br, ccy + br);
        ring.addColorStop(0.0f, "#e1e2dd");
        ring.addColorStop(0.26f, "#aeb4b5");
        ring.addColorStop(0.55f, "#555b5f");
        ring.addColorStop(0.78f, "#2a2e31");
        ring.addColorStop(1.0f, "#8e9395");
        c.beginPath();
        c.arc(ccx, ccy, br, 0.0f, kTau);
        c.setFillStyle(ring);
        c.fill();
        // Knurled tick marks around the bezel.
        for (int i = 0; i < 36; ++i) {
            const float a = float(i) * kTau / 36.0f;
            const float x0 = ccx + std::cos(a) * (br - 3.4f * s);
            const float y0 = ccy + std::sin(a) * (br - 3.4f * s);
            const float x1 = ccx + std::cos(a) * (br - 0.8f * s);
            const float y1 = ccy + std::sin(a) * (br - 0.8f * s);
            drawLine(c, x0, y0, x1, y1, "rgba(20, 24, 26, 0.45)", 0.9f * s);
        }
        drawCircle(c, ccx, ccy, ball.w * 0.5f + 1.0f * s, "rgba(9, 12, 14, 0.86)");
        c.drawImage(*navball, ball.x, ball.y, ball.w, ball.h);
        // A small specular arc on the silver bezel.
        c.beginPath();
        c.arc(ccx, ccy, br - 1.4f * s, -2.65f, -1.55f);
        c.setStrokeStyle("rgba(255, 255, 255, 0.64)");
        c.setLineWidth(1.2f * s);
        c.stroke();
    }

    drawText(c, "HDG " + formatHeading(attitude.hasHeading, attitude.headingDeg) +
             "    PITCH " + formatSigned(attitude.pitchDeg) + "\xC2\xB0",
             navCx, navDeck.y + 171.0f * s, "IBM Plex Mono", 6.8f * s, 500,
             "rgba(215, 207, 192, 0.8)", "center", "middle", 0.1f * s);

    // SAS / RCS / hold-mode chips.
    {
        const float chipGap = 4.0f * s;
        const float chipH = 20.0f * s;
        const float widths[3] = {46.0f * s, 46.0f * s, 86.0f * s};
        const float totalW = widths[0] + widths[1] + widths[2] + chipGap * 2.0f;
        // Packed under the stage key instead of floating across three banks.
        float x = stageCx - totalW * 0.5f;
        const float y = deck.y + 140.0f * s;
        for (int i = 0; i < 3; ++i) {
            Rect chip{x, y, widths[i], chipH};
            fillRound(c, chip, 2.0f * s, "rgba(3, 6, 7, 0.5)");
            strokeRound(c, chip, 2.0f * s, "rgba(255, 255, 255, 0.10)", 0.8f * s);
            if (i < 2) {
                const bool on = i == 0 ? sasOn : rcsOn;
                drawCircle(c, chip.x + 8.0f * s, chip.y + chip.h * 0.5f, 2.1f * s,
                           on ? "#7df09a" : "rgba(108, 110, 105, 0.7)");
                drawText(c, i == 0 ? "SAS" : "RCS", chip.x + 14.0f * s, chip.y + chip.h * 0.53f,
                         "IBM Plex Mono", 6.8f * s, 500, "rgba(198, 190, 176, 0.8)", "left", "middle");
                drawText(c, on ? "ON" : "OFF", chip.x + chip.w - 6.0f * s, chip.y + chip.h * 0.53f,
                         "Barlow Condensed", 8.8f * s, 600, on ? "#e7f5e5" : "rgba(170, 163, 150, 0.78)",
                         "right", "middle");
            } else {
                const float modePx = 6.6f * s;
                drawText(c, fitText(c, sasMode, "IBM Plex Mono", modePx, 500, chip.w - 10.0f * s, 0.02f * modePx),
                         chip.x + chip.w * 0.5f, chip.y + chip.h * 0.53f, "IBM Plex Mono", modePx, 500,
                         orbit ? "#addcff" : "#ffc27e", "center", "middle", 0.02f * modePx);
            }
            x += widths[i] + chipGap;
        }
    }

    // Throttle knob.
    {
        drawText(c, "THROTTLE", throttleCx, deck.y + 18.0f * s, "IBM Plex Mono", 9.4f * s, 500,
                 "rgba(196, 188, 172, 0.78)", "center", "middle", 0.6f * s);
        const float cy = deck.y + 75.0f * s;
        // 270-degree throttle scale.
        for (int i = 0; i <= 24; ++i) {
            const float phi = (-135.0f + float(i) * 11.25f) * kPi / 180.0f;
            const bool major = i % 6 == 0;
            const float r0 = (major ? 23.0f : 26.0f) * s;
            const float r1 = 31.0f * s;
            const float x0 = throttleCx + std::sin(phi) * r0;
            const float y0 = cy - std::cos(phi) * r0;
            const float x1 = throttleCx + std::sin(phi) * r1;
            const float y1 = cy - std::cos(phi) * r1;
            drawLine(c, x0, y0, x1, y1, major ? "rgba(230, 221, 204, 0.6)" : "rgba(230, 221, 204, 0.3)",
                     (major ? 1.1f : 0.8f) * s);
        }
        const float phi0 = -135.0f * kPi / 180.0f;
        const float phi1 = 135.0f * kPi / 180.0f;
        drawText(c, "0", throttleCx + std::sin(phi0) * 36.0f * s, cy - std::cos(phi0) * 36.0f * s,
                 "IBM Plex Mono", 7.2f * s, 500, "rgba(190, 182, 167, 0.8)", "center", "middle");
        drawText(c, "100", throttleCx + std::sin(phi1) * 36.0f * s, cy - std::cos(phi1) * 36.0f * s,
                 "IBM Plex Mono", 7.2f * s, 500, "rgba(190, 182, 167, 0.8)", "center", "middle");
        const float kr = 20.0f * s;
        c.save();
        c.setShadowColor("rgba(0, 0, 0, 0.6)");
        c.setShadowBlur(4.0f * s);
        c.setShadowOffset(0.0f, 2.0f * s);
        CanvasGradient knob = c.createRadialGradient(throttleCx - kr * 0.35f, cy - kr * 0.4f, kr * 0.1f,
                                                      throttleCx, cy, kr);
        knob.addColorStop(0.0f, "#fdfaf2");
        knob.addColorStop(0.4f, "#eee8dc");
        knob.addColorStop(0.78f, "#c9c1b3");
        knob.addColorStop(1.0f, "#817b70");
        c.beginPath();
        c.arc(throttleCx, cy, kr, 0.0f, kTau);
        c.setFillStyle(knob);
        c.fill();
        c.restore();
        c.setStrokeStyle("rgba(7, 8, 8, 0.76)");
        c.setLineWidth(1.1f * s);
        c.beginPath();
        c.arc(throttleCx, cy, kr, 0.0f, kTau);
        c.stroke();
        // Fluted knurl around the knob's shoulder.
        for (int i = 0; i < 40; ++i) {
            const float a = float(i) * kTau / 40.0f;
            const float x0 = throttleCx + std::cos(a) * (kr - 1.5f * s);
            const float y0 = cy + std::sin(a) * (kr - 1.5f * s);
            const float x1 = throttleCx + std::cos(a) * (kr - 4.2f * s);
            const float y1 = cy + std::sin(a) * (kr - 4.2f * s);
            drawLine(c, x0, y0, x1, y1, "rgba(61, 55, 46, 0.32)", 0.7f * s);
        }
        drawCircle(c, throttleCx, cy, kr * 0.68f, "rgba(245, 241, 232, 0.28)");
        c.setStrokeStyle("rgba(90, 83, 71, 0.28)");
        c.setLineWidth(0.9f * s);
        c.beginPath();
        c.arc(throttleCx, cy, kr * 0.68f, 0.0f, kTau);
        c.stroke();
        const float phi = (-135.0f + clampf(float(throttle), 0.0f, 1.0f) * 270.0f) * kPi / 180.0f;
        drawLine(c, throttleCx + std::sin(phi) * 2.0f * s, cy - std::cos(phi) * 2.0f * s,
                 throttleCx + std::sin(phi) * (kr * 0.76f), cy - std::cos(phi) * (kr * 0.76f),
                 "#ef7a21", 2.0f * s);
        drawCircle(c, throttleCx, cy, 2.6f * s, "#3d3428");
        drawText(c, std::to_string(roundLong(throttle * 100.0)) + "%", throttleCx, deck.y + 138.0f * s,
                 "Barlow Condensed", 22.0f * s, 600, "#f1ebdf", "center", "middle", 0.3f * s);
        drawText(c, "SHIFT / CTRL", throttleCx, deck.y + 156.0f * s, "IBM Plex Mono", 6.8f * s, 500,
                 "rgba(184, 176, 160, 0.68)", "center", "middle", 0.2f * s);
    }

    // Analog acceleration / thrust gauge.
    {
        drawText(c, gaugeLabel, gaugeCx, deck.y + 18.0f * s, "IBM Plex Mono", 9.4f * s, 500,
                 "rgba(196, 188, 172, 0.78)", "center", "middle", 0.6f * s);
        const float cy = deck.y + 75.0f * s;
        const float gr = 22.0f * s;
        // Bezel and cream face.
        c.save();
        c.setShadowColor("rgba(0, 0, 0, 0.6)");
        c.setShadowBlur(4.0f * s);
        c.setShadowOffset(0.0f, 2.0f * s);
        drawCircle(c, gaugeCx, cy, gr + 4.0f * s, "rgba(7, 9, 10, 0.94)");
        c.restore();
        CanvasGradient bezel = c.createLinearGradient(gaugeCx - gr, cy - gr, gaugeCx + gr, cy + gr);
        bezel.addColorStop(0.0f, "#e2e2dd");
        bezel.addColorStop(0.45f, "#7d8385");
        bezel.addColorStop(1.0f, "#34393c");
        c.beginPath();
        c.arc(gaugeCx, cy, gr + 2.0f * s, 0.0f, kTau);
        c.setFillStyle(bezel);
        c.fill();
        CanvasGradient face = c.createRadialGradient(gaugeCx - gr * 0.28f, cy - gr * 0.3f, gr * 0.1f,
                                                      gaugeCx, cy, gr);
        face.addColorStop(0.0f, "#fffdf7");
        face.addColorStop(0.6f, "#eee9dc");
        face.addColorStop(1.0f, "#c7c1b2");
        c.beginPath();
        c.arc(gaugeCx, cy, gr - 2.0f * s, 0.0f, kTau);
        c.setFillStyle(face);
        c.fill();
        c.setStrokeStyle("rgba(20, 22, 22, 0.65)");
        c.setLineWidth(1.0f * s);
        c.beginPath();
        c.arc(gaugeCx, cy, gr - 2.0f * s, 0.0f, kTau);
        c.stroke();
        for (int i = 0; i <= 12; ++i) {
            const float phi = (-135.0f + float(i) * 270.0f / 12.0f) * kPi / 180.0f;
            const bool major = i % 2 == 0;
            const float r0 = major ? gr * 0.76f : gr * 0.82f;
            const float x0 = gaugeCx + std::sin(phi) * r0;
            const float y0 = cy - std::cos(phi) * r0;
            const float x1 = gaugeCx + std::sin(phi) * (gr - 4.0f * s);
            const float y1 = cy - std::cos(phi) * (gr - 4.0f * s);
            drawLine(c, x0, y0, x1, y1, "rgba(32, 33, 31, 0.78)", (major ? 1.1f : 0.8f) * s);
        }
        // A few engraved scale numerals.
        const char* labels[5] = {nullptr, nullptr, nullptr, nullptr, nullptr};
        if (orbit) {
            labels[0] = "0"; labels[2] = "0.4"; labels[4] = "0.8";
        } else {
            labels[0] = "0"; labels[2] = "3"; labels[4] = "6";
        }
        for (int i = 0; i < 5; i += 2) {
            const float phi = (-135.0f + float(i) * 270.0f / 4.0f) * kPi / 180.0f;
            const float x = gaugeCx + std::sin(phi) * gr * 0.52f;
            const float y = cy - std::cos(phi) * gr * 0.52f;
            drawText(c, labels[i] ? labels[i] : "", x, y, "IBM Plex Mono", 5.8f * s, 500,
                     "rgba(48, 46, 40, 0.85)", "center", "middle");
        }
        const float phi = (-135.0f + clampf(float(gaugeNorm), 0.0f, 1.0f) * 270.0f) * kPi / 180.0f;
        drawLine(c, gaugeCx, cy, gaugeCx + std::sin(phi) * (gr * 0.72f),
                 cy - std::cos(phi) * (gr * 0.72f), "#e8641a", 1.8f * s);
        drawCircle(c, gaugeCx, cy, 3.0f * s, "#1f2120");
        drawCircle(c, gaugeCx, cy, 1.3f * s, "#d0c8b9");
        drawText(c, gaugeText, gaugeCx, deck.y + 139.0f * s, "Barlow Condensed", 21.5f * s, 600,
                 "#f1ebdf", "center", "middle", 0.3f * s);
        drawText(c, gaugeUnit, gaugeCx, deck.y + 156.0f * s, "IBM Plex Mono", 7.2f * s, 500,
                 "rgba(192, 184, 168, 0.76)", "center", "middle", 0.2f * s);
    }

    // Stage / engine key.
    {
        drawText(c, fitText(c, stageLabel, "IBM Plex Mono", 9.4f * s, 500, 206.0f * s, 0.4f * s),
                 stageCx, deck.y + 18.0f * s, "IBM Plex Mono", 9.4f * s, 500,
                 "rgba(196, 188, 172, 0.78)", "center", "middle", 0.6f * s);
        const std::string action = fitText(c, upper(stageAction), "Barlow Condensed", 17.0f * s, 600,
                                           206.0f * s, 0.15f * s);
        drawText(c, action, stageCx, deck.y + 40.0f * s, "Barlow Condensed", 17.0f * s, 600,
                 "#f1ebdf", "center", "middle", 0.15f * s);
        drawText(c, fitText(c, upper(stageHint), "IBM Plex Mono", 7.2f * s, 500, 206.0f * s, 0.02f * 7.2f * s),
                 stageCx, deck.y + 56.0f * s, "IBM Plex Mono", 7.2f * s, 500,
                 "rgba(206, 198, 182, 0.72)", "center", "middle", 0.02f * 7.2f * s);
        Rect key{stageCx - 90.0f * s, deck.y + 63.0f * s, 180.0f * s, 66.0f * s};
        const HudAction actionId = orbit ? HudAction::OrbitBurn : HudAction::Stage;
        const bool hover = isHover(actionId, -1);
        const bool pressed = isPressed(actionId, -1);
        if (stageEnabled) {
            drawButtonFace(c, key, 5.0f * s, true, hover, pressed, blue, s);
            Rect space{key.x + 10.0f * s, key.y + (key.h - 28.0f * s) * 0.5f, 50.0f * s, 28.0f * s};
            fillRound(c, space, 2.0f * s, "rgba(48, 23, 5, 0.28)");
            drawText(c, "SPACE", space.x + space.w * 0.5f, space.y + space.h * 0.52f, "IBM Plex Mono",
                     7.2f * s, 500, blue ? "#0d2a3c" : "#331604", "center", "middle");
            drawText(c, fitText(c, stageButton, "Barlow Condensed", 22.0f * s, 600, 108.0f * s, 0.4f * s),
                     key.x + 120.0f * s, key.y + key.h * 0.52f, "Barlow Condensed",
                     22.0f * s, 600, blue ? "#081a28" : "#261203", "center", "middle", 0.4f * s);
            addButton(key, actionId);
        } else {
            drawButtonFace(c, key, 4.0f * s, false, false, false, false, s);
            drawText(c, "NO STAGES", key.x + key.w * 0.5f, key.y + key.h * 0.52f, "Barlow Condensed",
                     14.5f * s, 600, "rgba(92, 83, 68, 0.6)", "center", "middle", 0.3f * s);
        }
    }
}

void Hud::Impl::drawCompactDeck(const HudFrame& f, bool orbit) {
    if (orbit && !f.orbit) return;
    if (!orbit && !f.hasFlight) return;
    const float s = scale;
    Canvas2D& c = *canvas;
    const float W = float(cssW) - 16.0f * s;
    const float H = kSmallDeckH * s;
    const float gap = 6.0f * s;
    const float navW = kSmallNavW * s;
    const float controlsW = std::max(110.0f * s, W - navW - gap);
    Rect deck{8.0f * s, float(cssH) - 8.0f * s - H, controlsW, H};
    Rect navDeck{deck.x + deck.w + gap, deck.y, navW, H};
    glassPanel(c, deck, 6.0f * s, true, 2.0f * s, s, false);
    addBlock(deck);
    glassPanel(c, navDeck, 6.0f * s, true, 2.0f * s, s, false);
    addBlock(navDeck);

    double throttle = 0.0;
    double speed = 0.0;
    bool sasOn = false;
    bool rcsOn = false;
    bool blue = orbit;
    bool stageEnabled = true;
    std::string speedMode;
    std::string stageLabel;
    std::string stageAction;
    std::string stageHint;
    std::string stageButton;
    std::string sasMode;
    NavballState nav;
    FlightAttitude attitude;
    if (orbit) {
        const OrbitPodController* oc = f.orbit;
        throttle = oc->throttle();
        speed = oc->speed();
        sasOn = oc->sasOn();
        rcsOn = oc->rcsOn();
        speedMode = "ORBITAL";
        sasMode = oc->sasModeLabel();
        stageLabel = "MAIN ENGINE";
        const bool burning = oc->engineOn() && oc->throttle() > 0.002f && oc->propellant() > 0.0f;
        stageAction = burning ? "ENGINE BURN" : (oc->engineOn() ? "ENGINE ARMED" : "ENGINE OFF");
        stageHint = oc->engineOn() ? "CUT ENGINE" : "IGNITE";
        stageButton = oc->engineOn() ? "CUT" : "IGNITE";
        nav = oc->navballState();
        attitude = oc->attitudeInfo();
    } else {
        const FlightHudState& st = f.flight;
        throttle = st.throttle;
        speed = st.speed;
        sasOn = st.sasOn;
        rcsOn = st.rcsOn;
        speedMode = f.spaceMode ? "INERTIAL" : "SURFACE";
        sasMode = st.sasModeLabel;
        const bool hasNext = !st.stage.nextId.empty();
        stageLabel = hasNext ? ("STAGE " + std::to_string(st.stage.number) + " / " + std::to_string(st.stage.total))
                             : std::string("FINAL STAGE");
        stageAction = st.stage.shortName.empty() ? st.stage.label : st.stage.shortName;
        stageHint = st.stage.hint;
        stageButton = st.stage.nextId == "ignition" ? "IGNITE" : (hasNext ? "STAGE" : "DONE");
        stageEnabled = st.stage.canStage;
        nav = f.navball;
        attitude = f.attitude;
    }

    const float throttleCx = deck.x + 38.0f * s;
    const float navCx = navDeck.x + navDeck.w * 0.5f;
    const float stageCx = deck.x + deck.w - 55.0f * s;

    // Throttle knob on the left.
    drawText(c, "THROTTLE", throttleCx, deck.y + 16.0f * s, "IBM Plex Mono", 8.2f * s, 500,
             "rgba(196, 188, 172, 0.78)", "center", "middle", 0.4f * s);
    {
        const float cy = deck.y + 61.0f * s;
        for (int i = 0; i <= 16; ++i) {
            const float phi = (-135.0f + float(i) * 270.0f / 16.0f) * kPi / 180.0f;
            const bool major = i % 4 == 0;
            const float r0 = (major ? 18.0f : 20.0f) * s;
            const float r1 = 23.0f * s;
            drawLine(c, throttleCx + std::sin(phi) * r0, cy - std::cos(phi) * r0,
                     throttleCx + std::sin(phi) * r1, cy - std::cos(phi) * r1,
                     major ? "rgba(230, 221, 204, 0.56)" : "rgba(230, 221, 204, 0.27)", (major ? 0.9f : 0.7f) * s);
        }
        const float kr = 15.0f * s;
        c.save();
        c.setShadowColor("rgba(0, 0, 0, 0.6)");
        c.setShadowBlur(3.0f * s);
        c.setShadowOffset(0.0f, 1.5f * s);
        CanvasGradient knob = c.createRadialGradient(throttleCx - kr * 0.35f, cy - kr * 0.4f, kr * 0.1f,
                                                      throttleCx, cy, kr);
        knob.addColorStop(0.0f, "#fdfaf2");
        knob.addColorStop(0.42f, "#eee8dc");
        knob.addColorStop(0.8f, "#c9c1b3");
        knob.addColorStop(1.0f, "#817b70");
        c.beginPath();
        c.arc(throttleCx, cy, kr, 0.0f, kTau);
        c.setFillStyle(knob);
        c.fill();
        c.restore();
        c.setStrokeStyle("rgba(7, 8, 8, 0.76)");
        c.setLineWidth(1.0f * s);
        c.beginPath();
        c.arc(throttleCx, cy, kr, 0.0f, kTau);
        c.stroke();
        for (int i = 0; i < 30; ++i) {
            const float a = float(i) * kTau / 30.0f;
            drawLine(c, throttleCx + std::cos(a) * (kr - 1.2f * s), cy + std::sin(a) * (kr - 1.2f * s),
                     throttleCx + std::cos(a) * (kr - 3.1f * s), cy + std::sin(a) * (kr - 3.1f * s),
                     "rgba(61, 55, 46, 0.32)", 0.7f * s);
        }
        const float phi = (-135.0f + clampf(float(throttle), 0.0f, 1.0f) * 270.0f) * kPi / 180.0f;
        drawLine(c, throttleCx + std::sin(phi) * 2.0f * s, cy - std::cos(phi) * 2.0f * s,
                 throttleCx + std::sin(phi) * (kr * 0.76f), cy - std::cos(phi) * (kr * 0.76f), "#ef7a21", 1.7f * s);
        drawCircle(c, throttleCx, cy, 2.3f * s, "#3d3428");
        drawText(c, std::to_string(roundLong(throttle * 100.0)) + "%", throttleCx, deck.y + 117.0f * s,
                 "Barlow Condensed", 19.5f * s, 600, "#f1ebdf", "center", "middle", 0.3f * s);
    }

    // Speed display and navball in the right-hand panel.
    Rect speedRect{navCx - 68.0f * s, navDeck.y + 9.0f * s, 136.0f * s, 26.0f * s};
    drawGlassWindow(c, speedRect, 2.0f * s, s, false);
    drawCircle(c, speedRect.x + 8.0f * s, speedRect.y + speedRect.h * 0.5f, 2.0f * s,
               orbit ? "#8cd0fb" : (f.spaceMode ? "#c9e8ff" : "#ff9d47"));
    drawText(c, speedMode, speedRect.x + 14.0f * s, speedRect.y + speedRect.h * 0.53f, "IBM Plex Mono",
             6.2f * s, 500, "rgba(196, 188, 173, 0.75)", "left", "middle", 0.2f * s);
    drawText(c, fitText(c, formatSpeed(speed), "Barlow Condensed", 15.5f * s, 600, 78.0f * s),
             speedRect.x + speedRect.w - 7.0f * s, speedRect.y + speedRect.h * 0.52f,
             "Barlow Condensed", 15.5f * s, 600, "#ede7da", "right", "middle", 0.2f * s);
    const float ballSize = 108.0f * s;
    Rect ball{navCx - ballSize * 0.5f, navDeck.y + 38.0f * s, ballSize, ballSize};
    {
        drawNavball(*navball, nav);
        const float ccx = navCx;
        const float ccy = ball.y + ball.h * 0.5f;
        const float br = ball.w * 0.5f + 4.0f * s;
        c.save();
        c.setShadowColor("rgba(0, 0, 0, 0.55)");
        c.setShadowBlur(4.0f * s);
        c.setShadowOffset(0.0f, 2.0f * s);
        drawCircle(c, ccx, ccy, br + 1.8f * s, "rgba(2, 4, 5, 0.95)");
        c.restore();
        CanvasGradient ring = c.createLinearGradient(ccx - br, ccy - br, ccx + br, ccy + br);
        ring.addColorStop(0.0f, "#e1e2dd");
        ring.addColorStop(0.26f, "#aeb4b5");
        ring.addColorStop(0.55f, "#555b5f");
        ring.addColorStop(0.78f, "#2a2e31");
        ring.addColorStop(1.0f, "#8e9395");
        c.beginPath();
        c.arc(ccx, ccy, br, 0.0f, kTau);
        c.setFillStyle(ring);
        c.fill();
        for (int i = 0; i < 30; ++i) {
            const float a = float(i) * kTau / 30.0f;
            drawLine(c, ccx + std::cos(a) * (br - 2.8f * s), ccy + std::sin(a) * (br - 2.8f * s),
                     ccx + std::cos(a) * (br - 0.8f * s), ccy + std::sin(a) * (br - 0.8f * s),
                     "rgba(20, 24, 26, 0.45)", 0.8f * s);
        }
        drawCircle(c, ccx, ccy, ball.w * 0.5f + 0.9f * s, "rgba(9, 12, 14, 0.86)");
        c.drawImage(*navball, ball.x, ball.y, ball.w, ball.h);
        c.beginPath();
        c.arc(ccx, ccy, br - 1.2f * s, -2.65f, -1.55f);
        c.setStrokeStyle("rgba(255, 255, 255, 0.64)");
        c.setLineWidth(1.0f * s);
        c.stroke();
    }
    drawText(c, "HDG " + formatHeading(attitude.hasHeading, attitude.headingDeg) + "  PITCH " +
             formatSigned(attitude.pitchDeg) + "\xC2\xB0", navCx, navDeck.y + 159.0f * s, "IBM Plex Mono",
             6.4f * s, 500, "rgba(215, 207, 192, 0.8)", "center", "middle", 0.1f * s);

    // SAS / RCS / mode chips.
    {
        const float chipGap = 4.0f * s;
        const float chipH = 20.0f * s;
        const float widths[3] = {42.0f * s, 42.0f * s, 82.0f * s};
        const float totalW = widths[0] + widths[1] + widths[2] + chipGap * 2.0f;
        float x = deck.x + deck.w * 0.5f - totalW * 0.5f;
        const float y = deck.y + 150.0f * s;
        for (int i = 0; i < 3; ++i) {
            Rect chip{x, y, widths[i], chipH};
            fillRound(c, chip, 2.0f * s, "rgba(3, 6, 7, 0.5)");
            strokeRound(c, chip, 2.0f * s, "rgba(255, 255, 255, 0.10)", 0.8f * s);
            if (i < 2) {
                const bool on = i == 0 ? sasOn : rcsOn;
                drawCircle(c, chip.x + 7.0f * s, chip.y + chip.h * 0.5f, 1.8f * s,
                           on ? "#7df09a" : "rgba(108, 110, 105, 0.7)");
                drawText(c, i == 0 ? "SAS" : "RCS", chip.x + 12.0f * s, chip.y + chip.h * 0.53f,
                         "IBM Plex Mono", 6.2f * s, 500, "rgba(198, 190, 176, 0.8)", "left", "middle");
                drawText(c, on ? "ON" : "OFF", chip.x + chip.w - 5.0f * s, chip.y + chip.h * 0.53f,
                         "Barlow Condensed", 8.0f * s, 600, on ? "#e7f5e5" : "rgba(170, 163, 150, 0.78)",
                         "right", "middle");
            } else {
                const float modePx = 5.8f * s;
                drawText(c, fitText(c, sasMode, "IBM Plex Mono", modePx, 500, chip.w - 8.0f * s, 0.02f * modePx),
                         chip.x + chip.w * 0.5f, chip.y + chip.h * 0.53f, "IBM Plex Mono", modePx, 500,
                         orbit ? "#addcff" : "#ffc27e", "center", "middle");
            }
            x += widths[i] + chipGap;
        }
    }

    // Stage / engine action and key.
    drawText(c, fitText(c, stageLabel, "IBM Plex Mono", 8.2f * s, 500, 98.0f * s, 0.04f * 8.2f * s),
             stageCx, deck.y + 16.0f * s, "IBM Plex Mono", 8.2f * s, 500,
             "rgba(196, 188, 172, 0.78)", "center", "middle", 0.05f * 8.2f * s);
    drawText(c, fitText(c, upper(stageAction), "Barlow Condensed", 13.5f * s, 600, 98.0f * s, 0.12f * 13.5f * s),
             stageCx, deck.y + 33.0f * s, "Barlow Condensed", 13.5f * s, 600,
             "#f1ebdf", "center", "middle", 0.12f * 13.5f * s);
    drawText(c, fitText(c, upper(stageHint), "IBM Plex Mono", 6.6f * s, 500, 98.0f * s, 0.02f * 6.6f * s),
             stageCx, deck.y + 47.0f * s, "IBM Plex Mono", 6.6f * s, 500,
             "rgba(206, 198, 182, 0.72)", "center", "middle");
    Rect key{stageCx - 50.0f * s, deck.y + 54.0f * s, 100.0f * s, 60.0f * s};
    const HudAction actionId = orbit ? HudAction::OrbitBurn : HudAction::Stage;
    const bool hover = isHover(actionId, -1);
        const bool pressed = isPressed(actionId, -1);
    if (stageEnabled) {
        drawButtonFace(c, key, 3.0f * s, true, hover, pressed, blue, s);
        drawText(c, stageButton, key.x + key.w * 0.5f, key.y + key.h * 0.53f, "Barlow Condensed",
                 16.5f * s, 600, blue ? "#081a28" : "#261203", "center", "middle", 0.4f * s);
        addButton(key, actionId);
    } else {
        drawButtonFace(c, key, 3.0f * s, false, false, false, false, s);
        drawText(c, "NO STAGES", key.x + key.w * 0.5f, key.y + key.h * 0.53f, "Barlow Condensed",
                 12.0f * s, 600, "rgba(92, 83, 68, 0.6)", "center", "middle");
    }

    // Abort / exit sits just above the left-hand console, in easy thumb reach.
    Rect danger{deck.x + deck.w - 110.0f * s, deck.y - 34.0f * s, 110.0f * s, 26.0f * s};
    if (orbit) {
        // Orbit map is a small key above the right-hand navball panel.
        Rect mapKey{navDeck.x + (navDeck.w - 100.0f * s) * 0.5f, navDeck.y - 34.0f * s,
                    100.0f * s, 26.0f * s};
        const bool mapHover = isHover(HudAction::OrbitMap, -1);
        const bool mapPressed = isPressed(HudAction::OrbitMap, -1);
        drawButtonFace(c, mapKey, 3.0f * s, f.orbitMapMode, mapHover, mapPressed, f.orbitMapMode, s);
        drawText(c, "M  ORBIT MAP", mapKey.x + mapKey.w * 0.5f, mapKey.y + mapKey.h * 0.52f,
                 "Barlow Condensed", 10.5f * s, 600, "#241f17", "center", "middle", 0.3f * s);
        addButton(mapKey, HudAction::OrbitMap);
        drawDangerKey(danger, HudAction::OrbitExit, "EXIT ORBIT", true, true);
    } else {
        drawDangerKey(danger, HudAction::Abort, "ABORT TO PAD", false, true);
    }
}

void Hud::Impl::drawBoot(const HudFrame& f) {
    (void)f;
    // Boot screen painted by the engine once WebGPU is alive.
}

void Hud::Impl::drawDangerKey(const Rect& r, HudAction action, const std::string& label, bool orbit, bool compactKey) {
    Canvas2D& c = *canvas;
    const float s = scale;
    const bool hover = isHover(action, -1);
    const bool pressed = isPressed(action, -1);
    Rect face = r;
    if (pressed) {
        face.y += 1.2f * s;
        face.h -= 0.5f * s;
    }
    c.save();
    c.setShadowColor(orbit ? "rgba(32, 107, 150, 0.45)" : "rgba(190, 52, 28, 0.5)");
    c.setShadowBlur((hover ? 7.0f : 4.0f) * s);
    c.setShadowOffset(0.0f, 2.5f * s);
    CanvasGradient g = c.createLinearGradient(0.0f, face.y, 0.0f, face.y + face.h);
    if (orbit) {
        g.addColorStop(0.0f, hover ? "#7cbfe4" : "#659fbe");
        g.addColorStop(0.45f, hover ? "#3f7f9f" : "#326a86");
        g.addColorStop(1.0f, hover ? "#23506a" : "#1b4054");
    } else {
        g.addColorStop(0.0f, hover ? "#ef7055" : "#dc5f45");
        g.addColorStop(0.45f, hover ? "#c04a31" : "#a93c25");
        g.addColorStop(1.0f, hover ? "#84301f" : "#702619");
    }
    fillRoundGrad(c, face, 3.0f * s, g);
    c.restore();
    strokeRound(c, face, 3.0f * s, "rgba(5, 7, 8, 0.78)", 1.0f * s);
    Rect inner{face.x + 1.5f * s, face.y + 1.4f * s, face.w - 3.0f * s, face.h - 2.8f * s};
    strokeRound(c, inner, 2.0f * s, "rgba(255, 255, 255, 0.28)", 0.8f * s);
    drawText(c, label, face.x + face.w * 0.5f, face.y + face.h * 0.53f,
             "Barlow Condensed", (compactKey ? 10.0f : 12.0f) * s, 600, "#fff3e2", "center", "middle", 0.8f * s);
    addButton(face, action);
}

void Hud::Impl::drawEvent(const HudFrame& f, float alpha, const std::string& title,
                          const std::string& detail, const std::string& type, bool orbitStyle) {
    if (f.resultOpen || alpha <= 0.001f || title.empty()) return;
    const float s = scale;
    Canvas2D& c = *canvas;
    const float pad = (compact ? 8.0f : 16.0f) * s;
    const float top = (compact ? 8.0f : 14.0f) * s;
    const float w = compact ? std::max(160.0f * s, float(cssW) - pad * 2.0f) : 330.0f * s;
    const float h = (compact ? 46.0f : 52.0f) * s;
    const float y = compact ? top + 44.0f * s : top;
    Rect r{(float(cssW) - w) * 0.5f, y, w, h};
    const std::string kind = type;
    const bool danger = kind.find("crash") != std::string::npos || kind.find("fail") != std::string::npos;
    const bool blue = orbitStyle || kind.find("space") != std::string::npos || kind.find("orbit") != std::string::npos;
    c.save();
    c.setGlobalAlpha(clampf(alpha, 0.0f, 1.0f));
    glassPanel(c, r, 4.0f * s, false, 2.0f * s, s, false);
    Rect stripe{r.x + 11.0f * s, r.y + 11.0f * s, 2.4f * s, r.h - 22.0f * s};
    fillRound(c, stripe, 1.2f * s, danger ? "#ff6a4d" : (blue ? "#8ccfff" : "#ff9f48"));
    const float titlePx = (compact ? 13.0f : 16.0f) * s;
    const float detailPx = (compact ? 7.0f : 7.6f) * s;
    const float tx = r.x + 23.0f * s;
    const float maxW = r.w - 36.0f * s;
    drawText(c, fitText(c, upper(title), "Barlow Condensed", titlePx, 600, maxW, 0.7f * s),
             tx, r.y + r.h * 0.36f, "Barlow Condensed", titlePx, 600, "#f3ede1", "left", "middle", 0.7f * s);
    if (!detail.empty()) {
        drawText(c, fitText(c, detail, "IBM Plex Mono", detailPx, 500, maxW, 0.02f * detailPx),
                 tx, r.y + r.h * 0.68f, "IBM Plex Mono", detailPx, 500,
                 blue ? "rgba(172, 209, 232, 0.82)" : "rgba(210, 201, 185, 0.78)", "left", "middle",
                 0.02f * detailPx);
    }
    c.restore();
    if (alpha > 0.25f) addBlock(r);
}

void Hud::Impl::drawFlight(const HudFrame& f) {
    if (!f.hasFlight) return;
    const float s = scale;
    const float pad = (compact ? 8.0f : 16.0f) * s;
    const float top = (compact ? 8.0f : 14.0f) * s;
    drawMissionClock(f, false);
    drawStageStack(f);
    if (f.spaceMode && !compact) drawSpacePanel(f);
    else drawDataPanel(f, false);
    if (!compact) {
        Rect abortKey{pad, top + (kClockH + kStageGap + kStageH + kStageGap) * s,
                      130.0f * s, 28.0f * s};
        drawDangerKey(abortKey, HudAction::Abort, "ABORT TO PAD", false, true);
    }
    drawEvent(f, f.flightEventAlpha, f.flightEventTitle, f.flightEventDetail, f.flightEventType, false);
    drawLowerDeck(f, false);
    {
        // Launch flight gets the same thumb-reachable map key as orbital
        // control. It is available on the pad, every staged burn and coast;
        // the map itself is a camera view, so opening it never interrupts
        // the flight simulation.
        Canvas2D& c = *canvas;
        const float H = (compact ? kSmallDeckH : kDeckH) * s;
        const float bottom = (compact ? 8.0f : kDeckBottom) * s;
        const float navW = (compact ? kSmallNavW : kNavW) * s;
        float navX = cssW - (compact ? 8.0f : 16.0f) * s - navW;
        if (compact) {
            const float W = float(cssW) - 16.0f * s;
            const float gap = 6.0f * s;
            const float controlsW = std::max(110.0f * s, W - navW - gap);
            navX = 8.0f * s + controlsW + gap;
        }
        Rect mapKey{navX + (navW - 112.0f * s) * 0.5f, cssH - bottom - H - 34.0f * s,
                    112.0f * s, 28.0f * s};
        const bool hover = isHover(HudAction::OrbitMap, -1);
        const bool pressed = isPressed(HudAction::OrbitMap, -1);
        drawButtonFace(c, mapKey, 3.0f * s, f.orbitMapMode, hover, pressed, f.orbitMapMode, s);
        drawText(c, "M  ORBIT MAP", mapKey.x + mapKey.w * 0.5f, mapKey.y + mapKey.h * 0.52f,
                 "Barlow Condensed", 10.5f * s, 600, "#241f17", "center", "middle", 0.3f * s);
        addButton(mapKey, HudAction::OrbitMap);
    }
}

void Hud::Impl::drawOrbit(const HudFrame& f) {
    if (!f.orbit) return;
    const float s = scale;
    const float pad = (compact ? 8.0f : 16.0f) * s;
    const float top = (compact ? 8.0f : 14.0f) * s;
    drawMissionClock(f, true);
    drawDataPanel(f, true);
    if (!compact) {
        Rect exitKey{pad, top + (kClockH + kStageGap) * s, 150.0f * s, 28.0f * s};
        drawDangerKey(exitKey, HudAction::OrbitExit, "EXIT ORBIT CONTROL", true, true);
    }
    drawEvent(f, f.orbitEventAlpha, f.orbitEventTitle, f.orbitEventDetail, f.orbitEventType, true);
    drawLowerDeck(f, true);
}

void Hud::Impl::drawResult(const HudFrame& f) {
    const float s = scale;
    Canvas2D& c = *canvas;
    // Modal: discard every hit region that belongs to the HUD behind us.
    buttons.clear();
    blocks.clear();
    const Rect full{0.0f, 0.0f, float(cssW), float(cssH)};
    addBlock(full);
    c.setFillStyle("rgba(1, 3, 4, 0.55)");
    c.fillRect(0.0f, 0.0f, float(cssW), float(cssH));

    const bool success = f.resultSuccess;
    const std::string kicker = success ? "FLIGHT COMPLETE" : "FLIGHT FAILURE";
    const std::string title = success ? "SPACE REACHED" : "VEHICLE LOST";
    const std::string body = success
        ? "Long Ascent 07 crossed 100 km above Meridian Launch Complex. The flight is held for review."
        : (f.resultDetail.empty() ? "Long Ascent 07 did not complete the ascent." : f.resultDetail);
    const float cardW = (compact ? float(cssW) - 16.0f * s : 560.0f * s);
    const float rim = 3.0f * s;
    const float innerPad = (compact ? 12.0f : 16.0f) * s;
    const float titlePx = (compact ? 28.0f : 40.0f) * s;
    const float bodyPx = (compact ? 10.5f : 12.5f) * s;
    const float bodyMaxW = cardW - rim * 2.0f - innerPad * 2.0f;
    const std::vector<std::string> lines = wrapText(c, body, "Barlow", bodyPx, 500, bodyMaxW, 2);
    const float lineH = bodyPx * 1.35f;
    const float kickerH = 22.0f * s;
    const float statsH = (compact ? 140.0f : 76.0f) * s;
    const float buttonH = 38.0f * s;
    const float statsGap = 12.0f * s;
    const float buttonGap = 12.0f * s;
    const float cardH = rim * 2.0f + innerPad * 2.0f + kickerH + 6.0f * s + titlePx * 1.06f + 8.0f * s +
                        float(lines.size()) * lineH + statsGap + statsH + buttonGap + buttonH + 4.0f * s;
    Rect card{(float(cssW) - cardW) * 0.5f, (float(cssH) - cardH) * 0.5f, cardW, cardH};
    glassPanel(c, card, 8.0f * s, true, rim, s, false);

    const float x = card.x + rim + innerPad;
    float y = card.y + rim + innerPad;
    // Kicker badge.
    const float kickerPx = (compact ? 7.0f : 8.4f) * s;
    const float kickW = textWidth(c, kicker, "IBM Plex Mono", kickerPx, 500, 0.06f * kickerPx) + 18.0f * s;
    Rect kb{x, y, kickW, kickerH};
    fillRound(c, kb, 2.0f * s, success ? "rgba(255, 132, 42, 0.9)" : "rgba(206, 67, 43, 0.9)");
    drawCircle(c, kb.x + 7.0f * s, kb.y + kb.h * 0.5f, 1.7f * s, "rgba(29, 12, 3, 0.8)");
    drawText(c, kicker, kb.x + 12.0f * s, kb.y + kb.h * 0.52f, "IBM Plex Mono", kickerPx, 500,
             "#241203", "left", "middle", 0.06f * kickerPx);
    y += kickerH + 6.0f * s;
    drawText(c, title, x, y + titlePx * 0.54f, "Barlow Condensed", titlePx, 600, "#f4efe3",
             "left", "middle", 0.3f * s);
    y += titlePx * 1.06f + 8.0f * s;
    for (const std::string& line : lines) {
        drawText(c, line, x, y + bodyPx * 0.6f, "Barlow", bodyPx, 500, "rgba(229, 221, 205, 0.72)",
                 "left", "middle");
        y += lineH;
    }
    y += statsGap;
    // Result summary.
    struct ResultStat { const char* label; std::string raw; int width; };
    ResultStat stats[4] = {
        {"MISSION TIME", formatClock(f.summary.missionTime), 4},
        {"PEAK ALTITUDE", formatAlt(f.summary.maxAltitude), 5},
        {"PEAK SPEED", formatSpeed(f.summary.maxSpeed), 5},
        {"MAX Q", formatFixed(f.summary.maxQ / 1000.0, 1) + " kPa", 5},
    };
    const float statW = bodyMaxW / (compact ? 2.0f : 4.0f);
    const float statRowH = (compact ? 68.0f : 70.0f) * s;
    for (int i = 0; i < 4; ++i) {
        const int col = compact ? i % 2 : i;
        const int row = compact ? i / 2 : 0;
        const float sx = x + float(col) * statW;
        const float sy = y + float(row) * statRowH;
        drawText(c, stats[i].label, sx, sy + 9.0f * s, "IBM Plex Mono", 8.8f * s, 500,
                 "rgba(198, 189, 173, 0.76)", "left", "middle", 0.4f * s);
        drawNixieBank(c, sx + statW - 6.0f * s, sy + 17.0f * s, 11.5f * s, 24.0f * s,
                      stats[i].raw, stats[i].width, true, s);
    }
    y += statsH + buttonGap;

    // Actions.
    const float gap = 10.0f * s;
    if (success) {
        const float bw = (bodyMaxW - gap) * 0.5f;
        Rect cont{x, y, bw, buttonH};
        Rect pad{x + bw + gap, y, bw, buttonH};
        const bool hoverC = isHover(HudAction::ContinueFlight, -1);
        const bool pressC = isPressed(HudAction::ContinueFlight, -1);
        const bool hoverP = isHover(HudAction::ReturnToPad, -1);
        const bool pressP = isPressed(HudAction::ReturnToPad, -1);
        drawButtonFace(c, cont, 4.0f * s, true, hoverC, pressC, false, s);
        drawText(c, "CONTINUE FLIGHT", cont.x + cont.w * 0.5f, cont.y + cont.h * 0.52f,
                 "Barlow Condensed", 16.0f * s, 600, "#2a1403", "center", "middle", 0.4f * s);
        drawButtonFace(c, pad, 4.0f * s, false, hoverP, pressP, false, s);
        drawText(c, "RETURN TO PAD", pad.x + pad.w * 0.5f, pad.y + pad.h * 0.52f,
                 "Barlow Condensed", 16.0f * s, 600, "#2a241b", "center", "middle", 0.4f * s);
        addButton(cont, HudAction::ContinueFlight);
        addButton(pad, HudAction::ReturnToPad);
    } else {
        Rect pad{x, y, bodyMaxW, buttonH};
        const bool hoverP = isHover(HudAction::ReturnToPad, -1);
        const bool pressP = isPressed(HudAction::ReturnToPad, -1);
        drawButtonFace(c, pad, 4.0f * s, false, hoverP, pressP, false, s);
        drawText(c, "RETURN TO PAD", pad.x + pad.w * 0.5f, pad.y + pad.h * 0.52f,
                 "Barlow Condensed", 16.0f * s, 600, "#2a241b", "center", "middle", 0.4f * s);
        addButton(pad, HudAction::ReturnToPad);
    }
}

void Hud::Impl::drawToast(const HudFrame& f) {
    if (f.toastAlpha <= 0.0f || f.toastText.empty()) return;
    const float s = scale;
    const float w = std::min(float(cssW) - 32.0f * s, 300.0f * s);
    const float h = 24.0f * s;
    Rect r{(float(cssW) - w) * 0.5f, 70.0f * s, w, h};
    fillRound(*canvas, r, 3.0f * s, "rgba(5, 8, 10, 0.36)");
    strokeRound(*canvas, r, 3.0f * s, "rgba(255, 167, 90, 0.16)", 0.8f * s);
    drawText(*canvas, f.toastText, r.x + r.w * 0.5f, r.y + r.h * 0.5f, "Barlow", 10.5f * s, 500,
             rgba(235, 227, 211, f.toastAlpha), "center", "middle");
}

const char* hudActionName(HudAction action) {
    switch (action) {
        case HudAction::None: return "none";
        case HudAction::SceneMeridian: return "scene-meridian";
        case HudAction::SceneOrbit: return "scene-orbit";
        case HudAction::Auto: return "auto";
        case HudAction::Quality: return "quality";
        case HudAction::Pause: return "pause";
        case HudAction::Fullscreen: return "fullscreen";
        case HudAction::HideHud: return "hide";
        case HudAction::RestoreHud: return "restore";
        case HudAction::Launch: return "launch";
        case HudAction::OrbitPilot: return "orbit-pilot";
        case HudAction::CameraPreset: return "camera-preset";
        case HudAction::Stage: return "stage";
        case HudAction::Abort: return "abort";
        case HudAction::ContinueFlight: return "continue-flight";
        case HudAction::ReturnToPad: return "return-to-pad";
        case HudAction::OrbitExit: return "orbit-exit";
        case HudAction::OrbitBurn: return "orbit-burn";
        case HudAction::OrbitMap: return "orbit-map";
    }
    return "none";
}

// ---------------------------------------------------------------------------
// Public HUD facade
// ---------------------------------------------------------------------------

Hud::Hud() : impl_(std::make_unique<Impl>()) {}
Hud::~Hud() = default;

void Hud::resize(int cssWidth, int cssHeight, float pixelScale) {
    impl_->resize(cssWidth, cssHeight, pixelScale);
}

bool Hud::update(const HudFrame& frame, double nowMs) {
    if (!impl_->canvas) return false;
    if (!impl_->dirty && nowMs < impl_->nextDrawMs) return false;
    impl_->draw(frame);
    return true;
}

const std::vector<uint8_t>& Hud::pixels() const { return impl_->pixels; }
int Hud::textureWidth() const { return impl_->texW; }
int Hud::textureHeight() const { return impl_->texH; }

void Hud::invalidate() { impl_->dirty = true; }

HudHit Hud::hitTest(float x, float y) const {
    return impl_->hit(x, y);
}

HudHit Hud::pointerDown(float x, float y) {
    const HudHit h = impl_->hit(x, y);
    impl_->pointerDown = true;
    impl_->pointerOnUi = h.blocked;
    if (h.action != HudAction::None) {
        impl_->pressedAction = h.action;
        impl_->pressedParam = h.param;
        impl_->invalidate();
    } else {
        impl_->pressedAction = HudAction::None;
        impl_->pressedParam = -1;
    }
    return h;
}

HudHit Hud::pointerUp(float x, float y) {
    const HudHit h = impl_->hit(x, y);
    HudHit result;
    if (impl_->pointerDown && h.action != HudAction::None &&
        h.action == impl_->pressedAction && h.param == impl_->pressedParam) {
        result = h;
    } else if (impl_->pointerOnUi && impl_->pointerDown) {
        result.blocked = true;
    }
    impl_->pointerDown = false;
    impl_->pointerOnUi = false;
    impl_->pressedAction = HudAction::None;
    impl_->pressedParam = -1;
    impl_->invalidate();
    return result;
}

void Hud::pointerCancel() {
    impl_->pointerDown = false;
    impl_->pointerOnUi = false;
    impl_->pressedAction = HudAction::None;
    impl_->pressedParam = -1;
    impl_->invalidate();
}

void Hud::pointerMove(float x, float y) {
    const HudHit h = impl_->hit(x, y);
    const HudAction action = h.action;
    const int param = h.param;
    if (action != impl_->hoverAction || param != impl_->hoverParam) {
        impl_->hoverAction = action;
        impl_->hoverParam = param;
        impl_->invalidate();
    }
}

void Hud::pointerLeave() {
    if (impl_->hoverAction != HudAction::None || impl_->hoverParam != -1) {
        impl_->hoverAction = HudAction::None;
        impl_->hoverParam = -1;
        impl_->invalidate();
    }
}

bool Hud::pointerBlocking(float x, float y) const {
    return impl_->hit(x, y).blocked;
}

bool Hud::hovered() const {
    return impl_->hoverAction != HudAction::None;
}

std::vector<HudButtonInfo> Hud::buttonInfos() const {
    std::vector<HudButtonInfo> out;
    out.reserve(impl_->buttons.size());
    for (const ButtonRect& b : impl_->buttons) {
        out.push_back(HudButtonInfo{b.action, b.param, b.rect.x, b.rect.y, b.rect.w, b.rect.h});
    }
    return out;
}

} // namespace game
