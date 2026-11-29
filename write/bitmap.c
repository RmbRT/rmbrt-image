#include <rmbrt-image/rmbrt-image.h>
#include <heap/heap.h>

#include <env.h>

enum BMPCompression: u32 {
	BC_RAW_RGB        = 0,
	BC_RLE8_RGB       = 1,
	BC_RLE4_RGB       = 2,
	BC_V2_BITFIELDS   = 3,
	BC_V3_RGBA        = 3,
	BC_JPEG           = 4,
	BC_PNG            = 5,
	BC_ALPHABITFIELDS = 6,
	BC_RAW_CMYK       = 11,
	BC_RLE8_CMYK      = 12,
	BC_RLE4_CMYK      = 13
};

#pragma pack(1)

struct BMPHeader {
	// File header
	u16 magic; // 'BM'
	u32 filesize;
	union {
		u16 reserved[2];
		u32 reserved_w;
	};
	u32 pixel_start;

	// Image header
	u32 info_header_size;
	union {
		struct {
			u16 width;
			i16 height;
			u16 constant_1;
			u16 bits_per_pixel;
		} core_12;
		struct {
			i32 width;
			i32 height;
			u16 constant_1;
			u16 bits_per_pixel;
			enum BMPCompression compression;
			u32 pixel_data_byte_size;
			i32 x_pixels_per_meter;
			i32 y_pixels_per_meter;
			u32 palette_size; // 0 = full bit size.
			u32 important_colours;
		} win_40;
	} info_header;
};

void * parse_bmp_file(
	void const * data,
	union ImageResult * out,
	u32 size,
	enum ImageType type)
{
	struct BMPHeader const * header = (struct BMPHeader const *)data;
	if(header->magic != 0x4D42)
		{ out->error = "invalid magic number";  return NULL; }
	if(header->filesize != size)
		{ out->error = "file size mismatch";    return NULL; }
	if(header->reserved_w != 0)
		{ out->error = "reserved fields not 0"; return NULL; }


	int width, height;
	bool downwards = false;
	int bytes_per_pixel;

	static enum ImageType const auto_image_type[4] = {
		IT_GRAYSCALE,
		IT_GRAY_ALPHA,
		IT_RGB,
		IT_RGBA
	};
	static u16 const allowed_image_types[4] = {
		// one-channel image types
		(1<<IT_GRAYSCALE) |
		(1<<IT_INV_GRAYSCALE) |
		(1<<IT_WHITE_ALPHA) |
		(1<<IT_BLACK_ALPHA) |
		(1<<IT_ALPHA) |
		(1<<IT_WHITE_INV_ALPHA) |
		(1<<IT_BLACK_INV_ALPHA) |
		(1<<IT_INV_ALPHA),

		// two-channel image types
		(1<<IT_GRAY_ALPHA),

		// three-channel image types
		(1<<IT_RGB),

		// four-channel image types
		(1<<IT_RGBA)
	};

	// detect image configuration.
	switch(header->info_header_size)
	{
	default: return NULL;
	case 12: // BITMAPCOREHEADER
	{
		if(header->info_header.core_12.constant_1 != 1)
			{ out->error = "number of colour planes not 1"; return NULL; }

		width = header->info_header.core_12.width;
		height = header->info_header.core_12.height;
		bytes_per_pixel = header->info_header.core_12.bits_per_pixel >> 3;
		switch(header->info_header.core_12.bits_per_pixel)
		{
		default: { out->error = "unsupported bit depth"; return NULL; }
		case 8: case 16: case 24: case 32: break;
		}
	} break;
	case 40:  // BITMAPINFOHEADER
	case 52:  // BITMAPV2INFOHEADER
	case 56:  // BITMAPV3INFOHEADER
	case 108: // BITMAPV4HEADER
	case 124: // BITMAPV5HEADER
	{
		int v = header->info_header_size > 56 ? 3 : 2;

		if(header->info_header.win_40.constant_1 != 1)
			{ out->error = "number of colour planes not 1"; return NULL; }

		width = header->info_header.win_40.width;
		height = header->info_header.win_40.height;
		bytes_per_pixel = header->info_header.win_40.bits_per_pixel >> 3;
		switch(header->info_header.win_40.bits_per_pixel)
		{
		default: { out->error = "unsupported bit depth"; return NULL; }
		case 8: case 16: case 24: case 32: break;
		}

		enum BMPCompression comp = header->info_header.win_40.compression;
		if(comp != BC_RAW_RGB && (v >= 3 && comp != BC_V3_RGBA))
			{ logint(out->error = "unsupported compression", comp); return NULL; }
	} break;
	}

	if(type == IT_AUTO)
		type = auto_image_type[bytes_per_pixel-1];
	if(((allowed_image_types[bytes_per_pixel-1] >> type) & 1) == 0)
		{ out->error = "requested image type that does not match file channels"; return NULL; }

