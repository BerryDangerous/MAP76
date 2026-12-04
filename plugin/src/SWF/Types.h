#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace MAP76::SWF
{
    /**
     * @brief Macromedia / Adobe SWF Tag IDs used in vector, timeline, morph, and text extraction.
     */
    enum class TagType : uint16_t
    {
        End               = 0,
        ShowFrame         = 1,
        DefineShape       = 2,
        PlaceObject       = 4,
        RemoveObject      = 5,
        DefineFont        = 10,
        DefineText        = 11,
        DefineShape2      = 22,
        PlaceObject2      = 26,
        RemoveObject2     = 28,
        DefineShape3      = 32,
        DefineText2       = 33,
        DefineSprite      = 39,
        DefineMorphShape  = 46,
        DefineFont2       = 48,
        PlaceObject3      = 70,
        DefineFont3       = 75,
        DefineShape4      = 83,
        DefineMorphShape2 = 84
    };

    /**
     * @brief Checks if a given tag ID defines vector shape geometry (DefineShape 1..4).
     */
    [[nodiscard]] constexpr bool IsShapeTag(uint16_t a_tagType) noexcept
    {
        return a_tagType == static_cast<uint16_t>(TagType::DefineShape) ||
               a_tagType == static_cast<uint16_t>(TagType::DefineShape2) ||
               a_tagType == static_cast<uint16_t>(TagType::DefineShape3) ||
               a_tagType == static_cast<uint16_t>(TagType::DefineShape4);
    }

    /**
     * @brief Checks if a given tag ID defines a morph shape (DefineMorphShape 1..2).
     */
    [[nodiscard]] constexpr bool IsMorphTag(uint16_t a_tagType) noexcept
    {
        return a_tagType == static_cast<uint16_t>(TagType::DefineMorphShape) ||
               a_tagType == static_cast<uint16_t>(TagType::DefineMorphShape2);
    }

    /**
     * @brief A 2D affine transformation matrix for 2D graphics rendering.
     *
     * Flash SWF and HTML5 Canvas 2D represent 2D affine transformations as a 3x3 matrix:
     *   | a   c   tx |
     *   | b   d   ty |
     *   | 0   0    1 |
     *
     * Canvas 2D context.transform(a, b, c, d, e, f) maps directly to [a, b, c, d, tx, ty].
     */
    struct Matrix2D
    {
        float a{1.0f};
        float b{0.0f};
        float c{0.0f};
        float d{1.0f};
        float tx{0.0f};
        float ty{0.0f};

        [[nodiscard]] Matrix2D Multiply(const Matrix2D& a_child) const noexcept
        {
            return Matrix2D{
                .a  = (a * a_child.a) + (c * a_child.b),
                .b  = (b * a_child.a) + (d * a_child.b),
                .c  = (a * a_child.c) + (c * a_child.d),
                .d  = (b * a_child.c) + (d * a_child.d),
                .tx = (a * a_child.tx) + (c * a_child.ty) + tx,
                .ty = (b * a_child.tx) + (d * a_child.ty) + ty
            };
        }

        [[nodiscard]] std::array<float, 6> ToArray() const noexcept
        {
            return { a, b, c, d, tx, ty };
        }

        [[nodiscard]] bool IsIdentity() const noexcept
        {
            return a == 1.0f && b == 0.0f && c == 0.0f && d == 1.0f && tx == 0.0f && ty == 0.0f;
        }
    };

    /**
     * @brief Represents a Flash SWF bounding rectangle (twips: 1/20th of a pixel).
     */
    struct Rect
    {
        int32_t xMinTwips{0};
        int32_t xMaxTwips{0};
        int32_t yMinTwips{0};
        int32_t yMaxTwips{0};

        [[nodiscard]] float XMin() const noexcept { return static_cast<float>(xMinTwips) / 20.0f; }
        [[nodiscard]] float XMax() const noexcept { return static_cast<float>(xMaxTwips) / 20.0f; }
        [[nodiscard]] float YMin() const noexcept { return static_cast<float>(yMinTwips) / 20.0f; }
        [[nodiscard]] float YMax() const noexcept { return static_cast<float>(yMaxTwips) / 20.0f; }

        [[nodiscard]] float Width() const noexcept { return XMax() - XMin(); }
        [[nodiscard]] float Height() const noexcept { return YMax() - YMin(); }
    };

    /**
     * @brief RGBA color representation used in SWF fill/line styles and color transforms.
     */
    struct ColorRGBA
    {
        uint8_t r{255};
        uint8_t g{255};
        uint8_t b{255};
        uint8_t a{255};

        [[nodiscard]] std::string ToHex() const
        {
            return std::format("#{:02x}{:02x}{:02x}", r, g, b);
        }

        [[nodiscard]] float Opacity() const noexcept
        {
            return static_cast<float>(a) / 255.0f;
        }
    };

    /**
     * @brief Full RGBA color transform (CXFORM / CXFORMWITHALPHA).
     * Multipliers are normalized (raw / 256.0f); additive terms are raw (-255..255).
     */
    struct ColorTransform
    {
        float rMult{1.0f};
        float gMult{1.0f};
        float bMult{1.0f};
        float aMult{1.0f};
        float rAdd{0.0f};
        float gAdd{0.0f};
        float bAdd{0.0f};
        float aAdd{0.0f};

        [[nodiscard]] bool IsIdentity() const noexcept
        {
            return rMult == 1.0f && gMult == 1.0f && bMult == 1.0f && aMult == 1.0f &&
                   rAdd == 0.0f && gAdd == 0.0f && bAdd == 0.0f && aAdd == 0.0f;
        }

        [[nodiscard]] std::array<float, 8> ToArray() const noexcept
        {
            return { rMult, gMult, bMult, aMult, rAdd, gAdd, bAdd, aAdd };
        }
    };

    // Standard Bethesda Pip-Boy quest animation stage bounds (7729 x 6980 twips)
    inline constexpr float DEFAULT_STAGE_WIDTH = 386.45f;
    inline constexpr float DEFAULT_STAGE_HEIGHT = 349.0f;

    struct GradientStop
    {
        float offset{0.0f};
        std::string color{"#ffffff"};
        float alpha{1.0f};
    };

    struct GradientStyle
    {
        std::string kind{"linear"}; // "linear" or "radial"
        Matrix2D matrix{};
        std::vector<GradientStop> stops;
        std::optional<float> focalPoint;
        std::string spreadMode{"pad"}; // "pad", "reflect", "repeat"
    };

    struct StrokeStyle
    {
        float width{1.0f};
        std::string color{"#ffffff"};
        float alpha{1.0f};
        std::optional<GradientStyle> gradient;
        std::string cap{"round"};  // "round", "butt", "square"
        std::string join{"round"}; // "round", "bevel", "miter"
        float miterLimit{3.0f};
        bool noHScale{false};
        bool noVScale{false};
    };

    /**
     * @brief A single vector fill or stroke operation belonging to a ShapeDef.
     */
    struct ShapeDrawOp
    {
        std::string id;
        std::string d;
        std::string fill;
        float alpha{1.0f};
        std::optional<GradientStyle> gradient;
        std::optional<StrokeStyle> stroke;
        bool windingNonZero{false};
    };

    /**
     * @brief Complete ordered drawing operations for a vector character (shape, morph snapshot, or text).
     */
    struct ShapeDef
    {
        std::vector<ShapeDrawOp> ops;
    };

    /**
     * @brief An object instance active on a timeline frame, ordered by ascending depth.
     */
    struct DisplayInstance
    {
        uint16_t depth{0};
        uint16_t characterId{0};
        Matrix2D matrix{};
        ColorTransform colorTransform{};
        uint16_t clipDepth{0};
        std::optional<uint16_t> ratio; // Set only when characterId is a DefineMorphShape
        std::string name;
        uint8_t blendMode{0};
    };

    struct TimelineFrame
    {
        std::vector<DisplayInstance> instances;
    };

    struct SpriteDef
    {
        std::vector<TimelineFrame> frames;
    };

    /**
     * @brief Non-flattened SWF v2 scene-graph animation dataset.
     */
    struct VaultBoyAnimationData
    {
        uint32_t version{2};
        float width{DEFAULT_STAGE_WIDTH};
        float height{DEFAULT_STAGE_HEIGHT};
        float originX{0.0f};
        float originY{0.0f};
        float fps{30.0f};
        std::size_t frameCount{1};
        std::map<std::string, ShapeDef> shapes;
        std::map<std::string, SpriteDef> sprites;
    };

    inline void to_json(nlohmann::json& j, const GradientStop& stop)
    {
        j = nlohmann::json{
            {"o", stop.offset},
            {"c", stop.color},
            {"a", stop.alpha}
        };
    }

    inline void to_json(nlohmann::json& j, const GradientStyle& grad)
    {
        j = nlohmann::json{
            {"k", grad.kind},
            {"m", grad.matrix.ToArray()},
            {"s", grad.stops}
        };
        if (grad.focalPoint.has_value()) {
            j["f"] = *grad.focalPoint;
        }
        if (!grad.spreadMode.empty() && grad.spreadMode != "pad") {
            j["sp"] = grad.spreadMode;
        }
    }

    inline void to_json(nlohmann::json& j, const StrokeStyle& st)
    {
        j = nlohmann::json{{"w", st.width}};
        if (st.gradient.has_value()) {
            j["g"] = *st.gradient;
        } else {
            j["c"] = st.color;
            if (st.alpha < 0.9999f) {
                j["a"] = st.alpha;
            }
        }
        if (!st.cap.empty() && st.cap != "round") {
            j["cap"] = st.cap;
        }
        if (!st.join.empty() && st.join != "round") {
            j["join"] = st.join;
            if (st.join == "miter") {
                j["ml"] = st.miterLimit;
            }
        }
        if (st.noHScale || st.noVScale) {
            j["ns"] = true;
        }
    }

    inline void to_json(nlohmann::json& j, const ShapeDrawOp& op)
    {
        j = nlohmann::json{
            {"id", op.id},
            {"d", op.d}
        };
        if (op.stroke.has_value()) {
            j["st"] = *op.stroke;
        } else if (op.gradient.has_value()) {
            j["g"] = *op.gradient;
        } else if (!op.fill.empty()) {
            j["f"] = op.fill;
            if (op.alpha < 0.9999f) {
                j["a"] = op.alpha;
            }
        }
        if (op.windingNonZero) {
            j["wr"] = "nonzero";
        }
    }

    inline void to_json(nlohmann::json& j, const ShapeDef& shape)
    {
        j = nlohmann::json{{"ops", shape.ops}};
    }

    inline void to_json(nlohmann::json& j, const DisplayInstance& inst)
    {
        j = nlohmann::json{
            {"d", inst.depth},
            {"id", inst.characterId}
        };
        if (!inst.matrix.IsIdentity()) {
            j["m"] = inst.matrix.ToArray();
        }
        if (!inst.colorTransform.IsIdentity()) {
            j["cx"] = inst.colorTransform.ToArray();
        }
        if (inst.clipDepth > 0) {
            j["cd"] = inst.clipDepth;
        }
        if (inst.ratio.has_value()) {
            j["r"] = *inst.ratio;
        }
        if (!inst.name.empty()) {
            j["n"] = inst.name;
        }
        if (inst.blendMode > 1) {
            j["bm"] = inst.blendMode;
        }
    }

    inline void to_json(nlohmann::json& j, const TimelineFrame& frame)
    {
        j = nlohmann::json{{"i", frame.instances}};
    }

    inline void to_json(nlohmann::json& j, const SpriteDef& sprite)
    {
        j = nlohmann::json{{"frames", sprite.frames}};
    }

    inline void to_json(nlohmann::json& j, const VaultBoyAnimationData& anim)
    {
        j = nlohmann::json{
            {"version", anim.version},
            {"width", anim.width},
            {"height", anim.height},
            {"fps", anim.fps},
            {"frameCount", anim.frameCount},
            {"shapes", anim.shapes},
            {"sprites", anim.sprites}
        };
        if (anim.originX != 0.0f || anim.originY != 0.0f) {
            j["origin"] = std::array<float, 2>{ anim.originX, anim.originY };
        }
    }
}
