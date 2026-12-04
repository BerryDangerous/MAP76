/**
 * vaultBoy.ts
 *
 * Defines the v2 non-flattened scene-graph contract for extracted Flash SWF animations,
 * including shapes (solid fills, gradients, strokes), sprites, timelines, masks, and color transforms.
 */

export type MatrixTuple = [number, number, number, number, number, number];
export type ColorTransformTuple = [number, number, number, number, number, number, number, number];

export interface GradientStop {
    o: number;
    c: string;
    a: number;
}

export interface GradientStyle {
    k: 'linear' | 'radial';
    m: MatrixTuple;
    s: GradientStop[];
    f?: number;
    sp?: 'pad' | 'reflect' | 'repeat';
}

export interface StrokeStyle {
    w: number;
    c?: string;
    a?: number;
    g?: GradientStyle;
    cap?: 'round' | 'butt' | 'square';
    join?: 'round' | 'bevel' | 'miter';
    ml?: number;
    ns?: boolean;
}

export interface ShapeDrawOp {
    id: string;
    d: string;
    f?: string;
    a?: number;
    g?: GradientStyle;
    st?: StrokeStyle;
    wr?: 'nonzero' | 'evenodd';
}

export interface ShapeDef {
    ops: ShapeDrawOp[];
}

export interface DisplayInstance {
    d: number;
    id: number;
    m?: MatrixTuple;
    cx?: ColorTransformTuple;
    cd?: number;
    r?: number;
    n?: string;
    bm?: number;
}

export interface TimelineFrame {
    i: DisplayInstance[];
}

export interface SpriteDef {
    frames: TimelineFrame[];
}

export interface VaultBoyAnimationData {
    _meta?: {
        version?: number;
        sourceSwf?: string;
        sourceSize?: number;
    };
    version: number;
    width: number;
    height: number;
    origin?: [number, number];
    fps: number;
    frameCount: number;
    shapes: Record<string, ShapeDef>;
    sprites: Record<string, SpriteDef>;
}

export interface VaultBoyRenderOptions {
    hiddenCharIds?: ReadonlySet<number>;
    hiddenOpIds?: ReadonlySet<string>;
    colorOverride?: (op: ShapeDrawOp, charId: number) => string | undefined;
}
