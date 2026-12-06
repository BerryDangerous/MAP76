import { PlayerData } from '@/types/map.js';
import { F4SEMapPayload, FastTravelCheckPayload, FastTravelFailPayload, FrameTickPayload } from '@/types/payloads.js';
import { BridgeEvents } from '@/types/seams.js';

import { TypedEventEmitter } from '@/core/events.js';
import { initI18n } from '@/core/i18n.js';
import { AssetManager } from '@/core/assets.js';
import { preloadVaultBoyAnimation, registerVaultBoyAnimation } from '@/core/vaultBoy.js';

export const EngineBridge = {
    events: new TypedEventEmitter<BridgeEvents>(),

    closeMap() {
        if (typeof window.requestClose === 'function') {
            window.requestClose();
        }
    },
    _lastSounds: {} as Record<string, number>,
    emitSound(soundDescriptor: string) {
        if (typeof window.triggerEngineSound === 'function') {
            const now = Date.now();
            if (this._lastSounds[soundDescriptor] && now - this._lastSounds[soundDescriptor] < 50) {
                return;
            }
            this._lastSounds[soundDescriptor] = now;
            const payload = JSON.stringify({ soundName: soundDescriptor });
            window.triggerEngineSound(payload);
        }
    },
    requestFastTravel(formId: number) {
        if (typeof window.requestFastTravel === 'function') {
            const payload = JSON.stringify({ formId });
            window.requestFastTravel(payload);
        } else {
            console.warn(`[Bridge] requestFastTravel not bound by engine. Mocking success for FormID: ${formId}`);
        }
    },
    checkFastTravelConditions(formId: number) {
        if (typeof window.checkFastTravel === 'function') {
            const payload = JSON.stringify({ formId });
            window.checkFastTravel(payload);
        }
    },
    setCustomMarker(x: number, y: number, worldspaceId?: number) {
        if (typeof window.setCustomMarker === 'function') {
            const payload = JSON.stringify({ x, y, worldspaceId });
            window.setCustomMarker(payload);
        }
    },
    removeCustomMarker() {
        if (typeof window.removeCustomMarker === 'function') {
            window.removeCustomMarker('');
        }
    },
    toggleQuestActive(formId: number) {
        if (typeof window.toggleQuestActive === 'function') {
            const payload = JSON.stringify({ formId });
            window.toggleQuestActive(payload);
        } else {
            console.warn(`[Bridge] toggleQuestActive not bound by engine for FormID: ${formId}`);
        }
    },
    makeOnlyQuestActive(formId: number) {
        if (typeof window.makeOnlyQuestActive === 'function') {
            const payload = JSON.stringify({ formId });
            window.makeOnlyQuestActive(payload);
        } else {
            console.warn(`[Bridge] makeOnlyQuestActive not bound by engine for FormID: ${formId}`);
        }
    },
    toggleFavoriteLocation(formId: number) {
        if (typeof window.toggleFavoriteLocation === 'function') {
            const payload = JSON.stringify({ formId });
            window.toggleFavoriteLocation(payload);
        } else {
            console.warn(`[Bridge] toggleFavoriteLocation not bound by engine for FormID: ${formId}`);
        }
    },
    requestAssetCache(refresh: boolean = false) {
        if (typeof window.requestAssetCache === 'function') {
            window.requestAssetCache(refresh ? "refresh" : "");
        } else {
            console.warn(`[Bridge] requestAssetCache not bound yet.`);
        }
    },
};

export function setCustomMarker(x: number, y: number, worldspaceId?: number): void {
    EngineBridge.setCustomMarker(x, y, worldspaceId);
}

export function removeCustomMarker(): void {
    EngineBridge.removeCustomMarker();
}

export function toggleQuestActive(formId: number): void {
    EngineBridge.toggleQuestActive(formId);
}

export function toggleFavoriteLocation(formId: number): void {
    EngineBridge.toggleFavoriteLocation(formId);
}

export function makeOnlyQuestActive(formId: number): void {
    EngineBridge.makeOnlyQuestActive(formId);
}

