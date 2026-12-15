#include "char_reduce.h"
#include <stdlib.h>
#include <string.h>
#include <float.h>
#include "palette.h"
#include "platform.h"

// attempt #2

// hires first

typedef struct {
	uint64_t bits;
	uint32_t index : 23;
	uint32_t multicolor : 1;
	uint32_t bit_count : 8;
	uint32_t weight;
} CharSum;

typedef struct {
	uint8_t col;
	uint8_t count;
} ColCnt;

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

	// find maximum char index in screen
	uint32_t max_chars = 0;
	for(uint32_t s=0, n= sw*sh; s<n; ++s) {
		if(screen[s] >= max_chars) max_chars = screen[s] + 1;
	}

	// allocate maximum number of unique chars
	CharSum* sums = calloc(max_chars, sizeof(CharSum));
	if (sums == NULL) { return 0; }
	uint32_t* idx2chr = malloc(max_chars * sizeof(uint32_t));
	if (idx2chr == NULL) { free(sums); return 0; }
	uint32_t count = 0;

	memset(idx2chr, 0xff, max_chars * sizeof(uint32_t));

	uint32_t pos = 0;
	for (uint32_t sy = 0; sy < sh; ++sy) {
		for (uint32_t sx = 0; sx < sw; ++sx) {
			uint32_t idx = screen[pos];
			uint32_t char_idx = idx2chr[idx];
			uint32_t is_mc = (cfg->mode == MODE_MULTICOLOR || (cfg->mode == MODE_MIXED && !(color_ram[pos] & 8)));
			if (char_idx == 0xffffffff) {
				uint64_t mask = chars64[idx];
				for (uint32_t u = 0; u < count; ++u) {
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
							.multicolor = is_mc,
							.weight = 0,
							.bit_count = (uint8_t)CountBits64(mask) };
				}
			}
			if (char_idx > max_chars) { continue; }
			uint64_t w = 0;
			uint8_t fg = color_ram[pos] & 0xf;

			if (!is_mc) {
				// calculate the weight based on the color delta and amount I guess
				uint32_t bit_count = sums[char_idx].bit_count;
				int dist = ColorDistance(fg, opt_color1 ? opt_color1[pos] : bg);
				int base = (bit_count & 0x20) ? (0x40 - bit_count) : bit_count;
				uint32_t m = (dist * base + 0x3f) >> 6;
				w = (uint64_t)sums[char_idx].weight + (bit_count ? m : (128 << 16));
			} else {
				uint8_t cnt[4] = { 0 },
					cl[4] = { bg, fg,
						opt_color1 ? opt_color1[pos] : cfg->shared_colors[1],
						opt_color2 ? opt_color2[pos] : cfg->shared_colors[2] };
				uint64_t mask = sums[char_idx].bits;
				for (int i = 0; i < 32; ++i) {
					cnt[mask & 3]++;
					mask >>= 2;
				}
				if (cnt[0] == 0x20 || cnt[1] == 0x20 || cnt[2] == 0x20 || cnt[3] == 0x20) {
					w = (uint64_t)sums[char_idx].weight + (128 << 16);
				} else {
					// scale by each color pairs delta minimum count and both colors distance
					uint64_t d01 = ColorDistance(cl[0], cl[1]);
					uint64_t d02 = ColorDistance(cl[0], cl[2]);
					uint64_t d03 = ColorDistance(cl[0], cl[3]);
					uint64_t d12 = ColorDistance(cl[1], cl[2]);
					uint64_t d13 = ColorDistance(cl[1], cl[3]);
					uint64_t d23 = ColorDistance(cl[2], cl[3]);
					w = (uint64_t)sums[char_idx].weight + 
						d01 * Min64(cnt[0], cnt[1]) +
						d02 * Min64(cnt[0], cnt[2]) +
						d03 * Min64(cnt[0], cnt[3]) +
						d12 * Min64(cnt[1], cnt[2]) +
						d13 * Min64(cnt[1], cnt[3]) +
						d23 * Min64(cnt[2], cnt[3]);
				}
			}
			sums[char_idx].weight = w < 0xffffffff ? (uint32_t)w : 0xffffffff;
			++pos;
		}
	}
	if (count > max_chars) { count = max_chars; }
	free(idx2chr);

	qsort(sums, count, sizeof(CharSum), SortSums);

	while(count > (uint32_t)cfg->target_chars) {
		--count;
		uint32_t idx = sums[count].index;
		uint64_t bits = sums[count].bits;
		// find the next best char to merge with
		uint32_t best_idx = 0xffffffff;
		uint32_t best_match = 0xffffffff;

		for(uint32_t i=0; i<count; ++i) {
			if(i >= max_chars || sums[i].index == idx) { continue; }
			uint64_t differ = sums[i].bits ^ bits;
			uint32_t merged_count = bitcount64(differ);
			if(merged_count < best_match) {
				best_idx = i;
				best_match = merged_count;
			}
		}

		if(best_idx != 0xffffffff) {
			// replace in the screen
			uint32_t replace_idx = sums[best_idx].index;
			for(uint32_t sp = 0, sn = sw * sh; sp<sn; ++sp) {
				if(screen[sp] == idx) {
					screen[sp] = replace_idx;
				}
			}
			sums[best_idx].weight += sums[count].weight;
		}
	}

	uint32_t* used_chars = calloc(max_chars, sizeof(uint32_t));
	if (used_chars == NULL) { return 0; }

	for(uint32_t sp=0, sn=sw*sh; sp<sn; ++sp) {
		uint32_t idx = screen[sp];
		if(idx < max_chars) {
			used_chars[idx] = 1;
		}
	}
	uint32_t chr_idx = 0;
	uint64_t* out_chars64 = (uint64_t*)out_charset;
	for(uint32_t i=0; i<max_chars; ++i) {
		uint32_t index = sums[i].index;
		if(used_chars[index] == 1) {
			out_chars64[chr_idx] = sums[i].bits;
			used_chars[index] = chr_idx++;
		} else {
			used_chars[index] = 0xffffffff;
		}
	}

	free(sums);

	for (uint32_t sp = 0, sn = sw * sh; sp < sn; ++sp) {
		uint32_t idx = screen[sp];

		screen[sp] = idx < max_chars ? used_chars[idx] : 0;
	}
	free(used_chars);

	return count;
}


