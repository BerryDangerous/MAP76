import { FastTravelStatus, PlayerData } from '@/types/map.js';
import {
    F4SEMapPayload,
    FastTravelCheckPayload,
    FastTravelFailPayload,
    FrameTickPayload
} from '@/types/payloads.js';

import { initializeF4SEBindings, EngineBridge } from '@/core/bridge.js';
import { requestSettings } from '@/core/settings.js';
import { SoundService } from '@/core/sound.js';
import { domainState } from '@/core/state/index.js';
import { getSwitchableWorldspaceIds } from '@/core/state/worldspaces.js';

import { InputRouter, cursorManager } from '@/input/index.js';
import { mapSurface, mapInputReceiver } from '@/map/index.js';
import { overlayCoordinator } from '@/overlays/index.js';

import { ButtonHintBar } from './ButtonHintBar.js';
import { ButtonHintMenu } from './ButtonHintMenu.js';
import { ModalManager } from './modalManager.js';
import { showFastTravelConfirmationModal, showFastTravelErrorModal } from './Modals.js';
import { SettingsMenu } from './SettingsMenu.js';
import { StatusBar } from './StatusBar.js';

/**
 * Top-level application composition root managing F4SE lifecycle hooks,
 * frame tick routing, peripheral chrome, and inter-subsystem seam wiring.
 */
export class AppShell {
    private bridgeBound = false;
    private domMounted = false;
    private mapClosedFlag = true;
    private pendingFastTravel: { formId: number; name: string } | null = null;

    public bindBridge(): void {
        if (this.bridgeBound) return;
        this.bridgeBound = true;

        EngineBridge.events.on('mapOpened', (playerData) => this.onMapOpened(playerData));
        EngineBridge.events.on('mapClosed', () => this.onMapClosed());
        EngineBridge.events.on('initialWorldspace', ({ worldspaceId, editorId }) => this.setInitialWorldspace(worldspaceId, editorId));
        EngineBridge.events.on('resetUIState', () => this.resetUIState());
        EngineBridge.events.on('frameTick', (tick) => this.handleFrameTick(tick));
        EngineBridge.events.on('fastTravelCheckResult', (detail) => this.handleFastTravelCheckResult(detail));
        EngineBridge.events.on('fastTravelFailed', (detail) => this.handleFastTravelFailed(detail));

        initializeF4SEBindings((payload) => this.handleMapPayload(payload));

        window.addEventListener('settingsUpdated', () => {
            mapSurface.invalidateConfig();
            this.snapSelectedWorldspaceIfHidden();
            if (domainState.lastPayload) {
                mapSurface.render();
            } else {
                mapSurface.syncLayerResidency();
            }
            overlayCoordinator.refreshPanels();
        });
    }

    public mountDOM(): void {
        if (this.domMounted) return;
        this.domMounted = true;

        cursorManager.init();

        const viewportElement = document.getElementById('map-viewport');
        if (viewportElement) {
            mapSurface.init({
                viewportElement,
                containerElement: document.getElementById('screen-container') ?? undefined,
                markerLayer: document.getElementById('marker-layer') ?? undefined,
                playerLayer: document.getElementById('player-layer') ?? undefined,
                questLayer: document.getElementById('quest-layer') ?? undefined,
                supplyLinesLayer: (document.getElementById('supply-lines-layer') as unknown as SVGSVGElement) ?? undefined
            });
            this.wireSubsystemSeams();
        }

        overlayCoordinator.init();
        SettingsMenu.init();
        ButtonHintBar.init();
        ButtonHintMenu.init();
        StatusBar.init();

        InputRouter.init();
        InputRouter.setCloseMapHandler(() => {
            this.resetUIState();
            this.onMapClosed();
            EngineBridge.closeMap();
        });
        InputRouter.push(mapInputReceiver);
    }

    public onMapOpened(playerData?: PlayerData): void {
        if (!this.mapClosedFlag) return;
        this.mapClosedFlag = false;
        SoundService.playMapOpen();
        mapSurface.handleMapOpened(playerData);
    }

    public onMapClosed(): void {
        if (this.mapClosedFlag) return;
        this.mapClosedFlag = true;
        SoundService.playMapClose();
        mapSurface.handleMapClosed();
    }

    public setInitialWorldspace(worldspaceId: number, editorId: string): void {
        if (domainState.selectedWorldspaceID !== null && domainState.selectedWorldspaceID !== undefined) {
            return;
        }

        domainState.updatePlayer({ worldspace: worldspaceId });
        mapSurface.updateWorldspaceConfig(worldspaceId, editorId);
    }

    public resetUIState(): void {
        mapSurface.setSupplyLinesActive(false);
        overlayCoordinator.dismissAll();
        ModalManager.close();
        SettingsMenu.forceClose();
    }

    private snapSelectedWorldspaceIfHidden(): void {
        if (!domainState.lastPayload || domainState.selectedWorldspaceID === null) return;
        if (!getSwitchableWorldspaceIds().includes(domainState.selectedWorldspaceID)) {
            domainState.setSelectedWorldspace(null);
        }
    }

    private handleMapPayload(payload: F4SEMapPayload): void {
        requestSettings();
        domainState.setPayload(payload);
        this.snapSelectedWorldspaceIfHidden();
        mapSurface.render();
        overlayCoordinator.syncPayload(payload);
        ButtonHintBar.render(InputRouter.getFocus());
    }

    private handleFrameTick(tick: FrameTickPayload): void {
        if (!this.mapClosedFlag) {
            overlayCoordinator.updateStats(tick);
            StatusBar.updateTime(tick);
        }

        if (tick.player) {
            mapSurface.handlePlayerTick(tick.player, !this.mapClosedFlag);
        }
    }

    private handleFastTravelCheckResult(detail: FastTravelCheckPayload): void {
        if (!this.pendingFastTravel) return;

        if (detail.status === FastTravelStatus.SUCCESS) {
            const { formId, name } = this.pendingFastTravel;
            showFastTravelConfirmationModal(name, () => {
                mapSurface.prepareForFastTravel(formId);
                EngineBridge.requestFastTravel(formId);
                overlayCoordinator.dismissActiveCard();
            });
        } else {
            showFastTravelErrorModal(detail.status);
        }
        this.pendingFastTravel = null;
    }

    private handleFastTravelFailed(detail: FastTravelFailPayload): void {
        showFastTravelErrorModal(detail.status);
    }

    private wireSubsystemSeams(): void {
        overlayCoordinator.setFastTravelHandler((formId, name) => {
            mapSurface.requestFastTravel(formId, name);
        });

        mapSurface.events.on('worldspaceChange', (payload) => {
            StatusBar.updateWorldspace(payload.worldspaceId);
        });

        mapSurface.events.on('markerSelect', (payload) => {
            mapSurface.clearSavedViewport(false);
            overlayCoordinator.handleMarkerSelect(payload);
        });

        mapSurface.events.on('emptyMapClick', (payload) => {
            overlayCoordinator.handleEmptyMapClick(payload);
        });

        mapSurface.events.on('panStart', () => {
            overlayCoordinator.dismissActiveCard();
        });

        mapSurface.events.on('fastTravelRequest', (payload) => {
            this.pendingFastTravel = { formId: payload.formId, name: payload.name };
            EngineBridge.checkFastTravelConditions(payload.formId);
        });

        mapInputReceiver.setHandlers({
            onOpenSettings: () => SettingsMenu.toggle(),
            onExpandPanel: (action) => overlayCoordinator.expandPanelForDirection(action)
        });
    }
}

export const appShell = new AppShell();
