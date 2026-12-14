#include "render.h"

#include <math.h>
#include "raymath.h"

/* Zoom thresholds for level of detail */
#define LOD_VISION_ZOOM   0.5f   /* FOV cones only at or above this zoom */
#define LOD_DETAIL_PX     6.0f   /* full circle + outline + heading above this radius in px */
#define LOD_DOT_PX        1.5f   /* below this radius in px draw a 2px square */

static Color EnergyColor(float t) {
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return (Color){ (unsigned char)(255 * (1.0f - t) * 0.9f),
                    (unsigned char)(180 * t),
                    (unsigned char)(220 * t), 220 };
}

static void DrawVisionCone(const Simulation *s, int i) {
    float faceDeg  = s->facing[i] * RAD2DEG;
    float halfAng  = acosf(s->cosHalf[i]);
    float halfDeg  = halfAng * RAD2DEG;
    int   segments = (int)(halfAng * 10.0f) + 4;
    Vector2 p = { s->px[i], s->py[i] };
    DrawCircleSector(p, s->vision[i], faceDeg - halfDeg, faceDeg + halfDeg,
                     segments, (Color){ 100, 210, 255, 8 });
    DrawCircleSectorLines(p, s->vision[i], faceDeg - halfDeg, faceDeg + halfDeg,
                          segments, (Color){ 100, 210, 255, 30 });
}

void RenderWorld(const Simulation *s, Camera2D cam, int vpW, int vpH,
                 int selected, bool showVision) {
    const float zoom = cam.zoom;

    /* Visible world rectangle (with margin for radii/cones) */
    Vector2 tl = GetScreenToWorld2D((Vector2){ 0, 0 }, cam);
    Vector2 br = GetScreenToWorld2D((Vector2){ (float)vpW, (float)vpH }, cam);
    float margin = 20.0f;
    float minX = tl.x - margin, minY = tl.y - margin;
    float maxX = br.x + margin, maxY = br.y + margin;

    /* Background, grid, border */
    DrawRectangle(0, 0, WORLD_WIDTH, WORLD_HEIGHT, (Color){ 18, 38, 18, 255 });
    if (zoom >= 0.08f) {
        const Color gridColor = { 30, 55, 30, 255 };
        for (int x = 0; x < WORLD_WIDTH; x += 200)  DrawLine(x, 0, x, WORLD_HEIGHT, gridColor);
        for (int y = 0; y < WORLD_HEIGHT; y += 200) DrawLine(0, y, WORLD_WIDTH, y, gridColor);
    }
    DrawRectangleLines(0, 0, WORLD_WIDTH, WORLD_HEIGHT, (Color){ 80, 160, 80, 255 });

    /* Food: one quad each, at least ~1.5 screen px */
    const World *w = &s->world;
    float fsz  = fmaxf(FOOD_SIZE, 1.5f / zoom);
    float half = fsz * 0.5f;
    const Color foodColor = { 80, 200, 80, 220 };
    for (int i = 0; i < w->count; i++) {
        float x = w->x[i], y = w->y[i];
        if (x < minX || x > maxX || y < minY || y > maxY) continue;
        DrawRectangleV((Vector2){ x - half, y - half }, (Vector2){ fsz, fsz }, foodColor);
    }

    /* Creatures with LOD */
    bool cones = showVision && zoom >= LOD_VISION_ZOOM;
    for (int i = 0; i < s->count; i++) {
        float x = s->px[i], y = s->py[i];
        if (x < minX || x > maxX || y < minY || y > maxY) continue;

        Color col = EnergyColor(s->energy[i] / s->maxEnergy[i]);
        float r   = s->size[i];
        float rpx = r * zoom;
        Vector2 p = { x, y };

        if (cones) DrawVisionCone(s, i);

        if (rpx < LOD_DOT_PX) {
            float h = 1.0f / zoom;
            DrawRectangleV((Vector2){ x - h, y - h }, (Vector2){ 2 * h, 2 * h }, col);
        } else if (rpx < LOD_DETAIL_PX) {
            DrawCircleSector(p, r, 0.0f, 360.0f, 8, col);
        } else {
            DrawCircleV(p, r, col);
            DrawCircleLinesV(p, r, (Color){ 255, 255, 255, 60 });
            Vector2 end = { x + s->dirX[i] * r * 1.8f, y + s->dirY[i] * r * 1.8f };
            DrawLineV(p, end, (Color){ 255, 255, 255, 120 });
        }
    }

    /* Selected creature: always show cone + highlight ring */
    if (selected >= 0 && selected < s->count) {
        if (!cones) DrawVisionCone(s, selected);
        float ringR = fmaxf(s->size[selected] + 4.0f, 6.0f / zoom);
        DrawCircleLinesV((Vector2){ s->px[selected], s->py[selected] }, ringR,
                         (Color){ 255, 220, 80, 255 });
    }
}
