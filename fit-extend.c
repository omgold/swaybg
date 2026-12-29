#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include "fit-extend.h"
#include "log.h"

static const struct {
	const char *name;
	double min, max, fallback;
	bool integer;
} option_info[FIT_EXTEND_OPTION_COUNT] = {
	[FIT_EXTEND_DESATURATE] = { "desaturate", 0, 1, 0, false },
	[FIT_EXTEND_DIM] = { "dim", 0, 1, 0, false },
	[FIT_EXTEND_FEATHER] = { "feather", 0, 65535, 0, true },
	[FIT_EXTEND_SHADOW] = { "shadow", 0, 1, 0.4, false },
	[FIT_EXTEND_SHADOW_SIZE] = { "shadow-size", 0.01, 1000, 1.5, false },
	[FIT_EXTEND_THUMB] = { "thumb", 1, 65535, 64, true },
	[FIT_EXTEND_THUMB_BLUR] = { "thumb-blur", 0, 1000, 2, false },
	[FIT_EXTEND_VIGNETTE] = { "vignette", 0, 1, 0, false },
};

void fit_extend_options_init(struct fit_extend_options *options) {
	for (int i = 0; i < FIT_EXTEND_OPTION_COUNT; ++i) {
		options->values[i] = -1;
	}
}

bool fit_extend_options_parse(struct fit_extend_options *options,
		enum fit_extend_option option, const char *value) {
	char *end;
	double number = strtod(value, &end);
	// The comparison is also false for NaN
	bool in_range = number >= option_info[option].min &&
		number <= option_info[option].max;
	if (end == value || *end != '\0' || !in_range ||
			(option_info[option].integer && number != floor(number))) {
		swaybg_log(LOG_ERROR, "Invalid value for --%s: '%s'. "
			"Expected %s from %g to %g.", option_info[option].name, value,
			option_info[option].integer ? "an integer" : "a number",
			option_info[option].min, option_info[option].max);
		return false;
	}
	options->values[option] = number;
	return true;
}

void fit_extend_options_merge(struct fit_extend_options *dest,
		const struct fit_extend_options *src) {
	for (int i = 0; i < FIT_EXTEND_OPTION_COUNT; ++i) {
		if (src->values[i] >= 0) {
			dest->values[i] = src->values[i];
		}
	}
}

static double get_option(const struct fit_extend_options *options,
		enum fit_extend_option option) {
	double value = options->values[option];
	return value >= 0 ? value : option_info[option].fallback;
}

static int clamp_index(int i, int size) {
	return i < 0 ? 0 : i >= size ? size - 1 : i;
}

static int round_size(double size) {
	return size < 1 ? 1 : (int)lround(size);
}

// RGB image with components from 0 to 255
struct thumbnail {
	int width, height;
	float (*pixels)[3];
};

// Reduce an area of an RGB24 image by averaging the pixels
static void downscale(struct thumbnail *thumb, const unsigned char *data,
		int stride, int x0, int y0, int width, int height) {
	double scale_x = (double)width / thumb->width;
	double scale_y = (double)height / thumb->height;
	for (int ty = 0; ty < thumb->height; ++ty) {
		double top = ty * scale_y, bottom = (ty + 1) * scale_y;
		for (int tx = 0; tx < thumb->width; ++tx) {
			double left = tx * scale_x, right = (tx + 1) * scale_x;
			double sum[3] = {0}, total = 0;
			for (int y = (int)top; y < height && y < bottom; ++y) {
				const uint32_t *row =
					(const uint32_t *)(data + (size_t)stride * (y0 + y)) + x0;
				double cover_y = fmin(bottom, y + 1) - fmax(top, y);
				for (int x = (int)left; x < width && x < right; ++x) {
					double weight = cover_y * (fmin(right, x + 1) - fmax(left, x));
					sum[0] += weight * ((row[x] >> 16) & 0xFF);
					sum[1] += weight * ((row[x] >> 8) & 0xFF);
					sum[2] += weight * (row[x] & 0xFF);
					total += weight;
				}
			}
			for (int c = 0; c < 3; ++c) {
				thumb->pixels[ty * thumb->width + tx][c] = sum[c] / total;
			}
		}
	}
}

// Convolve all lines of `src` along one axis, repeating the border pixels.
// `step` is the distance between neighbors along the axis, and `line_step`
// the distance between lines.
static void blur_axis(float (*dest)[3], float (*src)[3],
		int length, int step, int lines, int line_step,
		const float *kernel, int radius) {
	for (int line = 0; line < lines; ++line) {
		for (int i = 0; i < length; ++i) {
			float sum[3] = {0};
			for (int k = -radius; k <= radius; ++k) {
				const float *pixel =
					src[line * line_step + clamp_index(i + k, length) * step];
				for (int c = 0; c < 3; ++c) {
					sum[c] += kernel[abs(k)] * pixel[c];
				}
			}
			for (int c = 0; c < 3; ++c) {
				dest[line * line_step + i * step][c] = sum[c];
			}
		}
	}
}

