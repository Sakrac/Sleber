#include "c64_data.h"
#include "sleber.h"
#include "Edit.h"
#include "gpx_load.h"

typedef union {
	uint8_t bytes[63];
	uint64_t unit[8];
} C64Sprite;

typedef struct {
	int8_t color[4];
} CharColors;

typedef struct {
	C64Char* chars;
	int numChars;
} C64CharData;

CharColors C64CharColor(const uint8_t* pixels, const uint8_t* types, int stride) {
	CharColors charColors = {{-1, -1, -1, -1}};
	for(int y = 0; y < 8; y++) {
		for(int x = 0; x < 8; x++) {
			uint8_t type = *types++;
			if (type >= 4 ||charColors.color[type] != -1) {
				++pixels;
			} else {
				charColors.color[type] = *pixels++;
			}
		}
		types += stride-8;
		pixels += stride-8;
	}
	return charColors;
}

int CountC64Chars(const uint8_t* types, int width, int height, int stride, bool invertable) {
	int charsWide = width / 8;
	int charsHigh = height / 8;
	int numChars = charsWide * charsHigh;
	C64Char *chars = (C64Char*)malloc(numChars * sizeof(C64Char));
	if (!chars) { return 0; }
	int uniqueChars = 0;
	const uint8_t* t = types;
	for(int y = 0; y < charsHigh; y++) {
		for(int x = 0; x < charsWide; x++) {
			const uint8_t *row = t;
			C64Char current = { 0 };
			for(int py=0; py<8; py++) {
				uint8_t b = 0;
				for(int px=0; px<8; px++) {
					b |= (*row++ & 1) << (7 - px);
				}
				current.bytes[py] = b;
				row += stride - 8;
			}
			t += 8;
			bool match = false;
			uint64_t inv_chk = invertable ? ~current.unit : current.unit;
			for (int u = 0; u < uniqueChars; u++) {
				uint64_t cmp = chars[u].unit;
				if (current.unit == cmp || inv_chk == cmp) {
					match = true;
					break;
				}
			}
			if (!match) {
				chars[uniqueChars] = current;
				++uniqueChars;
			}
		}
		t += stride * 8 - charsWide * 8;
	}
	free(chars);
	return uniqueChars;
}

C64CharData CreateC64SingleColorData(const uint8_t* types, int width, int height) {
	int charsWide = width / 8;
	int charsHigh = height / 8;
	int numChars = charsWide * charsHigh;
	C64Char *chars = (C64Char*)malloc(numChars * sizeof(C64Char));
	if (!chars) { return (C64CharData) { 0 }; }

	C64Char *ch = chars;
	for(int y = 0; y < charsHigh; y++) {
		const uint8_t *t = types + y * width * 8;
		for(int x = 0; x < charsWide; x++) {
			const uint8_t *row = t;
			for(int py=0; py<8; py++) {
				uint8_t b = 0;
				for(int px=0; px<8; px++) {
					b |= (*row++ & 1) << (7 - px);
				}
				ch->bytes[py] = b;
				row += width-8;
			}
			t += 8;
			ch++;
		}
	}
	return (C64CharData){chars, numChars};
}

C64CharData CreateC64MultiColorData(const uint8_t* types, int width, int height) {
	int charsWide = width / 8;
	int charsHigh = height / 8;
	int numChars = charsWide * charsHigh;
	C64Char* chars = (C64Char*)malloc(numChars * sizeof(C64Char));
	if (!chars) { return (C64CharData) { 0 }; }

	C64Char* ch = chars;
	for (int y = 0; y < charsHigh; y++) {
		const uint8_t* t = types + y * width * 8;
		for (int x = 0; x < charsWide; x++) {
			const uint8_t* row = t;
			for (int py = 0; py < 8; py++) {
				uint8_t b = 0;
				for (int px = 0; px < 8; px+=2) {
					b |= (*row & 3) << (6 - px);
					row += 2;
				}
				ch->bytes[py] = b;
				row += width - 8;
			}
			t += 8;
			ch++;
		}
	}
	return (C64CharData) { chars, numChars };
}

