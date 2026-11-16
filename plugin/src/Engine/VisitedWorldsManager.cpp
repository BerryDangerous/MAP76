#include "PCH.h"
#include "Engine/VisitedWorldsManager.h"
#include "Engine/MapData.h"
#include "UI/Interop.h"
#include <mutex>
#include <REX/REX.h>

namespace MAP76::Engine {
    namespace {
        std::mutex g_visitedWorldsMutex;

        class CellEventSink final : public RE::BSTEventSink<RE::BGSActorCellEvent> {
        public:
            static CellEventSink* GetSingleton() {
                static CellEventSink instance;
                return &instance;
            }

            RE::BSEventNotifyControl ProcessEvent(
                const RE::BGSActorCellEvent& a_event,
                RE::BSTEventSource<RE::BGSActorCellEvent>*) override {
                if (a_event.flags == RE::BGSActorCellEvent::CellFlag::kEnter) {
                    VisitedWorldsManager::RecordCurrentPlayerWorldspace();
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    std::set<uint32_t> VisitedWorldsManager::s_visitedWorlds;
    bool VisitedWorldsManager::s_isLegacySave = false;
    bool VisitedWorldsManager::s_sinkRegistered = false;

    void VisitedWorldsManager::Initialize() {
        std::lock_guard lock(g_visitedWorldsMutex);
        if (s_sinkRegistered) {
            return;
        }

        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            static_cast<RE::BSTEventSource<RE::BGSActorCellEvent>*>(player)->RegisterSink(CellEventSink::GetSingleton());
            s_sinkRegistered = true;
            REX::INFO("MAP76: Registered BGSActorCellEvent sink for visited worldspace tracking.");
        }
    }

    void VisitedWorldsManager::RecordVisit(uint32_t a_worldspaceFormID) {
        if (a_worldspaceFormID == 0) {
            return;
        }

        std::lock_guard lock(g_visitedWorldsMutex);
        auto [it, inserted] = s_visitedWorlds.insert(a_worldspaceFormID);
        if (inserted) {
            REX::INFO("MAP76: Recorded visited worldspace {:08X}.", a_worldspaceFormID);
        }
    }

    void VisitedWorldsManager::RecordCurrentPlayerWorldspace() {
        if (!UI::CanOpenPipboyMap(false)) {
            return;
        }

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return;
        }

        bool usedFallback = false;
        auto* world = GetReferenceWorldspace(player, nullptr, nullptr, &usedFallback);
        if (!world || usedFallback) {
            return;
        }

        RecordVisit(world->formID);
    }

    bool VisitedWorldsManager::IsVisited(uint32_t a_worldspaceFormID) {
        std::lock_guard lock(g_visitedWorldsMutex);
        return s_visitedWorlds.contains(a_worldspaceFormID);
    }

    bool VisitedWorldsManager::IsLegacySave() {
        std::lock_guard lock(g_visitedWorldsMutex);
        return s_isLegacySave;
    }

    void VisitedWorldsManager::SetLegacySave(bool a_isLegacy) {
        std::lock_guard lock(g_visitedWorldsMutex);
        s_isLegacySave = a_isLegacy;
    }

    void VisitedWorldsManager::RevertCallback(const F4SE::SerializationInterface*) {
        std::lock_guard lock(g_visitedWorldsMutex);
        s_visitedWorlds.clear();
        s_isLegacySave = false;
    }

    void VisitedWorldsManager::SaveCallback(const F4SE::SerializationInterface* a_intfc) {
        if (!a_intfc->OpenRecord(RECORD_TYPE, RECORD_VERSION)) {
            REX::ERROR("MAP76: Failed to open record for visited worlds serialization!");
            return;
        }

        std::lock_guard lock(g_visitedWorldsMutex);
        VisitedWorldsHeader header{};
        header.version = RECORD_VERSION;
        header.flags = s_isLegacySave ? FLAG_LEGACY_SAVE : 0u;
        header.count = static_cast<uint32_t>(s_visitedWorlds.size());

        a_intfc->WriteRecordData(&header, sizeof(header));
        for (uint32_t formId : s_visitedWorlds) {
            a_intfc->WriteRecordData(&formId, sizeof(formId));
        }

        REX::INFO("MAP76: Saved {} visited worlds to co-save (legacySave={}).", header.count, s_isLegacySave);
    }

    void VisitedWorldsManager::LoadRecord(const F4SE::SerializationInterface* a_intfc, uint32_t a_version, uint32_t) {
        if (a_version != RECORD_VERSION) {
            REX::ERROR("MAP76: Invalid visited worlds record version (got {}, expected {})", a_version, RECORD_VERSION);
            return;
        }

        VisitedWorldsHeader header{};
        if (a_intfc->ReadRecordData(&header, sizeof(header)) != sizeof(header)) {
            REX::ERROR("MAP76: Failed to read visited worlds header!");
            return;
        }

        std::lock_guard lock(g_visitedWorldsMutex);
        s_isLegacySave = (header.flags & FLAG_LEGACY_SAVE) != 0;

        uint32_t resolvedCount = 0;
        for (uint32_t i = 0; i < header.count; ++i) {
            uint32_t rawFormId = 0;
            if (a_intfc->ReadRecordData(&rawFormId, sizeof(rawFormId)) != sizeof(rawFormId)) {
                REX::ERROR("MAP76: Failed to read visited world formId!");
                break;
            }

            if (auto resolved = a_intfc->ResolveFormID(rawFormId); resolved && *resolved != 0) {
                s_visitedWorlds.insert(*resolved);
                ++resolvedCount;
            }
        }

        REX::INFO("MAP76: Loaded {}/{} visited worlds from co-save (legacySave={}).", resolvedCount, header.count, s_isLegacySave);
    }
}