static bool gaussian_blur(struct thumbnail *thumb, double sigma) {
	int radius = (int)ceil(4 * sigma);
	if (radius == 0) {
		return true;
	}

	int width = thumb->width, height = thumb->height;
	float *kernel = calloc(radius + 1, sizeof(*kernel));
	float (*temp)[3] = calloc((size_t)width * height, sizeof(*temp));
	if (!kernel || !temp) {
		free(kernel);
		free(temp);
		return false;
	}

	double total = 0;
	for (int i = 0; i <= radius; ++i) {
		double weight = exp(-0.5 * (i / sigma) * (i / sigma));
		kernel[i] = weight;
		total += i == 0 ? weight : 2 * weight;
	}
	for (int i = 0; i <= radius; ++i) {
		kernel[i] /= total;
	}

	blur_axis(temp, thumb->pixels, width, 1, height, width, kernel, radius);
	blur_axis(thumb->pixels, temp, height, width, width, 1, kernel, radius);
	free(kernel);
	free(temp);
	return true;
}

// The source pixels and their weights for one pixel of an upscaled line.
//
// This is a cubic B-spline. Bilinear and the common bicubic filters are not
// smooth enough here: with large scale factors, the pixel grid of the source
// becomes visible.
struct spline {
	int index[4];
	float weight[4];
};

static struct spline get_spline(int position, int size, int source_size) {
	double x = (position + 0.5) * source_size / size - 0.5;
	int base = (int)floor(x);
	double t = x - base;
	struct spline spline = {
		.weight = {
			(1 - t) * (1 - t) * (1 - t) / 6,
			(3 * t * t * t - 6 * t * t + 4) / 6,
			(-3 * t * t * t + 3 * t * t + 3 * t + 1) / 6,
			t * t * t / 6,
		},
	};
	for (int i = 0; i < 4; ++i) {
		spline.index[i] = clamp_index(base + i - 1, source_size);
	}
	return spline;
}

// How to combine image and fill, depending on the position along the axis on
// which the image was extended
struct blend {
	float alpha; // opacity of the image
	float gain;  // brightness of the fill
};

// `offset` and `size` describe the extent of the image along that axis, and
// `seam_length` its size along the other one.
static void init_blend(struct blend *blend, int buffer_size, int offset,
		int size, int seam_length, const struct fit_extend_options *options) {
	double dim = get_option(options, FIT_EXTEND_DIM);
	double vignette = get_option(options, FIT_EXTEND_VIGNETTE);
	double shadow = get_option(options, FIT_EXTEND_SHADOW);
	double shadow_sigma =
		get_option(options, FIT_EXTEND_SHADOW_SIZE) / 100 * seam_length;
	double feather = fmin(get_option(options, FIT_EXTEND_FEATHER), size / 2.0);

	int end = offset + size;
	// If the difference is odd, this is the larger one
	int margin = buffer_size - end;
	for (int i = 0; i < buffer_size; ++i) {
		// Distance to the image, negative inside of it. A side without
		// margin does not count as an edge.
		double distance = -INFINITY;
		if (offset > 0) {
			distance = offset - (i + 0.5);
		}
		if (margin > 0) {
			distance = fmax(distance, i + 0.5 - end);
		}

		double outside = fmax(0, distance);
		double falloff = outside / shadow_sigma;
		blend[i].gain = (1 - dim) * (1 - vignette * outside / margin) *
			(1 - shadow * exp(-0.5 * falloff * falloff));
		if (distance >= 0) {
			blend[i].alpha = 0;
		} else {
			blend[i].alpha = feather > 0 ? fmin(1, -distance / feather) : 1;
		}
	}
}

static uint32_t blend_pixel(uint32_t image, const float fill[3],
		const struct blend *blend, float desaturate) {
	float gray = 0.2126f * fill[0] + 0.7152f * fill[1] + 0.0722f * fill[2];
	uint32_t result = 0;
	for (int c = 0; c < 3; ++c) {
		int shift = 16 - 8 * c;
		float value = (fill[c] + (gray - fill[c]) * desaturate) * blend->gain;
		value += (((image >> shift) & 0xFF) - value) * blend->alpha;
		value = value < 0 ? 0 : value > 255 ? 255 : value;
		result |= (uint32_t)(value + 0.5f) << shift;
	}
	return result;
}

