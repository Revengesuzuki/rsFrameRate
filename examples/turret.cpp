// SPDX-License-Identifier: GPL-3.0-or-later
//
// A tiny game loop without a window: a turret turns, shoots and heats up while
// the player regenerates health. "turret 60" is correct at every frame rate,
// "turret 60 --buggy" has two of the usual mistakes.
#include <cstdio>
#include <cstdlib>
#include <cstring>

struct Game {
    double heading = 0;
    double health = 40;
    double heat = 0;
    double cooldown = 0;
    int shots = 0;
    bool buggy = false;

    void update(double dt) {
        heading += buggy ? 0.02 : 1.2 * dt;           // a fixed step per frame
        if (health < 100) health += buggy ? 0.25 : 15 * dt;
        if (health > 100) health = 100;

        cooldown -= dt;
        if (cooldown <= 1e-9) {
            cooldown += 0.25;  // keep the remainder, or the fire rate drifts
            ++shots;
            heat += 10;
        }
        heat -= 20 * dt;
        if (heat < 0) heat = 0;
    }
};

int main(int argc, char** argv) {
    const int fps = argc > 1 ? std::atoi(argv[1]) : 0;
    if (fps <= 0) return 2;
    Game game;
    game.buggy = argc > 2 && std::strcmp(argv[2], "--buggy") == 0;
    for (int frame = 1; frame <= 3 * fps; ++frame) {
        game.update(1.0 / fps);
        std::printf("rsfr t=%.9f frame=%d heading=%.9f health=%.9f heat=%.9f shots=%d\n",
                    double(frame) / fps, frame, game.heading, game.health, game.heat, game.shots);
    }
}
