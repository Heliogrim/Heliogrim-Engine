#include "Font.hpp"

#include "TextAdvance.hpp"

import Engine.Graphics;

using namespace hg::engine::reflow;
using namespace hg;

Font::Font():
    _fontSize(16),
    _glyphCount(0),
    _ftFace(nullptr) {}

Font::~Font() noexcept {

    if (not _glyphs.empty()) {
        for (auto&& glyph : _glyphs) {
            delete glyph.second;
        }
        _glyphs.clear();
    }

};

cref<string> Font::name() const noexcept {
    return _name;
}

u32 Font::width() const noexcept {
    return _extent.x;
}

u32 Font::height() const noexcept {
    return _extent.y;
}

float Font::fontSize() const noexcept {
    return _fontSize;
}

u32 Font::nextFontSize(const u32 size_) const noexcept {
    if (_sizes.empty()) {
        return 0uL;
    }

    u32 nextSize { _sizes.front() };
    u32 sizeDiff {
        nextSize > size_ ?
            nextSize - size_ :
            size_ - nextSize
    };

    for (const auto& size : _sizes) {
        const u32 diff { size > size_ ? size - size_ : size_ - size };

        if (diff > sizeDiff) {
            return nextSize;
        }

        nextSize = size;
        sizeDiff = diff;
    }

    return nextSize;
}

u32 Font::encodeKey(const GlyphCode code_, const u32 fontSize_) const noexcept {
    return (code_ & 0x00FF'FFFF) | ((fontSize_ << 24) & 0xFF00'0000);
}

const ptr<const FontGlyph> Font::glyph(const GlyphCode code_, const u32 fontSize_) const noexcept {

    const auto nextSize { nextFontSize(fontSize_) };
    const auto key { encodeKey(code_, nextSize) };

    /**/

    const auto it { _glyphs.find(key) };
    if (it != _glyphs.end()) {
        return it->second;
    }

    return nullptr;
}

f32 Font::capHeight(const f32 fontSize_) const noexcept {

    const auto fss { nextFontSize(static_cast<u32>(fontSize_)) };
    if (fss == 0uL) {
        return 0.7F * fontSize_;
    }

    const auto h { glyph(static_cast<GlyphCode>('H'), fss) };
    if (h == nullptr) {
        return 0.7F * fontSize_;
    }

    return static_cast<f32>(h->_bearing.y) * fontSize_ / static_cast<f32>(fss);
}

f32 Font::descent(const f32 fontSize_) const noexcept {

    const auto fss { nextFontSize(static_cast<u32>(fontSize_)) };
    if (fss == 0uL) {
        return 0.25F * fontSize_;
    }

    const auto g { glyph(static_cast<GlyphCode>('g'), fss) };
    if (g == nullptr) {
        return 0.25F * fontSize_;
    }

    const auto below = static_cast<f32>(g->_size.y) - static_cast<f32>(g->_bearing.y);
    return std::max(below, 0.F) * fontSize_ / static_cast<f32>(fss);
}

f32 Font::baselineOffset(const f32 fontSize_, const f32 lineBoxHeight_) const noexcept {
    return (lineBoxHeight_ + capHeight(fontSize_)) / 2.F;
}

nmpt<const FontGlyph> Font::glyphOrFallback(const u32 code_, const u32 fontSize_) const noexcept {

    if (not hasGlyph(code_)) {
        return nullptr;
    }

    const auto* found = glyph(code_, fontSize_);
    return found != nullptr ? found : glyph('?', fontSize_);
}

cref<sptr<::hg::engine::graphics::Texture>> Font::atlas() const noexcept {
    return _atlas;
}
