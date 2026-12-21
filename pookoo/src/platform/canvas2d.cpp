#include "pookoo/canvas2d.hpp"

#include <emscripten.h>
#include <emscripten/val.h>

using emscripten::val;

namespace pookoo {

Canvas2D::Canvas2D(int width, int height, bool willReadFrequently) : width_(width), height_(height) {
    canvas_ = val::global("document").call<val>("createElement", std::string("canvas"));
    canvas_.set("width", width);
    canvas_.set("height", height);
    if (willReadFrequently) {
        val options = val::object();
        options.set("willReadFrequently", true);
        ctx_ = canvas_.call<val>("getContext", std::string("2d"), options);
    } else {
        ctx_ = canvas_.call<val>("getContext", std::string("2d"));
    }
}

Canvas2D::Canvas2D(val existingCanvas) : canvas_(std::move(existingCanvas)) {
    width_ = canvas_["width"].as<int>();
    height_ = canvas_["height"].as<int>();
    ctx_ = canvas_.call<val>("getContext", std::string("2d"));
}

void Canvas2D::setFillStyle(const std::string& style) { ctx_.set("fillStyle", style); }
void Canvas2D::setFillStyle(const CanvasGradient& gradient) { ctx_.set("fillStyle", gradient.value()); }
void Canvas2D::setStrokeStyle(const std::string& style) { ctx_.set("strokeStyle", style); }
void Canvas2D::setStrokeStyle(const CanvasGradient& gradient) { ctx_.set("strokeStyle", gradient.value()); }
void Canvas2D::setFont(const std::string& font) { ctx_.set("font", font); }
void Canvas2D::setTextAlign(const std::string& align) { ctx_.set("textAlign", align); }
void Canvas2D::setTextBaseline(const std::string& baseline) { ctx_.set("textBaseline", baseline); }
void Canvas2D::setLineWidth(float width) { ctx_.set("lineWidth", width); }
void Canvas2D::setLineJoin(const std::string& join) { ctx_.set("lineJoin", join); }
void Canvas2D::setLineCap(const std::string& cap) { ctx_.set("lineCap", cap); }
void Canvas2D::setGlobalAlpha(float alpha) { ctx_.set("globalAlpha", alpha); }
void Canvas2D::setShadowColor(const std::string& color) { ctx_.set("shadowColor", color); }
void Canvas2D::setShadowBlur(float blur) { ctx_.set("shadowBlur", blur); }
void Canvas2D::setShadowOffset(float x, float y) {
    ctx_.set("shadowOffsetX", x);
    ctx_.set("shadowOffsetY", y);
}
void Canvas2D::setLetterSpacing(float pixels) { ctx_.set("letterSpacing", std::to_string(pixels) + "px"); }
void Canvas2D::setImageSmoothingEnabled(bool enabled) { ctx_.set("imageSmoothingEnabled", enabled); }
void Canvas2D::setImageSmoothingQuality(const std::string& quality) { ctx_.set("imageSmoothingQuality", quality); }

CanvasGradient Canvas2D::createLinearGradient(float x0, float y0, float x1, float y1) {
    return CanvasGradient(ctx_.call<val>("createLinearGradient", x0, y0, x1, y1));
}

CanvasGradient Canvas2D::createRadialGradient(float x0, float y0, float r0,
                                              float x1, float y1, float r1) {
    return CanvasGradient(ctx_.call<val>("createRadialGradient", x0, y0, r0, x1, y1, r1));
}

void CanvasGradient::addColorStop(float offset, const std::string& color) {
    value_.call<void>("addColorStop", offset, color);
}

void Canvas2D::save() { ctx_.call<void>("save"); }
void Canvas2D::restore() { ctx_.call<void>("restore"); }
void Canvas2D::translate(float x, float y) { ctx_.call<void>("translate", x, y); }
void Canvas2D::scale(float sx, float sy) { ctx_.call<void>("scale", sx, sy); }
void Canvas2D::rotate(float radians) { ctx_.call<void>("rotate", radians); }
void Canvas2D::resetTransform() {
    ctx_.call<void>("setTransform", 1.0, 0.0, 0.0, 1.0, 0.0, 0.0);
}

void Canvas2D::beginPath() { ctx_.call<void>("beginPath"); }
void Canvas2D::closePath() { ctx_.call<void>("closePath"); }
void Canvas2D::moveTo(float x, float y) { ctx_.call<void>("moveTo", x, y); }
void Canvas2D::lineTo(float x, float y) { ctx_.call<void>("lineTo", x, y); }
void Canvas2D::quadraticCurveTo(float cpx, float cpy, float x, float y) {
    ctx_.call<void>("quadraticCurveTo", cpx, cpy, x, y);
}
void Canvas2D::bezierCurveTo(float cp1x, float cp1y, float cp2x, float cp2y, float x, float y) {
    ctx_.call<void>("bezierCurveTo", cp1x, cp1y, cp2x, cp2y, x, y);
}
void Canvas2D::arc(float x, float y, float radius, float start, float end, bool anticlockwise) {
    ctx_.call<void>("arc", x, y, radius, start, end, anticlockwise);
}
void Canvas2D::arcTo(float x1, float y1, float x2, float y2, float radius) {
    ctx_.call<void>("arcTo", x1, y1, x2, y2, radius);
}
void Canvas2D::ellipse(float x, float y, float rx, float ry, float rotation, float start, float end) {
    ctx_.call<void>("ellipse", x, y, rx, ry, rotation, start, end);
}
void Canvas2D::rect(float x, float y, float w, float h) { ctx_.call<void>("rect", x, y, w, h); }
void Canvas2D::fill() { ctx_.call<void>("fill"); }
void Canvas2D::stroke() { ctx_.call<void>("stroke"); }
void Canvas2D::clip() { ctx_.call<void>("clip"); }
void Canvas2D::clearRect(float x, float y, float w, float h) { ctx_.call<void>("clearRect", x, y, w, h); }
void Canvas2D::fillRect(float x, float y, float w, float h) { ctx_.call<void>("fillRect", x, y, w, h); }

void Canvas2D::setLineDash(const std::vector<float>& segments) {
    val arr = val::array();
    for (float s : segments) arr.call<void>("push", s);
    ctx_.call<void>("setLineDash", arr);
}

void Canvas2D::fillText(const std::string& text, float x, float y) {
    ctx_.call<void>("fillText", text, x, y);
}
void Canvas2D::strokeText(const std::string& text, float x, float y) {
    ctx_.call<void>("strokeText", text, x, y);
}
float Canvas2D::measureTextWidth(const std::string& text) {
    const val m = ctx_.call<val>("measureText", text);
    return m["width"].as<float>();
}

void Canvas2D::drawImage(const Canvas2D& source, float dx, float dy) {
    ctx_.call<void>("drawImage", source.canvas_, dx, dy);
}
void Canvas2D::drawImage(const Canvas2D& source, float dx, float dy, float dw, float dh) {
    ctx_.call<void>("drawImage", source.canvas_, dx, dy, dw, dh);
}
void Canvas2D::drawImage(const Canvas2D& source, float sx, float sy, float sw, float sh,
                         float dx, float dy, float dw, float dh) {
    ctx_.call<void>("drawImage", source.canvas_, sx, sy, sw, sh, dx, dy, dw, dh);
}

std::vector<uint8_t> Canvas2D::getPixels(int x, int y, int w, int h) const {
    if (w < 0) w = width_;
    if (h < 0) h = height_;
    const val img = ctx_.call<val>("getImageData", x, y, w, h);
    const val data = img["data"];
    std::vector<uint8_t> out(size_t(w) * size_t(h) * 4);
    const val view = val(emscripten::typed_memory_view(out.size(), out.data()));
    view.call<void>("set", data);
    return out;
}

void Canvas2D::putPixels(const std::vector<uint8_t>& rgba, int w, int h, int dx, int dy) {
    const val img = ctx_.call<val>("createImageData", w, h);
    const val data = img["data"];
    const val view = val(emscripten::typed_memory_view(rgba.size(), rgba.data()));
    data.call<void>("set", view);
    ctx_.call<void>("putImageData", img, dx, dy);
}

} // namespace pookoo
