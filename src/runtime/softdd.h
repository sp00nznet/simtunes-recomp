/* softdd: a software DirectDraw (softdd.c has the why). */
#ifndef SOFTDD_H
#define SOFTDD_H
#include <stdint.h>

extern int         softdd_headless;      /* show nothing: --shot only */
extern int         softdd_presenter;     /* the window is pcrecomp's presenter's */
extern volatile long softdd_frames;

/* DirectDrawCreate's body: one IDirectDraw per process. */
long softdd_create(void** out);

/* --shot: the game's screen surface now, to path (.bmp). */
void softdd_shot(const char* path);

/* A movie frame (8-bit, its RGBQUAD palette) onto the screen. */
#include <windows.h>
void softdd_movie(const uint8_t* px, int pitch, const RGBQUAD* pal, int x, int y, int w, int h);

/* What was drawn since the last call, shown in the window. On its thread. 1 if shown. */
int softdd_flush(void);

#endif
