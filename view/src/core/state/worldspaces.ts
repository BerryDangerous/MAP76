import { GameBounds, CellBoundsOverride } from '@/types/map.js';
import { CELL_SIZE_UNITS, COMMONWEALTH_WORLDSPACE_ID } from '@/core/constants.js';
import { appSettings } from '@/core/settings.js';
import { domainState } from './index.js';

const NUKA_WORLD_WORLDSPACE_ID = 100673807;
const FAR_HARBOR_WORLDSPACE_ID = 50334479;

const WORLDSPACE_SORT_PRIORITY: Record<number, number> = {
    [COMMONWEALTH_WORLDSPACE_ID]: 0,
    [NUKA_WORLD_WORLDSPACE_ID]: 1,
    [FAR_HARBOR_WORLDSPACE_ID]: 2
};

export interface EffectiveBounds {
    minX: number;
    maxX: number;
    minY: number;
    maxY: number;
}

export function isSameWorldspace(ws1: number, ws2: number): boolean {
    return ws1 === ws2;
}

/**
 * Retrieves the display name of a worldspace by form ID from the synchronized domain store.
 */
export function getWorldspaceName(worldspaceId?: number): string | undefined {
    if (worldspaceId === undefined) return undefined;
    const ws = domainState.worldspaces.get(worldspaceId);
    if (ws) return ws.fullName;
    return domainState.lastPayload?.worldspaces?.[worldspaceId]?.fullName;
}

/**
 * Retrieves the engine editor ID of a worldspace by form ID from the synchronized domain store.
 */
export function getWorldspaceEditorID(worldspaceId?: number): string | undefined {
    if (worldspaceId === undefined) return undefined;
    const ws = domainState.worldspaces.get(worldspaceId);
    if (ws) return ws.editorID;
    return domainState.lastPayload?.worldspaces?.[worldspaceId]?.editorID;
}

/**
 * Computes the effective worldspace coordinate bounding box taking optional cell bounds overrides into account.
 * Pure mathematical calculation with zero global state dependencies.
 */
export function getEffectiveWorldspaceBounds(bounds: GameBounds, cellBounds?: CellBoundsOverride): EffectiveBounds {
    const nwCellX = cellBounds ? cellBounds.nwCellX : bounds.nwCellX;
    const seCellX = cellBounds ? cellBounds.seCellX : bounds.seCellX;
    const nwCellY = cellBounds ? cellBounds.nwCellY : bounds.nwCellY;
    const seCellY = cellBounds ? cellBounds.seCellY : bounds.seCellY;

    const minX = (nwCellX !== undefined) ? nwCellX * CELL_SIZE_UNITS : bounds.minX;
    const maxX = (seCellX !== undefined) ? seCellX * CELL_SIZE_UNITS : bounds.maxX;
    const maxY = (nwCellY !== undefined) ? nwCellY * CELL_SIZE_UNITS : bounds.maxY;
    const minY = (seCellY !== undefined) ? seCellY * CELL_SIZE_UNITS : bounds.minY;

    return { minX, maxX, minY, maxY };
}

/**
 * Returns whether unvisited worldspace filtering is currently active based on user settings and save origin.
 */
export function isUnvisitedWorldFilteringActive(): boolean {
    const mode = appSettings.hideUnvisitedWorlds;
    if (mode === 'never') return false;
    if (mode === 'always') return true;
    return domainState.lastPayload?.isLegacySave !== true;
}

/**
 * Returns sorted worldspace form IDs available for map cycling from the synchronized domain store.
 */
export function getSwitchableWorldspaceIds(): number[] {
    if (domainState.worldspaces.size === 0) return [];

    const filterUnvisited = isUnvisitedWorldFilteringActive();
    const playerWorldspace = domainState.player.worldspace;

    const wsIds = Array.from(domainState.worldspaces.keys()).filter((wsId) => {
        if (!filterUnvisited) return true;
        if (playerWorldspace !== undefined && wsId === playerWorldspace) return true;
        const ws = domainState.worldspaces.get(wsId);
        return ws?.visited !== false;
    });

    wsIds.sort((a, b) => {
        const pA = WORLDSPACE_SORT_PRIORITY[a] ?? 3;
        const pB = WORLDSPACE_SORT_PRIORITY[b] ?? 3;
        if (pA !== pB) return pA - pB;

        const nameA = (domainState.worldspaces.get(a)?.fullName ?? '').toLowerCase();
        const nameB = (domainState.worldspaces.get(b)?.fullName ?? '').toLowerCase();
        return nameA.localeCompare(nameB);
    });

    return wsIds;
}
