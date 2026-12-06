import { MapConfig } from '@/types/map.js';

import { appSettings, normalizeMapTextureMemoryBudgetMB } from '@/core/settings.js';

import { AssetManager } from '@/core/assets.js';

const DEFAULT_UNKNOWN_RASTER_BYTES = 4096 * 4096 * 4;
const MAX_PREVIEW_DIMENSION = 2048;
const PRELOAD_DEBOUNCE_MS = 200;
const RASTER_STAGGER_MS = 250;
const PREVIEW_STAGGER_MS = 100;
const MIB_BYTES = 1024 * 1024;

interface MountedLayerEntry {
    texturePath: string;
    layerId: string;
    element: HTMLElement;
    isSvg: boolean;
    bytes: number;
    hasAuthoritativeDimensions: boolean;
    decoded: boolean;
    lastUsedAt: number;
}

interface MountedPreviewEntry {
    previewPath: string;
    layerId: string;
    element: HTMLImageElement;
}

function getLayerId(texturePath: string): string {
    return `map-layer-${texturePath.replace(/[^a-zA-Z0-9]/g, '_')}`;
}

function getPreviewLayerId(previewPath: string): string {
    return `map-preview-${previewPath.replace(/[^a-zA-Z0-9]/g, '_')}`;
}

function estimateRasterBytes(config: MapConfig, img?: HTMLImageElement): { bytes: number; authoritative: boolean } {
    const probed = config.probedDimensions;
    if (probed && probed.width > 0 && probed.height > 0) {
        return { bytes: probed.width * probed.height * 4, authoritative: true };
    }

    if (img && img.naturalWidth > 0 && img.naturalHeight > 0) {
        return { bytes: img.naturalWidth * img.naturalHeight * 4, authoritative: true };
    }

    const declared = config.imageDimensions;
    if (declared && declared.width > 0 && declared.height > 0) {
        return { bytes: declared.width * declared.height * 4, authoritative: true };
    }

    return { bytes: DEFAULT_UNKNOWN_RASTER_BYTES, authoritative: false };
}

/**
 * Manages DOM residency and VRAM budget enforcement for map background layers.
 * Keeps SVG layers exempt from raster eviction and maintains an LRU cache with
 * debounced, staggered neighbor preloading for smooth world cycling.
 */
export class MapLayerManager {
    private mountedLayers = new Map<string, MountedLayerEntry>();
    private mountedPreviews = new Map<string, MountedPreviewEntry>();
    private rejectedPreviews = new Set<string>();
    private activeTexturePath: string | null = null;
    private activeConfig: MapConfig | null = null;
    private switchableConfigs: MapConfig[] = [];
    private lruClock = 0;
    private preloadDebounceTimer: number | null = null;
    private staggerTimers: number[] = [];
    private previewStaggerTimers: number[] = [];

    public getBudgetBytes(): number {
        return normalizeMapTextureMemoryBudgetMB(appSettings.mapTextureMemoryBudgetMB) * MIB_BYTES;
    }

    public getResidentRasterBytes(): number {
        let total = 0;
        for (const entry of this.mountedLayers.values()) {
            if (!entry.isSvg) {
                total += entry.bytes;
            }
        }
        return total;
    }

    public activateConfig(config: MapConfig, switchableConfigs?: MapConfig[]): void {
        const container = document.getElementById('map-bg-container');
        if (!container) return;

        this.removeInitialPlaceholder(container);

        this.activeConfig = config;
        this.activeTexturePath = config.texturePath;
        if (switchableConfigs !== undefined) {
            this.switchableConfigs = switchableConfigs;
            this.pruneUnusedLayers();
        }

        const texturePath = config.texturePath;
        let entry = this.mountedLayers.get(texturePath);

        if (!entry) {
            const textureData = AssetManager.getMapTextureData(texturePath);
            if (textureData.type !== 'svg') {
                const { bytes } = estimateRasterBytes(config);
                const protectedPaths = this.buildProtectedNeighborSet(config.texturePath);
                this.evictToFit(bytes, protectedPaths);
            }
            entry = this.mountLayer(container, config, textureData);
        }

        entry.lastUsedAt = ++this.lruClock;
        if (entry.decoded || !this.isValidPreviewConfig(config)) {
            this.setActiveElement(container, entry.element);
        } else {
            const previewEntry = this.mountPreviewLayer(container, config.previewTexturePath!);
            this.setActiveElement(container, previewEntry.element);
        }

        this.enforceBudget(this.buildProtectedNeighborSet(config.texturePath));
        this.scheduleNeighborPreload();
        this.schedulePreviewPreload();
    }

