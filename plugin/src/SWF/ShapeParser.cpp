#include "SWF/ShapeParser.h"
#include <charconv>
#include <unordered_map>

namespace
{
    using namespace MAP76::SWF;

    std::string FormatCoord(float a_val)
    {
        char buffer[32];
        auto [ptr, ec] = std::to_chars(buffer, buffer + sizeof(buffer), a_val, std::chars_format::fixed, 2);
        std::string_view sv(buffer, ptr - buffer);

        if (auto dotPos = sv.find('.'); dotPos != std::string_view::npos) {
            while (sv.ends_with('0')) {
                sv.remove_suffix(1);
            }
            if (sv.ends_with('.')) {
                sv.remove_suffix(1);
            }
        }
        if (sv == "-0") {
            return "0";
        }
        return std::string(sv);
    }

    std::string FormatTwips(int32_t a_twips)
    {
        return FormatCoord(static_cast<float>(a_twips) / 20.0f);
    }

    uint64_t PackPoint(int32_t a_x, int32_t a_y) noexcept
    {
        return (static_cast<uint64_t>(static_cast<uint32_t>(a_x)) << 32) |
               static_cast<uint32_t>(a_y);
    }

    void AppendMove(std::string& a_out, int32_t a_x, int32_t a_y)
    {
        if (!a_out.empty()) {
            a_out.push_back(' ');
        }
        a_out += "M";
        a_out += FormatTwips(a_x);
        a_out.push_back(' ');
        a_out += FormatTwips(a_y);
    }

    void AppendEdgeCmd(std::string& a_out, const EdgeTwips& a_edge)
    {
        a_out.push_back(' ');
        if (a_edge.isCurve) {
            a_out += "Q";
            a_out += FormatTwips(a_edge.cx);
            a_out.push_back(' ');
            a_out += FormatTwips(a_edge.cy);
            a_out.push_back(' ');
            a_out += FormatTwips(a_edge.x1);
            a_out.push_back(' ');
            a_out += FormatTwips(a_edge.y1);
        } else {
            a_out += "L";
            a_out += FormatTwips(a_edge.x1);
            a_out.push_back(' ');
            a_out += FormatTwips(a_edge.y1);
        }
    }

    std::string MapCapStyle(uint32_t a_cap)
    {
        switch (a_cap) {
        case 1: return "butt"; // SWF CapStyle 1 = No cap -> Canvas "butt"
        case 2: return "square";
        default: return "round";
        }
    }

    std::string MapJoinStyle(uint32_t a_join)
    {
        switch (a_join) {
        case 1: return "bevel";
        case 2: return "miter";
        default: return "round";
        }
    }

    std::string MapSpreadMode(uint32_t a_spread)
    {
        switch (a_spread) {
        case 1: return "reflect";
        case 2: return "repeat";
        default: return "pad";
        }
    }

    uint16_t ReadStyleCount(uint16_t a_tagType, BitReader& a_reader)
    {
        uint16_t count = a_reader.ReadUI8();
        if (a_tagType != static_cast<uint16_t>(TagType::DefineShape) && count == 0xFF) {
            count = a_reader.ReadUI16();
        }
        return count;
    }

    void ParseFillStyleArray(uint16_t a_tagType, BitReader& a_reader, std::vector<ParsedFillStyle>& a_outFills)
    {
        a_outFills.clear();
        const uint16_t fillCount = ReadStyleCount(a_tagType, a_reader);
        a_outFills.reserve(fillCount);
        for (uint16_t i = 0; i < fillCount; ++i) {
            a_outFills.push_back(ShapeParser::ParseFillStyle(a_tagType, a_reader));
        }
    }

