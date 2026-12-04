import {
    ColorTransformTuple,
    DisplayInstance,
    GradientStyle,
    MatrixTuple,
    ShapeDef,
    ShapeDrawOp,
    VaultBoyAnimationData,
    VaultBoyRenderOptions,
} from '@/types/vaultBoy.js';
import { viewportState } from '@/map/viewportState.js';
import {
    getVaultBoyPath2D,
    hasVaultBoyAnimation,
    getVaultBoyAnimation,
    loadVaultBoyAnimation,
} from '@/core/vaultBoy.js';

let activeRafId: number | null = null;
let cancelCurrentLoad: (() => void) | null = null;
let startDelayTimer: number | null = null;

const DEFAULT_START_DELAY_MS = 500;
const IDENTITY_CX: ColorTransformTuple = [1, 1, 1, 1, 0, 0, 0, 0];
const FLASH_GRADIENT_EXTENT = 819.2;

function isCanvasActive(canvas: HTMLCanvasElement): boolean {
    return canvas.isConnected;
}

function parseHexRgb(hex: string): [number, number, number] | null {
    const m = /^#?([0-9a-f]{6})$/i.exec(hex);
    if (!m) return null;
    const val = parseInt(m[1], 16);
    return [(val >> 16) & 0xff, (val >> 8) & 0xff, val & 0xff];
}

function clampByte(v: number): number {
    return Math.max(0, Math.min(255, Math.round(v)));
}

function clampUnit(v: number): number {
    return Math.max(0, Math.min(1, v));
}

function composeColorTransform(
    parent: ColorTransformTuple,
    child?: ColorTransformTuple
): ColorTransformTuple {
    if (!child) return parent;
    return [
        parent[0] * child[0],
        parent[1] * child[1],
        parent[2] * child[2],
        parent[3] * child[3],
        parent[0] * child[4] + parent[4],
        parent[1] * child[5] + parent[5],
        parent[2] * child[6] + parent[6],
        parent[3] * child[7] + parent[7],
    ];
}

function hasRgbColorTransform(cx: ColorTransformTuple): boolean {
    return (
        cx[0] !== 1 || cx[1] !== 1 || cx[2] !== 1 ||
        cx[4] !== 0 || cx[5] !== 0 || cx[6] !== 0
    );
}

function resolveColorAndAlpha(
    baseHex: string,
    baseAlpha: number,
    tintColor: string,
    tintRgb: [number, number, number] | null,
    cx: ColorTransformTuple
): { color: string; alpha: number; rgbaCss: string } {
    const isWhite = baseHex === '#ffffff' || baseHex === '#FFFFFF';
    const finalAlpha = clampUnit(baseAlpha * cx[3] + cx[7] / 255);
    const rgb = isWhite && tintRgb ? tintRgb : parseHexRgb(baseHex);

    if (!rgb) {
        const col = isWhite ? tintColor : baseHex;
        return { color: col, alpha: finalAlpha, rgbaCss: col };
    }

    const r = hasRgbColorTransform(cx) ? clampByte(rgb[0] * cx[0] + cx[4]) : rgb[0];
    const g = hasRgbColorTransform(cx) ? clampByte(rgb[1] * cx[1] + cx[5]) : rgb[1];
    const b = hasRgbColorTransform(cx) ? clampByte(rgb[2] * cx[2] + cx[6]) : rgb[2];
    return {
        color: hasRgbColorTransform(cx) ? `rgb(${r},${g},${b})` : (isWhite ? tintColor : baseHex),
        alpha: finalAlpha,
        rgbaCss: `rgba(${r},${g},${b},${finalAlpha})`,
    };
}

function mapBlendMode(bm?: number): GlobalCompositeOperation {
    switch (bm) {
    case 3: return 'multiply';
    case 4: return 'screen';
    case 5: return 'lighten';
    case 6: return 'darken';
    case 7: return 'difference';
    case 8: return 'lighter';
    case 13: return 'overlay';
    case 14: return 'hard-light';
    default: return 'source-over';
    }
}

