#ifndef __compress_h_defined
#define __compress_h_defined

struct ChannelHistogram {
	u16 distinct_values; // number of distinct values that occur.
	u32 occurrences[256]; // how often does each value occur?
	u8 palette[256];
	u8 index[256];
};

// Generate frequency-sorted palettes and histograms of the image channels.
void get_histograms(struct ImageHeader header, void const * data, struct ChannelHistogram *);

#endif