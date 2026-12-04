#include "SWF/MorphParser.h"
#include <algorithm>
#include <cmath>

namespace
{
    using namespace MAP76::SWF;

    uint16_t ReadExtendedCount(BitReader& a_reader)
    {
        uint16_t count = a_reader.ReadUI8();
        if (count == 0xFF) {
            count = a_reader.ReadUI16();
        }
        return count;
    }

    float LerpF(float a_start, float a_end, float a_t) noexcept
    {
        return a_start + (a_end - a_start) * a_t;
    }

    int32_t LerpTwips(int32_t a_start, int32_t a_end, float a_t) noexcept
    {
        return static_cast<int32_t>(std::lround(
            static_cast<double>(a_start) + static_cast<double>(a_end - a_start) * static_cast<double>(a_t)
        ));
    }

    uint8_t LerpU8(uint8_t a_start, uint8_t a_end, float a_t) noexcept
    {
        const float v = LerpF(static_cast<float>(a_start), static_cast<float>(a_end), a_t);
        return static_cast<uint8_t>(std::clamp(std::lround(v), 0L, 255L));
    }

    ColorRGBA LerpColor(const ColorRGBA& a_s, const ColorRGBA& a_e, float a_t) noexcept
    {
        return ColorRGBA{
            .r = LerpU8(a_s.r, a_e.r, a_t),
            .g = LerpU8(a_s.g, a_e.g, a_t),
            .b = LerpU8(a_s.b, a_e.b, a_t),
            .a = LerpU8(a_s.a, a_e.a, a_t)
        };
    }

    Matrix2D LerpMatrix(const Matrix2D& a_s, const Matrix2D& a_e, float a_t) noexcept
    {
        return Matrix2D{
            .a  = LerpF(a_s.a,  a_e.a,  a_t),
            .b  = LerpF(a_s.b,  a_e.b,  a_t),
            .c  = LerpF(a_s.c,  a_e.c,  a_t),
            .d  = LerpF(a_s.d,  a_e.d,  a_t),
            .tx = LerpF(a_s.tx, a_e.tx, a_t),
            .ty = LerpF(a_s.ty, a_e.ty, a_t)
        };
    }

    std::string MapCap(uint32_t a_cap)
    {
        switch (a_cap) {
        case 1: return "butt";
        case 2: return "square";
        default: return "round";
        }
    }

    std::string MapJoin(uint32_t a_join)
    {
        switch (a_join) {
        case 1: return "bevel";
        case 2: return "miter";
        default: return "round";
        }
    }

    std::string MapSpread(uint32_t a_spread)
    {
        switch (a_spread) {
        case 1: return "reflect";
        case 2: return "repeat";
        default: return "pad";
        }
    }

    MorphFillStyle ParseMorphFillStyle(BitReader& a_reader)
    {
        MorphFillStyle style{};
        const uint8_t fillType = a_reader.ReadUI8();

        if (fillType == 0x00) {
            style.kind = ParsedFillStyle::Kind::Solid;
            style.startColor = a_reader.ReadRGBA();
            style.endColor = a_reader.ReadRGBA();
        } else if (fillType == 0x10 || fillType == 0x12 || fillType == 0x13) {
            style.kind = ParsedFillStyle::Kind::Gradient;
            style.gradKind = (fillType == 0x10) ? "linear" : "radial";
            style.startMatrix = a_reader.ReadMatrix();
            style.endMatrix = a_reader.ReadMatrix();

            a_reader.AlignByte();
            const uint32_t spread = a_reader.ReadBits(2);
            (void)a_reader.ReadBits(2);
            const uint32_t numGrads = a_reader.ReadBits(4);
            style.spreadMode = MapSpread(spread);
            style.stops.reserve(numGrads);

            for (uint32_t g = 0; g < numGrads; ++g) {
                MorphColorGradientStop st{};
                st.startRatio = a_reader.ReadUI8();
                st.startColor = a_reader.ReadRGBA();
                st.endRatio = a_reader.ReadUI8();
                st.endColor = a_reader.ReadRGBA();
                style.stops.push_back(st);
            }

            if (fillType == 0x13) {
                style.hasFocal = true;
                style.startFocal = static_cast<float>(a_reader.ReadSI16()) / 256.0f;
                style.endFocal = static_cast<float>(a_reader.ReadSI16()) / 256.0f;
            }
        } else if (fillType >= 0x40 && fillType <= 0x43) {
            style.kind = ParsedFillStyle::Kind::BitmapPlaceholder;
            (void)a_reader.ReadUI16();
            (void)a_reader.ReadMatrix();
            (void)a_reader.ReadMatrix();
        } else {
            style.kind = ParsedFillStyle::Kind::BitmapPlaceholder;
        }

        return style;
    }

