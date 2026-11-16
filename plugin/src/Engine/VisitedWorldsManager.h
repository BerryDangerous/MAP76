#pragma once

#include <cstdint>
#include <set>
#include <F4SE/Interfaces.h>

namespace MAP76::Engine {
    class VisitedWorldsManager {
    public:
        static void Initialize();
        static void RecordVisit(uint32_t a_worldspaceFormID);
        static void RecordCurrentPlayerWorldspace();
        static bool IsVisited(uint32_t a_worldspaceFormID);
        static bool IsLegacySave();
        static void SetLegacySave(bool a_isLegacy);

        static void RevertCallback(const F4SE::SerializationInterface* a_intfc);
        static void SaveCallback(const F4SE::SerializationInterface* a_intfc);
        static void LoadRecord(const F4SE::SerializationInterface* a_intfc, uint32_t a_version, uint32_t a_length);

        static constexpr uint32_t RECORD_TYPE = 'VWLD';
        static constexpr uint32_t RECORD_VERSION = 1;
        static constexpr uint32_t FLAG_LEGACY_SAVE = 1u << 0;

    private:
        struct VisitedWorldsHeader {
            uint32_t version{ RECORD_VERSION };
            uint32_t flags{ 0 };
            uint32_t count{ 0 };
        };

        static std::set<uint32_t> s_visitedWorlds;
        static bool s_isLegacySave;
        static bool s_sinkRegistered;
    };
}
