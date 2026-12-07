#ifndef C64_CHAR_REDUCE_H
#define C64_CHAR_REDUCE_H

#include <stdint.h>
#include <stdbool.h>

typedef enum {
    MODE_HIRES      = 0, /* Pure 8x8 1bpp */
    MODE_MULTICOLOR = 1, /* Pure 4x8 2bpp */
    MODE_MIXED      = 2  /* C64 $D016 bit 4: Color RAM bit 3 selects 1bpp vs 2bpp */
} CharColorMode;

typedef struct {
    int width;                  /* Screen width in chars (e.g., 40) */
    int height;                 /* Screen height in chars (e.g., 25) */
    int target_chars;           /* Target unique character count (e.g., 256 or 64) */
    CharColorMode mode;         /* HIRES, MULTICOLOR, or MIXED */
    uint8_t shared_colors[4];
    bool allow_1px_shift;       /* Allow dx,dy in {-1, 0, 1} during matching */
    bool allow_color_swap;      /* Allow permuting cell colors (for bitmap modes) */
    bool is_ecm;                /* Enable ECM mode (swapped background must exist in $D021-$D024) */
    int lloyd_iterations;       /* Post-merge refinement passes (e.g., 4) */
} ReduceConfig;

int CharReduce2(const uint8_t* charset, uint32_t* screen, uint8_t* color_ram, uint8_t* opt_color1, uint8_t* opt_color2, const ReduceConfig* cfg, uint8_t* out_charset);
int ReduceChars(const uint8_t* charset, uint32_t* screen, uint8_t* color_ram,
	uint8_t* opt_color1, uint8_t* opt_color2, const ReduceConfig* cfg, uint8_t* out_charset);

#endif
