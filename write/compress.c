#include <rmbrt-image/rmbrt-image.h>
#include <rmbrt-image/rmbrt-image-internal.h>
#include <heap/heap.h>
#include <env.h>

#include "compress.h"

static struct ChannelHistogram g_hist[4];

static inline void swap_u8(u8 *a, u8 *b)
{
	u8 old = *a;
	*a = *b;
	*b = old;
}

/* Compression scheme:
	- get frequency-sorted palette & histogram
	- have one variable-depth stream encoding the palette indices.
	- have another stream encoding the palette index depth.
		- We have multiple choices here:
			- enter an area of reduced index depth: fewer bits are needed to indicate the actual index (basically choosing the cutoff, and min/max bit depth).
			- repeated values, allowing us to skip the index size info altogether (for mostly solid pictures, alpha would be quite repetitive)
			- ?

	When decoding, we first decompress the stream of index bit-depth patterns.
	Then, we parse the actual colour data based on the decompressed bit depths.

	Theoretically, we can also have another pass of compression on the bit depth, again by palettising it, so that certain bit depths take less to encode or something, or that some sequences can be compressed into a single bit or something.
*/


// Generate frequency-sorted palettes and histograms of the image channels.
void get_histograms(
	struct ImageHeader header,
	void const * data,
	struct ChannelHistogram * g_hist)
{
	memset(g_hist, 0, sizeof(struct ChannelHistogram[4]));

	enum { channels = 4 }; // currently, all images are RGBA when decoded.

	u32 pixels = header.width * header.height;
	for(unsigned c = 0; c < channels; c++)
	{
		u8 const * image = (u8 const *) data + c;
		u8 const * end = image + channels * pixels;
		struct ChannelHistogram * hist = &g_hist[c];
		while(image != end)
		{
			unsigned occurrences = hist->occurrences[*image];
			hist->occurrences[*image] = occurrences + 1;
			hist->distinct_values += !(occurrences);
			image += channels;
		}

		for(unsigned i = 0; i < 256; i++)
		{
			hist->index[i] = i;
			hist->palette[i] = i;
		}
		for(unsigned palette_idx = 0; palette_idx <= 255; palette_idx++)
		{
			// find next most frequent value.
			int max_occurrences = -1, max_idx = palette_idx;
			for(unsigned cmp_idx = palette_idx; cmp_idx <= 255; cmp_idx++)
			{
				int occ = (int)hist->occurrences[hist->palette[cmp_idx]];
				if(occ > max_occurrences)
				{
					max_occurrences = occ;
					max_idx = cmp_idx;
				}
			}

			// insert into palette:
				// adjust index lookups for the colours.
			swap_u8(
				&hist->index[hist->palette[palette_idx]],
				&hist->index[hist->palette[max_idx]]);
				// adjust palette entries.
			swap_u8(
				&hist->palette[palette_idx],
				&hist->palette[max_idx]);
		}
	}
}

static inline u8 palette_bits(struct ChannelHistogram const * this)
{
	unsigned palette_bits = 0;
	while(this->distinct_values > (1 << palette_bits))
		palette_bits++;
	return palette_bits;
}

