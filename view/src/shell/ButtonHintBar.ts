import { appSettings } from '@/core/settings.js';
import { FocusOwner, InputRouter, KeyAction, KeybindsSystem, type ControlActionDef } from '@/input/index.js';

import { mapSurface } from '@/map/index.js';

export class ButtonHintBar {
    private static container: HTMLElement | null = null;

    public static init(): void {
        this.container = document.getElementById('control-bar');
        if (!this.container) {
            console.error('[ButtonHintBar] Container not found (#control-bar)');
            return;
        }

        InputRouter.subscribe((newFocus) => {
            this.render(newFocus);
        });

        window.addEventListener('settingsUpdated', () => {
            this.render(InputRouter.getFocus());
        });

        window.addEventListener('controlsUpdated', () => {
            this.render(InputRouter.getFocus());
        });

        this.render(InputRouter.getFocus());
    }

    public static render(focus: FocusOwner): void {
        if (!this.container) return;

        const activeReceiver = InputRouter.getActiveReceiver();
        let actions: ControlActionDef[];

        if (activeReceiver && activeReceiver.getAvailableControls) {
            actions = activeReceiver.getAvailableControls();
        } else {
            actions = ['NAV_BACK'];
        }

        const filteredActions = actions.filter(actionDef => {
            const actionId = typeof actionDef === 'string' ? actionDef : actionDef.action;
            if (actionId === 'PAN_MOUSE' && KeybindsSystem.isControllerActive && focus !== 'MAP') {
                return false;
            }
            if (actionId === 'CENTER_ITEM' && appSettings.focusMarkerOnSelection) {
                return false;
            }
            return true;
        });

        const text = filteredActions.map(actionDef => {
            let actionId: KeyAction;
            let label: string | undefined;
            if (typeof actionDef === 'string') {
                actionId = actionDef as KeyAction;
            } else {
                actionId = actionDef.action;
                label = actionDef.label;
            }

            const html = KeybindsSystem.getControlHtml(
                actionId,
                label,
                actionId === 'TOGGLE_SUPPLY_LINES' && mapSurface.isSupplyLinesActive()
            );

            return `<span class="control-action" style="display: flex; align-items: center; gap: 4px;">${html}</span>`;
        }).join('');

        this.container.style.gap = '18px';
        this.container.innerHTML = text;
    }
}