    public syncResidency(activeConfig: MapConfig, switchableConfigs: MapConfig[]): void {
        this.activeConfig = activeConfig;
        this.activeTexturePath = activeConfig.texturePath;
        this.switchableConfigs = switchableConfigs;

        this.pruneUnusedLayers();
        this.enforceBudget(this.buildProtectedNeighborSet(activeConfig.texturePath));
        this.scheduleNeighborPreload();
        this.schedulePreviewPreload();
    }

    private removeInitialPlaceholder(container: HTMLElement): void {
        const placeholders = container.querySelectorAll('[data-initial-placeholder="true"]');
        placeholders.forEach((node) => {
            if (node instanceof HTMLImageElement) {
                node.src = '';
            }
            node.remove();
        });
    }

    private setActiveElement(container: HTMLElement, activeEl: HTMLElement): void {
        Array.from(container.children).forEach((child) => {
            if (child !== activeEl) {
                child.classList.remove('active');
            }
        });
        activeEl.classList.add('active');
    }

    private mountLayer(
        container: HTMLElement,
        config: MapConfig,
        textureData: { type: 'svg' | 'url'; content: string }
    ): MountedLayerEntry {
        const layerId = getLayerId(config.texturePath);
        const existingDom = document.getElementById(layerId);
        if (existingDom) {
            if (existingDom instanceof HTMLImageElement) {
                existingDom.src = '';
            }
            existingDom.remove();
        }

        if (textureData.type === 'svg') {
            const el = document.createElement('div');
            el.innerHTML = textureData.content;
            const svgElement = el.querySelector('svg');
            if (svgElement) svgElement.id = 'map-bg';
            el.id = layerId;
            el.className = 'map-bg-layer';
            container.appendChild(el);

            const entry: MountedLayerEntry = {
                texturePath: config.texturePath,
                layerId,
                element: el,
                isSvg: true,
                bytes: 0,
                hasAuthoritativeDimensions: true,
                decoded: true,
                lastUsedAt: ++this.lruClock
            };
            this.mountedLayers.set(config.texturePath, entry);
            return entry;
        }

        const initialSize = estimateRasterBytes(config);
        const img = document.createElement('img');
        img.id = layerId;
        img.className = 'map-bg-layer';
        img.decoding = 'async';
        img.draggable = false;

        const entry: MountedLayerEntry = {
            texturePath: config.texturePath,
            layerId,
            element: img,
            isSvg: false,
            bytes: initialSize.bytes,
            hasAuthoritativeDimensions: initialSize.authoritative,
            decoded: false,
            lastUsedAt: ++this.lruClock
        };

        const markReady = () => {
            if (this.mountedLayers.get(config.texturePath) !== entry) return;
            entry.decoded = true;
            if (!entry.hasAuthoritativeDimensions && img.naturalWidth > 0 && img.naturalHeight > 0) {
                entry.bytes = img.naturalWidth * img.naturalHeight * 4;
                entry.hasAuthoritativeDimensions = true;
                this.enforceBudget(this.buildProtectedNeighborSet(this.activeTexturePath));
            }
            if (this.activeTexturePath === config.texturePath && !entry.element.classList.contains('active')) {
                const liveContainer = document.getElementById('map-bg-container');
                if (liveContainer) {
                    this.setActiveElement(liveContainer, entry.element);
                }
            }
        };

        img.onload = markReady;
        img.onerror = () => {
            img.onload = null;
            img.onerror = null;
        };
        img.src = textureData.content;

        if (typeof img.decode === 'function') {
            img.decode().then(markReady).catch(() => {});
        } else if (img.complete && img.naturalWidth > 0) {
            markReady();
        }

        container.appendChild(img);
        this.mountedLayers.set(config.texturePath, entry);
        return entry;
    }

