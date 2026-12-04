import { FocusOwner, InputRouter, KeybindsSystem } from '@/input/index.js';

export class ButtonHintMenu {
    private static container: HTMLElement | null = null;

    public static init(): void {
        this.container = document.getElementById('settings-bar');
        if (!this.container) return;

        this.render();
        this.updateVisibility(InputRouter.getFocus());

        InputRouter.subscribe((newFocus) => {
            this.updateVisibility(newFocus);
        });

        window.addEventListener('languageChanged', () => {
            this.reloadLocales();
        });

        window.addEventListener('controlsUpdated', () => {
            this.render();
        });
    }

    public static render(): void {
        if (!this.container) return;
        this.container.innerHTML = `<span style="display: flex; align-items: center; gap: 4px;">${KeybindsSystem.getControlHtml('OPEN_MENU')}</span>`;
    }

    public static reloadLocales(): void {
        this.render();
    }

    private static updateVisibility(focus: FocusOwner): void {
        if (this.container) {
            this.container.style.display = focus === FocusOwner.MAP ? '' : 'none';
        }
    }
}
