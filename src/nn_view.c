#include "nn_view.h"
#include "genome.h"
#include "config.h"

#include <math.h>
#include "raylib.h"
#include "raymath.h"

/* ── Layout constants ────────────────────────────────────────── */
#define PANEL_X      10
#define PANEL_Y      10
#define PANEL_W     370
#define NODE_R       11
#define NODES_H     300   /* height of the node-drawing area */
#define HEADER_PAD    6
#define ROW_H        15
#define SEP_PAD       4
#define COL_LABEL_H  14
#define FOOTER_H     16

/* Column x positions (panel-relative) */
#define COL_IN      70
#define COL_HID    185
#define COL_OUT    300

/* ── Helpers ─────────────────────────────────────────────────── */

static Vector2 NodePos(int col, int idx, int total, int nodeAreaTop) {
    float spacing = (float)NODES_H / (float)(total > 0 ? total : 1);
    float y = (float)nodeAreaTop + ((float)idx + 0.5f) * spacing;
    return (Vector2){ (float)(PANEL_X + col), y };
}

static Color NodeColor(float val) {
    float t = tanhf(fabsf(val));
    return (Color){ (unsigned char)(30 + t * 180), (unsigned char)(40 + t * 210),
                    (unsigned char)(60 + t * 195), 235 };
}

static void DrawEdge(Vector2 a, Vector2 b, float weight) {
    float absW = fabsf(weight);
    if (absW < 0.05f) return;
    unsigned char alpha = (unsigned char)Clamp(absW / 2.0f * 180.0f + 25.0f, 25.0f, 200.0f);
    float thick = Clamp(absW * 1.4f, 0.5f, 3.5f);
    Color col = weight > 0.0f ? (Color){ 70, 130, 255, alpha } : (Color){ 255, 70, 70, alpha };
    DrawLineEx(a, b, thick, col);
}

static void DrawNode(Vector2 p, float val) {
    DrawCircleV(p, NODE_R, NodeColor(val));
    DrawCircleLinesV(p, NODE_R, (Color){ 160, 160, 200, 180 });
    DrawText(TextFormat("%.2f", val), (int)(p.x - 10), (int)(p.y + NODE_R + 1), 8,
             (Color){ 150, 200, 150, 200 });
}

/* ── Public API ──────────────────────────────────────────────── */