// the work below was a horrible mistake, another AI setback. I should know by now not to trust it.

typedef struct {
	uint8_t palette[4];
	uint8_t num_colors;
	bool is_mc;
	uint8_t target_padded[10][10];
} CellContext;

typedef struct {
	uint8_t bytes[8];
	int *cell_indices;
	int cell_count;
	int cell_cap;
	double current_error;
} Cluster;

//static float color_dist[16][16];

static const uint8_t PERM4[24][4] = {
	{0,1,2,3},{0,1,3,2},{0,2,1,3},{0,2,3,1},{0,3,1,2},{0,3,2,1},
	{1,0,2,3},{1,0,3,2},{1,2,0,3},{1,2,3,0},{1,3,0,2},{1,3,2,0},
	{2,0,1,3},{2,0,3,1},{2,1,0,3},{2,1,3,0},{2,3,0,1},{2,3,1,0},
	{3,0,1,2},{3,0,2,1},{3,1,0,2},{3,1,2,0},{3,2,0,1},{3,2,1,0}
};
#if 0
static void init_c64_palette_distances(void) {
	static const uint8_t rgb[16][3] = {
		{0x00,0x00,0x00}, {0xFF,0xFF,0xFF}, {0x68,0x37,0x2B}, {0x70,0xA4,0xB2},
		{0x6F,0x3D,0x86}, {0x58,0x8D,0x43}, {0x35,0x28,0x79}, {0xB8,0xC7,0x6F},
		{0x6F,0x4F,0x25}, {0x43,0x39,0x00}, {0x9A,0x67,0x59}, {0x44,0x44,0x44},
		{0x6C,0x6C,0x6C}, {0x9A,0xD2,0x84}, {0x6C,0x5E,0xB5}, {0x95,0x95,0x95}
	};
	float yuv[16][3];
	for (int i = 0; i < 16; i++) {
		float r = rgb[i][0] / 255.0f;
		float g = rgb[i][1] / 255.0f;
		float b = rgb[i][2] / 255.0f;
		yuv[i][0] =  0.29900f * r + 0.58700f * g + 0.11400f * b;
		yuv[i][1] = -0.14713f * r - 0.28886f * g + 0.43600f * b;
		yuv[i][2] =  0.61500f * r - 0.51499f * g - 0.10001f * b;
	}
	for (int i = 0; i < 16; i++) {
		for (int j = 0; j < 16; j++) {
			float dy = (yuv[i][0] - yuv[j][0]) * 2.0f;
			float du = yuv[i][1] - yuv[j][1];
			float dv = yuv[i][2] - yuv[j][2];
			color_dist[i][j] = (dy * dy + du * du + dv * dv) * 255.0f;
		}
	}
}
#endif
static inline void RenderReduceChar(const uint8_t bytes[8], bool is_mc,
								   const uint8_t pal[4], uint8_t out[8][8]) {
	if (!is_mc) {
		for (int y = 0; y < 8; y++) {
			uint8_t row = bytes[y];
			for (int x = 0; x < 8; x++) {
				out[y][x] = pal[(row >> (7 - x)) & 1];
			}
		}
	} else {
		for (int y = 0; y < 8; y++) {
			uint8_t row = bytes[y];
			for (int x = 0; x < 4; x++) {
				uint8_t c = pal[(row >> (6 - x * 2)) & 3];
				out[y][x * 2]     = c;
				out[y][x * 2 + 1] = c;
			}
		}
	}
}