export function initializeF4SEBindings(onDataReceived: (payload: F4SEMapPayload) => void) {
    let isAssetsLoaded = false;
    let isLocalesLoaded = false;
    let pendingPayload: F4SEMapPayload | null = null;
    let hasPreloadedVaultBoys = false;

    const preloadAllVaultBoysOnce = (payload: F4SEMapPayload) => {
        if (hasPreloadedVaultBoys || !payload.quests) return;
        hasPreloadedVaultBoys = true;
        for (const quest of payload.quests) {
            if (quest.vaultBoyKey) {
                preloadVaultBoyAnimation(quest.vaultBoyKey);
            }
        }
    };

    const dispatchPayload = (payload: F4SEMapPayload) => {
        preloadAllVaultBoysOnce(payload);
        onDataReceived(payload);
    };

    const processPayload = (jsonString: string) => {
        if (!jsonString || jsonString === "[]") return;
        
        try {
            const payload: F4SEMapPayload = JSON.parse(jsonString);
            if (!isAssetsLoaded || !isLocalesLoaded) {
                console.log(`[Bridge] Assets or Locales not loaded yet. Buffering payload.`);
                pendingPayload = payload;
                return;
            }
            dispatchPayload(payload);
        } catch (err) {
            console.error(`[Bridge] JSON Processing Failure: ${err}`);
        }
    };

    window.__loadMarkersRegister = (jsonString: string) => {
        console.log(`[Bridge] Pipeline execution running. Stream length: ${jsonString.length}`);
        processPayload(jsonString);
    };

    window.__loadAssetsRegister = (jsonString: string) => {
        try {
            const payload = JSON.parse(jsonString);
            AssetManager.init(payload);
            isAssetsLoaded = true;
            if (pendingPayload && isLocalesLoaded) {
                console.log(`[Bridge] Assets loaded. Processing buffered payload.`);
                dispatchPayload(pendingPayload);
                pendingPayload = null;
            }
        } catch (err) {
            console.error(`[Bridge] Asset Payload JSON Processing Failure: ${err}`);
        }
    };

    initI18n().then(() => {
        isLocalesLoaded = true;
        if (pendingPayload && isAssetsLoaded) {
            console.log(`[Bridge] Locales loaded. Processing buffered payload.`);
            dispatchPayload(pendingPayload);
            pendingPayload = null;
        }
    });

    window.onMapOpened = (playerData?: PlayerData) => {
        EngineBridge.events.emit('mapOpened', playerData);
    };

    window.onMapClosed = () => {
        EngineBridge.events.emit('mapClosed', undefined);
    };

    window.setInitialWorldspace = (worldspaceId: number, editorId: string) => {
        EngineBridge.events.emit('initialWorldspace', { worldspaceId, editorId });
    };

    window.resetUIState = () => {
        EngineBridge.events.emit('resetUIState', undefined);
    };

    window.onFastTravelFailed = (jsonString: string) => {
        try {
            const data: FastTravelFailPayload = JSON.parse(jsonString);
            EngineBridge.events.emit('fastTravelFailed', data);
        } catch (err) {
            console.error("[Bridge] Failed to parse onFastTravelFailed payload", err);
        }
    };

    window.onFastTravelCheckResult = (jsonString: string) => {
        try {
            const data: FastTravelCheckPayload = JSON.parse(jsonString);
            EngineBridge.events.emit('fastTravelCheckResult', data);
        } catch (err) {
            console.error("[Bridge] Failed to parse onFastTravelCheckResult payload", err);
        }
    };

    window.onFrameTick = (jsonString: string) => {
        try {
            const data: FrameTickPayload = JSON.parse(jsonString);
            EngineBridge.events.emit('frameTick', data);
        } catch (err) {
            console.error("[Bridge] Failed to parse onFrameTick payload", err);
        }
    };

    window.onVaultBoyLoaded = (jsonString: string) => {
        try {
            const payload = JSON.parse(jsonString);
            if (payload.key && payload.data) {
                registerVaultBoyAnimation(payload.key, payload.data);
            }
        } catch (err) {
            console.error("[Bridge] Failed to parse onVaultBoyLoaded payload", err);
        }
    };

    const earlyCache = window.__f4seCache;
    if (earlyCache) {
        console.log(`[Bridge] Processing cached startup array stream. Length: ${earlyCache.length}`);
        processPayload(earlyCache);
        window.__f4seCache = null;
    }

    const earlyAssetCache = window.__f4seAssetCache;
    if (earlyAssetCache) {
        console.log(`[Bridge] Processing cached startup asset stream. Length: ${earlyAssetCache.length}`);
        window.__loadAssetsRegister!(earlyAssetCache);
        window.__f4seAssetCache = null;
    }

    if (window.MapInterop) {
        window.MapInterop.updateWorkshopStats = (jsonString: string) => {
            console.log("[Interop] Workshop Data received:", jsonString);
        };
    }
}