void NNViewDraw(const Simulation *s, int i) {
    static const char *inputLabels[NN_INPUTS] = {
        "FoodDst", "FoodSin", "FoodCos", "CrtDst", "CrtSin", "Energy", "Bias"
    };
    static const char *outputLabels[NN_OUTPUTS] = { "Thrust", "Turn", "Repro" };

    if (i < 0 || i >= s->count) return;
    int slot = s->gslot[i];
    const Genome *g = &s->genome[slot];
    int  hidCount  = g->hiddenCount;
    bool live      = (s->inspectSlot == slot);
    float zero[NN_NODE_COUNT] = { 0 };
    const float *vals = live ? s->inspectVals : zero;

    /* Energy cost breakdown */
    float sizeW      = (g->size / CREATURE_SIZE) * (g->size / CREATURE_SIZE);
    float costBase   = g->metabolism * sizeW;
    float costVision = g->vision * g->vision * g->visionAngle * VISION_COST_SCALE;
    float costMove   = MOVE_COST_SCALE * g->speed * sizeW;

    /* ── Layout geometry ─────────────────────────────────────── */
    int py = PANEL_Y + HEADER_PAD + ROW_H + 2 + 5 * ROW_H + SEP_PAD;
    int sepY = py;
    py += 1 + SEP_PAD;
    int colLabelY = py;
    py += COL_LABEL_H;
    int nodeAreaTop = py;
    int panelH = nodeAreaTop - PANEL_Y + NODES_H + FOOTER_H;

    DrawRectangle(PANEL_X, PANEL_Y, PANEL_W, panelH, (Color){ 12, 12, 22, 230 });
    DrawRectangleLines(PANEL_X, PANEL_Y, PANEL_W, panelH, (Color){ 80, 80, 110, 255 });

    /* ── Header rows ─────────────────────────────────────────── */
    Color c1 = { 180, 220, 180, 255 }, c2 = { 150, 190, 220, 230 };
    Color c3 = { 190, 170, 220, 220 }, c4 = { 130, 160, 180, 200 };
    int tx = PANEL_X + 8;
    py = PANEL_Y + HEADER_PAD;

    DrawText(TextFormat("Creature #%d", s->slotId[slot]), tx, py, 11, c1); py += ROW_H + 2;
    DrawText(TextFormat("Age: %.0fs   Energy: %.0f / %.0f", s->age[i], s->energy[i], s->maxEnergy[i]),
             tx, py, 10, c1); py += ROW_H;
    DrawText(TextFormat("Size: %.1fpx   Speed: %.0fpx/s   Lifespan: %.0fs", g->size, g->speed, g->lifespan),
             tx, py, 10, c2); py += ROW_H;
    DrawText(TextFormat("Vision: %.0fpx   FOV: %.0fdeg   Metabolism: %.2f/s",
                        g->vision, g->visionAngle * 2.0f * RAD2DEG, g->metabolism),
             tx, py, 10, c2); py += ROW_H;
    DrawText(TextFormat("Mut.rate: %.3f   Repro.CD: %.1fs   Conns: %d   Hidden: %d",
                        g->mutationRate, s->cooldown[i], g->connCount, hidCount),
             tx, py, 10, c3); py += ROW_H;
    DrawText(TextFormat("Cost/s:  base=%.2f  vis=%.3f  move+%.2f  max=%.2f",
                        costBase, costVision, costMove, costBase + costVision + costMove),
             tx, py, 10, c4);

    DrawLine(PANEL_X + 4, sepY, PANEL_X + PANEL_W - 4, sepY, (Color){ 60, 60, 90, 180 });
    DrawText("INPUTS", PANEL_X + COL_IN - 25, colLabelY, 10, GRAY);
    if (hidCount > 0) DrawText("HIDDEN", PANEL_X + COL_HID - 20, colLabelY, 10, GRAY);
    DrawText("OUTPUTS", PANEL_X + COL_OUT - 25, colLabelY, 10, GRAY);

    /* ── Node positions (hidden drawn in slot order) ─────────── */
    Vector2 pos[NN_NODE_COUNT] = { 0 };
    for (int k = 0; k < NN_INPUTS; k++)  pos[k] = NodePos(COL_IN, k, NN_INPUTS, nodeAreaTop);
    for (int h = 0; h < hidCount; h++)   pos[NN_NODE_HIDDEN_BASE + h] = NodePos(COL_HID, h, hidCount, nodeAreaTop);
    for (int o = 0; o < NN_OUTPUTS; o++) pos[NN_NODE_OUT_BASE + o] = NodePos(COL_OUT, o, NN_OUTPUTS, nodeAreaTop);

    /* ── Edges ───────────────────────────────────────────────── */
    for (int c = 0; c < g->connCount; c++) {
        int from = g->conns[c].from, to = g->conns[c].to;
        bool fromValid = from < NN_INPUTS ||
                         (from >= NN_NODE_HIDDEN_BASE && from < NN_NODE_HIDDEN_BASE + hidCount);
        bool toValid = (to >= NN_NODE_HIDDEN_BASE && to < NN_NODE_HIDDEN_BASE + hidCount) ||
                       (to >= NN_NODE_OUT_BASE && to < NN_NODE_OUT_BASE + NN_OUTPUTS);
        if (fromValid && toValid) DrawEdge(pos[from], pos[to], g->conns[c].weight);
    }

    /* ── Nodes ───────────────────────────────────────────────── */
    for (int k = 0; k < NN_INPUTS; k++) {
        DrawNode(pos[k], vals[k]);
        DrawText(inputLabels[k], (int)(pos[k].x - NODE_R - 52), (int)(pos[k].y - 5), 9,
                 (Color){ 200, 200, 220, 220 });
    }
    for (int h = 0; h < hidCount; h++) {
        Vector2 p = pos[NN_NODE_HIDDEN_BASE + h];
        DrawNode(p, vals[NN_NODE_HIDDEN_BASE + h]);
        DrawText(ActivationFuncName((ActivationFunc)g->hiddenAct[h]), (int)(p.x - 14), (int)(p.y - 5), 8,
                 (Color){ 220, 220, 180, 230 });
    }
    for (int o = 0; o < NN_OUTPUTS; o++) {
        Vector2 p = pos[NN_NODE_OUT_BASE + o];
        DrawNode(p, vals[NN_NODE_OUT_BASE + o]);
        DrawText(outputLabels[o], (int)(p.x + NODE_R + 4), (int)(p.y - 5), 9,
                 (Color){ 200, 200, 220, 220 });
    }

    DrawText(live ? "[ESC] close" : "[ESC] close  (values update when running)",
             PANEL_X + 8, PANEL_Y + panelH - 14, 9, (Color){ 100, 100, 120, 180 });
}