static void BuildCellContexts(
	int total_cells, const uint8_t *charset, const uint32_t *screen,
	const uint8_t *color_ram, const uint8_t *opt_c1, const uint8_t *opt_c2,
	const ReduceConfig *cfg, CellContext *cells)
{
	uint8_t (*raw_8x8)[8][8] = malloc(total_cells * sizeof(*raw_8x8));
	for (int i = 0; i < total_cells; i++) {
		uint8_t cram = color_ram ? color_ram[i] : 1;
		bool is_mc = (cfg->mode == MODE_MULTICOLOR) ||
					 (cfg->mode == MODE_MIXED && (cram & 0x08));
		cells[i].is_mc = is_mc;

		if (!is_mc) {
			cells[i].num_colors = 2;
			cells[i].palette[0] = (opt_c1 ? opt_c1[i] : cfg->shared_colors[0]) & 0x0F;
			cells[i].palette[1] = cram & (cfg->mode == MODE_MIXED ? 0x07 : 0x0F);
		} else {
			cells[i].num_colors = 4;
			cells[i].palette[0] = cfg->shared_colors[0] & 0x0F;
			cells[i].palette[1] = (opt_c1 ? opt_c1[i] : cfg->shared_colors[1]) & 0x0F;
			cells[i].palette[2] = (opt_c2 ? opt_c2[i] : cfg->shared_colors[2]) & 0x0F;
			cells[i].palette[3] = cram & (cfg->mode == MODE_MIXED ? 0x07 : 0x0F);
		}
		RenderReduceChar(&charset[screen[i] * 8], is_mc, cells[i].palette, raw_8x8[i]);
	}

	int w = cfg->width;
	int h = cfg->height;
	for (int cy = 0; cy < h; cy++) {
		for (int cx = 0; cx < w; cx++) {
			int idx = cy * w + cx;
			for (int py = -1; py <= 8; py++) {
				for (int px = -1; px <= 8; px++) {
					int gx = cx * 8 + px;
					int gy = cy * 8 + py;
					if (gx < 0) gx = 0;
					if (gy < 0) gy = 0;
					if (gx >= w * 8) gx = w * 8 - 1;
					if (gy >= h * 8) gy = h * 8 - 1;
					int n_idx = (gy / 8) * w + (gx / 8);
					cells[idx].target_padded[py + 1][px + 1] = raw_8x8[n_idx][gy % 8][gx % 8];
				}
			}
		}
	}
	free(raw_8x8);
}

