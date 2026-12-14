#include "settings.h"
#include "config.h"

#include <assert.h>
#include <stddef.h>

void SimSettingsDefault(SimSettings *s) {
    assert(s != NULL);
    s->paused        = false;
    s->stepsPerFrame = 1;
    s->turbo         = false;
    s->foodTarget    = FOOD_TARGET;
    s->foodSpawnRate = FOOD_SPAWN_RATE;
    s->mutRateMult   = 1.0f;
    s->minPopulation = 50;
    s->renderWorld   = true;
    s->showVision    = true;
}