struct RmbRT_Image * compress_image(
	struct ImageHeader header,
	void const * data)
{
	get_histograms(header, data, g_hist);

	// we can do a correlation matrix between palette indices of different channels.
	// We first reduce the colour space by palettising.
	// We can palettise the palette again theoretically, by creating sections that operate on a subset of the palette.


	// steps to compress: palettise. compress again.
	// if palettisation of a region does not yield benefits, try other methods, including formulas that try to describe the raw data as a gradient (of multiple orders).
	// note that repalettisation only really creates value if we can represent enough pixels with the new palette and if it takes up fewer bits per colour.
	// we can also squash adjacent values in the palette, if losses are allowed. But this can lead to ugly banding.

	// try squashing identical channels.
	enum { channels = 4 };

	//                        012     34     5
	u8 same = (1<<6)-1; // r: gba, g: ba, b: a = 3 + 2 + 1 = 6
	u8 const * pixels = (u8 const *)data;
	u8 mask = 1;
	for(unsigned c1 = 0; c1 < 3; c1++)
	for(unsigned c2 = c1+1; c2 < 4; c2++)
	{
		for(unsigned i = 0; i < header.width * header.height; i++)
		{
			if(pixels[c1+i*channels] != pixels[c2+i*channels])
			{
				same &= ~mask;
				break;
			}
		}
		mask <<= 1;
	}

	// 3 indices:     0xgba (r = 0 always)
	u16 channel_idx = 0x0000;
	int channel_dedup = 0x0; // 4 bools

	mask = 1;
	int channel_count = 4;
	for(u8 c1 = 0; c1 < 4; c1++)
	{
		if(!(channel_dedup & (1 << c1)))
			if(c1)
				channel_idx |= c1 << (4 * (c1-1));

		for(u8 c2 = c1 + 1; c2 < 4; c2++, mask <<= 1)
		{
			if(channel_dedup & (1<<c2))
				continue;
			if(same & mask)
			{
				channel_dedup |= (1<<c2); // eliminate c2.
				channel_idx |= c1 << (4 * (c2-1)); // move c2 into c1.
				--channel_count;
			}
		}
	}

	unsigned initial_size = sizeof(struct RmbRT_Image)
		+ header.width * header.height * (2 * channel_count)
		+ 1024 * 1024; // just some buffer for sanity.
	struct RmbRT_Image * image = malloc_region(
		initial_size,
		CACHELINE,
		NULL, NULL);

	void * write = &image[+1];
#define APPEND(type) (type *)((write += sizeof(type))-sizeof(type))
	*APPEND(struct CompressedChannelsW) = (struct CompressedChannelsW) {
		.channels = channel_count,
		.channel_indices  = channel_idx,
	};

	for(unsigned channel = 0; channel < 4; channel++)
	{
		if(channel_dedup & (1<<channel))
			continue;

		u8 const * img = data + channel;

		struct ChannelHistogram * hist = &g_hist[channel];

		unsigned pbits = palette_bits(hist);
		*APPEND(u8) = hist->distinct_values-1; // TODO: move this after bit division, and only if we are not 0x88.

		// -- Get the best palette division (0: short, 1: full palette)
			// -- TODO: factor in compressability of the shorthand?
		unsigned pxCount = header.width * header.height;
		unsigned sum = 0;

		unsigned best_bit_divide = pbits;
		unsigned best_size = pxCount * pbits;
		for(unsigned bits = 0; bits < pbits; bits++)
		{
			for(unsigned i = (1<<bits)>>1; i < (1<<bits); i++)
				sum += hist->occurrences[hist->palette[i]];

			unsigned small = sum * (bits+1);
			unsigned big = (pxCount - sum) * (pbits+1);
			if(small + big < best_size)
			{
				best_bit_divide = bits;
				best_size = big + small;
			}
		}

		// : savings vs. uncompressed.
		unsigned divide_bit_savings = pxCount * 8 - best_size;
		// -- /palette bit division selector.
		*APPEND(u8) = best_bit_divide | (pbits << 4); // min / max depth (no select bit).

		// If compression gains us more than using a palette. Although our palette only really needs to contain the "hot" half, and the other half can be implicit / natural order. TODO. Also, we might introduce a second reduction factor that can be applied when the first one fails.
		if((divide_bit_savings << 3) <= g_hist[channel].distinct_values)
		{
			logint("not compressing channel", channel);
			for(unsigned i = 0; i < header.width * header.height; i++)
				((u8 *)write)[i] = img[channels*i];
			write += header.width * header.height;
		} else
		{
			logint("compressing channel", channel);
			logint("   min bits", best_bit_divide);
			logint("   max bits", pbits);
			// TODO: sort all cold palette entries and omit them.
			// This simply needs a pre-sorted array and swapping all the hot ones into the hot positions, and then terminating. This would not leave them sorted, but reproducibly ordered, and it is fast.
			write += memcpy(write, g_hist[channel].palette, g_hist[channel].distinct_values);
			u8 * start = write;

			u32 bytes = (header.width * header.height * pbits + 7) >> 3;
			memset(start, 0, bytes);
			u64 bits_written = 0;

			// Constant bit size?
			if(best_bit_divide == pbits)
			{
				for(unsigned i = 0; i < header.width * header.height; i++)
				{
					u8 c = img[channels*i];
					u8 idx = g_hist[channel].index[c];
					*(u16 *)&start[bits_written>>3] |= (u16)idx << (bits_written&7);
					bits_written += pbits;
				}
			} else
			{
				// Otherwise, put the selector and use variable bit depth.
				u8 selector = 1 << best_bit_divide;
				for(unsigned i = 0; i < header.width * header.height; i++)
				{
					u8 c = img[channels*i];
					u8 idx = g_hist[channel].index[c];
					// lowest order bit comes first, and determines the bit size of the data.
					u16 data = (idx >= selector) | ((u16)idx << 1);
					*(u16 *)&start[bits_written>>3] |= data << (bits_written&7);
					bits_written += 1 + ((idx < selector) ? best_bit_divide : pbits);
				}
			}
			write += (bits_written + 7) / 8;
		}
	}

	u32 total = (addr_t)write - (addr_t)image;
	if(total > initial_size)
		panic("compression went out of bounds.");
	image = resize_region(image, total, CACHELINE, 0, NULL);

	image->encoded_size = total;
	image->width = header.width;
	image->height = header.height;
	image->channels = channels;

	return image;
}