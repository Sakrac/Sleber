#include "char_reduce.h"
#include <stdlib.h>
#include "palette.h"
#include "platform.h"

typedef struct {
	uint64_t bits;
	uint32_t index : 23;
	uint32_t bit_count : 8;
	uint32_t weight;
} CharSum;

static uint32_t CountBits64(const uint64_t v) {
	return (uint32_t)bitcount64(v);
}

static int SortSums(const void *a, const void *b) {
	const CharSum* ca = (const CharSum*)a;
	const CharSum* cb = (const CharSum*)b;
	return (int)(cb->weight - ca->weight);
}

static uint64_t Min64(const uint64_t a, const uint64_t b) {
	return (a < b) ? a : b;
}

int CharReduce2(const uint8_t* charset, uint32_t* screen, uint8_t* color_ram,
	uint8_t* opt_color1, uint8_t* opt_color2, const ReduceConfig* cfg, uint8_t* out_charset)
{
	(void)opt_color1;
	(void)opt_color2;

	const uint64_t* chars64 = (const uint64_t*)charset;
	uint32_t sw = cfg->width, sh = cfg->height;
	uint8_t bg = cfg->shared_colors[0] & 0xf;

	uint32_t max_chars = 0;
	for (uint32_t s = 0, n = sw * sh; s < n; s++) {
		if (screen[s] >= max_chars) {
			max_chars = screen[s] + 1;
		}
	}

	CharSum* sums = calloc(max_chars, sizeof(CharSum));
	if (!sums) { return 0; }
	uint32_t* idx2chr = malloc(max_chars * sizeof(uint32_t));
	if (!idx2chr) {
		free(sums);
		return 0;
	}
	memset(idx2chr, 0xff, max_chars * sizeof(uint32_t));

	uint32_t count = 0;
	uint32_t pos = 0;
	for (uint32_t sy = 0; sy < sh; sy++) {
		for (uint32_t sx = 0; sx < sw; sx++) {
			uint32_t idx = screen[pos];
			uint32_t char_idx = idx2chr[idx];
			uint32_t is_mc = cfg->mode == MODE_MULTICOLOR ||
				cfg->mode == MODE_BITMAP_MC ||
				(cfg->mode == MODE_MIXED && !(color_ram[pos] & 8));

			if (char_idx == 0xffffffff) {
				uint64_t mask = chars64[idx];
				for (uint32_t u = 0; u < count; u++) {
					if (sums[u].index == idx || sums[u].bits == mask) {
						screen[pos] = sums[u].index;
						char_idx = u;
						break;
					}
				}
				if (char_idx == 0xffffffff) {
					char_idx = count++;
					idx2chr[idx] = char_idx;
					sums[char_idx] = (CharSum){
						.bits = mask,
						.index = idx,
						.weight = 0,
						.bit_count = (uint8_t)CountBits64(mask)
					};
				}
			}

			if (char_idx > max_chars) { continue; }
			uint8_t fg = color_ram[pos] & 0xf;
			uint64_t weight = sums[char_idx].weight;

			if (!is_mc) {
				uint32_t bit_count = sums[char_idx].bit_count;
				int dist = ColorDistance(fg, opt_color1 ? opt_color1[pos] : bg);
				int base = (bit_count & 0x20) ? (0x40 - bit_count) : bit_count;
				uint32_t match = (dist * base + 0x3f) >> 6;
				weight += bit_count ? match : (128 << 16);
			} else {
				uint8_t counts[4] = { 0 };
				uint8_t colors[4] = {
					bg, fg,
					opt_color1 ? opt_color1[pos] : cfg->shared_colors[1],
					opt_color2 ? opt_color2[pos] : cfg->shared_colors[2]
				};
				uint64_t mask = sums[char_idx].bits;
				for (int i = 0; i < 32; i++) {
					counts[mask & 3]++;
					mask >>= 2;
				}

				if (counts[0] == 0x20 || counts[1] == 0x20 ||
					counts[2] == 0x20 || counts[3] == 0x20) {
					weight += 128 << 16;
				} else {
					weight +=
						ColorDistance(colors[0], colors[1]) * Min64(counts[0], counts[1]) +
						ColorDistance(colors[0], colors[2]) * Min64(counts[0], counts[2]) +
						ColorDistance(colors[0], colors[3]) * Min64(counts[0], counts[3]) +
						ColorDistance(colors[1], colors[2]) * Min64(counts[1], counts[2]) +
						ColorDistance(colors[1], colors[3]) * Min64(counts[1], counts[3]) +
						ColorDistance(colors[2], colors[3]) * Min64(counts[2], counts[3]);
				}
			}
			sums[char_idx].weight = weight < 0xffffffff ? (uint32_t)weight : 0xffffffff;
			pos++;
		}
	}
	if (count > max_chars) { count = max_chars; }
	free(idx2chr);

	qsort(sums, count, sizeof(CharSum), SortSums);
	while (count > (uint32_t)cfg->target_chars) {
		--count;
		uint32_t idx = sums[count].index;
		uint64_t bits = sums[count].bits;
		uint32_t best_idx = 0xffffffff;
		uint32_t best_match = 0xffffffff;

		for (uint32_t i = 0; i < count; i++) {
			if (i >= max_chars || sums[i].index == idx) { continue; }
			uint32_t merged_count = bitcount64(sums[i].bits ^ bits);
			if (merged_count < best_match) {
				best_idx = i;
				best_match = merged_count;
			}
		}

		if (best_idx != 0xffffffff) {
			uint32_t replace_idx = sums[best_idx].index;
			for (uint32_t sp = 0, sn = sw * sh; sp < sn; sp++) {
				if (screen[sp] == idx) {
					screen[sp] = replace_idx;
				}
			}
			sums[best_idx].weight += sums[count].weight;
		}
	}

	uint32_t* used_chars = calloc(max_chars, sizeof(uint32_t));
	if (!used_chars) {
		free(sums);
		return 0;
	}
	for (uint32_t sp = 0, sn = sw * sh; sp < sn; sp++) {
		uint32_t idx = screen[sp];
		if (idx < max_chars) {
			used_chars[idx] = 1;
		}
	}

	uint32_t chr_idx = 0;
	uint64_t* out_chars64 = (uint64_t*)out_charset;
	for (uint32_t i = 0; i < max_chars; i++) {
		uint32_t index = sums[i].index;
		if (used_chars[index] == 1) {
			out_chars64[chr_idx] = sums[i].bits;
			used_chars[index] = chr_idx++;
		} else {
			used_chars[index] = 0xffffffff;
		}
	}
	free(sums);

	for (uint32_t sp = 0, sn = sw * sh; sp < sn; sp++) {
		uint32_t idx = screen[sp];
		screen[sp] = idx < max_chars ? used_chars[idx] : 0;
	}
	free(used_chars);
	return count;
}
