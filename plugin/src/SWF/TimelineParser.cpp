#include "SWF/TimelineParser.h"

namespace
{
    using namespace MAP76::SWF;

    void SkipBytes(BitReader& a_reader, std::size_t a_count)
    {
        (void)a_reader.ReadBytes(a_count);
    }

    void SkipSurfaceFilterList(BitReader& a_reader)
    {
        const uint8_t numFilters = a_reader.ReadUI8();
        for (uint8_t i = 0; i < numFilters; ++i) {
            const uint8_t filterId = a_reader.ReadUI8();
            switch (filterId) {
            case 0: // DropShadowFilter
                SkipBytes(a_reader, 23);
                break;
            case 1: // BlurFilter
                SkipBytes(a_reader, 9);
                break;
            case 2: // GlowFilter
                SkipBytes(a_reader, 15);
                break;
            case 3: // BevelFilter
                SkipBytes(a_reader, 27);
                break;
            case 4: // GradientGlowFilter
            case 7: { // GradientBevelFilter
                const uint8_t numColors = a_reader.ReadUI8();
                SkipBytes(a_reader, static_cast<std::size_t>(numColors) * 5 + 19);
                break;
            }
            case 5: { // ConvolutionFilter
                const uint8_t mx = a_reader.ReadUI8();
                const uint8_t my = a_reader.ReadUI8();
                SkipBytes(a_reader, 8 + static_cast<std::size_t>(mx) * my * 4 + 5);
                break;
            }
            case 6: // ColorMatrixFilter
                SkipBytes(a_reader, 80);
                break;
            default:
                return;
            }
        }
    }
}

namespace MAP76::SWF
{
    void TimelineBuilder::ProcessTag(uint16_t a_tagCode, BitReader& a_reader, std::size_t a_payloadEnd)
    {
        const auto tagType = static_cast<TagType>(a_tagCode);

        switch (tagType) {
        case TagType::ShowFrame: {
            TimelineFrame frame{};
            frame.instances.reserve(_displayList.size());
            for (const auto& [depth, inst] : _displayList) {
                if (inst.characterId != 0) {
                    frame.instances.push_back(inst);
                }
            }
            _frames.push_back(std::move(frame));
            break;
        }

        case TagType::PlaceObject: {
            const uint16_t characterId = a_reader.ReadUI16();
            const uint16_t depth = a_reader.ReadUI16();
            const Matrix2D matrix = a_reader.ReadMatrix();
            ColorTransform ct{};
            if (a_reader.ByteOffset() < a_payloadEnd) {
                ct = a_reader.ReadColorTransform(false);
            }
            DisplayInstance inst{};
            inst.depth = depth;
            inst.characterId = characterId;
            inst.matrix = matrix;
            inst.colorTransform = ct;
            _displayList[depth] = std::move(inst);
            break;
        }

        case TagType::PlaceObject2: {
            const uint8_t flags = a_reader.ReadUI8();
            const uint16_t depth = a_reader.ReadUI16();

            const bool placeFlagMove     = (flags & 0x01) != 0;
            const bool hasCharacter      = (flags & 0x02) != 0;
            const bool hasMatrix         = (flags & 0x04) != 0;
            const bool hasColorTransform = (flags & 0x08) != 0;
            const bool hasRatio          = (flags & 0x10) != 0;
            const bool hasName           = (flags & 0x20) != 0;
            const bool hasClipDepth      = (flags & 0x40) != 0;

            if (!placeFlagMove) {
                DisplayInstance fresh{};
                fresh.depth = depth;
                _displayList[depth] = std::move(fresh);
            }
            DisplayInstance& inst = _displayList[depth];
            inst.depth = depth;

            if (hasCharacter) {
                inst.characterId = a_reader.ReadUI16();
            }
            if (hasMatrix) {
                inst.matrix = a_reader.ReadMatrix();
            }
            if (hasColorTransform) {
                inst.colorTransform = a_reader.ReadColorTransform(true);
            }
            if (hasRatio) {
                inst.ratio = a_reader.ReadUI16();
            }
            if (hasName) {
                inst.name = a_reader.ReadString();
            }
            if (hasClipDepth) {
                inst.clipDepth = a_reader.ReadUI16();
            }
            break;
        }

        case TagType::PlaceObject3: {
            const uint8_t flags1 = a_reader.ReadUI8();
            const uint8_t flags2 = a_reader.ReadUI8();
            const uint16_t depth = a_reader.ReadUI16();

            const bool placeFlagMove     = (flags1 & 0x01) != 0;
            const bool hasCharacter      = (flags1 & 0x02) != 0;
            const bool hasMatrix         = (flags1 & 0x04) != 0;
            const bool hasColorTransform = (flags1 & 0x08) != 0;
            const bool hasRatio          = (flags1 & 0x10) != 0;
            const bool hasName           = (flags1 & 0x20) != 0;
            const bool hasClipDepth      = (flags1 & 0x40) != 0;

            const bool hasFilterList     = (flags2 & 0x01) != 0;
            const bool hasBlendMode      = (flags2 & 0x02) != 0;
            const bool hasCacheAsBitmap  = (flags2 & 0x04) != 0;
            const bool hasClassName      = (flags2 & 0x08) != 0;
            const bool hasImage          = (flags2 & 0x10) != 0;

            if (!placeFlagMove) {
                DisplayInstance fresh{};
                fresh.depth = depth;
                _displayList[depth] = std::move(fresh);
            }
            DisplayInstance& inst = _displayList[depth];
            inst.depth = depth;

            if (hasClassName || (hasImage && hasCharacter)) {
                (void)a_reader.ReadString();
            }
            if (hasCharacter) {
                inst.characterId = a_reader.ReadUI16();
            }
            if (hasMatrix) {
                inst.matrix = a_reader.ReadMatrix();
            }
            if (hasColorTransform) {
                inst.colorTransform = a_reader.ReadColorTransform(true);
            }
            if (hasRatio) {
                inst.ratio = a_reader.ReadUI16();
            }
            if (hasName) {
                inst.name = a_reader.ReadString();
            }
            if (hasClipDepth) {
                inst.clipDepth = a_reader.ReadUI16();
            }
            if (hasFilterList) {
                SkipSurfaceFilterList(a_reader);
            }
            if (hasBlendMode) {
                inst.blendMode = a_reader.ReadUI8();
            }
            if (hasCacheAsBitmap) {
                (void)a_reader.ReadUI8();
            }
            break;
        }

        case TagType::RemoveObject: {
            (void)a_reader.ReadUI16(); // CharacterId
            const uint16_t depth = a_reader.ReadUI16();
            _displayList.erase(depth);
            break;
        }

        case TagType::RemoveObject2: {
            const uint16_t depth = a_reader.ReadUI16();
            _displayList.erase(depth);
            break;
        }

        default:
            break;
        }
    }

