#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Sets the rumble of a player's controller (0 = player 1, which also drives the handheld Joy-Con); 0,0 stops it. */
void nx_rumble(int player, unsigned char large, unsigned char small);
/* A short pulse on player 1's controller, to show that rumble works. */
void nx_rumble_test(void);
#ifdef __cplusplus
}
#endif
