#include <stdlib.h>
#include <string.h>
#define SIMPLEWEBP_DISABLE_STDIO
#define SIMPLEWEBP_IMPLEMENTATION
#include "simplewebp.h"
#define NANOSVG_IMPLEMENTATION
#define NANOSVG_ALL_COLOR_KEYWORDS
#include "nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvgrast.h"

unsigned char *webp_decode(unsigned char *data, int n, int *w, int *h)
{
	simplewebp *image;
	unsigned char *px = 0;
	size_t wide, high;
	if (simplewebp_load_from_memory(data, n, 0, &image))
		return 0;
	simplewebp_get_dimensions(image, &wide, &high);
	if (wide && high && wide <= 16383 && high <= 16383 && (px = malloc(wide * high * 4)) && simplewebp_decode(image, px, 0)) {
		free(px);
		px = 0;
	}
	simplewebp_unload(image);
	*w = wide;
	*h = high;
	return px;
}

unsigned char *svg_decode(unsigned char *data, int n, int *w, int *h)
{
	char *text = malloc(n + 1);
	unsigned char *px = 0;
	NSVGimage *image;
	NSVGrasterizer *raster;
	float scale = 1;
	if (!text)
		return 0;
	memcpy(text, data, n);
	text[n] = 0;
	image = nsvgParse(text, "px", 96);
	free(text);
	if (!image)
		return 0;
	if (image->width >= 1 && image->height >= 1 && image->width <= 16383 && image->height <= 16383) {
		if (*w && *h)
			scale = *w / image->width < *h / image->height ? *w / image->width : *h / image->height;
		*w = image->width * scale + .5f;
		*h = image->height * scale + .5f;
		if (*w < 1)
			*w = 1;
		if (*h < 1)
			*h = 1;
		raster = nsvgCreateRasterizer();
		if (raster && (px = calloc(*w * *h, 4)))
			nsvgRasterize(raster, image, 0, 0, scale, px, *w, *h, *w * 4);
		if (raster)
			nsvgDeleteRasterizer(raster);
	}
	nsvgDelete(image);
	return px;
}
