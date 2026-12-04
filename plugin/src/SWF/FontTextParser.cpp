#include "SWF/FontTextParser.h"
#include <cmath>
#include <tuple>

namespace
{
    using namespace MAP76::SWF;

    FontGlyph ParseGlyphShape(BitReader& a_reader)
    {
        FontGlyph glyph{};
        a_reader.AlignByte();
        const uint8_t numFillBits = static_cast<uint8_t>(a_reader.ReadBits(4));
        const uint8_t numLineBits = static_cast<uint8_t>(a_reader.ReadBits(4));

        int32_t currX = 0;
        int32_t currY = 0;
        uint16_t fillStyle0 = 0;
        uint16_t fillStyle1 = 0;

        while (a_reader.HasRemaining()) {
            const bool typeFlag = a_reader.ReadBits(1) != 0;
            if (!typeFlag) {
                const bool stateNewStyles  = a_reader.ReadBits(1) != 0;
                const bool stateLineStyle  = a_reader.ReadBits(1) != 0;
                const bool stateFillStyle1 = a_reader.ReadBits(1) != 0;
                const bool stateFillStyle0 = a_reader.ReadBits(1) != 0;
                const bool stateMoveTo     = a_reader.ReadBits(1) != 0;

                if (!stateNewStyles && !stateLineStyle && !stateFillStyle1 && !stateFillStyle0 && !stateMoveTo) {
                    break;
                }

                if (stateMoveTo) {
                    const uint8_t moveBits = static_cast<uint8_t>(a_reader.ReadBits(5));
                    currX = a_reader.ReadSignedBits(moveBits);
                    currY = a_reader.ReadSignedBits(moveBits);
                }
                if (stateFillStyle0) {
                    fillStyle0 = static_cast<uint16_t>(a_reader.ReadBits(numFillBits));
                }
                if (stateFillStyle1) {
                    fillStyle1 = static_cast<uint16_t>(a_reader.ReadBits(numFillBits));
                }
                if (stateLineStyle) {
                    (void)a_reader.ReadBits(numLineBits);
                }
                if (stateNewStyles) {
                    break;
                }
            } else {
                const bool straightFlag = a_reader.ReadBits(1) != 0;
                const uint8_t numBits = static_cast<uint8_t>(a_reader.ReadBits(4)) + 2;

                EdgeTwips edge{};
                edge.x0 = currX;
                edge.y0 = currY;

                if (straightFlag) {
                    const bool generalLineFlag = a_reader.ReadBits(1) != 0;
                    int32_t dx = 0;
                    int32_t dy = 0;
                    if (generalLineFlag) {
                        dx = a_reader.ReadSignedBits(numBits);
                        dy = a_reader.ReadSignedBits(numBits);
                    } else {
                        const bool vertFlag = a_reader.ReadBits(1) != 0;
                        if (vertFlag) {
                            dy = a_reader.ReadSignedBits(numBits);
                        } else {
                            dx = a_reader.ReadSignedBits(numBits);
                        }
                    }
                    edge.x1 = currX + dx;
                    edge.y1 = currY + dy;
                    edge.isCurve = false;
                } else {
                    const int32_t cxDelta = a_reader.ReadSignedBits(numBits);
                    const int32_t cyDelta = a_reader.ReadSignedBits(numBits);
                    const int32_t axDelta = a_reader.ReadSignedBits(numBits);
                    const int32_t ayDelta = a_reader.ReadSignedBits(numBits);
                    edge.cx = currX + cxDelta;
                    edge.cy = currY + cyDelta;
                    edge.x1 = edge.cx + axDelta;
                    edge.y1 = edge.cy + ayDelta;
                    edge.isCurve = true;
                }

                currX = edge.x1;
                currY = edge.y1;

                if (fillStyle1 > 0) {
                    glyph.edges.push_back(edge);
                }
                if (fillStyle0 > 0 && fillStyle0 != fillStyle1) {
                    EdgeTwips rev = edge;
                    rev.x0 = edge.x1;
                    rev.y0 = edge.y1;
                    rev.x1 = edge.x0;
                    rev.y1 = edge.y0;
                    glyph.edges.push_back(rev);
                }
            }
        }

        return glyph;
    }

