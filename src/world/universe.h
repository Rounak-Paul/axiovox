#pragma once
#include "scene.h"
/** Most bodies one generated system can hold: planets plus their moons. */
#define AX_UNIVERSE_MAX_BODIES 16u
/** Bytes needed for a generated body name, including the terminator. */
#define AX_UNIVERSE_NAME_CAPACITY 24u
/** Deterministically generates a star system: planets of mixed archetypes with moons on a shared plane.
 * The same seed and index always give identical descriptions, so saves need only the seed and player edits.
 * @param seed Universe seed. @param index Which of the 2^64 systems to generate.
 * @param bodies Receives the descriptions, planets first in orbit order, each followed by its moons.
 * @return Number of bodies written (at least 3), or zero when bodies is NULL.
 */
size_t ax_universe_system(uint64_t seed,uint64_t index,AxPlanetDesc bodies[AX_UNIVERSE_MAX_BODIES]);
/** Fills the stable pronounceable name for a generated body identity. */
void ax_universe_name(AxPlanetId id,char name[AX_UNIVERSE_NAME_CAPACITY]);
/** Adds every body of a generated system to an empty scene; leaves the scene untouched on failure. */
bool ax_universe_populate(AxScene *scene,uint64_t seed,uint64_t index);