    private isValidPreviewConfig(config: MapConfig): boolean {
        const previewPath = config.previewTexturePath;
        if (!previewPath || previewPath === config.texturePath) return false;
        if (this.rejectedPreviews.has(previewPath)) return false;

        const textureData = AssetManager.getMapTextureData(previewPath);
        if (textureData.type === 'svg') return false;

        const dims = config.probedPreviewDimensions;
        if (dims && (dims.width > MAX_PREVIEW_DIMENSION || dims.height > MAX_PREVIEW_DIMENSION)) {
            console.warn(`[MapLayerManager] Ignoring oversized preview ${previewPath} (${dims.width}x${dims.height})`);
            this.rejectedPreviews.add(previewPath);
            return false;
        }
        return true;
    }

    private mountPreviewLayer(container: HTMLElement, previewPath: string): MountedPreviewEntry {
        const existing = this.mountedPreviews.get(previewPath);
        if (existing) return existing;

        const layerId = getPreviewLayerId(previewPath);
        const existingDom = document.getElementById(layerId);
        if (existingDom) {
            if (existingDom instanceof HTMLImageElement) {
                existingDom.src = '';
            }
            existingDom.remove();
        }

        const textureData = AssetManager.getMapTextureData(previewPath);
        const img = document.createElement('img');
        img.id = layerId;
        img.className = 'map-bg-layer map-preview-layer';
        img.decoding = 'async';
        img.draggable = false;

        const entry: MountedPreviewEntry = {
            previewPath,
            layerId,
            element: img
        };

        const validateLoadedPreview = () => {
            if (this.mountedPreviews.get(previewPath) !== entry) return;
            if (img.naturalWidth > MAX_PREVIEW_DIMENSION || img.naturalHeight > MAX_PREVIEW_DIMENSION) {
                console.warn(
                    `[MapLayerManager] Evicting oversized preview ${previewPath} (${img.naturalWidth}x${img.naturalHeight})`
                );
                this.rejectedPreviews.add(previewPath);
                const wasActive = img.classList.contains('active');
                this.evictPreviewLayer(previewPath);
                if (wasActive && this.activeTexturePath) {
                    const activeEntry = this.mountedLayers.get(this.activeTexturePath);
                    const liveContainer = document.getElementById('map-bg-container');
                    if (activeEntry && liveContainer) {
                        this.setActiveElement(liveContainer, activeEntry.element);
                    }
                }
            }
        };

        img.onload = validateLoadedPreview;
        img.onerror = () => {
            img.onload = null;
            img.onerror = null;
            const wasActive = img.classList.contains('active');
            this.evictPreviewLayer(previewPath);
            if (wasActive && this.activeTexturePath) {
                const activeEntry = this.mountedLayers.get(this.activeTexturePath);
                const liveContainer = document.getElementById('map-bg-container');
                if (activeEntry && liveContainer) {
                    this.setActiveElement(liveContainer, activeEntry.element);
                }
            }
        };
        img.src = textureData.content;

        if (typeof img.decode === 'function') {
            img.decode().then(validateLoadedPreview).catch(() => {});
        } else if (img.complete && img.naturalWidth > 0) {
            validateLoadedPreview();
        }

        container.appendChild(img);
        this.mountedPreviews.set(previewPath, entry);
        return entry;
    }

    private evictPreviewLayer(previewPath: string): void {
        const entry = this.mountedPreviews.get(previewPath);
        if (!entry) return;

        this.mountedPreviews.delete(previewPath);
        entry.element.onload = null;
        entry.element.onerror = null;
        entry.element.src = '';
        entry.element.remove();
    }

    private clearPreviewTimers(): void {
        for (const timer of this.previewStaggerTimers) {
            window.clearTimeout(timer);
        }
        this.previewStaggerTimers = [];
    }

    private schedulePreviewPreload(): void {
        this.clearPreviewTimers();
        if (this.switchableConfigs.length === 0) return;

        let staggerIndex = 0;
        const seen = new Set<string>();

        for (const cfg of this.switchableConfigs) {
            if (!this.isValidPreviewConfig(cfg)) continue;
            const previewPath = cfg.previewTexturePath!;
            if (seen.has(previewPath) || this.mountedPreviews.has(previewPath)) continue;
            seen.add(previewPath);

            const delayMs = staggerIndex++ * PREVIEW_STAGGER_MS;
            const timer = window.setTimeout(() => {
                const liveContainer = document.getElementById('map-bg-container');
                if (!liveContainer || this.mountedPreviews.has(previewPath)) return;
                if (!this.switchableConfigs.some((c) => c.previewTexturePath === previewPath)) return;
                this.mountPreviewLayer(liveContainer, previewPath);
            }, delayMs);
            this.previewStaggerTimers.push(timer);
        }
    }