C64CharData CreateC64MixedCharData(const uint8_t* types, int width, int height) {
	int charsWide = width / 8;
	int charsHigh = height / 8;
	int numChars = charsWide * charsHigh;
	C64Char *chars = (C64Char*)malloc(numChars * sizeof(C64Char));
	if (!chars) { return (C64CharData) { 0 }; }
	C64Char *ch = chars;
	for(int y = 0; y < charsHigh; y++) {
		const uint8_t *t = types + y * width * 8;
		for(int x = 0; x < charsWide; x++) {
			const uint8_t *row = t;
			bool multiColor = false;
			for(int py=0; py<8 && !multiColor; py++) {
				for(int px=0; px<8; px++) {
					if (row[px]>1) {
						multiColor = true;
						break;
					}
				}
				row += width;
			}
			row = t;
			if(multiColor) {
				for(int py=0; py<8; py++) {
					uint8_t b = 0;
					for(int px=0; px<8; px+=2) {
						b |= (row[px] & 3) << (6 - px);
					}
					ch->bytes[py] = b;
					row += width;
				}
			} else {
				for(int py=0; py<8; py++) {
					uint8_t b = 0;
					for(int px=0; px<8; px++) {
						b |= (row[px] & 1) << (7 - px);
					}
					ch->bytes[py] = b;
					row += width;
				}
			}
			t += 8;
			ch++;
		}
	}
	return (C64CharData){chars, numChars};
}

C64ExportData BuildC64BitmapData(const uint8_t* pixels, const uint8_t* types, int width, int height) {
	(void)pixels;
	C64ExportData data = {0};
	data.chars = (C64Char*)malloc((width / 8) * (height / 8) * sizeof(C64Char));
	if (!data.chars) { return data; }
	data.numChars = (width / 8) * (height / 8);
	data.screen = (uint8_t*)calloc(data.numChars, sizeof(uint8_t));
	data.charsWide = width / 8;
	data.charsHigh = height / 8;

	const uint8_t* row = types;
	for(int y = 0; y < data.charsHigh; y++) {
		for(int x = 0; x < data.charsWide; x++) {
			const uint8_t* col = row + x * 8;
			C64Char current = { 0 };
			struct CellCols cols = GetCellColsAtBuf(pixels, types, width, height, x * 8, y * 8);
			data.screen[x + y * data.charsWide] = (cols.bg & 0xf) | ((cols.fg & 0xf) << 4);
			for(int py=0; py<8; py++) {
				uint8_t b = 0;
				for(int px=0; px<8; px++) {
					b = (b << 1) | (col[px] & 1);
				}
				current.bytes[py] = b;
				col += width;
			}
			data.chars[y * data.charsWide + x] = current;
		}
		row += width * 8;
	}
	
	return data;
}

static C64ExportData BuildC64BitmapMCData(const uint8_t* pixels, const uint8_t* types, int width, int height) {
	C64ExportData data = {0};
	data.charsWide = width / 8;
	data.charsHigh = height / 8;
	data.numChars = data.charsWide * data.charsHigh;
	data.chars = (C64Char*)malloc(data.numChars * sizeof(C64Char));
	data.screen = (uint8_t*)malloc(data.numChars);
	data.colors = (uint8_t*)malloc(data.numChars);
	if (!data.chars || !data.screen || !data.colors) {
		FreeC64CharData(data);
		return (C64ExportData){0};
	}

	static const uint8_t rebit[4] = { 0, 3, 1, 2 };
	for (int y = 0; y < data.charsHigh; y++) {
		for (int x = 0; x < data.charsWide; x++) {
			const uint8_t* row = types + y * width * 8 + x * 8;
			C64Char* current = &data.chars[y * data.charsWide + x];
			struct CellColsMC cols = GetCellColsMCFromBuf(pixels, types, width, height, x * 8, y * 8);
			for (int py = 0; py < 8; py++) {
				uint8_t bits = 0;
				for (int px = 0; px < 8; px += 2) {
					bits = (uint8_t)((bits << 2) | rebit[row[px] & 3]);
				}
				current->bytes[py] = bits;
				row += width;
			}
			if (cols.m0 == 0xff && cols.m1 != 0xff) { cols.m0 = cols.m1; }
			if (cols.m0 != 0xff && cols.m1 == 0xff) { cols.m1 = cols.m0; }
			data.colors[y * data.charsWide + x] = cols.fg & 0xf;
			data.screen[y * data.charsWide + x] = (cols.m1 & 0xf) | ((cols.m0 & 0xf) << 4);
		}
	}
	return data;
}

