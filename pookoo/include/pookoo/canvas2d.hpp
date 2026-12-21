// Pookoo C++ — Canvas2D helper used to author procedural textures and HUD art
// from C++. The browser owns the pixels; all authoring code stays in C++.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <emscripten/val.h>

namespace pookoo {

class CanvasGradient {
public:
    CanvasGradient() = default;
    explicit CanvasGradient(emscripten::val v) : value_(std::move(v)) {}
    void addColorStop(float offset, const std::string& color);
    const emscripten::val& value() const { return value_; }

private:
    emscripten::val value_;
};

class Canvas2D {
public:
    Canvas2D(int width, int height, bool willReadFrequently = false);
    /** Wraps an existing canvas element (for HUD canvases owned by the page). */
    explicit Canvas2D(emscripten::val existingCanvas);

    int width() const { return width_; }
    int height() const { return height_; }
    emscripten::val& canvas() { return canvas_; }
    emscripten::val& ctx() { return ctx_; }

    // Properties.
    void setFillStyle(const std::string& style);
    void setFillStyle(const CanvasGradient& gradient);
    void setStrokeStyle(const std::string& style);
    void setStrokeStyle(const CanvasGradient& gradient);
    void setFont(const std::string& font);
    void setTextAlign(const std::string& align);
    void setTextBaseline(const std::string& baseline);
    void setLineWidth(float width);
    void setLineJoin(const std::string& join);
    void setLineCap(const std::string& cap);
    void setGlobalAlpha(float alpha);
    void setShadowColor(const std::string& color);
    void setShadowBlur(float blur);
    void setShadowOffset(float x, float y);
    void setLetterSpacing(float pixels);
    void setImageSmoothingEnabled(bool enabled);
    void setImageSmoothingQuality(const std::string& quality);

    CanvasGradient createLinearGradient(float x0, float y0, float x1, float y1);
    CanvasGradient createRadialGradient(float x0, float y0, float r0,
                                        float x1, float y1, float r1);

    // State.
    void save();
    void restore();
    void translate(float x, float y);
    void scale(float sx, float sy);
    void rotate(float radians);
    void resetTransform();

    // Paths and shapes.
    void beginPath();
    void closePath();
    void moveTo(float x, float y);
    void lineTo(float x, float y);
    void quadraticCurveTo(float cpx, float cpy, float x, float y);
    void bezierCurveTo(float cp1x, float cp1y, float cp2x, float cp2y, float x, float y);
    void arc(float x, float y, float radius, float start, float end, bool anticlockwise = false);
    void arcTo(float x1, float y1, float x2, float y2, float radius);
    void ellipse(float x, float y, float rx, float ry, float rotation, float start, float end);
    void rect(float x, float y, float w, float h);
    void fill();
    void stroke();
    void clip();
    void clearRect(float x, float y, float w, float h);
    void fillRect(float x, float y, float w, float h);
    void setLineDash(const std::vector<float>& segments);

    // Text.
    void fillText(const std::string& text, float x, float y);
    void strokeText(const std::string& text, float x, float y);
    float measureTextWidth(const std::string& text);

    // Images.
    void drawImage(const Canvas2D& source, float dx, float dy);
    void drawImage(const Canvas2D& source, float dx, float dy, float dw, float dh);
    void drawImage(const Canvas2D& source, float sx, float sy, float sw, float sh,
                   float dx, float dy, float dw, float dh);

    // Pixel access.
    std::vector<uint8_t> getPixels(int x = 0, int y = 0, int w = -1, int h = -1) const;
    void putPixels(const std::vector<uint8_t>& rgba, int w, int h, int dx = 0, int dy = 0);

private:
    int width_;
    int height_;
    emscripten::val canvas_;
    emscripten::val ctx_;
};

} // namespace pookoo