    std::pair<int32_t, int32_t> TransformGlyphPointToTwips(
        int32_t a_gx,
        int32_t a_gy,
        double a_scale,
        int32_t a_penXTwips,
        int32_t a_penYTwips,
        const Matrix2D& a_textMatrix)
    {
        const double lxPx = (static_cast<double>(a_penXTwips) + static_cast<double>(a_gx) * a_scale) / 20.0;
        const double lyPx = (static_cast<double>(a_penYTwips) + static_cast<double>(a_gy) * a_scale) / 20.0;
        const double fxPx = static_cast<double>(a_textMatrix.a) * lxPx +
                            static_cast<double>(a_textMatrix.c) * lyPx +
                            static_cast<double>(a_textMatrix.tx);
        const double fyPx = static_cast<double>(a_textMatrix.b) * lxPx +
                            static_cast<double>(a_textMatrix.d) * lyPx +
                            static_cast<double>(a_textMatrix.ty);
        return {
            static_cast<int32_t>(std::lround(fxPx * 20.0)),
            static_cast<int32_t>(std::lround(fyPx * 20.0))
        };
    }
}

namespace MAP76::SWF
{
    ParsedFont FontTextParser::ParseFont(uint16_t a_tagType, BitReader& a_reader)
    {
        ParsedFont font{};
        font.fontId = a_reader.ReadUI16();
        font.emSquare = (a_tagType == static_cast<uint16_t>(TagType::DefineFont3)) ? 20480.0f : 1024.0f;

        if (a_tagType == static_cast<uint16_t>(TagType::DefineFont)) {
            const std::size_t offsetTableStart = a_reader.ByteOffset();
            if (a_reader.BytesRemaining() < 2) {
                return font;
            }
            const uint16_t firstOffset = a_reader.ReadUI16();
            const uint16_t numGlyphs = firstOffset / 2;
            std::vector<uint32_t> offsets;
            offsets.reserve(numGlyphs);
            offsets.push_back(firstOffset);
            for (uint16_t i = 1; i < numGlyphs; ++i) {
                offsets.push_back(a_reader.ReadUI16());
            }
            font.glyphs.reserve(numGlyphs);
            for (uint16_t i = 0; i < numGlyphs; ++i) {
                a_reader.Seek(offsetTableStart + offsets[i]);
                font.glyphs.push_back(ParseGlyphShape(a_reader));
            }
            return font;
        }

        // DefineFont2 / DefineFont3
        const uint8_t flags = a_reader.ReadUI8();
        const bool wideOffsets = (flags & 0x08) != 0;
        (void)a_reader.ReadUI8(); // LanguageCode
        const uint8_t nameLen = a_reader.ReadUI8();
        (void)a_reader.ReadBytes(nameLen);
        const uint16_t numGlyphs = a_reader.ReadUI16();

        if (numGlyphs == 0) {
            return font;
        }

        const std::size_t offsetTableStart = a_reader.ByteOffset();
        std::vector<uint32_t> offsets;
        offsets.reserve(numGlyphs);
        for (uint16_t i = 0; i < numGlyphs; ++i) {
            offsets.push_back(wideOffsets ? a_reader.ReadUI32() : a_reader.ReadUI16());
        }
        (void)(wideOffsets ? a_reader.ReadUI32() : a_reader.ReadUI16()); // CodeTableOffset

        const std::size_t totalSize = a_reader.ByteOffset() + a_reader.BytesRemaining();
        font.glyphs.reserve(numGlyphs);
        for (uint16_t i = 0; i < numGlyphs; ++i) {
            const std::size_t target = offsetTableStart + offsets[i];
            if (target < totalSize) {
                a_reader.Seek(target);
                font.glyphs.push_back(ParseGlyphShape(a_reader));
            } else {
                font.glyphs.push_back(FontGlyph{});
            }
        }
        return font;
    }