    void ParseLineStyleArray(uint16_t a_tagType, BitReader& a_reader, std::vector<ParsedLineStyle>& a_outLines)
    {
        a_outLines.clear();
        const uint16_t lineCount = ReadStyleCount(a_tagType, a_reader);
        a_outLines.reserve(lineCount);
        for (uint16_t i = 0; i < lineCount; ++i) {
            a_outLines.push_back(ShapeParser::ParseLineStyle(a_tagType, a_reader));
        }
    }
}

namespace MAP76::SWF
{
    ParsedFillStyle ShapeParser::ParseFillStyle(uint16_t a_tagType, BitReader& a_reader)
    {
        const auto tagType = static_cast<TagType>(a_tagType);
        const bool hasAlpha = (tagType == TagType::DefineShape3 || tagType == TagType::DefineShape4);

        ParsedFillStyle style{};
        const uint8_t fillType = a_reader.ReadUI8();

        if (fillType == 0x00) {
            style.kind = ParsedFillStyle::Kind::Solid;
            style.color = hasAlpha ? a_reader.ReadRGBA() : a_reader.ReadRGB();
        } else if (fillType == 0x10 || fillType == 0x12 || fillType == 0x13) {
            style.kind = ParsedFillStyle::Kind::Gradient;
            style.gradient.kind = (fillType == 0x10) ? "linear" : "radial";
            style.gradient.matrix = a_reader.ReadMatrix();

            a_reader.AlignByte();
            const uint32_t spreadMode = a_reader.ReadBits(2);
            (void)a_reader.ReadBits(2); // InterpolationMode
            const uint32_t numGradients = a_reader.ReadBits(4);

            style.gradient.spreadMode = MapSpreadMode(spreadMode);
            style.gradient.stops.reserve(numGradients);

            for (uint32_t g = 0; g < numGradients; ++g) {
                const uint8_t ratio = a_reader.ReadUI8();
                const ColorRGBA col = hasAlpha ? a_reader.ReadRGBA() : a_reader.ReadRGB();
                style.gradient.stops.push_back(GradientStop{
                    .offset = static_cast<float>(ratio) / 255.0f,
                    .color = col.ToHex(),
                    .alpha = col.Opacity()
                });
            }

            if (fillType == 0x13) {
                style.gradient.focalPoint = static_cast<float>(a_reader.ReadSI16()) / 256.0f;
            }
        } else if (fillType >= 0x40 && fillType <= 0x43) {
            style.kind = ParsedFillStyle::Kind::BitmapPlaceholder;
            (void)a_reader.ReadUI16();   // BitmapId
            (void)a_reader.ReadMatrix(); // BitmapMatrix
        } else {
            style.kind = ParsedFillStyle::Kind::BitmapPlaceholder;
        }

        return style;
    }

    ParsedLineStyle ShapeParser::ParseLineStyle(uint16_t a_tagType, BitReader& a_reader)
    {
        const auto tagType = static_cast<TagType>(a_tagType);
        ParsedLineStyle line{};

        const uint16_t widthTwips = a_reader.ReadUI16();
        line.width = (widthTwips == 0) ? 1.0f : (static_cast<float>(widthTwips) / 20.0f);

        if (tagType == TagType::DefineShape4) {
            const uint32_t startCap = a_reader.ReadBits(2);
            const uint32_t joinStyle = a_reader.ReadBits(2);
            const bool hasFill = a_reader.ReadBits(1) != 0;
            line.noHScale = a_reader.ReadBits(1) != 0;
            line.noVScale = a_reader.ReadBits(1) != 0;
            (void)a_reader.ReadBits(1); // PixelHintingFlag
            (void)a_reader.ReadBits(5); // Reserved
            line.noClose = a_reader.ReadBits(1) != 0;
            (void)a_reader.ReadBits(2); // EndCapStyle

            line.cap = MapCapStyle(startCap);
            line.join = MapJoinStyle(joinStyle);

            if (joinStyle == 2) {
                line.miterLimit = a_reader.ReadFixed8();
            }

            if (!hasFill) {
                line.color = a_reader.ReadRGBA();
            } else {
                const ParsedFillStyle fill = ParseFillStyle(a_tagType, a_reader);
                if (fill.kind == ParsedFillStyle::Kind::Gradient) {
                    line.gradient = fill.gradient;
                } else {
                    line.color = fill.color;
                }
            }
        } else {
            line.color = (tagType == TagType::DefineShape3) ? a_reader.ReadRGBA() : a_reader.ReadRGB();
        }

        return line;
    }

