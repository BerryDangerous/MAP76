import { mapSurface } from '@/map/index.js';
import { appShell } from '@/shell/index.js';
import { injectSVGFilters } from '@/utils/svgFilters.js';

const globalConfig = window.DEFAULT_COMMONWEALTH_CONFIG;
if (globalConfig) {
    mapSurface.setWorldspaceConfig(globalConfig.worldspaceID, globalConfig);
    console.log(`[Init] Overrode layout using global config: ${globalConfig.mapName ?? globalConfig.mapName_en ?? globalConfig.configID ?? 'Unknown'}`);
} else {
    console.log('[Init] Using built-in hardcoded map configuration fallback.');
}

if (navigator.userAgent.includes('Ultralight')) {
    document.body.classList.add('is-ultralight');
}

appShell.bindBridge();

function bootstrapDOM(): void {
    injectSVGFilters();
    appShell.mountDOM();

    if (import.meta.env.DEV) {
        import('./dev/mock.js').then(({ initMockData }) => {
            initMockData();
            if (typeof window.requestAssetCache === 'function') {
                window.requestAssetCache('');
            }
        });
    } else if (window.requestFreshMapData) {
        window.requestFreshMapData('');
    }
}

if (document.readyState === 'loading') {
    window.addEventListener('DOMContentLoaded', bootstrapDOM);
} else {
    bootstrapDOM();
}
