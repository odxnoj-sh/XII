#ifndef XII_SCREEN_H
#define XII_SCREEN_H

#define SCREEN_EXTENDED 0x80
#define SCREEN_UP 0x100
#define SCREEN_MOUSE 0x200

#define SOUND_RATE 48000

void screen_open(const char *name, int width, int height);
void screen_size(int *width, int *height);
void screen_mode(int width, int height);
void screen_palette(unsigned char rgb[256][3]);
void screen_draw(const unsigned char *pixels);
int screen_key(void);
void screen_mouse(void);
void screen_pointer(int *x, int *y);

int sound_open(void);
long long sound_clock(void);
int sound_room(void);
void sound_write(short (*samples)[2], int count);

#endif