    MorphLineStyle ParseMorphLineStyle(uint16_t a_tagType, BitReader& a_reader)
    {
        MorphLineStyle line{};
        line.startWidth = a_reader.ReadUI16();
        line.endWidth = a_reader.ReadUI16();

        if (a_tagType == static_cast<uint16_t>(TagType::DefineMorphShape2)) {
            const uint32_t startCap = a_reader.ReadBits(2);
            const uint32_t joinStyle = a_reader.ReadBits(2);
            const bool hasFill = a_reader.ReadBits(1) != 0;
            line.noHScale = a_reader.ReadBits(1) != 0;
            line.noVScale = a_reader.ReadBits(1) != 0;
            (void)a_reader.ReadBits(1); // PixelHintingFlag
            (void)a_reader.ReadBits(5); // Reserved
            line.noClose = a_reader.ReadBits(1) != 0;
            (void)a_reader.ReadBits(2); // EndCapStyle

            line.cap = MapCap(startCap);
            line.join = MapJoin(joinStyle);

            if (joinStyle == 2) {
                line.miterLimit = a_reader.ReadFixed8();
            }
            if (!hasFill) {
                line.startColor = a_reader.ReadRGBA();
                line.endColor = a_reader.ReadRGBA();
            } else {
                line.fill = ParseMorphFillStyle(a_reader);
            }
        } else {
            line.startColor = a_reader.ReadRGBA();
            line.endColor = a_reader.ReadRGBA();
        }
        return line;
    }

    void ParseEdgeList(BitReader& a_reader, std::vector<MorphStartEdge>& a_outEdges)
    {
        a_reader.AlignByte();
        const uint8_t numFillBits = static_cast<uint8_t>(a_reader.ReadBits(4));
        const uint8_t numLineBits = static_cast<uint8_t>(a_reader.ReadBits(4));

        int32_t currX = 0;
        int32_t currY = 0;
        uint16_t fillStyle0 = 0;
        uint16_t fillStyle1 = 0;
        uint16_t lineStyle = 0;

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
                    lineStyle = static_cast<uint16_t>(a_reader.ReadBits(numLineBits));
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

                a_outEdges.push_back(MorphStartEdge{
                    .edge = edge,
                    .fillStyle0 = fillStyle0,
                    .fillStyle1 = fillStyle1,
                    .lineStyle = lineStyle
                });
            }
        }
    }

    ParsedFillStyle EvaluateMorphFill(const MorphFillStyle& a_mf, float a_t)
    {
        ParsedFillStyle out{};
        out.kind = a_mf.kind;
        if (a_mf.kind == ParsedFillStyle::Kind::Solid) {
            out.color = LerpColor(a_mf.startColor, a_mf.endColor, a_t);
        } else if (a_mf.kind == ParsedFillStyle::Kind::Gradient) {
            out.gradient.kind = a_mf.gradKind;
            out.gradient.matrix = LerpMatrix(a_mf.startMatrix, a_mf.endMatrix, a_t);
            out.gradient.spreadMode = a_mf.spreadMode;
            if (a_mf.hasFocal) {
                out.gradient.focalPoint = LerpF(a_mf.startFocal, a_mf.endFocal, a_t);
            }
            out.gradient.stops.reserve(a_mf.stops.size());
            for (const auto& s : a_mf.stops) {
                const uint8_t ratio = LerpU8(s.startRatio, s.endRatio, a_t);
                const ColorRGBA col = LerpColor(s.startColor, s.endColor, a_t);
                out.gradient.stops.push_back(GradientStop{
                    .offset = static_cast<float>(ratio) / 255.0f,
                    .color = col.ToHex(),
                    .alpha = col.Opacity()
                });
            }
        }
        return out;
    }
}

namespace MAP76::SWF
{
    ParsedMorphShape MorphParser::Parse(uint16_t a_tagType, BitReader& a_reader)
    {
        ParsedMorphShape morph{};
        morph.characterId = a_reader.ReadUI16();
        (void)a_reader.ReadRect(); // StartBounds
        (void)a_reader.ReadRect(); // EndBounds

        if (a_tagType == static_cast<uint16_t>(TagType::DefineMorphShape2)) {
            (void)a_reader.ReadRect(); // StartEdgeBounds
            (void)a_reader.ReadRect(); // EndEdgeBounds
            (void)a_reader.ReadBits(8); // Reserved + stroke scaling flags
        }

        const uint32_t offset = a_reader.ReadUI32();
        const std::size_t endEdgesOffset = a_reader.ByteOffset() + offset;

        const uint16_t fillCount = ReadExtendedCount(a_reader);
        morph.fills.reserve(fillCount);
        for (uint16_t i = 0; i < fillCount; ++i) {
            morph.fills.push_back(ParseMorphFillStyle(a_reader));
        }

        const uint16_t lineCount = ReadExtendedCount(a_reader);
        morph.lines.reserve(lineCount);
        for (uint16_t i = 0; i < lineCount; ++i) {
            morph.lines.push_back(ParseMorphLineStyle(a_tagType, a_reader));
        }

        ParseEdgeList(a_reader, morph.startEdges);

        if (endEdgesOffset <= a_reader.ByteOffset() + a_reader.BytesRemaining()) {
            a_reader.Seek(endEdgesOffset);
            std::vector<MorphStartEdge> endRaw;
            ParseEdgeList(a_reader, endRaw);
            morph.endEdges.reserve(endRaw.size());
            for (const auto& r : endRaw) {
                morph.endEdges.push_back(r.edge);
            }
        }

        return morph;
    }