    std::string ShapeParser::ChainFillEdges(const std::vector<EdgeTwips>& a_edges)
    {
        if (a_edges.empty()) {
            return {};
        }

        std::unordered_map<uint64_t, std::vector<std::size_t>> startMap;
        startMap.reserve(a_edges.size());
        for (std::size_t i = 0; i < a_edges.size(); ++i) {
            startMap[PackPoint(a_edges[i].x0, a_edges[i].y0)].push_back(i);
        }

        std::vector<uint8_t> used(a_edges.size(), 0);
        std::string svgPath;

        for (std::size_t i = 0; i < a_edges.size(); ++i) {
            if (used[i]) {
                continue;
            }

            const int32_t startX = a_edges[i].x0;
            const int32_t startY = a_edges[i].y0;
            AppendMove(svgPath, startX, startY);

            std::size_t curIdx = i;
            int32_t curX = startX;
            int32_t curY = startY;

            for (;;) {
                used[curIdx] = 1;
                const EdgeTwips& e = a_edges[curIdx];
                AppendEdgeCmd(svgPath, e);
                curX = e.x1;
                curY = e.y1;

                if (curX == startX && curY == startY) {
                    break;
                }

                auto it = startMap.find(PackPoint(curX, curY));
                if (it == startMap.end()) {
                    break;
                }

                std::size_t nextIdx = a_edges.size();
                for (std::size_t cand : it->second) {
                    if (!used[cand]) {
                        nextIdx = cand;
                        break;
                    }
                }
                if (nextIdx == a_edges.size()) {
                    break;
                }
                curIdx = nextIdx;
            }

            svgPath += " Z";
        }

        return svgPath;
    }

    std::string ShapeParser::ChainStrokeEdges(const std::vector<EdgeTwips>& a_edges, bool a_noClose)
    {
        if (a_edges.empty()) {
            return {};
        }

        std::unordered_map<uint64_t, std::vector<std::size_t>> startMap;
        startMap.reserve(a_edges.size());
        for (std::size_t i = 0; i < a_edges.size(); ++i) {
            startMap[PackPoint(a_edges[i].x0, a_edges[i].y0)].push_back(i);
        }

        std::vector<uint8_t> used(a_edges.size(), 0);
        std::string svgPath;

        for (std::size_t i = 0; i < a_edges.size(); ++i) {
            if (used[i]) {
                continue;
            }

            const int32_t startX = a_edges[i].x0;
            const int32_t startY = a_edges[i].y0;
            AppendMove(svgPath, startX, startY);

            std::size_t curIdx = i;
            int32_t curX = startX;
            int32_t curY = startY;

            for (;;) {
                used[curIdx] = 1;
                const EdgeTwips& e = a_edges[curIdx];
                AppendEdgeCmd(svgPath, e);
                curX = e.x1;
                curY = e.y1;

                if (curX == startX && curY == startY) {
                    if (!a_noClose) {
                        svgPath += " Z";
                    }
                    break;
                }

                auto it = startMap.find(PackPoint(curX, curY));
                if (it == startMap.end()) {
                    break;
                }

                std::size_t nextIdx = a_edges.size();
                for (std::size_t cand : it->second) {
                    if (!used[cand]) {
                        nextIdx = cand;
                        break;
                    }
                }
                if (nextIdx == a_edges.size()) {
                    break;
                }
                curIdx = nextIdx;
            }
        }

        return svgPath;
    }

