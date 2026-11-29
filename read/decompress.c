#include "rmbrt-image.h"
#include "rmbrt-image-internal.h"
#include <heap/heap.h>

/* RmbRT image compression:
	- lossless compression, using multiple techniques
		- palettes
		- per-channel compression
		- pattern descriptors
	- streamable / "progressive" detail loading
	- images can be encoded as programs, maybe?

	We start with the lowest mipmap tier, and then walk down the mipmaps.
	Each mipmap level has its own compression strategy, and each mipmap tile has its own compression strategy. In that sense, the image structure is recursive (if you ignore the header).

	The compression is basically an interpreted program that emits colour data.
	Each image tile splits at the parent's state.
*/

// We can nest compression schemes, but switching to relative mode or reduced bit depth makes little sense when already inside palette mode. But splitting channels does make sense for them all.

void * decompress_image(
	struct RmbRT_Image const * img)
{
	enum { channels = 4 };
	u8 * const pixels = malloc_region(
		img->width * img->height * channels,
		CACHELINE,
		NULL,NULL);

	void const * read = img+1;
#define READ(type) *(type *)((read += sizeof(type))-sizeof(type))

	auto comp = READ(struct CompressedChannelsW);

	for(unsigned channel = 0; channel < channels; channel++)
	{
		unsigned ch_idx = channel ? (comp.channel_indices >> (4*(channel-1))) & 3 : 0;
		if(ch_idx != channel)
		{
			// channel is duplicate, so we simply copy the other channel.
			for(unsigned i = 0; i < img->width * img->height; i++)
				pixels[channels*i + channel] = pixels[channels*i + ch_idx];
			continue;
		}

		u16 palette_size = READ(u8) + 1;
		u8 bit_depth = READ(u8);
		u8 max_bit_depth = bit_depth >> 4;
		u8 min_bit_depth = bit_depth & 0xf;
		unsigned pxCount = img->width * img->height;

		if(bit_depth == 0x88) // uncompressed
		{
			for(unsigned i = 0; i < img->width * img->height; i++)
				pixels[channels*i + channel] = ((u8 const*)read)[i];
			read += img->width * img->height;
		} else
		{
			u8 const * const palette = read;
			read += palette_size;

			u64 bits_read = 0;
			u8 const * bits = read;

			u8 max_mask = (1<<max_bit_depth)-1;
			u8 min_mask = (1<<min_bit_depth)-1;

			if(max_bit_depth == min_bit_depth)
				for(unsigned i = 0; i < pxCount; i++)
				{
					u8 idx = *(u16 const*)&bits[bits_read >> 3] >> (bits_read & 7);
					idx &= max_mask;
					pixels[channels*i + channel] = palette[idx];
					bits_read += max_bit_depth;
				}
			else // variable bit depth, leading selector bit.
				for(unsigned i = 0; i < pxCount; i++)
				{
					u16 idx = *(u16 const*)&bits[bits_read >> 3] >> (bits_read & 7);
					bool select = idx & 1;
					idx >>= 1; // remove selector.
					idx &= (select ? max_mask : min_mask);
					pixels[channels*i + channel] = palette[idx];
					bits_read += 1 + (select ? max_bit_depth : min_bit_depth);
				}
			read += (bits_read + 7) / 8;
		}
	}

	return pixels;
}