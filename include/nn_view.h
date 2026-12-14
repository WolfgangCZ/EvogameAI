#pragma once

#include "simulation.h"

/* Draw the neural network inspector overlay for creature `index`.
   Live node values come from s->inspectVals (set s->inspectSlot to the
   creature's genome slot before stepping). Call in screen space. */
void NNViewDraw(const Simulation *s, int index);