function computeInverseGradientBounds(m: MatrixTuple): [number, number, number, number] {
    const [a, b, c, d, tx, ty] = m;
    const det = a * d - b * c;
    if (Math.abs(det) < 1e-8) {
        return [-50000, -50000, 100000, 100000];
    }

    const invDet = 1 / det;
    let minX = Infinity;
    let minY = Infinity;
    let maxX = -Infinity;
    let maxY = -Infinity;

    const corners: [number, number][] = [
        [-2048, -2048],
        [2048, -2048],
        [2048, 2048],
        [-2048, 2048],
    ];

    for (const [wx, wy] of corners) {
        const dx = wx - tx;
        const dy = wy - ty;
        const gx = (d * dx - c * dy) * invDet;
        const gy = (-b * dx + a * dy) * invDet;
        if (gx < minX) minX = gx;
        if (gy < minY) minY = gy;
        if (gx > maxX) maxX = gx;
        if (gy > maxY) maxY = gy;
    }

    return [minX, minY, maxX - minX, maxY - minY];
}

function buildCanvasGradient(
    ctx: CanvasRenderingContext2D,
    gradDef: GradientStyle,
    tintColor: string,
    tintRgb: [number, number, number] | null,
    cx: ColorTransformTuple
): CanvasGradient {
    let grad: CanvasGradient;
    if (gradDef.k === 'radial') {
        const focalX = (gradDef.f ?? 0) * FLASH_GRADIENT_EXTENT;
        grad = ctx.createRadialGradient(focalX, 0, 0, 0, 0, FLASH_GRADIENT_EXTENT);
    } else {
        grad = ctx.createLinearGradient(-FLASH_GRADIENT_EXTENT, 0, FLASH_GRADIENT_EXTENT, 0);
    }

    for (const stop of gradDef.s) {
        const offset = clampUnit(stop.o);
        const resolved = resolveColorAndAlpha(stop.c, stop.a, tintColor, tintRgb, cx);
        grad.addColorStop(offset, resolved.rgbaCss);
    }
    return grad;
}

interface SpriteClockEntry {
    id: number;
    frame: number;
}

interface ClipEntry {
    clipDepth: number;
}

/**
 * Starts rendering a dynamic Flash vector Vault Boy animation on the specified canvas.
 * Renders Frame 1 immediately upon opening, holding it for a brief initial delay (default 500ms)
 * to prevent initiating animation loops during rapid UI card switching.
 * Once the initial delay elapses, the animation loops continuously and seamlessly without pause.
 */
