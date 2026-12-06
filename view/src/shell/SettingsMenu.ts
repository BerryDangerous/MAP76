import { MapConfig } from '@/types/map.js';

import {
    appSettings,
    updateSettings,
    getDefaultSettings,
    AppSettings,
    HideUnvisitedWorldsMode,
    MapTextureMemoryBudgetMB
} from '@/core/settings.js';
import { domainState } from '@/core/state/index.js';

import { AssetManager, getMapConfigName, isDefaultMapConfig } from '@/core/assets.js';
import { SoundService } from '@/core/sound.js';

import { mapSurface } from '@/map/index.js';

import { showConfirmationModal } from '@/shell/Modals.js';

import {
    MultiChoice,
    SettingsRow,
    Slider,
    Toggle,
    type SettingsControl
} from '@/ui/index.js';
import { t } from '@/core/i18n.js';
import { FocusOwner, InputRouter, KeyAction, ControllerStyle } from '@/input/index.js';

export const SETTINGS_TABS = ['DISPLAY', 'GAMEPLAY', 'MAPS', 'DEBUG'] as const;
export type SettingsTab = (typeof SETTINGS_TABS)[number];

interface SettingControlEntry {
    key: keyof AppSettings | string;
    label: string;
    tab: SettingsTab;
    updateUI: (val: any) => void;
    row: SettingsRow;
}