static double CalculateBlurredError(const uint8_t cand_8x8[8][8],
								 const CellContext *cell, int dx, int dy) {
	static const float k[3][3] = {
		{1.0f/16, 2.0f/16, 1.0f/16},
		{2.0f/16, 4.0f/16, 2.0f/16},
		{1.0f/16, 2.0f/16, 1.0f/16}
	};
	double err = 0.0;
	const float* color_dist = GetColorDistFloat();
	for (int y = 0; y < 8; y++) {
		for (int x = 0; x < 8; x++) {
			int ty = y + 1 + dy;
			int tx = x + 1 + dx;
			uint8_t c_cand = cand_8x8[y][x];
			float pixel_err = 0.0f;
			for (int ky = -1; ky <= 1; ky++) {
				for (int kx = -1; kx <= 1; kx++) {
					uint8_t c_targ = cell->target_padded[ty + ky][tx + kx];
					pixel_err += k[ky + 1][kx + 1] * color_dist[c_cand + c_targ * 16];
				}
			}
			err += pixel_err;
		}
	}
	return err;
}

static double ScoreCandidateChar(const uint8_t bytes[8], const CellContext *cell,
								   const ReduceConfig *cfg,
								   int *best_dx, int *best_dy, uint8_t best_pal[4]) {
	double min_err = DBL_MAX;
	int num_perms = cfg->allow_color_swap ? (cell->is_mc ? 24 : 2) : 1;
	int d_min = cfg->allow_1px_shift ? -1 : 0;
	int d_max = cfg->allow_1px_shift ?  1 : 0;
	int dx_step = cell->is_mc ? 2 : 1;

	uint8_t cand_8x8[8][8];
	uint8_t test_pal[4];

	for (int p = 0; p < num_perms; p++) {
		/* In ECM mode, a swapped background (PERM4[1][0] == 1) must exist in $D021-$D024 */
		if (cfg->is_ecm && p == 1) {
			uint8_t new_bg = cell->palette[1];
			if (new_bg != cfg->shared_colors[0] && new_bg != cfg->shared_colors[1] &&
				new_bg != cfg->shared_colors[2] && new_bg != cfg->shared_colors[3]) {
				continue;
			}
		}
		for (int c = 0; c < cell->num_colors; c++) {
			test_pal[c] = cell->palette[PERM4[p][c]];
		}
		RenderReduceChar(bytes, cell->is_mc, test_pal, cand_8x8);

		for (int dy = d_min; dy <= d_max; dy++) {
			for (int dx = d_min * dx_step; dx <= d_max * dx_step; dx += dx_step) {
				double e = CalculateBlurredError(cand_8x8, cell, dx, dy);
				if (e < min_err) {
					min_err = e;
					if (best_dx) *best_dx = dx;
					if (best_dy) *best_dy = dy;
					if (best_pal) memcpy(best_pal, test_pal, 4);
				}
			}
		}
	}
	return min_err;
}


// ----------------


