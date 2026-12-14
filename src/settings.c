#include "settings.h"

#include <assert.h>
#include <stddef.h>

void SimSettingsDefault(SimSettings *s) {
    assert(s != NULL);
    s->paused        = false;
    s->stepsPerFrame = 1;
    s->turbo         = false;
    s->renderWorld   = true;
    s->showCurrents  = false;
    s->showGlyphs    = true;
    s->showVesicles  = true;
    s->nightShade    = 0.75f;
    s->seedVesicle   = true;
    s->viewMode      = VIEW_COMPOSITE;
    s->uiTab         = TAB_CHAINS;
    s->tool          = TOOL_INSPECT;
    for (int i = 0; i < UI_MAX_SECTIONS; i++) s->collapsed[i] = false;
    for (int i = 0; i < TAB_COUNT; i++) s->scroll[i] = 0.0f;
}
