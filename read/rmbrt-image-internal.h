enum CompressionOp : u8 {
	Palette,
	SplitChannels,
	ReduceBitDepth,
	RelativeMode
};

enum TileCompressionMode : u8 {
	Uncompressed,
	Compressed
};


#pragma pack(push, 1)
struct Crgba8 {
};

struct UncompressedMipHeader {
	enum TileCompressionMode compression: 1; // Uncompressed
	u8 uncompressed_layers: 4; // up to 2^16 image size
	u8 unused: 3;
};

struct CompressedMipHeader {
	enum TileCompressionMode compression: 1; // Compressed
	bool palette: 1;
	bool splitChannels: 1;
	bool reduceBitDepth: 1;
	bool relativeMode: 1;
	u8 unused: 3;
};

union MipHeader {
	enum TileCompressionMode compression: 1;
	struct UncompressedMipHeader uncompressed;
	struct CompressedMipHeader compressed;
};

// TODO: how would we compress multiple channels together?
struct CompressedChannels {
	u16 channels: 2; // channel count: 1-3
	u16 g_index: 4;  // if > channels: no such channel.
	u16 b_index: 4;
	u16 a_index: 4;
};
struct CompressedChannelsW {
	u16 channels: 2;
	u16 channel_indices: 12;
};
#pragma pack(pop)
