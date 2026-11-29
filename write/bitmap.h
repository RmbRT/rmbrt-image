#include <rmbrt-image/rmbrt-image.h>

/** Mostly for debugging or converting BMP files to our internal texture format.
	Loads the image to have its origin in the upper left corner.
	Returns NULL on failure. */
// TODO: we may want to specify the intended image type
void * parse_bmp_file(
	void const * data,
	union ImageResult * out,
	u32 size,
	enum ImageType type);

// For debugging? Or screenshots or something?
void * create_bmp_file(
	struct ImageHeader const * header,
	void const * data,
	u32 * encoded_size);