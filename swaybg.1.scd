swaybg(1)

# NAME

swaybg - Background for Wayland

# SYNOPSIS

*swaybg* [options...]

Displays a background image on all outputs of your Wayland session.

Without an output specified, appearance options apply to all outputs.
Per-output appearance options can be set by passing _-o, --output_ followed by
these options.

# OPTIONS

*-c, --color* <[#]rrggbb>
	Set the background color.

*-h, --help*
	Show help message and quit.

*-i, --image* <path>
	Set the background image.

*-m, --mode* <mode>
	Scaling mode for images: _stretch_, _fill_, _fit_, _fit\_extend_, _center_,
	or _tile_. Default is _stretch_. Use the additional mode _solid\_color_ to
	display only the background color, even if a background image is specified.

	The mode _fit\_extend_ works like _fit_, but fills the remaining space with a
	blurred copy of the image instead of the background color. See *FIT_EXTEND
	OPTIONS*.

*-o, --output* <name>
	Select an output to configure. Subsequent appearance options will only
	apply to this output. The special value _\*_ selects all outputs.

*-v, --version*
	Show the version number and quit.

# FIT_EXTEND OPTIONS

These appearance options adjust the mode _fit\_extend_, and have no effect in
other modes. Sizes in pixels refer to physical pixels of the output.

*--desaturate* <amount>
	Remove color from the fill, from 0 (unchanged) to 1 (grayscale). Default is
	0.

*--dim* <amount>
	Darken the fill, from 0 (unchanged) to 1 (black). Default is 0.

*--feather* <pixels>
	Blend the outermost pixels of the image into the fill, for a soft
	transition. This works best with *--shadow 0*. Default is 0.

*--shadow* <opacity>
	Opacity of the shadow which the image casts onto the fill, from 0 (no
	shadow) to 1. Default is 0.4.

*--shadow-size* <percent>
	Size of the shadow, as a percentage of the length of the image edge that
	casts it. Default is 1.5.

*--thumb* <pixels>
	The image is reduced to a thumbnail before it is blurred. This sets the
	length of the longer side of the thumbnail. Smaller values result in a
	stronger blur. Default is 64.

*--thumb-blur* <pixels>
	Standard deviation of the Gaussian blur, in pixels of the thumbnail. Default
	is 2.

*--vignette* <amount>
	Darken the fill gradually towards the edge of the screen, from 0 (unchanged)
	to 1 (black at the edge). Default is 0.

# AUTHORS

Maintained by Simon Ser <contact@emersion.fr>, who is assisted by other open
source contributors. For more information about swaybg development, see
<https://github.com/swaywm/swaybg>.