    private evictLayer(texturePath: string): void {
        const entry = this.mountedLayers.get(texturePath);
        if (!entry) return;

        this.mountedLayers.delete(texturePath);
        if (entry.element instanceof HTMLImageElement) {
            entry.element.onload = null;
            entry.element.onerror = null;
            entry.element.src = '';
        }
        entry.element.remove();
    }

    private pruneUnusedLayers(): void {
        if (this.switchableConfigs.length === 0) return;

        const allowed = new Set<string>();
        const allowedPreviews = new Set<string>();
        if (this.activeTexturePath) {
            allowed.add(this.activeTexturePath);
        }
        if (this.activeConfig?.previewTexturePath) {
            allowedPreviews.add(this.activeConfig.previewTexturePath);
        }
        for (const cfg of this.switchableConfigs) {
            allowed.add(cfg.texturePath);
            if (cfg.previewTexturePath) {
                allowedPreviews.add(cfg.previewTexturePath);
            }
        }

        for (const texturePath of Array.from(this.mountedLayers.keys())) {
            if (!allowed.has(texturePath)) {
                this.evictLayer(texturePath);
            }
        }
        for (const previewPath of Array.from(this.mountedPreviews.keys())) {
            if (!allowedPreviews.has(previewPath)) {
                this.evictPreviewLayer(previewPath);
            }
        }
    }

    private getNeighborConfigs(): MapConfig[] {
        if (this.switchableConfigs.length <= 1 || !this.activeConfig) {
            return [];
        }

        let currentIdx = this.switchableConfigs.findIndex(
            (cfg) => cfg.worldspaceID === this.activeConfig!.worldspaceID
        );
        if (currentIdx === -1) {
            currentIdx = this.switchableConfigs.findIndex(
                (cfg) => cfg.texturePath === this.activeConfig!.texturePath
            );
        }
        if (currentIdx === -1) return [];

        const count = this.switchableConfigs.length;
        const nextConfig = this.switchableConfigs[(currentIdx + 1) % count];
        const prevConfig = this.switchableConfigs[(currentIdx - 1 + count) % count];

        const neighbors: MapConfig[] = [];
        const seenPaths = new Set<string>([this.activeConfig.texturePath]);

        for (const candidate of [nextConfig, prevConfig]) {
            if (candidate && !seenPaths.has(candidate.texturePath)) {
                seenPaths.add(candidate.texturePath);
                neighbors.push(candidate);
            }
        }
        return neighbors;
    }

    private buildProtectedNeighborSet(activePath: string | null): Set<string> {
        const protectedPaths = new Set<string>();
        if (activePath) protectedPaths.add(activePath);
        for (const neighbor of this.getNeighborConfigs()) {
            protectedPaths.add(neighbor.texturePath);
        }
        return protectedPaths;
    }

    private getEvictionCandidates(protectedPaths: Set<string>): MountedLayerEntry[] {
        const candidates: MountedLayerEntry[] = [];
        for (const entry of this.mountedLayers.values()) {
            if (entry.isSvg || entry.texturePath === this.activeTexturePath) continue;
            candidates.push(entry);
        }

        candidates.sort((a, b) => {
            const aProtected = protectedPaths.has(a.texturePath) ? 1 : 0;
            const bProtected = protectedPaths.has(b.texturePath) ? 1 : 0;
            if (aProtected !== bProtected) return aProtected - bProtected;
            return a.lastUsedAt - b.lastUsedAt;
        });

        return candidates;
    }

    private enforceBudget(protectedPaths: Set<string>): void {
        const budget = this.getBudgetBytes();
        let used = this.getResidentRasterBytes();
        if (used <= budget) return;

        for (const candidate of this.getEvictionCandidates(protectedPaths)) {
            if (used <= budget) break;
            used -= candidate.bytes;
            this.evictLayer(candidate.texturePath);
        }
    }