typedef C64CharData (*C64CharDataCreator)(const uint8_t*, int, int);

static C64ExportData BuildC64CharModeData(const uint8_t* pixels, const uint8_t* types,
	int width, int height, bool screen8bit, C64CharDataCreator createData) {
	C64CharData data = createData(types, width, height);
	if (!data.chars) { return (C64ExportData){0}; }

	C64Char* unique = (C64Char*)malloc(data.numChars * sizeof(C64Char));
	uint32_t* screen = (uint32_t*)malloc(data.numChars * sizeof(uint32_t));
	uint8_t* colors = (uint8_t*)malloc(data.numChars);
	if (!unique || !screen || !colors) {
		free(data.chars);
		free(unique);
		free(screen);
		free(colors);
		return (C64ExportData){0};
	}

	int charsWide = width / 8;
	uint32_t uniqueChars = 0;
	for (int c = 0; c < data.numChars; c++) {
		uint64_t current = data.chars[c].unit;
		uint32_t match = uniqueChars;
		for (uint32_t u = 0; u < uniqueChars; u++) {
			if (unique[u].unit == current) {
				match = u;
				break;
			}
		}
		screen[c] = match;
		if (match == uniqueChars) {
			unique[uniqueChars++].unit = current;
		}

		int offset = (c / charsWide) * 8 * width + (c % charsWide) * 8;
		CharColors charColors = C64CharColor(pixels + offset, types + offset, width);
		colors[c] = charColors.color[1];
	}
	free(data.chars);

	if (screen8bit) {
		uint8_t* screen8 = (uint8_t*)malloc(data.numChars);
		if (!screen8) {
			free(unique);
			free(screen);
			free(colors);
			return (C64ExportData){0};
		}
		for (int i = 0; i < data.numChars; i++) {
			screen8[i] = (uint8_t)screen[i];
		}
		free(screen);
		return (C64ExportData){
			.chars = unique, .screen = screen8, .colors = colors,
			.numChars = uniqueChars, .screenSize = uniqueChars,
			.charsWide = charsWide, .charsHigh = height / 8
		};
	}

	return (C64ExportData){
		.chars = unique, .screen32 = screen, .colors = colors,
		.numChars = uniqueChars, .screenSize = uniqueChars,
		.charsWide = charsWide, .charsHigh = height / 8
	};
}

C64ExportData CreateC64CharData(uint8_t mode, const uint8_t* pixels, const uint8_t* types, int width, int height, bool screen8bit) {
	switch(mode) {
		case SCREEN_MODE_CHAR:
			return BuildC64CharModeData(pixels, types, width, height, screen8bit, CreateC64SingleColorData);
		case SCREEN_MODE_CHAR_MIXED:
			return BuildC64CharModeData(pixels, types, width, height, screen8bit, CreateC64MixedCharData);
		case SCREEN_MODE_CHAR_MULTICOLOR:
			return BuildC64CharModeData(pixels, types, width, height, screen8bit, CreateC64MultiColorData);
		case SCREEN_MODE_BITMAP:
			return BuildC64BitmapData(pixels, types, width, height);
		case SCREEN_MODE_BITMAP_MULTICOLOR:
			return BuildC64BitmapMCData(pixels, types, width, height);
		default:
			break;
	}
	return (C64ExportData) { 0 };
}

void FreeC64CharData(C64ExportData data) {
	if (data.chars) { free(data.chars); }
	if (data.screen) { free(data.screen); }
	if (data.colors) { free(data.colors); }
}