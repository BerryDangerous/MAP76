#include "SWF/Extractor.h"
#include "SWF/BitReader.h"
#include "SWF/Decompressor.h"
#include "SWF/FontTextParser.h"
#include "SWF/MorphParser.h"
#include "SWF/ShapeParser.h"
#include "SWF/TimelineParser.h"

#include <algorithm>
#include <map>
#include <set>
#include <unordered_set>

namespace
{
    using namespace MAP76::SWF;

    std::size_t ComputeEffectiveFrameCount(const std::map<std::string, SpriteDef>& a_sprites) noexcept
    {
        auto rootIt = a_sprites.find("0");
        if (rootIt != a_sprites.end() && rootIt->second.frames.size() > 1) {
            return rootIt->second.frames.size();
        }

        std::size_t maxChildFrames = 1;
        for (const auto& [sid, sprite] : a_sprites) {
            if (sid != "0") {
                maxChildFrames = std::max(maxChildFrames, sprite.frames.size());
            }
        }
        return maxChildFrames;
    }
}

namespace MAP76::SWF
{
    std::optional<VaultBoyAnimationData> Extractor::Extract(std::span<const uint8_t> a_rawSwf, std::string* a_error)
    {
        auto uncompressed = Decompress(a_rawSwf, a_error);
        if (!uncompressed || uncompressed->size() < 8) {
            if (a_error && a_error->empty()) {
                *a_error = "Failed to decompress SWF stream.";
            }
            return std::nullopt;
        }

        BitReader reader(*uncompressed);
        reader.Seek(8);

        const Rect frameSize = reader.ReadRect();
        const float stageWidth = frameSize.Width();
        const float stageHeight = frameSize.Height();
        const float originX = frameSize.XMin();
        const float originY = frameSize.YMin();

        const float fps = reader.ReadFixed8();
        (void)reader.ReadUI16(); // FrameCount

        std::map<std::string, ShapeDef> shapes;
        std::map<uint16_t, ParsedMorphShape> morphs;
        std::unordered_set<uint16_t> morphIds;
        std::map<uint16_t, ParsedFont> fonts;
        std::map<uint16_t, std::span<const uint8_t>> spritePayloads;
        TimelineBuilder rootTimeline;

        while (reader.BytesRemaining() >= 2) {
            const uint16_t tagCodeAndLength = reader.ReadUI16();
            const uint16_t tagCode = tagCodeAndLength >> 6;
            uint32_t tagLength = tagCodeAndLength & 0x3F;

            if (tagLength == 0x3F) {
                tagLength = reader.ReadUI32();
            }

            const std::size_t payloadStart = reader.ByteOffset();
            const std::size_t payloadEnd = std::min(payloadStart + tagLength, uncompressed->size());

            const auto tagType = static_cast<TagType>(tagCode);
            if (tagType == TagType::End) {
                break;
            }

            if (IsShapeTag(tagCode)) {
                auto tagBytes = reader.ReadBytes(payloadEnd - payloadStart);
                BitReader shapeReader(tagBytes);
                ExtractedShape shape = ShapeParser::Parse(tagCode, shapeReader);
                if (shape.shapeId != 0 && !shape.ops.empty()) {
                    shapes[std::to_string(shape.shapeId)] = ShapeDef{.ops = std::move(shape.ops)};
                }
            } else if (IsMorphTag(tagCode)) {
                auto tagBytes = reader.ReadBytes(payloadEnd - payloadStart);
                BitReader morphReader(tagBytes);
                ParsedMorphShape morph = MorphParser::Parse(tagCode, morphReader);
                if (morph.characterId != 0 && !morph.startEdges.empty()) {
                    morphIds.insert(morph.characterId);
                    morphs[morph.characterId] = std::move(morph);
                }
            } else if (tagType == TagType::DefineFont ||
                       tagType == TagType::DefineFont2 ||
                       tagType == TagType::DefineFont3) {
                auto tagBytes = reader.ReadBytes(payloadEnd - payloadStart);
                BitReader fontReader(tagBytes);
                ParsedFont font = FontTextParser::ParseFont(tagCode, fontReader);
                if (font.fontId != 0) {
                    fonts[font.fontId] = std::move(font);
                }
            } else if (tagType == TagType::DefineText || tagType == TagType::DefineText2) {
                auto tagBytes = reader.ReadBytes(payloadEnd - payloadStart);
                BitReader textReader(tagBytes);
                uint16_t textCharId = 0;
                ShapeDef textShape = FontTextParser::ParseText(tagCode, textReader, fonts, textCharId);
                if (textCharId != 0 && !textShape.ops.empty()) {
                    shapes[std::to_string(textCharId)] = std::move(textShape);
                }
            } else if (tagType == TagType::DefineSprite) {
                auto payloadSpan = reader.ReadBytes(payloadEnd - payloadStart);
                if (payloadSpan.size() >= 4) {
                    const uint16_t spriteId = static_cast<uint16_t>(payloadSpan[0]) |
                                              (static_cast<uint16_t>(payloadSpan[1]) << 8);
                    spritePayloads[spriteId] = payloadSpan;
                }
            } else {
                rootTimeline.ProcessTag(tagCode, reader, payloadEnd);
            }

            if (reader.ByteOffset() != payloadEnd) {
                reader.Seek(payloadEnd);
            }
        }

        std::map<std::string, SpriteDef> sprites;
        SpriteDef rootSprite = rootTimeline.Finalize(morphIds);
        if (!rootSprite.frames.empty()) {
            sprites["0"] = std::move(rootSprite);
        }

        for (const auto& [sid, payload] : spritePayloads) {
            SpriteDef sprite = TimelineParser::ParseSprite(payload, morphIds);
            if (!sprite.frames.empty()) {
                sprites[std::to_string(sid)] = std::move(sprite);
            }
        }

        // Collect and evaluate every (morphId, ratio) pair referenced across all timelines
        std::set<std::pair<uint16_t, uint16_t>> usedMorphPairs;
        for (auto& [sid, sprite] : sprites) {
            for (auto& frame : sprite.frames) {
                for (auto& inst : frame.instances) {
                    if (morphIds.contains(inst.characterId)) {
                        const uint16_t ratio = inst.ratio.value_or(0);
                        inst.ratio = ratio;
                        usedMorphPairs.emplace(inst.characterId, ratio);
                    }
                }
            }
        }

        for (const auto& [morphId, ratio] : usedMorphPairs) {
            if (auto it = morphs.find(morphId); it != morphs.end()) {
                ShapeDef evaluated = MorphParser::Evaluate(it->second, ratio);
                if (!evaluated.ops.empty()) {
                    const std::string key = "m" + std::to_string(morphId) + "_" + std::to_string(ratio);
                    shapes[key] = std::move(evaluated);
                }
            }
        }

        if (sprites.empty() || shapes.empty()) {
            if (a_error) {
                *a_error = "No valid vector shapes or frames found in SWF.";
            }
            return std::nullopt;
        }

        VaultBoyAnimationData result{};
        result.version = 2;
        result.width = stageWidth > 0.0f ? stageWidth : DEFAULT_STAGE_WIDTH;
        result.height = stageHeight > 0.0f ? stageHeight : DEFAULT_STAGE_HEIGHT;
        result.originX = originX;
        result.originY = originY;
        result.fps = (fps > 0.0f && fps <= 120.0f) ? fps : 30.0f;
        result.frameCount = ComputeEffectiveFrameCount(sprites);
        result.shapes = std::move(shapes);
        result.sprites = std::move(sprites);

        return result;
    }
}
