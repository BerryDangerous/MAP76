#pragma once

#include "SWF/BitReader.h"
#include "SWF/ShapeParser.h"
#include "SWF/Types.h"
#include <cstdint>
#include <map>
#include <vector>

namespace MAP76::SWF
{
    struct FontGlyph
    {
        std::vector<EdgeTwips> edges;
    };

    struct ParsedFont
    {
        uint16_t fontId{0};
        float emSquare{1024.0f};
        std::vector<FontGlyph> glyphs;
    };

    /**
     * @brief Parses Flash SWF DefineFont1/2/3 and DefineText/DefineText2 tags into vector ShapeDefs.
     */
    class FontTextParser
    {
    public:
        [[nodiscard]] static ParsedFont ParseFont(uint16_t a_tagType, BitReader& a_reader);

        [[nodiscard]] static ShapeDef ParseText(
            uint16_t a_tagType,
            BitReader& a_reader,
            const std::map<uint16_t, ParsedFont>& a_fonts,
            uint16_t& a_outCharId
        );
    };
}