export const SettingsMenu = {
    isOpen: false,
    container: null as HTMLElement | null,
    backdrop: null as HTMLElement | null,
    controls: [] as SettingControlEntry[],

    tabsContainer: null as HTMLElement | null,
    listContainer: null as HTMLElement | null,
    activeTab: 'DISPLAY' as SettingsTab,
    pendingCloseAction: null as KeyAction | null,

    init() {
        this.container = document.createElement('div');
        this.container.id = 'settings-menu-panel';
        this.container.className = 'panel-hidden';

        this.backdrop = document.createElement('div');
        this.backdrop.id = 'settings-backdrop';
        this.backdrop.className = 'panel-hidden';
        this.backdrop.addEventListener('click', (e) => {
            e.stopPropagation();
            this.handleCloseRequest();
        });

        const body = document.createElement('div');
        body.className = 'settings-body';

        this.tabsContainer = document.createElement('div');
        this.tabsContainer.className = 'settings-tabs';
        
        this.listContainer = document.createElement('div');
        this.listContainer.className = 'settings-list';

        body.appendChild(this.tabsContainer);
        body.appendChild(this.listContainer);
        this.container.appendChild(body);

        const registerControl = <K extends keyof AppSettings>(
            key: K, 
            label: string, 
            tab: SettingsTab,
            control: SettingsControl
        ) => {
            const row = new SettingsRow(label, control);
            const rowEl = row.getElement();
            this.controls.push({ key, label, tab, updateUI: (val: any) => control.setValue(val), row });
        };

        const uiScaleOptions = [];
        for (let i = 50; i <= 200; i += 10) {
            uiScaleOptions.push({ label: `${i}%`, value: i / 100 });
        }

        const scaleMulti = new MultiChoice(uiScaleOptions, appSettings.uiScale, (val) => { updateSettings({ uiScale: val }); });
        registerControl('uiScale', t('settings.labels.uiScale'), 'DISPLAY', scaleMulti);
        
        const markerScaleMulti = new MultiChoice(uiScaleOptions, appSettings.markerSize, (val) => { updateSettings({ markerSize: val }); });
        registerControl('markerSize', t('settings.labels.markerSize'), 'DISPLAY', markerScaleMulti);
        
        const hideInactiveQuestToggle = new Toggle(appSettings.hideInactiveQuestMarkers, (val) => { updateSettings({ hideInactiveQuestMarkers: val }); });
        registerControl('hideInactiveQuestMarkers', t('settings.labels.hideInactiveQuestMarkers'), 'DISPLAY', hideInactiveQuestToggle);
        
        const focusToggle = new Toggle(appSettings.focusMarkerOnSelection, (val) => { updateSettings({ focusMarkerOnSelection: val }); });
        registerControl('focusMarkerOnSelection', t('settings.labels.focusMarkerOnSelection'), 'DISPLAY', focusToggle);

        const resetViewportToggle = new Toggle(appSettings.resetViewportOnPanelCollapse, (val) => { updateSettings({ resetViewportOnPanelCollapse: val }); });
        registerControl('resetViewportOnPanelCollapse', t('settings.labels.resetViewportOnPanelCollapse'), 'DISPLAY', resetViewportToggle);

        const centerOnPlayerToggle = new Toggle(appSettings.centerOnPlayerWhenOpened, (val) => { updateSettings({ centerOnPlayerWhenOpened: val }); });
        registerControl('centerOnPlayerWhenOpened', t('settings.labels.centerOnPlayerWhenOpened', { defaultValue: 'Center on Player when Opened' }), 'DISPLAY', centerOnPlayerToggle);

        const limitQuestToggle = new Toggle(appSettings.limitQuestPanelHeight, (val) => { updateSettings({ limitQuestPanelHeight: val }); });
        registerControl('limitQuestPanelHeight', t('settings.labels.limitQuestPanelHeight'), 'DISPLAY', limitQuestToggle);

        const compactPanelsToggle = new Toggle(appSettings.compactPanels, (val) => { updateSettings({ compactPanels: val }); });
        registerControl('compactPanels', t('settings.labels.compactPanels', { defaultValue: 'Compact Panels' }), 'DISPLAY', compactPanelsToggle);

        const altSoundToggle = new Toggle(appSettings.alternativeMapSound, (val) => { updateSettings({ alternativeMapSound: val }); });
        registerControl('alternativeMapSound', t('settings.labels.alternativeMapSound'), 'DISPLAY', altSoundToggle);

        const freezeToggle = new Toggle(appSettings.freezeSimulation, (val) => { updateSettings({ freezeSimulation: val }); });
        registerControl('freezeSimulation', t('settings.labels.freezeSimulation'), 'GAMEPLAY', freezeToggle);

        const ftToggle = new Toggle(appSettings.confirmFastTravel, (val) => { updateSettings({ confirmFastTravel: val }); });
        registerControl('confirmFastTravel', t('settings.labels.confirmFastTravel'), 'GAMEPLAY', ftToggle);

        const skipSurvivalToggle = new Toggle(appSettings.skipSurvivalFastTravelCheck, (val) => { updateSettings({ skipSurvivalFastTravelCheck: val }); });
        registerControl('skipSurvivalFastTravelCheck', t('settings.labels.skipSurvivalFastTravelCheck'), 'GAMEPLAY', skipSurvivalToggle);

        const panSensitivitySlider = new Slider(appSettings.gamepadPanSensitivity, 0.05, 2.0, 0.05, (val) => { updateSettings({ gamepadPanSensitivity: val }); });
        registerControl('gamepadPanSensitivity', t('settings.labels.gamepadPanSensitivity'), 'GAMEPLAY', panSensitivitySlider);

        const gamepadHoldOptions = [
            { label: t('settings.options.none', { defaultValue: 'NONE' }), value: 0 },
            { label: t('settings.options.hold250ms', { defaultValue: '250ms' }), value: 0.25 },
            { label: t('settings.options.hold500ms', { defaultValue: '500ms' }), value: 0.5 },
            { label: t('settings.options.hold1s', { defaultValue: '1s' }), value: 1 }
        ];
        const gamepadHoldMulti = new MultiChoice(gamepadHoldOptions, appSettings.gamepadMapHoldSeconds, (val) => { updateSettings({ gamepadMapHoldSeconds: val }); });
        registerControl('gamepadMapHoldSeconds', t('settings.labels.gamepadMapHoldSeconds', { defaultValue: 'Hold Menu Button to Open Map' }), 'GAMEPLAY', gamepadHoldMulti);

        const controllerStyleOptions = [
            { label: t('settings.options.xbox', { defaultValue: 'Xbox' }), value: ControllerStyle.XBOX },
            { label: t('settings.options.playstation', { defaultValue: 'PlayStation' }), value: ControllerStyle.PLAYSTATION }
        ];
        const controllerStyleMulti = new MultiChoice(controllerStyleOptions, appSettings.controllerStyle, (val) => { 
            updateSettings({ controllerStyle: val }); 
            window.dispatchEvent(new Event('controlsUpdated'));
        });
        registerControl('controllerStyle', t('settings.labels.controllerStyle', { defaultValue: 'Controller Icons' }), 'DISPLAY', controllerStyleMulti);

        const hideUnvisitedOptions: { label: string; value: HideUnvisitedWorldsMode }[] = [
            { label: t('settings.options.auto', { defaultValue: 'Auto' }), value: 'auto' },
            { label: t('settings.options.always', { defaultValue: 'Always' }), value: 'always' },
            { label: t('settings.options.off', { defaultValue: 'Off' }), value: 'never' }
        ];
        const hideUnvisitedMulti = new MultiChoice(hideUnvisitedOptions, appSettings.hideUnvisitedWorlds, (val) => {
            updateSettings({ hideUnvisitedWorlds: val });
            window.dispatchEvent(new Event('controlsUpdated'));
        });
        registerControl('hideUnvisitedWorlds', t('settings.labels.hideUnvisitedWorlds', { defaultValue: 'Hide Unvisited Worlds' }), 'DISPLAY', hideUnvisitedMulti);

        const vramBudgetOptions: { label: string; value: MapTextureMemoryBudgetMB }[] = [
            { label: t('settings.options.vram512', { defaultValue: '512 MB' }), value: 512 },
            { label: t('settings.options.vram768', { defaultValue: '768 MB' }), value: 768 },
            { label: t('settings.options.vram1024', { defaultValue: '1 GB' }), value: 1024 },
            { label: t('settings.options.vram1536', { defaultValue: '1.5 GB' }), value: 1536 },
            { label: t('settings.options.vram2048', { defaultValue: '2 GB' }), value: 2048 }
        ];
        const vramBudgetMulti = new MultiChoice(vramBudgetOptions, appSettings.mapTextureMemoryBudgetMB, (val) => {
            updateSettings({ mapTextureMemoryBudgetMB: val });
        });
        registerControl('mapTextureMemoryBudgetMB', t('settings.labels.mapTextureMemoryBudget', { defaultValue: 'Map Texture Memory Limit' }), 'MAPS', vramBudgetMulti);

        const writePayloadToggle = new Toggle(appSettings.writePayloadToFile, (val) => { updateSettings({ writePayloadToFile: val }); });
        registerControl('writePayloadToFile', t('settings.labels.writePayloadToFile'), 'DEBUG', writePayloadToggle);

        const showWorkshopLogToggle = new Toggle(appSettings.showWorkshopInfoLog, (val) => { updateSettings({ showWorkshopInfoLog: val }); });
        registerControl('showWorkshopInfoLog', t('settings.labels.showWorkshopInfoLog'), 'DEBUG', showWorkshopLogToggle);

        this.buildTabs();

        document.body.appendChild(this.backdrop);
        document.body.appendChild(this.container);

        InputRouter.register({
            id: FocusOwner.SETTINGS_MENU,
            getAvailableControls: () => [KeyAction.NAV_BACK, KeyAction.RESET_DEFAULTS],
            handleAction: (action: KeyAction) => {
                const activeEl = document.activeElement as HTMLElement;
                const isFocusedOnTab = activeEl?.classList.contains('settings-tab');

                if (activeEl?.classList.contains('settings-row')) {
                    const controlEntry = this.controls.find(c => c.row.getElement() === activeEl);
                    if (controlEntry && controlEntry.row.control.handleAction(action)) {
                        return true;
                    }
                }

                if (action === KeyAction.NAV_BACK || action === KeyAction.CLOSE_MAP || action === KeyAction.OPEN_MENU) {
                    if (!isFocusedOnTab) {
                        this.focusActiveTab();
                        return true;
                    }
                    this.pendingCloseAction = action;
                    return true;
                }

                if (action === KeyAction.RESET_DEFAULTS) {
                    showConfirmationModal("Restore default settings?\nThis cannot be undone.", () => {
                        updateSettings(getDefaultSettings());
                        this.updateUIFromSettings();
                    }, undefined, "RESTORE", "CANCEL");
                    return true;
                }

                if (action === KeyAction.NAV_DOWN || action === KeyAction.NAV_UP) {
                    if (activeEl?.classList.contains('settings-row') || activeEl?.classList.contains('settings-tab')) {
                        const target = action === KeyAction.NAV_DOWN ? activeEl.nextElementSibling : activeEl.previousElementSibling;
                        if (target) (target as HTMLElement).focus();
                        return true;
                    }
                }

                if (activeEl?.classList.contains('settings-tab')) {
                    if (action === KeyAction.NAV_RIGHT || action === KeyAction.SELECT) {
                        this.focusFirstItemInList();
                        return true;
                    }
                }

                return false;
            },
            handleActionRelease: (action: KeyAction) => {
                if (this.pendingCloseAction === action) {
                    this.pendingCloseAction = null;
                    this.handleCloseRequest();
                    return true;
                }
                this.pendingCloseAction = null;
                return false;
            }
        });
    },

    buildTabs() {
        if (!this.tabsContainer) return;
        this.tabsContainer.innerHTML = '';
        
        const tabs: SettingsTab[] = [...SETTINGS_TABS];
        
        tabs.forEach(tabName => {
            const tabEl = document.createElement('div');
            tabEl.className = 'settings-tab';
            tabEl.textContent = t(`settings.tabs.${tabName}`);
            tabEl.tabIndex = 0;
            
            if (tabName === this.activeTab) {
                tabEl.classList.add('active');
            }

            tabEl.addEventListener('click', () => {
                this.switchTab(tabName);
                tabEl.focus();
            });

            tabEl.addEventListener('focus', () => {
                SoundService.playFocus();
                this.switchTab(tabName);
            });

            tabEl.addEventListener('mouseenter', () => {
                tabEl.focus();
            });

            this.tabsContainer!.appendChild(tabEl);
        });
        
        this.renderList();
    },

    switchTab(tab: SettingsTab) {
        if (this.activeTab === tab) return;
        this.activeTab = tab;
        
        const tabs: SettingsTab[] = [...SETTINGS_TABS];
        
        if (this.tabsContainer) {
            Array.from(this.tabsContainer.children).forEach((child, index) => {
                if (tabs[index] === tab) {
                    child.classList.add('active');
                } else {
                    child.classList.remove('active');
                }
            });
        }
        
        this.renderList();
    },

    renderList() {
        if (!this.listContainer) return;
        this.listContainer.innerHTML = '';
        
        const activeControls = this.controls.filter(c => c.tab === this.activeTab);
        activeControls.forEach(c => {
            this.listContainer!.appendChild(c.row.getElement());
        });
    },

    focusActiveTab() {
        if (!this.tabsContainer) return;
        const active = Array.from(this.tabsContainer.children).find(c => c.classList.contains('active')) as HTMLElement;
        if (active) {
            active.focus();
        } else {
            (this.tabsContainer.firstElementChild as HTMLElement)?.focus();
        }
    },

    focusFirstItemInList() {
        if (!this.listContainer) return;
        const first = this.listContainer.firstElementChild as HTMLElement;
        if (first) {
            first.focus();
        }
    },

    createMapChoiceControl(wsId: number, ws: any, configs: MapConfig[]) {
        if (configs.length === 0) {
            return new MultiChoice<string>(
                [{ label: t('settings.options.none'), value: 'NONE' }],
                'NONE',
                () => {}
            );
        }

        const options = configs.map(config => ({
            label: getMapConfigName(config),
            value: config.configID || ws.editorID,
            isDefault: isDefaultMapConfig(config)
        })).sort((a, b) => a.label.localeCompare(b.label));

        const defaultOption = options.find(o => o.isDefault) || options[0];

        const initialValue = appSettings.preferredMapConfigs[ws.editorID] || defaultOption.value;

        return new MultiChoice<string>(options, initialValue, (selectedConfigId: string) => {
            updateSettings({
                preferredMapConfigs: {
                    ...appSettings.preferredMapConfigs,
                    [ws.editorID]: selectedConfigId
                }
            });

            if (domainState.getActiveWorldspaceID() === wsId) {
                mapSurface.updateWorldspaceConfig(wsId, ws.editorID);
                mapSurface.render(true);
            }
        });
    },

    buildMapControlEntry(wsId: number, ws: any, configs: MapConfig[]) {
        const control = this.createMapChoiceControl(wsId, ws, configs);
        const label = t('settings.labels.mapStyle', { name: ws.fullName || ws.editorID });

        const row = new SettingsRow(label, control);

        return {
            key: `map_pref_${ws.editorID}`,
            label,
            tab: 'MAPS' as const,
            updateUI: (val: any) => control.setValue(val),
            row
        };
    },

    refreshMapSettings() {
        this.controls = this.controls.filter(control => control.tab !== 'MAPS' || !String(control.key).startsWith('map_pref_'));

        const worldspaces = domainState.lastPayload?.worldspaces;
        if (!worldspaces) return;

        const allConfigs = Object.values(AssetManager.mapConfigs) as MapConfig[];

        const mapControls = Object.entries(worldspaces).map(([wsIdStr, ws]) => {
            const wsId = parseInt(wsIdStr, 10);
            const wsEditorID = ((ws as any).editorID || '').toLowerCase();
            const configs = allConfigs.filter(c => c.worldspaceEditorID?.toLowerCase() === wsEditorID);
            return { ws: ws as any, entry: this.buildMapControlEntry(wsId, ws, configs) };
        });

        const pinnedOrder = ['commonwealth', 'nukaworld', 'dlc03farharbor'];

        mapControls.sort((a, b) => {
            const idxA = pinnedOrder.indexOf((a.ws.editorID || '').toLowerCase());
            const idxB = pinnedOrder.indexOf((b.ws.editorID || '').toLowerCase());
            
            if (idxA !== -1 && idxB !== -1) return idxA - idxB;
            if (idxA !== -1) return -1;
            if (idxB !== -1) return 1;
            
            const nameA = a.ws.fullName || a.ws.editorID;
            const nameB = b.ws.fullName || b.ws.editorID;
            return nameA.localeCompare(nameB);
        });

        this.controls.push(...mapControls.map(m => m.entry));

        if (this.activeTab === 'MAPS') {
            this.renderList();
        }
    },

    open() {
        if (this.isOpen) return;
        if (!this.container) this.init();

        this.refreshMapSettings();
        this.updateUIFromSettings();

        this.container!.classList.remove('panel-hidden');
        this.backdrop!.classList.remove('panel-hidden');
        document.body.classList.add('settings-open');
        this.isOpen = true;

        InputRouter.push(FocusOwner.SETTINGS_MENU);
        this.focusActiveTab();
    },

    close() {
        if (!this.isOpen) return;
        this.container!.classList.add('panel-hidden');
        this.backdrop!.classList.add('panel-hidden');
        document.body.classList.remove('settings-open');
        this.isOpen = false;

        InputRouter.remove(FocusOwner.SETTINGS_MENU);
    },

    forceClose() {
        this.close();
    },

    toggle() {
        if (this.isOpen) {
            this.handleCloseRequest();
        } else {
            this.open();
        }
    },

    handleCloseRequest() {
        this.close();
    },

    updateUIFromSettings() {
        this.controls.forEach(c => {
            if (typeof c.key === 'string' && c.key.startsWith('map_pref_')) {
                const editorID = c.key.replace('map_pref_', '');
                const preferredMapId = appSettings.preferredMapConfigs[editorID];
                if (preferredMapId) {
                    c.updateUI(preferredMapId);
                }
            } else if (c.key in appSettings) {
                const val = (appSettings as any)[c.key];
                c.updateUI(val);
            }
        });
    },

    reloadLocales() {
        const wasOpen = this.isOpen;
        let focusedControlKey: string | null = null;

        if (wasOpen) {
            const activeEl = document.activeElement;
            const focusedControl = this.controls.find(c => c.row.getElement().contains(activeEl));
            if (focusedControl) {
                focusedControlKey = focusedControl.key as string;
            }
            this.forceClose();
        }
        
        if (this.container) {
            this.container.remove();
            this.container = null;
        }
        if (this.backdrop) {
            this.backdrop.remove();
            this.backdrop = null;
        }
        this.controls = [];
        this.tabsContainer = null;
        this.listContainer = null;
        
        if (wasOpen) {
            this.open();
            if (focusedControlKey) {
                const newControl = this.controls.find(c => c.key === focusedControlKey);
                if (newControl) {
                    newControl.row.getElement().focus();
                }
            }
        }
    }
};

window.addEventListener('languageChanged', () => {
    SettingsMenu.reloadLocales();
});
