/*
 * Derived from glaucusec/4barcode-macos-driver at 197c300.
 * Copyright (c) 2026 4BARCODE macOS Driver contributors
 * Copyright (c) 2026 4B-2054L driver contributors
 * SPDX-License-Identifier: MIT
 */
#include <cups/cups.h>
#include <cups/ppd.h>
#include <cups/raster.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#define DRIVER_VERSION "0.1.0"
#define MAX_WIDTH 864u
#define MAX_HEIGHT 18270u

typedef enum { THRESHOLD, ORDERED, FLOYD } dither_t;
typedef struct {
  int speed, density, gap, copies, media;
  bool mirror, negative, rotate;
  dither_t dither;
} settings_t;

static void errorf(const char *message) {
  fprintf(stderr, "ERROR: 4B-2054L: %s\n", message);
}

static bool integer(const char *value, int low, int high, int *out) {
  if (!value || !*value) return false;
  errno = 0;
  char *end;
  long number = strtol(value, &end, 10);
  if (errno || *end || number < low || number > high) return false;
  *out = (int)number;
  return true;
}

static const char *option(int count, cups_option_t *options, ppd_file_t *ppd,
                          const char *key, const char *fallback) {
  const char *value = cupsGetOption(key, count, options);
  if (value) return value;
  ppd_choice_t *choice = ppd ? ppdFindMarkedChoice(ppd, key) : NULL;
  return choice ? choice->choice : fallback;
}

static bool choice(const char *value, const char *const *choices, int count,
                   int *out) {
  for (int i = 0; i < count; ++i) {
    if (strcasecmp(value, choices[i]) == 0) {
      *out = i;
      return true;
    }
  }
  return false;
}

static bool parse_settings(const char *text, const char *copies, settings_t *s) {
  *s = (settings_t){0};
  cups_option_t *options = NULL;
  int count = cupsParseOptions(text, 0, &options);
  const char *path = getenv("PPD");
  ppd_file_t *ppd = path ? ppdOpenFile(path) : NULL;
  if (path && !ppd) {
    errorf("unable to open the PPD specified by CUPS");
    cupsFreeOptions(count, options);
    return false;
  }
  if (ppd) ppdMarkDefaults(ppd);
  static const char *const media[] = {"LabelGaps", "LabelMark", "Continue"};
  static const char *const origins[] = {"Default", "Rotation180"};
  static const char *const booleans[] = {"False", "True"};
  static const char *const dithers[] = {"None", "Ordered", "FloydSteinberg"};
  int mirror = 0, negative = 0, rotate = 0, dither = 0;
#define OPT(key, fallback) option(count, options, ppd, key, fallback)
  bool ok =
      integer(copies, 1, 999, &s->copies) &&
      integer(OPT("PrintSpeed", "4"), 2, 6, &s->speed) &&
      integer(OPT("Darkness", "8"), 0, 15, &s->density) &&
      integer(OPT("GapsHeight", "3"), 0, 10, &s->gap) &&
      choice(OPT("PaperType", "LabelGaps"), media, 3, &s->media) &&
      choice(OPT("Origin", "Default"), origins, 2, &rotate) &&
      choice(OPT("MirrorImage", "False"), booleans, 2, &mirror) &&
      choice(OPT("NegativeImage", "False"), booleans, 2, &negative) &&
      choice(OPT("HalftoneType", "None"), dithers, 3, &dither);
#undef OPT
  s->mirror = mirror != 0;
  s->negative = negative != 0;
  s->rotate = rotate != 0;
  s->dither = (dither_t)dither;
  if (ppd) ppdClose(ppd);
  cupsFreeOptions(count, options);
  if (!ok) errorf("invalid copies or driver option (see README for supported values)");
  return ok;
}

static bool valid_layout(const cups_page_header2_t *h) {
  if (!h->cupsWidth || h->cupsWidth > MAX_WIDTH ||
      !h->cupsHeight || h->cupsHeight > MAX_HEIGHT ||
      h->HWResolution[0] != 203 || h->HWResolution[1] != 203 ||
      h->cupsColorOrder != CUPS_ORDER_CHUNKED || h->NumCopies > 999)
    return false;
  unsigned colors;
  switch (h->cupsColorSpace) {
    case CUPS_CSPACE_K:
    case CUPS_CSPACE_W:
    case CUPS_CSPACE_SW:
    case CUPS_CSPACE_WHITE:
      colors = 1;
      break;
    case CUPS_CSPACE_RGB:
    case CUPS_CSPACE_SRGB:
    case CUPS_CSPACE_ADOBERGB:
      colors = 3;
      break;
    case CUPS_CSPACE_RGBA:
    case CUPS_CSPACE_CMYK:
      colors = 4;
      break;
    default:
      return false;
  }
  if (h->cupsNumColors != colors) return false;
  if (!((colors == 1 && h->cupsBitsPerColor == 1 && h->cupsBitsPerPixel == 1) ||
        (h->cupsBitsPerColor == 8 && h->cupsBitsPerPixel == 8 * colors)))
    return false;
  unsigned minimum = (h->cupsWidth * h->cupsBitsPerPixel + 7) / 8;
  return h->cupsBytesPerLine >= minimum &&
         h->cupsBytesPerLine <= minimum + 65536;
}