	if((downwards = height < 0)) height = -height;
	if(width < 0)
		{ out->error = "negative width"; return NULL; }
	if((width | height) > 0xffff)
		{ out->error = "image too large"; return NULL; }

	int row_bytes = (width * bytes_per_pixel + 3) & ~3;
	// verify pixel buffer boundaries.
	if(header->pixel_start + height * row_bytes > size)
		{ out->error = "incomplete image"; return NULL; }


	// allocate destination buffer.
	union Pixel {
		struct {
			u8 r, g, b, a;
		};
		u32 word;
	};
	union Pixel * const buffer = (union Pixel *)malloc_region(
		width * height * 4,
		64,
		NULL, NULL);

	union Pixel * write = buffer;
	u8 const * row = (u8 const *)data + header->pixel_start;

	// adjust for vertical flipping
	if(!downwards)
	{
		row += row_bytes * (height - 1);
		row_bytes = -row_bytes;
	}

	// parse image.
	switch(type)
	{
	case IT_AUTO: panic("error");
	case IT_GRAYSCALE:
	{
		for(u16 y = 0; y < (u16)height; y++)
		{
			for(u16 x = 0; x < (u16)width; x++)
			{
				u8 v = row[x];
				write[x].r = v;
				write[x].g = v;
				write[x].b = v;
				write[x].a = 255;
			}
			row += row_bytes;
			write += (u16)width;
		}
	} break;
	case IT_INV_GRAYSCALE:
	{
		for(u16 y = 0; y < (u16)height; y++)
		{
			for(u16 x = 0; x < (u16)width; x++)
			{
				u8 v = row[x];
				write[x].r = 255-v;
				write[x].g = 255-v;
				write[x].b = 255-v;
				write[x].a = 255;
			}
			row += row_bytes;
			write += (u16)width;
		}
	} break;
	case IT_ALPHA:
	case IT_BLACK_ALPHA:
	{
		for(u16 y = 0; y < (u16)height; y++)
		{
			for(u16 x = 0; x < (u16)width; x++)
			{
				u8 v = row[x];
				write[x].r = 0;
				write[x].g = 0;
				write[x].b = 0;
				write[x].a = v;
			}
			row += row_bytes;
			write += (u16)width;
		}
	} break;
	case IT_INV_ALPHA:
	case IT_BLACK_INV_ALPHA:
	{
		for(u16 y = 0; y < (u16)height; y++)
		{
			for(u16 x = 0; x < (u16)width; x++)
			{
				u8 v = row[x];
				write[x].r = 0;
				write[x].g = 0;
				write[x].b = 0;
				write[x].a = 255-v;
			}
			row += row_bytes;
			write += (u16)width;
		}
	} break;
	case IT_WHITE_ALPHA:
	{
		for(u16 y = 0; y < (u16)height; y++)
		{
			for(u16 x = 0; x < (u16)width; x++)
			{
				u8 v = row[x];
				write[x].r = 255;
				write[x].g = 255;
				write[x].b = 255;
				write[x].a = v;
			}
			row += row_bytes;
			write += (u16)width;
		}
	} break;
	case IT_WHITE_INV_ALPHA:
	{
		for(u16 y = 0; y < (u16)height; y++)
		{
			for(u16 x = 0; x < (u16)width; x++)
			{
				u8 v = row[x];
				write[x].r = 255;
				write[x].g = 255;
				write[x].b = 255;
				write[x].a = 255 -v;
			}
			row += row_bytes;
			write += (u16)width;
		}
	} break;
	case IT_GRAY_ALPHA:
	{
		for(u16 y = 0; y < (u16)height; y++)
		{
			for(u16 x = 0; x < (u16)width; x++)
			{
				u8 v = row[2*x];
				u8 a = row[2*x+1];
				write[x].r = v;
				write[x].g = v;
				write[x].b = v;
				write[x].a = a;
			}
			row += row_bytes;
			write += (u16)width;
		}
	} break;
	case IT_RGB:
	{
		for(u16 y = 0; y < (u16)height; y++)
		{
			for(u16 x = 0; x < (u16)width; x++)
			{
				u8 b = row[3*x];
				u8 g = row[3*x+1];
				u8 r = row[3*x+2];
				write[x].r = r;
				write[x].g = g;
				write[x].b = b;
				write[x].a = 255;
			}
			row += row_bytes;
			write += (u16)width;
		}
	} break;
	case IT_RGBA:
	{
		for(u16 y = 0; y < (u16)height; y++)
		{
			for(u16 x = 0; x < (u16)width; x++)
			{
				u8 b = row[4*x];
				u8 g = row[4*x+1];
				u8 r = row[4*x+2];
				u8 a = row[4*x+3];
				write[x].r = r;
				write[x].g = g;
				write[x].b = b;
				write[x].a = a;
			}
			row += row_bytes;
			write += (u16)width;
		}
	} break;
	}

	// set output header.
	out->ok.width  = width;
	out->ok.height = height;
	out->ok.type   = IT_RGBA;

	return buffer;
}