static double SynthOptimalChar(Cluster *cl, const CellContext *cells,
										   const ReduceConfig *cfg) {
	if (cl->cell_count == 0) return 0.0;

	int *dx = malloc(cl->cell_count * sizeof(int));
	int *dy = malloc(cl->cell_count * sizeof(int));
	uint8_t (*pals)[4] = malloc(cl->cell_count * sizeof(*pals));

	for (int i = 0; i < cl->cell_count; i++) {
		ScoreCandidateChar(cl->bytes, &cells[cl->cell_indices[i]], cfg, &dx[i], &dy[i], pals[i]);
	}

	const float* color_dist = GetColorDistFloat();

	for (int y = 0; y < 8; y++) {
		uint8_t best_byte = cl->bytes[y];
		double best_row_err = DBL_MAX;

		for (int b = 0; b < 256; b++) {
			double row_err = 0.0;
			for (int i = 0; i < cl->cell_count; i++) {
				const CellContext *cell = &cells[cl->cell_indices[i]];
				int ty = y + 1 + dy[i];

				if (!cell->is_mc) {
					for (int x = 0; x < 8; x++) {
						uint8_t c_cand = pals[i][(b >> (7 - x)) & 1];
						uint8_t c_targ = cell->target_padded[ty][x + 1 + dx[i]];
						row_err += color_dist[c_cand + c_targ * 16];
					}
				} else {
					for (int x = 0; x < 4; x++) {
						uint8_t c_cand = pals[i][(b >> (6 - x * 2)) & 3];
						uint8_t c_t0 = cell->target_padded[ty][x * 2 + 1 + dx[i]];
						uint8_t c_t1 = cell->target_padded[ty][x * 2 + 2 + dx[i]];
						row_err += color_dist[c_cand + c_t0 * 16] + color_dist[c_cand + c_t1 * 16];
					}
				}
				if (row_err >= best_row_err) break;
			}
			if (row_err < best_row_err) {
				best_row_err = row_err;
				best_byte = (uint8_t)b;
			}
		}
		cl->bytes[y] = best_byte;
	}

	double total_err = 0.0;
	for (int i = 0; i < cl->cell_count; i++) {
		total_err += ScoreCandidateChar(cl->bytes, &cells[cl->cell_indices[i]], cfg, NULL, NULL, NULL);
	}
	cl->current_error = total_err;

	free(dx);
	free(dy);
	free(pals);
	return total_err;
}

static void AddCharToCluster(Cluster *cl, int cell_idx) {
	if (cl->cell_count == cl->cell_cap) {
		int new_cell_cap = cl->cell_cap ? cl->cell_cap * 2 : 8;
		int* new_cell_indices = realloc(cl->cell_indices, new_cell_cap * sizeof(int));
		if (new_cell_indices == NULL) { return; }
		cl->cell_cap = new_cell_cap;
		cl->cell_indices = new_cell_indices;
	}
	cl->cell_indices[cl->cell_count++] = cell_idx;
}

static void FreeCluster(Cluster *cl) {
	free(cl->cell_indices);
	memset(cl, 0, sizeof(Cluster));
}

static int InitClustersFromScreen(int total_cells, const uint8_t *charset,
									 const uint32_t *screen, const CellContext *cells,
									 const ReduceConfig *cfg, Cluster *clusters) {
	int num_clusters = 0;
	for (int i = 0; i < total_cells; i++) {
		const uint8_t *tile = &charset[screen[i] * 8];
		int found = -1;
		for (int c = 0; c < num_clusters; c++) {
			if (memcmp(clusters[c].bytes, tile, 8) == 0) {
				found = c;
				break;
			}
		}
		if (found >= 0) {
			AddCharToCluster(&clusters[found], i);
		} else {
			memcpy(clusters[num_clusters].bytes, tile, 8);
			AddCharToCluster(&clusters[num_clusters], i);
			num_clusters++;
		}
	}
	for (int c = 0; c < num_clusters; c++) {
		SynthOptimalChar(&clusters[c], cells, cfg);
	}
	return num_clusters;
}

