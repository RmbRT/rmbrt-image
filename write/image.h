#ifndef __image_h_defined
#define __image_h_defined

#include <rmbrt-image/rmbrt-image.h>
#include <webgl.h>

#include "compress.h"

struct Image {
	char * name;
	u8 name_len;
	struct ImageHeader header;
	void * pixels;
	alignas(GLHandle) GLHandle texture;

	int has_histograms;
	struct ChannelHistogram histograms[4];
};

static struct ChannelHistogram * image_get_histograms(struct Image *this)
{
	if(!this->has_histograms)
	{
		get_histograms(this->header, this->pixels, this->histograms);
		this->has_histograms = true;
	}
	return this->histograms;
}

#endif