#ifndef _SWAYBG_FIT_EXTEND_H
#define _SWAYBG_FIT_EXTEND_H
#include <cairo.h>
#include <stdbool.h>

enum fit_extend_option {
	FIT_EXTEND_DESATURATE,
	FIT_EXTEND_DIM,
	FIT_EXTEND_FEATHER,
	FIT_EXTEND_SHADOW,
	FIT_EXTEND_SHADOW_SIZE,
	FIT_EXTEND_THUMB,
	FIT_EXTEND_THUMB_BLUR,
	FIT_EXTEND_VIGNETTE,
	FIT_EXTEND_OPTION_COUNT,
};

// Option values, indexed by enum fit_extend_option. Negative means unset.
struct fit_extend_options {
	double values[FIT_EXTEND_OPTION_COUNT];
};

void fit_extend_options_init(struct fit_extend_options *options);
// Set one option from a string. Logs an error and returns false if invalid.
bool fit_extend_options_parse(struct fit_extend_options *options,
		enum fit_extend_option option, const char *value);
// Overwrite the options in `dest` which are set in `src`
void fit_extend_options_merge(struct fit_extend_options *dest,
		const struct fit_extend_options *src);

// Scale the image to fit the buffer, and fill the space next to it with a
// blurred version of the image which covers the entire buffer. `cairo` must
// draw to an RGB24 image surface of the given size.
void render_fit_extend(cairo_t *cairo, cairo_surface_t *image,
		const struct fit_extend_options *options,
		int buffer_width, int buffer_height);

#endif
