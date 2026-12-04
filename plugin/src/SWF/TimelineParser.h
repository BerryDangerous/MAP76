#pragma once

#include "SWF/BitReader.h"
#include "SWF/Types.h"
#include <cstdint>
#include <map>
#include <span>
#include <unordered_set>

namespace MAP76::SWF
{
    /**
     * @brief Stateful display-list timeline builder shared by the root SWF timeline
     *        and nested DefineSprite tags.
     */
    class TimelineBuilder
    {
    public:
        void ProcessTag(uint16_t a_tagCode, BitReader& a_reader, std::size_t a_payloadEnd);

        [[nodiscard]] SpriteDef Finalize(const std::unordered_set<uint16_t>& a_morphIds) const;
        [[nodiscard]] std::size_t FrameCount() const noexcept { return _frames.size(); }

    private:
        std::map<uint16_t, DisplayInstance> _displayList;
        std::vector<TimelineFrame> _frames;
    };

    class TimelineParser
    {
    public:
        [[nodiscard]] static SpriteDef ParseSprite(
            std::span<const uint8_t> a_spriteData,
            const std::unordered_set<uint16_t>& a_morphIds
        );
    };
}
