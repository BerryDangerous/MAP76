#pragma once

#include "SWF/BitReader.h"
#include "SWF/Types.h"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace MAP76::SWF
{
    struct EdgeTwips
    {
        int32_t x0{0};
        int32_t y0{0};
        int32_t cx{0};
        int32_t cy{0};
        int32_t x1{0};
        int32_t y1{0};
        bool isCurve{false};
    };

    struct ParsedFillStyle
    {
        enum class Kind
        {
            Solid,
            Gradient,
            BitmapPlaceholder
        };

        Kind kind{Kind::Solid};
        ColorRGBA color{};
        GradientStyle gradient{};
    };

    struct ParsedLineStyle
    {
        float width{1.0f};
        ColorRGBA color{};
        std::optional<GradientStyle> gradient;
        std::string cap{"round"};
        std::string join{"round"};
        float miterLimit{3.0f};
        bool noHScale{false};
        bool noVScale{false};
        bool noClose{false};
    };

    struct ExtractedShape
    {
        uint16_t shapeId{0};
        Rect bounds{};
        bool usesFillWindingRule{false};
        std::vector<ShapeDrawOp> ops;
    };

    /**
     * @brief Parses Flash SWF DefineShape1..4 tags and exposes shared style/contour helpers
     *        reused by morph and font/text extractors.
     */
    class ShapeParser
    {
    public:
        [[nodiscard]] static ExtractedShape Parse(uint16_t a_tagType, BitReader& a_reader);

        [[nodiscard]] static ParsedFillStyle ParseFillStyle(uint16_t a_tagType, BitReader& a_reader);
        [[nodiscard]] static ParsedLineStyle ParseLineStyle(uint16_t a_tagType, BitReader& a_reader);

        [[nodiscard]] static std::string ChainFillEdges(const std::vector<EdgeTwips>& a_edges);
        [[nodiscard]] static std::string ChainStrokeEdges(const std::vector<EdgeTwips>& a_edges, bool a_noClose = false);

        static void EmitLayerOps(
            std::string_view a_idPrefix,
            const std::vector<ParsedFillStyle>& a_fills,
            const std::vector<ParsedLineStyle>& a_lines,
            const std::vector<std::vector<EdgeTwips>>& a_fillBuckets,
            const std::vector<std::vector<EdgeTwips>>& a_lineBuckets,
            bool a_windingNonZero,
            std::size_t& a_opCounter,
            std::vector<ShapeDrawOp>& a_outOps
        );
    };
}