void render_fit_extend(cairo_t *cairo, cairo_surface_t *image,
		const struct fit_extend_options *options,
		int buffer_width, int buffer_height) {
	int image_width = cairo_image_surface_get_width(image);
	int image_height = cairo_image_surface_get_height(image);

	// Align the image to whole pixels, to get well-defined edges
	double scale = fmin((double)buffer_width / image_width,
		(double)buffer_height / image_height);
	int width = round_size(image_width * scale);
	int height = round_size(image_height * scale);
	int left = (buffer_width - width) / 2;
	int top = (buffer_height - height) / 2;

	cairo_save(cairo);
	cairo_rectangle(cairo, left, top, width, height);
	cairo_clip(cairo);
	cairo_translate(cairo, left, top);
	cairo_scale(cairo, (double)width / image_width,
		(double)height / image_height);
	cairo_set_source_surface(cairo, image, 0, 0);
	// Do not blend the edges with the background
	cairo_pattern_set_extend(cairo_get_source(cairo), CAIRO_EXTEND_PAD);
	cairo_paint(cairo);
	cairo_restore(cairo);

	if (width == buffer_width && height == buffer_height) {
		return;
	}

	cairo_surface_t *target = cairo_get_target(cairo);
	assert(cairo_image_surface_get_format(target) == CAIRO_FORMAT_RGB24);
	cairo_surface_flush(target);
	unsigned char *data = cairo_image_surface_get_data(target);
	int stride = cairo_image_surface_get_stride(target);

	// The part of the image that covers the buffer when it is enlarged
	bool horizontal = width < buffer_width;
	int crop_width = width, crop_height = height;
	if (horizontal) {
		crop_height = round_size((double)height * width / buffer_width);
	} else {
		crop_width = round_size((double)width * height / buffer_height);
	}
	int crop_x = left + (width - crop_width) / 2;
	int crop_y = top + (height - crop_height) / 2;

	int crop_size = crop_width > crop_height ? crop_width : crop_height;
	double thumb_scale =
		fmin(1, get_option(options, FIT_EXTEND_THUMB) / crop_size);
	struct thumbnail thumb = {
		.width = round_size(crop_width * thumb_scale),
		.height = round_size(crop_height * thumb_scale),
	};

	int axis_size = horizontal ? buffer_width : buffer_height;
	struct blend *blend = calloc(axis_size, sizeof(*blend));
	struct spline *columns = calloc(buffer_width, sizeof(*columns));
	float (*line)[3] = calloc(thumb.width, sizeof(*line));
	thumb.pixels = calloc((size_t)thumb.width * thumb.height,
		sizeof(*thumb.pixels));
	if (!blend || !columns || !line || !thumb.pixels) {
		swaybg_log(LOG_ERROR, "Failed to allocate memory for fit_extend");
		goto out;
	}

	downscale(&thumb, data, stride, crop_x, crop_y, crop_width, crop_height);
	if (!gaussian_blur(&thumb, get_option(options, FIT_EXTEND_THUMB_BLUR))) {
		swaybg_log(LOG_ERROR, "Failed to allocate memory for fit_extend");
		goto out;
	}

	if (horizontal) {
		init_blend(blend, buffer_width, left, width, height, options);
	} else {
		init_blend(blend, buffer_height, top, height, width, options);
	}
	for (int x = 0; x < buffer_width; ++x) {
		columns[x] = get_spline(x, buffer_width, thumb.width);
	}

	float desaturate = get_option(options, FIT_EXTEND_DESATURATE);
	for (int y = 0; y < buffer_height; ++y) {
		if (!horizontal && blend[y].alpha >= 1) {
			continue;
		}

		// Interpolate vertically to get one line of the thumbnail...
		struct spline row = get_spline(y, buffer_height, thumb.height);
		for (int x = 0; x < thumb.width; ++x) {
			for (int c = 0; c < 3; ++c) {
				line[x][c] = 0;
				for (int i = 0; i < 4; ++i) {
					line[x][c] += row.weight[i] *
						thumb.pixels[row.index[i] * thumb.width + x][c];
				}
			}
		}

		// ...and then horizontally for each pixel
		uint32_t *pixels = (uint32_t *)(data + (size_t)stride * y);
		for (int x = 0; x < buffer_width; ++x) {
			const struct blend *pixel_blend = &blend[horizontal ? x : y];
			if (pixel_blend->alpha >= 1) {
				continue;
			}
			float fill[3] = {0};
			for (int i = 0; i < 4; ++i) {
				for (int c = 0; c < 3; ++c) {
					fill[c] += columns[x].weight[i] * line[columns[x].index[i]][c];
				}
			}
			pixels[x] = blend_pixel(pixels[x], fill, pixel_blend, desaturate);
		}
	}
	cairo_surface_mark_dirty(target);

out:
	free(blend);
	free(columns);
	free(line);
	free(thumb.pixels);
}
