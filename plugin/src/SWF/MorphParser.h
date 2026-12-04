#pragma once

#include "SWF/BitReader.h"
#include "SWF/ShapeParser.h"
#include "SWF/Types.h"
#include <cstdint>
#include <vector>

namespace MAP76::SWF
{
    struct MorphColorGradientStop
    {
        uint8_t startRatio{0};
        ColorRGBA startColor{};
        uint8_t endRatio{0};
        ColorRGBA endColor{};
    };

    struct MorphFillStyle
    {
        ParsedFillStyle::Kind kind{ParsedFillStyle::Kind::Solid};
        ColorRGBA startColor{};
        ColorRGBA endColor{};
        std::string gradKind{"linear"};
        Matrix2D startMatrix{};
        Matrix2D endMatrix{};
        std::vector<MorphColorGradientStop> stops;
        float startFocal{0.0f};
        float endFocal{0.0f};
        bool hasFocal{false};
        std::string spreadMode{"pad"};
    };

    struct MorphLineStyle
    {
        uint16_t startWidth{0};
        uint16_t endWidth{0};
        ColorRGBA startColor{};
        ColorRGBA endColor{};
        std::optional<MorphFillStyle> fill;
        std::string cap{"round"};
        std::string join{"round"};
        float miterLimit{3.0f};
        bool noHScale{false};
        bool noVScale{false};
        bool noClose{false};
    };

    struct MorphStartEdge
    {
        EdgeTwips edge{};
        uint16_t fillStyle0{0};
        uint16_t fillStyle1{0};
        uint16_t lineStyle{0};
    };

    struct ParsedMorphShape
    {
        uint16_t characterId{0};
        std::vector<MorphFillStyle> fills;
        std::vector<MorphLineStyle> lines;
        std::vector<MorphStartEdge> startEdges;
        std::vector<EdgeTwips> endEdges;
    };

    /**
     * @brief Parses DefineMorphShape (tag 46) and DefineMorphShape2 (tag 84) and evaluates
     *        interpolated vector ShapeDefs at any requested 16-bit ratio (0..65535).
     */
    class MorphParser
    {
    public:
        [[nodiscard]] static ParsedMorphShape Parse(uint16_t a_tagType, BitReader& a_reader);
        [[nodiscard]] static ShapeDef Evaluate(const ParsedMorphShape& a_morph, uint16_t a_ratio);
    };
}