static void FindBestMergePair(const Cluster *clusters, int num_clusters,
								 const CellContext *cells, const ReduceConfig *cfg,
								 int *out_a, int *out_b) {
	int best_a = 0, best_b = 1;
	double best_delta = DBL_MAX;

	for (int a = 0; a < num_clusters; a++) {
		for (int b = a + 1; b < num_clusters; b++) {
			double err_using_a = 0.0;
			for (int i = 0; i < clusters[b].cell_count; i++) {
				err_using_a += ScoreCandidateChar(clusters[a].bytes,
					&cells[clusters[b].cell_indices[i]], cfg, NULL, NULL, NULL);
			}
			double total_a = clusters[a].current_error + err_using_a;

			double err_using_b = 0.0;
			for (int i = 0; i < clusters[a].cell_count; i++) {
				err_using_b += ScoreCandidateChar(clusters[b].bytes,
					&cells[clusters[a].cell_indices[i]], cfg, NULL, NULL, NULL);
			}
			double total_b = clusters[b].current_error + err_using_b;

			double merged_est = (total_a < total_b) ? total_a : total_b;
			double delta = merged_est - (clusters[a].current_error + clusters[b].current_error);

			if (delta < best_delta) {
				best_delta = delta;
				best_a = a;
				best_b = b;
			}
		}
	}
	*out_a = best_a;
	*out_b = best_b;
}

static void MergeClusters(Cluster *clusters, int *num_clusters, int a, int b,
						   const CellContext *cells, const ReduceConfig *cfg) {
	if (clusters[b].cell_count > clusters[a].cell_count) {
		memcpy(clusters[a].bytes, clusters[b].bytes, 8);
	}
	for (int i = 0; i < clusters[b].cell_count; i++) {
		AddCharToCluster(&clusters[a], clusters[b].cell_indices[i]);
	}
	SynthOptimalChar(&clusters[a], cells, cfg);

	FreeCluster(&clusters[b]);
	clusters[b] = clusters[*num_clusters - 1];
	memset(&clusters[*num_clusters - 1], 0, sizeof(Cluster));
	(*num_clusters)--;
}

static void RunLloydRefinement(Cluster *clusters, int num_clusters, int total_cells,
								 const CellContext *cells, const ReduceConfig *cfg) {
	for (int iter = 0; iter < cfg->lloyd_iterations; iter++) {
		for (int c = 0; c < num_clusters; c++) {
			clusters[c].cell_count = 0;
		}
		for (int i = 0; i < total_cells; i++) {
			int best_c = 0;
			double best_err = DBL_MAX;
			for (int c = 0; c < num_clusters; c++) {
				double e = ScoreCandidateChar(clusters[c].bytes, &cells[i], cfg, NULL, NULL, NULL);
				if (e < best_err) {
					best_err = e;
					best_c = c;
				}
			}
			AddCharToCluster(&clusters[best_c], i);
		}
		for (int c = 0; c < num_clusters; c++) {
			if (clusters[c].cell_count > 0) {
				SynthOptimalChar(&clusters[c], cells, cfg);
			}
		}
	}
}

static int WriteReducedOutput(const Cluster *clusters, int num_clusters,
								const CellContext *cells, const ReduceConfig *cfg,
								uint32_t *screen, uint8_t *color_ram,
								uint8_t *opt_c1, uint8_t *opt_c2, uint8_t *out_charset) {
	int out_count = 0;
	for (int c = 0; c < num_clusters; c++) {
		if (clusters[c].cell_count == 0) continue;
		memcpy(&out_charset[out_count * 8], clusters[c].bytes, 8);

		for (int i = 0; i < clusters[c].cell_count; i++) {
			int cell_idx = clusters[c].cell_indices[i];
			uint8_t final_pal[4];
			ScoreCandidateChar(clusters[c].bytes, &cells[cell_idx], cfg, NULL, NULL, final_pal);

			screen[cell_idx] = (uint32_t)out_count;

			if (cfg->allow_color_swap) {
				if (!cells[cell_idx].is_mc) {
					if (opt_c1) opt_c1[cell_idx] = final_pal[0];
					if (color_ram) {
						uint8_t hi = (cfg->mode == MODE_MIXED) ? (color_ram[cell_idx] & 0x08) : 0;
						color_ram[cell_idx] = hi | (final_pal[1] & 0x0F);
					}
				} else {
					if (opt_c1) opt_c1[cell_idx] = final_pal[1];
					if (opt_c2) opt_c2[cell_idx] = final_pal[2];
					if (color_ram) {
						uint8_t hi = (cfg->mode == MODE_MIXED) ? 0x08 : 0;
						color_ram[cell_idx] = hi | (final_pal[3] & 0x07);
					}
				}
			}
		}
		out_count++;
	}
	return out_count;
}