export function startVaultBoyAnimation(
    canvas: HTMLCanvasElement,
    animationKey?: string,
    tintColor: string = '#ffffcb',
    startDelayMs: number = DEFAULT_START_DELAY_MS,
    options?: VaultBoyRenderOptions
): () => void {
    stopVaultBoyAnimation();

    const ctx = canvas.getContext('2d');
    if (!ctx) return () => {};

    ctx.clearRect(0, 0, canvas.width, canvas.height);

    if (!animationKey || animationKey.trim().length === 0) {
        return () => {};
    }

    const key = animationKey.trim();
    let isCancelled = false;
    cancelCurrentLoad = () => {
        isCancelled = true;
    };

    const setupAndRun = (data: VaultBoyAnimationData) => {
        if (isCancelled || !isCanvasActive(canvas)) return;
        if (!data || !data.sprites || !data.shapes) return;

        if (data.width && data.height) {
            canvas.width = Math.round(data.width);
            canvas.height = Math.round(data.height);
            canvas.style.aspectRatio = `${data.width} / ${data.height}`;
        }

        const tintRgb = parseHexRgb(tintColor);
        const totalFrames = Math.max(1, data.frameCount || 1);
        const targetFps = data.fps && data.fps > 0 ? data.fps : 30;
        const frameInterval = 1000 / targetFps;

        const rootSprite = data.sprites['0'];
        if (!rootSprite || rootSprite.frames.length === 0) return;

        let currentFrame = 0;
        let lastTime = 0;
        let accumulatedTime = 0;
        const spriteClocks = new Map<string, SpriteClockEntry>();

        function getSpriteFrameIndex(pathKey: string, spriteId: number): number {
            const entry = spriteClocks.get(pathKey);
            if (entry && entry.id === spriteId) {
                return entry.frame;
            }
            return 0;
        }

        function syncChildClocksForFrame(
            spriteId: string,
            frameIdx: number,
            pathPrefix: string,
            advance: boolean
        ): void {
            const sprite = data.sprites[spriteId];
            if (!sprite || sprite.frames.length === 0) return;
            const frame = sprite.frames[frameIdx % sprite.frames.length];
            if (!frame) return;

            const activeKeys = new Set<string>();
            for (const inst of frame.i) {
                const childSprite = data.sprites[String(inst.id)];
                if (!childSprite || childSprite.frames.length === 0) continue;

                const clockKey = `${pathPrefix}${inst.d}`;
                activeKeys.add(clockKey);

                const prev = spriteClocks.get(clockKey);
                let nextFrame = 0;
                if (prev && prev.id === inst.id) {
                    nextFrame = advance
                        ? (prev.frame + 1) % childSprite.frames.length
                        : prev.frame;
                }
                spriteClocks.set(clockKey, { id: inst.id, frame: nextFrame });
                syncChildClocksForFrame(String(inst.id), nextFrame, `${clockKey}/`, advance);
            }

            for (const existingKey of Array.from(spriteClocks.keys())) {
                if (
                    existingKey.startsWith(pathPrefix) &&
                    !existingKey.slice(pathPrefix.length).includes('/') &&
                    !activeKeys.has(existingKey)
                ) {
                    const removedSubPrefix = `${existingKey}/`;
                    spriteClocks.delete(existingKey);
                    for (const subKey of Array.from(spriteClocks.keys())) {
                        if (subKey.startsWith(removedSubPrefix)) {
                            spriteClocks.delete(subKey);
                        }
                    }
                }
            }
        }

        function resolveShape(inst: DisplayInstance): ShapeDef | undefined {
            if (inst.r !== undefined) {
                const morphKey = `m${inst.id}_${inst.r}`;
                if (data.shapes[morphKey]) {
                    return data.shapes[morphKey];
                }
            }
            return data.shapes[String(inst.id)];
        }

        function applyMaskClip(inst: DisplayInstance): boolean {
            if (!ctx) return false;
            const shape = resolveShape(inst);
            if (!shape || shape.ops.length === 0) return false;

            const fillOps = shape.ops.filter((op) => !op.st && op.d);
            if (fillOps.length === 0) return false;

            let maskPath: Path2D | undefined;
            let rule: CanvasFillRule = 'evenodd';
            if (fillOps.length === 1) {
                maskPath = getVaultBoyPath2D(key, fillOps[0].id, fillOps[0].d);
                rule = fillOps[0].wr ?? 'evenodd';
            } else {
                const combinedD = fillOps.map((op) => op.d).join(' ');
                maskPath = getVaultBoyPath2D(key, `mask_${inst.id}`, combinedD);
            }
            if (!maskPath) return false;

            ctx.save();
            if (inst.m) {
                const m = inst.m;
                ctx.transform(m[0], m[1], m[2], m[3], m[4], m[5]);
            }
            ctx.clip(maskPath, rule);
            if (inst.m) {
                // Undo mask's local transform while keeping the clipped region active for siblings
                const [a, b, c, d, tx, ty] = inst.m;
                const det = a * d - b * c;
                if (Math.abs(det) > 1e-8) {
                    const invDet = 1 / det;
                    ctx.transform(
                        d * invDet,
                        -b * invDet,
                        -c * invDet,
                        a * invDet,
                        (c * ty - d * tx) * invDet,
                        (b * tx - a * ty) * invDet
                    );
                }
            }
            return true;
        }

        function drawShapeOp(op: ShapeDrawOp, charId: number, cx: ColorTransformTuple): void {
            if (!ctx) return;
            if (options?.hiddenOpIds?.has(op.id)) return;

            const pathObj = getVaultBoyPath2D(key, op.id, op.d);
            if (!pathObj) return;

            const overrideColor = options?.colorOverride?.(op, charId);

            if (op.st) {
                ctx.save();
                ctx.lineWidth = op.st.w;
                ctx.lineCap = op.st.cap ?? 'round';
                ctx.lineJoin = op.st.join ?? 'round';
                if (op.st.join === 'miter' && op.st.ml) {
                    ctx.miterLimit = op.st.ml;
                }
                if (op.st.g && !overrideColor) {
                    const gm = op.st.g.m;
                    const x0 = gm[0] * -FLASH_GRADIENT_EXTENT + gm[4];
                    const y0 = gm[1] * -FLASH_GRADIENT_EXTENT + gm[5];
                    const x1 = gm[0] * FLASH_GRADIENT_EXTENT + gm[4];
                    const y1 = gm[1] * FLASH_GRADIENT_EXTENT + gm[5];
                    const grad = ctx.createLinearGradient(x0, y0, x1, y1);
                    for (const stop of op.st.g.s) {
                        const resolved = resolveColorAndAlpha(stop.c, stop.a, tintColor, tintRgb, cx);
                        grad.addColorStop(clampUnit(stop.o), resolved.rgbaCss);
                    }
                    ctx.strokeStyle = grad;
                    ctx.stroke(pathObj);
                } else {
                    const baseColor = overrideColor ?? op.st.c ?? '#ffffff';
                    const baseAlpha = op.st.a ?? 1.0;
                    const resolved = resolveColorAndAlpha(baseColor, baseAlpha, tintColor, tintRgb, cx);
                    if (resolved.alpha > 0) {
                        ctx.globalAlpha = resolved.alpha;
                        ctx.strokeStyle = resolved.color;
                        ctx.stroke(pathObj);
                    }
                }
                ctx.restore();
                return;
            }

            if (op.g && !overrideColor) {
                const gm = op.g.m;
                const [bx, by, bw, bh] = computeInverseGradientBounds(gm);
                ctx.save();
                ctx.clip(pathObj, op.wr ?? 'evenodd');
                ctx.transform(gm[0], gm[1], gm[2], gm[3], gm[4], gm[5]);
                ctx.fillStyle = buildCanvasGradient(ctx, op.g, tintColor, tintRgb, cx);
                ctx.fillRect(bx, by, bw, bh);
                ctx.restore();
                return;
            }

            const baseColor = overrideColor ?? op.f;
            if (baseColor) {
                const baseAlpha = op.a ?? 1.0;
                const resolved = resolveColorAndAlpha(baseColor, baseAlpha, tintColor, tintRgb, cx);
                if (resolved.alpha <= 0) return;

                ctx.save();
                ctx.globalAlpha = resolved.alpha;
                ctx.fillStyle = resolved.color;
                ctx.fill(pathObj, op.wr ?? 'evenodd');
                ctx.restore();
            }
        }

        function renderSprite(
            spriteId: string,
            frameIdx: number,
            pathPrefix: string,
            parentCx: ColorTransformTuple
        ): void {
            if (!ctx) return;
            const sprite = data.sprites[spriteId];
            if (!sprite || sprite.frames.length === 0) return;
            const frame = sprite.frames[frameIdx % sprite.frames.length];
            if (!frame) return;

            const clipStack: ClipEntry[] = [];

            for (const inst of frame.i) {
                while (clipStack.length > 0 && inst.d > clipStack[clipStack.length - 1].clipDepth) {
                    clipStack.pop();
                    ctx.restore();
                }

                if (options?.hiddenCharIds?.has(inst.id)) continue;

                if (inst.cd && inst.cd > 0) {
                    if (applyMaskClip(inst)) {
                        clipStack.push({ clipDepth: inst.cd });
                    }
                    continue;
                }

                ctx.save();
                if (inst.bm && inst.bm > 1) {
                    ctx.globalCompositeOperation = mapBlendMode(inst.bm);
                }
                if (inst.m) {
                    const m = inst.m;
                    ctx.transform(m[0], m[1], m[2], m[3], m[4], m[5]);
                }

                const nextCx = composeColorTransform(parentCx, inst.cx);
                const childKey = String(inst.id);
                if (data.sprites[childKey]) {
                    const clockKey = `${pathPrefix}${inst.d}`;
                    const childFrame = getSpriteFrameIndex(clockKey, inst.id);
                    renderSprite(childKey, childFrame, `${clockKey}/`, nextCx);
                } else {
                    const shape = resolveShape(inst);
                    if (shape) {
                        for (const op of shape.ops) {
                            drawShapeOp(op, inst.id, nextCx);
                        }
                    }
                }
                ctx.restore();
            }

            while (clipStack.length > 0) {
                clipStack.pop();
                ctx.restore();
            }
        }

        function renderCurrentFrame(): void {
            if (!ctx) return;
            ctx.clearRect(0, 0, canvas.width, canvas.height);
            ctx.save();
            if (data.origin && (data.origin[0] !== 0 || data.origin[1] !== 0)) {
                ctx.translate(-data.origin[0], -data.origin[1]);
            }
            const rootFrameIdx = currentFrame % rootSprite.frames.length;
            renderSprite('0', rootFrameIdx, '', IDENTITY_CX);
            ctx.restore();
        }

        function stepFrames(advanceCount: number): void {
            const steps = Math.min(advanceCount, totalFrames);
            for (let s = 0; s < steps; s++) {
                currentFrame = (currentFrame + 1) % totalFrames;
                if (currentFrame === 0) {
                    spriteClocks.clear();
                    syncChildClocksForFrame('0', 0, '', false);
                } else {
                    const rootFrameIdx = currentFrame % rootSprite.frames.length;
                    syncChildClocksForFrame('0', rootFrameIdx, '', true);
                }
            }
        }

        function loop(timestamp: number): void {
            if (isCancelled || !isCanvasActive(canvas)) {
                stopVaultBoyAnimation();
                return;
            }

            if (viewportState.isDragging) {
                lastTime = timestamp;
                activeRafId = requestAnimationFrame(loop);
                return;
            }

            if (!lastTime) lastTime = timestamp;
            const delta = timestamp - lastTime;
            lastTime = timestamp;
            accumulatedTime += delta;

            if (totalFrames > 1 && accumulatedTime >= frameInterval) {
                const advance = Math.floor(accumulatedTime / frameInterval);
                accumulatedTime %= frameInterval;
                stepFrames(advance);
                renderCurrentFrame();
            }

            activeRafId = requestAnimationFrame(loop);
        }

        syncChildClocksForFrame('0', 0, '', false);
        renderCurrentFrame();

        if (totalFrames > 1) {
            if (startDelayMs > 0) {
                startDelayTimer = window.setTimeout(() => {
                    startDelayTimer = null;
                    if (isCancelled || !isCanvasActive(canvas)) {
                        stopVaultBoyAnimation();
                        return;
                    }
                    accumulatedTime = 0;
                    lastTime = 0;
                    activeRafId = requestAnimationFrame(loop);
                }, startDelayMs);
            } else {
                activeRafId = requestAnimationFrame(loop);
            }
        }
    };

    if (hasVaultBoyAnimation(key)) {
        setupAndRun(getVaultBoyAnimation(key)!);
    } else {
        loadVaultBoyAnimation(key)
            .then((loadedData) => {
                if (isCancelled || !isCanvasActive(canvas)) return;
                setupAndRun(loadedData);
            })
            .catch((err) => {
                console.warn(`[VaultBoyAnimation] Failed to load '${key}':`, err);
            });
    }

    return () => stopVaultBoyAnimation();
}

/**
 * Stops any active animation loop, cancels pending load promises, and clears pending timers.
 */
export function stopVaultBoyAnimation(): void {
    if (startDelayTimer !== null) {
        window.clearTimeout(startDelayTimer);
        startDelayTimer = null;
    }
    if (cancelCurrentLoad) {
        cancelCurrentLoad();
        cancelCurrentLoad = null;
    }
    if (activeRafId !== null) {
        cancelAnimationFrame(activeRafId);
        activeRafId = null;
    }
}