static uint8_t rgb_luma(unsigned r, unsigned g, unsigned b) {
  return (uint8_t)((77 * r + 150 * g + 29 * b) >> 8);
}

static uint8_t luminance(const uint8_t *pixel, cups_cspace_t space) {
  if (space == CUPS_CSPACE_K) return (uint8_t)(255 - pixel[0]);
  if (space == CUPS_CSPACE_W || space == CUPS_CSPACE_SW ||
      space == CUPS_CSPACE_WHITE) return pixel[0];
  if (space == CUPS_CSPACE_CMYK) {
    unsigned c = pixel[0] + pixel[3], m = pixel[1] + pixel[3];
    unsigned y = pixel[2] + pixel[3];
    return rgb_luma(c > 255 ? 0 : 255 - c, m > 255 ? 0 : 255 - m,
                    y > 255 ? 0 : 255 - y);
  }
  uint8_t gray = rgb_luma(pixel[0], pixel[1], pixel[2]);
  if (space == CUPS_CSPACE_RGBA)
    gray = (uint8_t)((gray * pixel[3] + 255u * (255u - pixel[3])) / 255u);
  return gray;
}

static int clamp(int value) {
  return value < 0 ? 0 : (value > 255 ? 255 : value);
}

static bool threshold_page(const uint8_t *luma, uint8_t *bits, unsigned width,
                           unsigned height, dither_t mode, bool negative) {
  static const uint8_t bayer[4][4] = {
      {15, 135, 45, 165}, {195, 75, 225, 105},
      {60, 180, 30, 150}, {240, 120, 210, 90}};
  int *errors = NULL, *next = NULL;
  if (mode == FLOYD) {
    errors = calloc(width + 2, sizeof(int));
    next = calloc(width + 2, sizeof(int));
    if (!errors || !next) {
      errorf("out of memory for Floyd-Steinberg dithering");
      free(errors);
      free(next);
      return false;
    }
  }
  for (unsigned y = 0; y < height; ++y) {
    if (mode == FLOYD) memset(next, 0, (width + 2) * sizeof(int));
    for (unsigned x = 0; x < width; ++x) {
      int value = luma[(size_t)y * width + x];
      int cut = mode == ORDERED ? bayer[y % 4][x % 4] : 128;
      if (mode == FLOYD) value = clamp(value + errors[x + 1] / 16);
      bool black = value < cut;
      if (black != negative)
        bits[(size_t)y * ((width + 7) / 8) + x / 8] |= (uint8_t)(0x80u >> (x % 8));
      if (mode == FLOYD) {
        int error = value - (black ? 0 : 255);
        errors[x + 2] += error * 7;
        next[x] += error * 3;
        next[x + 1] += error * 5;
        next[x + 2] += error;
      }
    }
    if (mode == FLOYD) {
      int *swap = errors;
      errors = next;
      next = swap;
    }
  }
  free(errors);
  free(next);
  return true;
}

static void transform_bitmap(const uint8_t *source, uint8_t *dest,
                             unsigned width, unsigned height,
                             bool mirror, bool rotate) {
  size_t stride = (width + 7) / 8;
  for (unsigned y = 0; y < height; ++y) {
    for (unsigned x = 0; x < width; ++x) {
      if (!(source[(size_t)y * stride + x / 8] & (0x80u >> (x % 8)))) continue;
      unsigned ox = mirror ? width - 1 - x : x;
      unsigned oy = y;
      if (rotate) {
        ox = width - 1 - ox;
        oy = height - 1 - y;
      }
      dest[(size_t)oy * stride + ox / 8] &= (uint8_t)~(0x80u >> (ox % 8));
    }
  }
}