    ShapeDef MorphParser::Evaluate(const ParsedMorphShape& a_morph, uint16_t a_ratio)
    {
        const float t = static_cast<float>(a_ratio) / 65535.0f;

        std::vector<ParsedFillStyle> fills;
        fills.reserve(a_morph.fills.size());
        for (const auto& mf : a_morph.fills) {
            fills.push_back(EvaluateMorphFill(mf, t));
        }

        std::vector<ParsedLineStyle> lines;
        lines.reserve(a_morph.lines.size());
        for (const auto& ml : a_morph.lines) {
            ParsedLineStyle ls{};
            const float widthTwips = LerpF(static_cast<float>(ml.startWidth), static_cast<float>(ml.endWidth), t);
            ls.width = (widthTwips <= 0.5f) ? 1.0f : (widthTwips / 20.0f);
            ls.cap = ml.cap;
            ls.join = ml.join;
            ls.miterLimit = ml.miterLimit;
            ls.noHScale = ml.noHScale;
            ls.noVScale = ml.noVScale;
            ls.noClose = ml.noClose;
            if (ml.fill.has_value()) {
                ParsedFillStyle pf = EvaluateMorphFill(*ml.fill, t);
                if (pf.kind == ParsedFillStyle::Kind::Gradient) {
                    ls.gradient = pf.gradient;
                } else {
                    ls.color = pf.color;
                }
            } else {
                ls.color = LerpColor(ml.startColor, ml.endColor, t);
            }
            lines.push_back(std::move(ls));
        }

        std::vector<std::vector<EdgeTwips>> fillBuckets(fills.size());
        std::vector<std::vector<EdgeTwips>> lineBuckets(lines.size());

        const std::size_t count = a_morph.startEdges.size();
        for (std::size_t i = 0; i < count; ++i) {
            const auto& se = a_morph.startEdges[i];
            const EdgeTwips& s = se.edge;
            EdgeTwips interp = s;

            if (i < a_morph.endEdges.size()) {
                const EdgeTwips& e = a_morph.endEdges[i];
                interp.x0 = LerpTwips(s.x0, e.x0, t);
                interp.y0 = LerpTwips(s.y0, e.y0, t);
                interp.x1 = LerpTwips(s.x1, e.x1, t);
                interp.y1 = LerpTwips(s.y1, e.y1, t);

                if (s.isCurve || e.isCurve) {
                    const int32_t scx = s.isCurve ? s.cx : ((s.x0 + s.x1) / 2);
                    const int32_t scy = s.isCurve ? s.cy : ((s.y0 + s.y1) / 2);
                    const int32_t ecx = e.isCurve ? e.cx : ((e.x0 + e.x1) / 2);
                    const int32_t ecy = e.isCurve ? e.cy : ((e.y0 + e.y1) / 2);
                    interp.cx = LerpTwips(scx, ecx, t);
                    interp.cy = LerpTwips(scy, ecy, t);
                    interp.isCurve = true;
                }
            }

            if (se.fillStyle1 > 0 && se.fillStyle1 <= fillBuckets.size()) {
                fillBuckets[se.fillStyle1 - 1].push_back(interp);
            }
            if (se.fillStyle0 > 0 && se.fillStyle0 <= fillBuckets.size() && se.fillStyle0 != se.fillStyle1) {
                EdgeTwips rev = interp;
                rev.x0 = interp.x1;
                rev.y0 = interp.y1;
                rev.x1 = interp.x0;
                rev.y1 = interp.y0;
                fillBuckets[se.fillStyle0 - 1].push_back(rev);
            }
            if (se.lineStyle > 0 && se.lineStyle <= lineBuckets.size()) {
                lineBuckets[se.lineStyle - 1].push_back(interp);
            }
        }

        ShapeDef shape{};
        const std::string idPrefix = "m" + std::to_string(a_morph.characterId) + "_" + std::to_string(a_ratio);
        std::size_t opCounter = 0;
        ShapeParser::EmitLayerOps(
            idPrefix,
            fills,
            lines,
            fillBuckets,
            lineBuckets,
            false,
            opCounter,
            shape.ops
        );
        return shape;
    }
}
