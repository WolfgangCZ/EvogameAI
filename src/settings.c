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
    s->viewMode      = VIEW_COMPOSITE;
    s->uiTab         = 1;
}