static int process_page(cups_raster_t *raster, const cups_page_header2_t *h,
                        const settings_t *s) {
  if (!valid_layout(h)) {
    errorf("unsupported raster layout, dimensions, resolution, or copy count");
    return 1;
  }
  unsigned width = h->cupsWidth, height = h->cupsHeight;
  size_t stride = (width + 7) / 8;
  double width_mm = width * 25.4 / 203, height_mm = height * 25.4 / 203;
  /* Physical media dimensions need not equal byte-padded bitmap dimensions. */
  if (h->cupsPageSize[0] != 0 || h->cupsPageSize[1] != 0) {
    width_mm = h->cupsPageSize[0] * 25.4 / 72;
    height_mm = h->cupsPageSize[1] * 25.4 / 72;
  } else if (h->PageSize[0] || h->PageSize[1]) {
    width_mm = h->PageSize[0] * 25.4 / 72;
    height_mm = h->PageSize[1] * 25.4 / 72;
  }
  if (!isfinite(width_mm) || !isfinite(height_mm) ||
      width_mm <= 0 || width_mm > 108.01 ||
      height_mm <= 0 || height_mm > 2286.01) {
    errorf("invalid physical media dimensions");
    return 1;
  }
  uint8_t *row = malloc(h->cupsBytesPerLine);
  uint8_t *luma = malloc((size_t)width * height);
  uint8_t *bits = calloc(stride, height);
  uint8_t *out = malloc(stride * height);
  int result = 1;
  if (!row || !luma || !bits || !out) {
    errorf("out of memory");
    goto done;
  }
  for (unsigned y = 0; y < height; ++y) {
    if (cupsRasterReadPixels(raster, row, h->cupsBytesPerLine) != h->cupsBytesPerLine) {
      errorf("truncated raster page");
      goto done;
    }
    for (unsigned x = 0; x < width; ++x) {
      if (h->cupsBitsPerPixel == 1) {
        bool set = (row[x / 8] & (0x80u >> (x % 8))) != 0;
        luma[(size_t)y * width + x] =
            (set != (h->cupsColorSpace == CUPS_CSPACE_K)) ? 255 : 0;
      } else {
        luma[(size_t)y * width + x] =
            luminance(row + x * (h->cupsBitsPerPixel / 8), h->cupsColorSpace);
      }
    }
  }
  if (!threshold_page(luma, bits, width, height, s->dither, s->negative)) goto done;
  memset(out, 255, stride * height);
  transform_bitmap(bits, out, width, height, s->mirror, s->rotate);
  printf("SIZE %.3f mm,%.3f mm\r\n", width_mm, height_mm);
  if (s->media == 1) printf("BLINE %d mm,0 mm\r\n", s->gap);
  else printf("GAP %d mm,0 mm\r\n", s->media == 2 ? 0 : s->gap);
  printf("REFERENCE 0,0\r\nDIRECTION 0,0\r\nSPEED %d\r\nDENSITY %d\r\nCLS\r\n",
         s->speed, s->density);
  printf("BITMAP 0,0,%zu,%u,1,", stride, height);
  if (fwrite(out, stride, height, stdout) != height) {
    errorf("failed writing TSPL bitmap");
    goto done;
  }
  /* The renderer can expand copies to pages and leave argv[4] unchanged. */
  printf("\r\nPRINT %u,1\r\n", h->NumCopies ? h->NumCopies : (unsigned)s->copies);
  if (fflush(stdout) != 0) {
    errorf("failed flushing TSPL output");
    goto done;
  }
  result = 0;
done:
  free(row);
  free(luma);
  free(bits);
  free(out);
  return result;
}

int main(int argc, char **argv) {
  if (argc == 2 && strcmp(argv[1], "--version") == 0) {
    puts("rasterto2054l " DRIVER_VERSION);
    return 0;
  }
  if (argc != 6 && argc != 7) {
    fprintf(stderr, "Usage: %s job-id user title copies options [raster-file]\n", argv[0]);
    return 1;
  }
  signal(SIGPIPE, SIG_IGN);
  settings_t settings;
  if (!parse_settings(argv[5], argv[4], &settings)) return 1;
  int fd = argc == 7 ? open(argv[6], O_RDONLY) : STDIN_FILENO;
  if (fd < 0) {
    fprintf(stderr, "ERROR: 4B-2054L: open: %s\n", strerror(errno));
    return 1;
  }
  cups_raster_t *raster = cupsRasterOpen(fd, CUPS_RASTER_READ);
  if (!raster) {
    errorf("unable to open CUPS raster stream");
    if (fd != STDIN_FILENO) close(fd);
    return 1;
  }
  cups_page_header2_t header;
  unsigned pages = 0;
  int result = 0;
  while (cupsRasterReadHeader2(raster, &header)) {
    if (process_page(raster, &header, &settings) != 0) {
      result = 1;
      break;
    }
    fprintf(stderr, "PAGE: %u %u\n", ++pages,
            header.NumCopies ? header.NumCopies : (unsigned)settings.copies);
  }
  if (!pages && !result) {
    errorf("input contained no complete raster pages");
    result = 1;
  }
  if (!result) fprintf(stderr, "INFO: 4B-2054L: converted %u raster pages\n", pages);
  cupsRasterClose(raster);
  if (fd != STDIN_FILENO && close(fd) != 0) {
    errorf("failed closing raster input");
    result = 1;
  }
  return result;
}