    void ShapeParser::EmitLayerOps(
        std::string_view a_idPrefix,
        const std::vector<ParsedFillStyle>& a_fills,
        const std::vector<ParsedLineStyle>& a_lines,
        const std::vector<std::vector<EdgeTwips>>& a_fillBuckets,
        const std::vector<std::vector<EdgeTwips>>& a_lineBuckets,
        bool a_windingNonZero,
        std::size_t& a_opCounter,
        std::vector<ShapeDrawOp>& a_outOps)
    {
        for (std::size_t i = 0; i < a_fillBuckets.size(); ++i) {
            if (a_fillBuckets[i].empty() || i >= a_fills.size()) {
                continue;
            }
            const ParsedFillStyle& fs = a_fills[i];
            if (fs.kind == ParsedFillStyle::Kind::BitmapPlaceholder) {
                continue;
            }

            std::string d = ChainFillEdges(a_fillBuckets[i]);
            if (d.empty()) {
                continue;
            }

            ShapeDrawOp op{};
            op.id = std::string(a_idPrefix) + "_" + std::to_string(a_opCounter++);
            op.d = std::move(d);
            op.windingNonZero = a_windingNonZero;
            if (fs.kind == ParsedFillStyle::Kind::Gradient) {
                op.gradient = fs.gradient;
            } else {
                op.fill = fs.color.ToHex();
                op.alpha = fs.color.Opacity();
            }
            a_outOps.push_back(std::move(op));
        }

        for (std::size_t i = 0; i < a_lineBuckets.size(); ++i) {
            if (a_lineBuckets[i].empty() || i >= a_lines.size()) {
                continue;
            }
            const ParsedLineStyle& ls = a_lines[i];
            if (!ls.gradient.has_value() && ls.color.a == 0) {
                continue;
            }

            std::string d = ChainStrokeEdges(a_lineBuckets[i], ls.noClose);
            if (d.empty()) {
                continue;
            }

            StrokeStyle st{};
            st.width = ls.width;
            st.cap = ls.cap;
            st.join = ls.join;
            st.miterLimit = ls.miterLimit;
            st.noHScale = ls.noHScale;
            st.noVScale = ls.noVScale;
            if (ls.gradient.has_value()) {
                st.gradient = ls.gradient;
            } else {
                st.color = ls.color.ToHex();
                st.alpha = ls.color.Opacity();
            }

            ShapeDrawOp op{};
            op.id = std::string(a_idPrefix) + "_" + std::to_string(a_opCounter++);
            op.d = std::move(d);
            op.stroke = std::move(st);
            a_outOps.push_back(std::move(op));
        }
    }