    SpriteDef TimelineBuilder::Finalize(const std::unordered_set<uint16_t>& a_morphIds) const
    {
        SpriteDef sprite;
        sprite.frames = _frames;
        for (auto& frame : sprite.frames) {
            for (auto& inst : frame.instances) {
                if (inst.ratio.has_value() && !a_morphIds.contains(inst.characterId)) {
                    inst.ratio.reset();
                }
            }
        }
        return sprite;
    }

    SpriteDef TimelineParser::ParseSprite(
        std::span<const uint8_t> a_spriteData,
        const std::unordered_set<uint16_t>& a_morphIds)
    {
        if (a_spriteData.size() < 4) {
            return {};
        }

        BitReader reader(a_spriteData);
        (void)reader.ReadUI16(); // SpriteId
        (void)reader.ReadUI16(); // FrameCount

        TimelineBuilder builder;

        while (reader.BytesRemaining() >= 2) {
            const uint16_t tagCodeAndLength = reader.ReadUI16();
            const uint16_t tagCode = tagCodeAndLength >> 6;
            uint32_t tagLength = tagCodeAndLength & 0x3F;

            if (tagLength == 0x3F) {
                tagLength = reader.ReadUI32();
            }

            const std::size_t payloadStart = reader.ByteOffset();
            const std::size_t payloadEnd = std::min(payloadStart + tagLength, a_spriteData.size());

            if (static_cast<TagType>(tagCode) == TagType::End) {
                break;
            }

            builder.ProcessTag(tagCode, reader, payloadEnd);

            if (reader.ByteOffset() != payloadEnd) {
                reader.Seek(payloadEnd);
            }
        }

        return builder.Finalize(a_morphIds);
    }
}