int ReduceChars(
	const uint8_t *charset,
	uint32_t *screen,
	uint8_t *color_ram,
	uint8_t *opt_color1,
	uint8_t *opt_color2,
	const ReduceConfig *cfg,
	uint8_t *out_charset)
{
	int total_cells = cfg->width * cfg->height;
	if (total_cells <= 0 || cfg->target_chars <= 0) return 0;

	CellContext *cells = calloc(total_cells, sizeof(CellContext));
	BuildCellContexts(total_cells, charset, screen, color_ram,
						opt_color1, opt_color2, cfg, cells);

	Cluster *clusters = calloc(total_cells, sizeof(Cluster));
	int num_clusters = InitClustersFromScreen(total_cells, charset, screen,
												 cells, cfg, clusters);

	while (num_clusters > cfg->target_chars) {
		int a = 0, b = 1;
		FindBestMergePair(clusters, num_clusters, cells, cfg, &a, &b);
		MergeClusters(clusters, &num_clusters, a, b, cells, cfg);
	}

	RunLloydRefinement(clusters, num_clusters, total_cells, cells, cfg);

	int out_count = WriteReducedOutput(clusters, num_clusters, cells, cfg,
										 screen, color_ram, opt_color1, opt_color2,
										 out_charset);

	for (int c = 0; c < num_clusters; c++) {
		FreeCluster(&clusters[c]);
	}
	free(clusters);
	free(cells);
	return out_count;
}

// --- how to handle ECBM ---
#if 0
/* Example: Pre-unpacking and post-packing an ECM screen */
uint8_t ecm_bg_regs[4] = { 0, 6, 11, 12 }; /* $D021..$D024 */
uint8_t orig_bg_bits[1000];
uint8_t cell_bg_color[1000];

for (int i = 0; i < 1000; i++) {
	uint8_t bg_sel = (raw_screen[i] >> 6) & 3;
	orig_bg_bits[i] = bg_sel << 6;
	cell_bg_color[i] = ecm_bg_regs[bg_sel];
	unpacked_screen[i] = raw_screen[i] & 0x3F; /* Strip bits 6-7 */
}

ReduceConfig cfg = {
	.width = 40, .height = 25,
	.target_chars = 64,
	.mode = MODE_HIRES,
	.allow_1px_shift = true,
	.allow_color_swap = false, /* Keep bg restricted to $D021-$D024 */
	.lloyd_iterations = 4
};

reduce_c64_characters(charset, unpacked_screen, color_ram,
					  cell_bg_color, NULL, &cfg, out_charset);

/* Re-pack into 8-bit C64 screen codes */
for (int i = 0; i < 1000; i++) {
	final_screen[i] = (uint8_t)(unpacked_screen[i] | orig_bg_bits[i]);
}
#endif

// --- Handle color inversion for ECM safely ---

/*
In ReduceConfig, add bool is_ecm; and uint8_t d024;. In score_candidate_cell(), when p == 1 (the foreground/background swap in Hi-Res), simply skip the permutation if the new background color (cell->palette) isn't one of the 4 global ECM registers (d021–d024):
*/
#if 0
for (int p = 0; p < num_perms; p++) {
	/* In ECM mode, a swapped background (PERM4[1][0] == 1) must exist in $D021-$D024 */
	if (cfg->is_ecm && p == 1) {
		uint8_t new_bg = cell->palette[1];
		if (new_bg != cfg->d021 && new_bg != cfg->d022 &&
			new_bg != cfg->d023 && new_bg != cfg->d024) {
			continue;
		}
	}
	/* ... existing permutation rendering & shift loop ... */
}
#endif
