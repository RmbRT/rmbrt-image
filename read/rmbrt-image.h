#ifndef __rmbrt_image_h_defined
#define __rmbrt_image_h_defined


enum ImageType: u8 {
	IT_AUTO,
	// one-channel image types
	IT_GRAYSCALE,       /// g,g,g,1
	IT_INV_GRAYSCALE,
	IT_WHITE_ALPHA,     /// 1,1,1,a
	IT_BLACK_ALPHA,     /// 0,0,0,a
	IT_ALPHA,           /// ?,?,?,a
	IT_WHITE_INV_ALPHA, /// 1,1,1,~a - black pixels are opaque, white pixels are transparent
	IT_BLACK_INV_ALPHA, /// 0,0,0,~a
	IT_INV_ALPHA,       /// ?,?,?,~a

	// two-channel image types
	IT_GRAY_ALPHA,      /// g,g,g,a

	// three-channel image types
	IT_RGB,             /// r,g,b,1

	// four-channel image types
	IT_RGBA             /// r,g,b,a
};
enum { ImageType_Count = IT_RGBA + 1 };

struct ImageHeader {
	u16 width, height;
	enum ImageType type;
};

union ImageResult {
	struct ImageHeader ok;
	char const * error;
};

#ifdef __cplusplus
extern "C" {
#endif


/** Mostly for debugging or converting BMP files to our internal texture format.
	Loads the image to have its origin in the upper left corner.
	Returns NULL on failure. */
// TODO: we may want to specify the intended image type
/*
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
*/


/* Compressed image format:
	- Progressive mipmap loading
	- Only first 3 values of a mip chunk are needed, the last one only needs 2 bits of error correction (as the parent is known). (error is 0-3).
		- Additionally, we might want an additional bit per value that lets us decide whether to use a compression scheme for the tile. So we start with average + 4 bits indicating compression or not, of the individual tiles.
			- Uncompressed tiles have 3 colours + 4th error correction + compression flags for the next tier. This means each uncompressable mip tier wastes some data.
			- Compressed tiles can have various compression techniques:
				- paletted colours (of various palette sizes, with bit compression)
					- sequences of paletted + unpaletted colours
					- unpaletted colours but with reduced bit depth
					- per-channel palettes
					- combinations of those
					- colours relative to tile average.
				- separate per-channel compression schemes or not.

	This format allows progressive loading of detail while losslessly compressing the image. This way, it is perfect for baking low-detail versions into an executable or into a "hot" asset bundle, and loading more detailed versions on demand. This also allows for arbitrarily cutting the level of detail when shipping a lower-quality build by simply removing later stages.

	A similar progressive audio compression technique could be used for sounds, too. Bit depth could be reduced, or sample rate, or both, at varying speeds. Multiple decoding passes could then be used to get quick first results and higher quality results afterwards, allowing for realtime constraints to be met even when quality has to be reduced. Error correction can be done in multiple passes.
*/

/* Generic header; public fields. The rest of the image is not for public use. */
#pragma pack(push, 1)
struct RmbRT_Image {
	u16 width;
	u16 height;
	u32 encoded_size;
	u8 channels;
};
#pragma pack(pop)

struct RmbRT_Image * compress_image(
	struct ImageHeader header,
	void const * data);

void * decompress_image(
	struct RmbRT_Image const *);

#ifdef __cplusplus
}
#endif

#endif