import { ControlActionDef, FocusOwner, InputReceiver, InputRouter, KeyAction } from '@/input/index.js';
import { domainState } from '@/core/state/index.js';
import { getSwitchableWorldspaceIds } from '@/core/state/worldspaces.js';
import { SoundService } from '@/core/sound.js';
import { mapSurface } from './mapSurface.js';

export interface MapInputHandlers {
    onOpenSettings?: () => void;
    onExpandPanel?: (action: KeyAction) => boolean;
}
export class MapInputReceiver implements InputReceiver {
    public readonly id = FocusOwner.MAP;
    private handlers: MapInputHandlers = {};

    public setHandlers(handlers: MapInputHandlers): void {
        this.handlers = handlers;
    }

    public handleAction(action: KeyAction): boolean {
        switch (action) {
            case KeyAction.NAV_BACK:
            case KeyAction.CLOSE_MAP:
                InputRouter.triggerCloseMap();
                return true;

            case KeyAction.ZOOM_IN:
                SoundService.playMapZoom();
                mapSurface.setZoomHold('in');
                return true;

            case KeyAction.ZOOM_OUT:
                SoundService.playMapZoom();
                mapSurface.setZoomHold('out');
                return true;

            case KeyAction.CENTER_CAMERA:
                SoundService.playMapZoom();
                if (domainState.player) {
                    mapSurface.saveCurrentWorldViewport();
                    domainState.setSelectedWorldspace(null);
                    if (domainState.lastPayload) {
                        mapSurface.render(true);
                    }
                    if (domainState.player.active) {
                        mapSurface.centerOnWorldCoords(domainState.player.x, domainState.player.y);
                    }
                }
                return true;

            case KeyAction.SELECT:
                return mapSurface.activateHoveredMarker();

            case KeyAction.PLACE_MARKER:
                mapSurface.triggerCustomMarkerPlacement();
                return true;

            case KeyAction.OPEN_SETTINGS:
                this.handlers.onOpenSettings?.();
                return true;

            case KeyAction.TOGGLE_SUPPLY_LINES:
                if (mapSurface.hasSupplyLines()) {
                    mapSurface.toggleSupplyLines();
                    if (domainState.lastPayload) {
                        mapSurface.render();
                    }
                    InputRouter.notifyActionsChanged();
                }
                return true;

            case KeyAction.PREV_WORLD:
            case KeyAction.NEXT_WORLD:
                return this.cycleWorldspace(action === KeyAction.PREV_WORLD);

            case KeyAction.NAV_UP:
            case KeyAction.NAV_DOWN:
            case KeyAction.NAV_LEFT:
            case KeyAction.NAV_RIGHT:
                return this.handlers.onExpandPanel?.(action) ?? false;

            default:
                return false;
        }
    }

    public handleActionRelease(action: KeyAction): boolean {
        if (action === KeyAction.ZOOM_IN || action === KeyAction.ZOOM_OUT) {
            mapSurface.setZoomHold(null);
            return true;
        }
        return false;
    }

    public getAvailableControls(): ControlActionDef[] {
        const actions: ControlActionDef[] = [
            KeyAction.OPEN_SETTINGS,
            KeyAction.NAV_BACK,
            KeyAction.PLACE_MARKER,
            KeyAction.ZOOM_IN,
            KeyAction.ZOOM_OUT,
            KeyAction.PAN_MOUSE
        ];

        if (mapSurface.hasSupplyLines()) {
            actions.push(KeyAction.TOGGLE_SUPPLY_LINES);
        }

        if (getSwitchableWorldspaceIds().length > 1) {
            actions.push(KeyAction.PREV_WORLD);
            actions.push(KeyAction.NEXT_WORLD);
        }

        actions.push(KeyAction.CENTER_CAMERA);
        return actions;
    }

    private cycleWorldspace(isPrev: boolean): boolean {
        const wsKeys = getSwitchableWorldspaceIds();
        if (wsKeys.length <= 1) return false;

        const currentIdx = wsKeys.indexOf(domainState.getActiveWorldspaceID());
        let nextIdx = 0;
        if (isPrev) {
            nextIdx = currentIdx > 0 ? currentIdx - 1 : wsKeys.length - 1;
        } else {
            nextIdx = currentIdx < wsKeys.length - 1 ? currentIdx + 1 : 0;
        }

        SoundService.playMapOpen();
        mapSurface.switchWorldspace(wsKeys[nextIdx]);
        return true;
    }
}

export const mapInputReceiver = new MapInputReceiver();
