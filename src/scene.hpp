#pragma once
#include "render.hpp"
#include "world.hpp"

namespace smutard { struct Gameplay; }
View spawnView(const smutard::World &);
Scene makeScene(const smutard::World &);
void movePlayer(const smutard::World &, View &, float forward, float right, float seconds = .055f,
                const smutard::Gameplay *game = nullptr);
int updatePlayerFloor(smutard::World &, View &, float seconds, const smutard::Gameplay *, bool stepped = false);
void updateFloor(smutard::World &, View &, float seconds, const smutard::Gameplay *game = nullptr,
                 bool stepped = false);
float supportingFloor(const smutard::World &, const View &);
int standingEye(const smutard::World &, const View &);
bool floorActionActive(const smutard::World &, const View &);
void beginSprites(Scene &);
void addActors(Scene &scene, const View &camera, int outputHeight, const smutard::World &world,
               const smutard::Gameplay &game);
void addBillboard(Scene &, const View &, int height, int frame, float x, float y, float bottom, float scale, bool blend = false);
void updateHand(Scene &, const smutard::ObjectSet &, int height, int frame, int shift, bool offsets);
void addDoors(Scene &, const smutard::World &);