    ShapeDef FontTextParser::ParseText(
        uint16_t a_tagType,
        BitReader& a_reader,
        const std::map<uint16_t, ParsedFont>& a_fonts,
        uint16_t& a_outCharId)
    {
        ShapeDef result{};
        a_outCharId = a_reader.ReadUI16();
        (void)a_reader.ReadRect(); // TextBounds
        const Matrix2D textMatrix = a_reader.ReadMatrix();
        const uint8_t glyphBits = a_reader.ReadUI8();
        const uint8_t advanceBits = a_reader.ReadUI8();

        const bool hasAlpha = (a_tagType == static_cast<uint16_t>(TagType::DefineText2));

        uint16_t fontId = 0;
        uint16_t textHeight = 240;
        ColorRGBA color{};
        int32_t penX = 0;
        int32_t penY = 0;

        struct ColorBatch
        {
            ColorRGBA color{};
            std::vector<EdgeTwips> edges;
        };
        std::vector<ColorBatch> batches;

        auto appendToBatch = [&](const ColorRGBA& a_col, const EdgeTwips& a_edge) {
            if (!batches.empty()) {
                const auto& prev = batches.back().color;
                if (prev.r == a_col.r && prev.g == a_col.g && prev.b == a_col.b && prev.a == a_col.a) {
                    batches.back().edges.push_back(a_edge);
                    return;
                }
            }
            batches.push_back(ColorBatch{.color = a_col, .edges = {a_edge}});
        };

        while (a_reader.BytesRemaining() >= 1) {
            const uint8_t flags = a_reader.ReadUI8();
            if (flags == 0) {
                break;
            }

            const bool hasFont    = (flags & 0x08) != 0;
            const bool hasColor   = (flags & 0x04) != 0;
            const bool hasYOffset = (flags & 0x02) != 0;
            const bool hasXOffset = (flags & 0x01) != 0;

            if (hasFont) {
                fontId = a_reader.ReadUI16();
            }
            if (hasColor) {
                color = hasAlpha ? a_reader.ReadRGBA() : a_reader.ReadRGB();
            }
            if (hasXOffset) {
                penX = a_reader.ReadSI16();
            }
            if (hasYOffset) {
                penY = a_reader.ReadSI16();
            }
            if (hasFont) {
                textHeight = a_reader.ReadUI16();
            }

            const uint8_t glyphCount = a_reader.ReadUI8();
            auto fontIt = a_fonts.find(fontId);

            for (uint8_t g = 0; g < glyphCount; ++g) {
                const uint32_t glyphIndex = a_reader.ReadBits(glyphBits);
                const int32_t advance = a_reader.ReadSignedBits(advanceBits);

                if (fontIt != a_fonts.end() && glyphIndex < fontIt->second.glyphs.size()) {
                    const double scale = static_cast<double>(textHeight) /
                                         static_cast<double>(fontIt->second.emSquare);
                    const auto& glyph = fontIt->second.glyphs[glyphIndex];

                    for (const auto& ge : glyph.edges) {
                        auto [x0, y0] = TransformGlyphPointToTwips(ge.x0, ge.y0, scale, penX, penY, textMatrix);
                        auto [x1, y1] = TransformGlyphPointToTwips(ge.x1, ge.y1, scale, penX, penY, textMatrix);
                        EdgeTwips outEdge{};
                        outEdge.x0 = x0;
                        outEdge.y0 = y0;
                        outEdge.x1 = x1;
                        outEdge.y1 = y1;
                        outEdge.isCurve = ge.isCurve;
                        if (ge.isCurve) {
                            auto [cx, cy] = TransformGlyphPointToTwips(ge.cx, ge.cy, scale, penX, penY, textMatrix);
                            outEdge.cx = cx;
                            outEdge.cy = cy;
                        }
                        appendToBatch(color, outEdge);
                    }
                }

                penX += advance;
            }
        }

        const std::string idPrefix = "t" + std::to_string(a_outCharId);
        std::size_t opCounter = 0;
        for (const auto& batch : batches) {
            if (batch.edges.empty()) {
                continue;
            }
            std::string d = ShapeParser::ChainFillEdges(batch.edges);
            if (d.empty()) {
                continue;
            }
            ShapeDrawOp op{};
            op.id = idPrefix + "_" + std::to_string(opCounter++);
            op.d = std::move(d);
            op.fill = batch.color.ToHex();
            op.alpha = batch.color.Opacity();
            result.ops.push_back(std::move(op));
        }

        return result;
    }
}