    ExtractedShape ShapeParser::Parse(uint16_t a_tagType, BitReader& a_reader)
    {
        const auto tagType = static_cast<TagType>(a_tagType);

        ExtractedShape result{};
        result.shapeId = a_reader.ReadUI16();
        result.bounds = a_reader.ReadRect();

        if (tagType == TagType::DefineShape4) {
            (void)a_reader.ReadRect(); // EdgeBounds
            (void)a_reader.ReadBits(5); // Reserved
            result.usesFillWindingRule = a_reader.ReadBits(1) != 0;
            (void)a_reader.ReadBits(1); // UsesNonScalingStrokes
            (void)a_reader.ReadBits(1); // UsesScalingStrokes
        }

        std::vector<ParsedFillStyle> fills;
        std::vector<ParsedLineStyle> lines;
        ParseFillStyleArray(a_tagType, a_reader, fills);
        ParseLineStyleArray(a_tagType, a_reader, lines);

        std::vector<std::vector<EdgeTwips>> fillBuckets(fills.size());
        std::vector<std::vector<EdgeTwips>> lineBuckets(lines.size());

        a_reader.AlignByte();
        uint8_t numFillBits = static_cast<uint8_t>(a_reader.ReadBits(4));
        uint8_t numLineBits = static_cast<uint8_t>(a_reader.ReadBits(4));

        int32_t currX = 0;
        int32_t currY = 0;
        uint16_t fillStyle0 = 0;
        uint16_t fillStyle1 = 0;
        uint16_t lineStyle = 0;

        const std::string idPrefix = "s" + std::to_string(result.shapeId);
        std::size_t opCounter = 0;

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
                    EmitLayerOps(
                        idPrefix,
                        fills,
                        lines,
                        fillBuckets,
                        lineBuckets,
                        result.usesFillWindingRule,
                        opCounter,
                        result.ops
                    );

                    ParseFillStyleArray(a_tagType, a_reader, fills);
                    ParseLineStyleArray(a_tagType, a_reader, lines);
                    fillBuckets.assign(fills.size(), {});
                    lineBuckets.assign(lines.size(), {});

                    a_reader.AlignByte();
                    numFillBits = static_cast<uint8_t>(a_reader.ReadBits(4));
                    numLineBits = static_cast<uint8_t>(a_reader.ReadBits(4));
                    fillStyle0 = 0;
                    fillStyle1 = 0;
                    lineStyle = 0;
                }
            } else {
                const bool straightFlag = a_reader.ReadBits(1) != 0;
                const uint8_t numBits = static_cast<uint8_t>(a_reader.ReadBits(4)) + 2;

                const int32_t startX = currX;
                const int32_t startY = currY;
                EdgeTwips edge{};
                edge.x0 = startX;
                edge.y0 = startY;

                if (straightFlag) {
                    const bool generalLineFlag = a_reader.ReadBits(1) != 0;
                    int32_t deltaX = 0;
                    int32_t deltaY = 0;

                    if (generalLineFlag) {
                        deltaX = a_reader.ReadSignedBits(numBits);
                        deltaY = a_reader.ReadSignedBits(numBits);
                    } else {
                        const bool vertLineFlag = a_reader.ReadBits(1) != 0;
                        if (vertLineFlag) {
                            deltaY = a_reader.ReadSignedBits(numBits);
                        } else {
                            deltaX = a_reader.ReadSignedBits(numBits);
                        }
                    }

                    edge.x1 = startX + deltaX;
                    edge.y1 = startY + deltaY;
                    edge.isCurve = false;
                } else {
                    const int32_t controlDeltaX = a_reader.ReadSignedBits(numBits);
                    const int32_t controlDeltaY = a_reader.ReadSignedBits(numBits);
                    const int32_t anchorDeltaX  = a_reader.ReadSignedBits(numBits);
                    const int32_t anchorDeltaY  = a_reader.ReadSignedBits(numBits);

                    edge.cx = startX + controlDeltaX;
                    edge.cy = startY + controlDeltaY;
                    edge.x1 = edge.cx + anchorDeltaX;
                    edge.y1 = edge.cy + anchorDeltaY;
                    edge.isCurve = true;
                }

                currX = edge.x1;
                currY = edge.y1;

                if (fillStyle1 > 0 && fillStyle1 <= fillBuckets.size()) {
                    fillBuckets[fillStyle1 - 1].push_back(edge);
                }
                if (fillStyle0 > 0 && fillStyle0 <= fillBuckets.size() && fillStyle0 != fillStyle1) {
                    EdgeTwips rev = edge;
                    rev.x0 = edge.x1;
                    rev.y0 = edge.y1;
                    rev.x1 = edge.x0;
                    rev.y1 = edge.y0;
                    fillBuckets[fillStyle0 - 1].push_back(rev);
                }
                if (lineStyle > 0 && lineStyle <= lineBuckets.size()) {
                    lineBuckets[lineStyle - 1].push_back(edge);
                }
            }
        }

        EmitLayerOps(
            idPrefix,
            fills,
            lines,
            fillBuckets,
            lineBuckets,
            result.usesFillWindingRule,
            opCounter,
            result.ops
        );

        return result;
    }
}