    private evictToFit(incomingBytes: number, protectedPaths: Set<string>): void {
        const budget = this.getBudgetBytes();
        let used = this.getResidentRasterBytes();
        if (used + incomingBytes <= budget) return;

        for (const candidate of this.getEvictionCandidates(protectedPaths)) {
            if (used + incomingBytes <= budget) break;
            used -= candidate.bytes;
            this.evictLayer(candidate.texturePath);
        }
    }

    private clearPreloadTimers(): void {
        if (this.preloadDebounceTimer !== null) {
            window.clearTimeout(this.preloadDebounceTimer);
            this.preloadDebounceTimer = null;
        }
        for (const timer of this.staggerTimers) {
            window.clearTimeout(timer);
        }
        this.staggerTimers = [];
    }

    private scheduleNeighborPreload(): void {
        this.clearPreloadTimers();
        if (this.switchableConfigs.length <= 1 || !this.activeConfig) return;

        this.preloadDebounceTimer = window.setTimeout(() => {
            this.preloadDebounceTimer = null;
            this.runNeighborPreload();
        }, PRELOAD_DEBOUNCE_MS);
    }

    private runNeighborPreload(): void {
        const container = document.getElementById('map-bg-container');
        if (!container || !this.activeConfig) return;

        const neighbors = this.getNeighborConfigs();
        const budget = this.getBudgetBytes();
        const protectedPaths = new Set<string>();
        if (this.activeTexturePath) protectedPaths.add(this.activeTexturePath);

        let rasterPreloadIndex = 0;
        let pendingProtectedBytes = 0;

        for (const neighbor of neighbors) {
            protectedPaths.add(neighbor.texturePath);
            if (this.mountedLayers.has(neighbor.texturePath)) {
                continue;
            }

            const textureData = AssetManager.getMapTextureData(neighbor.texturePath);
            if (textureData.type === 'svg') {
                this.mountLayer(container, neighbor, textureData);
                continue;
            }

            const { bytes: incomingBytes } = estimateRasterBytes(neighbor);
            if (!this.canFitWithoutEvictingProtected(incomingBytes + pendingProtectedBytes, budget, protectedPaths)) {
                continue;
            }
            pendingProtectedBytes += incomingBytes;

            const targetPath = neighbor.texturePath;
            const targetConfig = neighbor;
            const delayMs = rasterPreloadIndex++ * RASTER_STAGGER_MS;

            const timer = window.setTimeout(() => {
                const liveContainer = document.getElementById('map-bg-container');
                if (!liveContainer || this.mountedLayers.has(targetPath)) return;

                const currentNeighbors = this.getNeighborConfigs();
                if (!currentNeighbors.some((cfg) => cfg.texturePath === targetPath)) return;

                const currentProtected = new Set<string>();
                if (this.activeTexturePath) currentProtected.add(this.activeTexturePath);
                for (const n of currentNeighbors) {
                    currentProtected.add(n.texturePath);
                    if (n.texturePath === targetPath) break;
                }

                const { bytes } = estimateRasterBytes(targetConfig);
                if (!this.canFitWithoutEvictingProtected(bytes, this.getBudgetBytes(), currentProtected)) {
                    return;
                }

                this.evictNonProtectedToFit(bytes, this.getBudgetBytes(), currentProtected);
                const latestData = AssetManager.getMapTextureData(targetPath);
                this.mountLayer(liveContainer, targetConfig, latestData);
            }, delayMs);

            this.staggerTimers.push(timer);
        }
    }

    private canFitWithoutEvictingProtected(incomingBytes: number, budget: number, protectedPaths: Set<string>): boolean {
        let protectedUsed = 0;
        for (const entry of this.mountedLayers.values()) {
            if (!entry.isSvg && protectedPaths.has(entry.texturePath)) {
                protectedUsed += entry.bytes;
            }
        }
        return protectedUsed + incomingBytes <= budget;
    }

    private evictNonProtectedToFit(incomingBytes: number, budget: number, protectedPaths: Set<string>): void {
        let used = this.getResidentRasterBytes();
        if (used + incomingBytes <= budget) return;

        for (const candidate of this.getEvictionCandidates(protectedPaths)) {
            if (protectedPaths.has(candidate.texturePath)) continue;
            if (used + incomingBytes <= budget) break;
            used -= candidate.bytes;
            this.evictLayer(candidate.texturePath);
        }
    }
}

export const mapLayerManager = new MapLayerManager();
