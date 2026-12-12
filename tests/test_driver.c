#include <cups/raster.h>
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static unsigned checks;
#define CHECK(condition) do { ++checks; if (!(condition)) { \
  fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); exit(1); } } while (0)

typedef struct {
  int status;
  unsigned char *data;
  size_t size;
  char *errors;
} result_t;

static cups_page_header2_t header(unsigned width, unsigned height,
                                  cups_cspace_t space, unsigned bpc) {
  cups_page_header2_t h = {0};
  h.HWResolution[0] = h.HWResolution[1] = 203;
  h.cupsWidth = width;
  h.cupsHeight = height;
  h.cupsColorSpace = space;
  h.cupsNumColors = space == CUPS_CSPACE_RGB ? 3 :
                    (space == CUPS_CSPACE_CMYK || space == CUPS_CSPACE_RGBA ? 4 : 1);
  h.cupsBitsPerColor = bpc;
  h.cupsBitsPerPixel = bpc * h.cupsNumColors;
  h.cupsBytesPerLine = (width * h.cupsBitsPerPixel + 7) / 8;
  h.cupsColorOrder = CUPS_ORDER_CHUNKED;
  h.NumCopies = 1;
  return h;
}

static void fixture(const char *path, cups_page_header2_t h, unsigned pages,
                    const unsigned char *pixels, bool compressed) {
  int fd = open(path, O_CREAT | O_TRUNC | O_WRONLY, 0600);
  CHECK(fd >= 0);
  cups_raster_t *r = cupsRasterOpen(fd, compressed ?
                                   CUPS_RASTER_WRITE_COMPRESSED : CUPS_RASTER_WRITE);
  CHECK(r != NULL);
  for (unsigned p = 0; p < pages; ++p) {
    CHECK(cupsRasterWriteHeader2(r, &h));
    for (unsigned y = 0; y < h.cupsHeight; ++y)
      CHECK(cupsRasterWritePixels(r, (unsigned char *)pixels +
                                  (size_t)y * h.cupsBytesPerLine,
                                  h.cupsBytesPerLine) == h.cupsBytesPerLine);
  }
  cupsRasterClose(r);
  CHECK(close(fd) == 0);
}

static unsigned char *contents(FILE *file, size_t *size) {
  CHECK(fseek(file, 0, SEEK_END) == 0);
  long length = ftell(file);
  CHECK(length >= 0);
  CHECK(fseek(file, 0, SEEK_SET) == 0);
  unsigned char *data = calloc((size_t)length + 1, 1);
  CHECK(data != NULL);
  CHECK(fread(data, 1, (size_t)length, file) == (size_t)length);
  *size = (size_t)length;
  return data;
}

static result_t run(const char *filter, const char *path, const char *copies,
                    const char *options, const char *ppd, bool stdin_input,
                    bool broken_output) {
  FILE *output = tmpfile(), *errors = tmpfile();
  CHECK(output && errors);
  pid_t pid = fork();
  CHECK(pid >= 0);
  if (!pid) {
    if (ppd) setenv("PPD", ppd, 1);
    else unsetenv("PPD");
    if (dup2(fileno(errors), STDERR_FILENO) < 0) _exit(125);
    if (broken_output) {
      int pipefd[2];
      if (pipe(pipefd) < 0) _exit(125);
      close(pipefd[0]);
      if (dup2(pipefd[1], STDOUT_FILENO) < 0) _exit(125);
      close(pipefd[1]);
    } else if (dup2(fileno(output), STDOUT_FILENO) < 0) _exit(125);
    if (stdin_input) {
      int fd = open(path, O_RDONLY);
      if (fd < 0 || dup2(fd, STDIN_FILENO) < 0) _exit(125);
      close(fd);
      execl(filter, filter, "1", "test", "fixture", copies, options, (char *)NULL);
    } else {
      execl(filter, filter, "1", "test", "fixture", copies, options, path, (char *)NULL);
    }
    _exit(126);
  }
  int status;
  CHECK(waitpid(pid, &status, 0) == pid);
  CHECK(WIFEXITED(status));
  result_t r = {.status = WEXITSTATUS(status)};
  r.data = contents(output, &r.size);
  size_t error_size;
  r.errors = (char *)contents(errors, &error_size);
  fclose(output);
  fclose(errors);
  return r;
}

static void release(result_t *r) {
  free(r->data);
  free(r->errors);
}

static const unsigned char *find(const result_t *r, const char *text) {
  size_t length = strlen(text);
  for (size_t i = 0; i + length <= r->size; ++i)
    if (!memcmp(r->data + i, text, length)) return r->data + i;
  return NULL;
}

static void bitmap(const result_t *r, const unsigned char *expected, size_t length,
                   unsigned stride, unsigned height) {
  char marker[80];
  snprintf(marker, sizeof(marker), "BITMAP 0,0,%u,%u,1,", stride, height);
  const unsigned char *start = find(r, marker);
  CHECK(start != NULL);
  start += strlen(marker);
  CHECK(start + length <= r->data + r->size);
  CHECK(memcmp(start, expected, length) == 0);
}

static void failure(result_t *r) {
  CHECK(r->status == 1);
  CHECK(strstr(r->errors, "ERROR:") != NULL);
  CHECK(r->size == 0);
  release(r);
}

static void pdf(const char *path) {
  CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL,
      (const UInt8 *)path, (CFIndex)strlen(path), false);
  CHECK(url != NULL);
  CGRect box = CGRectMake(0, 0, 288, 432);
  CGContextRef ctx = CGPDFContextCreateWithURL(url, &box, NULL);
  CHECK(ctx != NULL);
  CGPDFContextBeginPage(ctx, NULL);
  CGContextSetGrayStrokeColor(ctx, 0, 1);
  CGContextSetLineWidth(ctx, 1);
  CGContextStrokeRect(ctx, CGRectMake(9, 9, 270, 414));
  CTFontRef font = CTFontCreateWithName(CFSTR("Helvetica"), 16, NULL);
  const void *keys[] = {kCTFontAttributeName};
  const void *values[] = {font};
  CFDictionaryRef attrs = CFDictionaryCreate(NULL, keys, values, 1,
      &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  CFAttributedStringRef text = CFAttributedStringCreate(NULL,
      CFSTR("2054L raster test - TOP"), attrs);
  CTLineRef line = CTLineCreateWithAttributedString(text);
  CGContextSetTextPosition(ctx, 18, 395);
  CTLineDraw(line, ctx);
  CGContextSetGrayFillColor(ctx, 0, 1);
  CGContextFillRect(ctx, CGRectMake(18, 350, 18, 18));
  CGContextFillRect(ctx, CGRectMake(220, 40, 36, 36));
  for (int i = 0; i < 12; ++i) {
    CGContextSetGrayFillColor(ctx, i / 11.0, 1);
    CGContextFillRect(ctx, CGRectMake(18 + i * 21, 220, 21, 50));
  }
  CGPDFContextEndPage(ctx);
  CGPDFContextClose(ctx);
  CFRelease(line);
  CFRelease(text);
  CFRelease(attrs);
  CFRelease(font);
  CGContextRelease(ctx);
  CFRelease(url);
}

static int compare(const char *left, const char *right) {
  result_t streams[2] = {{0}};
  const unsigned char *payloads[2];
  unsigned widths[2], heights[2], modes[2];
  const char *paths[] = {left, right};
  for (int i = 0; i < 2; ++i) {
    FILE *file = fopen(paths[i], "rb");
    CHECK(file != NULL);
    streams[i].data = contents(file, &streams[i].size);
    fclose(file);
    const unsigned char *start = find(&streams[i], "BITMAP 0,0,");
    CHECK(start != NULL);
    int consumed = 0;
    CHECK(sscanf((const char *)start, "BITMAP 0,0,%u,%u,%u,%n",
                 &widths[i], &heights[i], &modes[i], &consumed) == 3);
    CHECK(consumed > 0);
    payloads[i] = start + consumed;
    CHECK(payloads[i] + (size_t)widths[i] * heights[i] <=
          streams[i].data + streams[i].size);
    printf("%s: stride=%u rows=%u mode=%u\n", paths[i], widths[i], heights[i], modes[i]);
  }
  CHECK(widths[0] == widths[1] && heights[0] == heights[1]);
  size_t size = (size_t)widths[0] * heights[0], different = 0, complemented = 0;
  for (size_t i = 0; i < size; ++i) {
    different += payloads[0][i] != payloads[1][i];
    complemented += (payloads[0][i] ^ payloads[1][i]) == 255;
  }
  printf("Bitmap: %zu bytes; %zu differ; %zu are bitwise complements\n",
         size, different, complemented);
  release(&streams[0]);
  release(&streams[1]);
  return different ? 1 : 0;
}

int main(int argc, char **argv) {
  if (argc == 4 && !strcmp(argv[1], "--compare")) return compare(argv[2], argv[3]);
  if (argc == 3 && !strcmp(argv[1], "--pdf")) {
    pdf(argv[2]);
    return 0;
  }
  if (argc != 3) return 2;
  const char *filter = argv[1], *ppd = argv[2];
  char directory[] = "/tmp/2054l-tests.XXXXXX";
  CHECK(mkdtemp(directory) != NULL);
  char path[512], custom_ppd[512];
  snprintf(path, sizeof(path), "%s/input.ras", directory);
  snprintf(custom_ppd, sizeof(custom_ppd), "%s/defaults.ppd", directory);
  const unsigned char pattern[] = {
      255,0,0,0,0,0,0,0,255,0,
      0,255,0,0,0,0,0,0,0,0};
  cups_page_header2_t h = header(10, 2, CUPS_CSPACE_K, 8);
  const unsigned char normal[] = {0x7f,0x7f,0xbf,0xff};
  const unsigned char mirrored[] = {0xbf,0xbf,0xff,0x7f};
  const unsigned char rotated[] = {0xff,0x7f,0xbf,0xbf};
  const unsigned char negative[] = {0x80,0xbf,0x40,0x3f};
  struct { const char *options; const unsigned char *expected; } cases[] = {
    {"", normal}, {"MirrorImage=True", mirrored},
    {"Origin=Rotation180", rotated}, {"NegativeImage=True", negative}
  };
  for (unsigned compressed = 0; compressed < 2; ++compressed) {
    fixture(path, h, 1, pattern, compressed != 0);
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
      result_t r = run(filter, path, "1", cases[i].options, ppd, i == 0, false);
      if (r.status) fprintf(stderr, "%s", r.errors);
      CHECK(r.status == 0);
      bitmap(&r, cases[i].expected, 4, 2, 2);
      CHECK(find(&r, "PRINT 1,1\r\n") != NULL);
      release(&r);
    }
  }
  cups_cspace_t spaces[] = {CUPS_CSPACE_K, CUPS_CSPACE_W, CUPS_CSPACE_RGB,
                            CUPS_CSPACE_RGBA, CUPS_CSPACE_CMYK};
  unsigned char pixels[80];
  for (unsigned i = 0; i < sizeof(spaces) / sizeof(spaces[0]); ++i) {
    h = header(10, 2, spaces[i], 8);
    for (unsigned x = 0; x < 20; ++x) {
      bool black = pattern[x] != 0;
      unsigned char *p = pixels + x * h.cupsNumColors;
      memset(p, black ? 0 : 255, h.cupsNumColors);
      if (spaces[i] == CUPS_CSPACE_K) p[0] = black ? 255 : 0;
      if (spaces[i] == CUPS_CSPACE_RGBA) p[3] = 255;
      if (spaces[i] == CUPS_CSPACE_CMYK) {
        memset(p, 0, 3);
        p[3] = black ? 255 : 0;
      }
    }
    fixture(path, h, 1, pixels, false);
    result_t r = run(filter, path, "1", "", ppd, false, false);
    CHECK(r.status == 0);
    bitmap(&r, normal, 4, 2, 2);
    release(&r);
  }
  /* Fully transparent black must composite onto white. */
  h = header(1, 1, CUPS_CSPACE_RGBA, 8);
  const unsigned char transparent[] = {0,0,0,0}, white[] = {255};
  fixture(path, h, 1, transparent, false);
  result_t r = run(filter, path, "1", "", ppd, false, false);
  CHECK(r.status == 0);
  bitmap(&r, white, 1, 1, 1);
  release(&r);

  for (unsigned k = 0; k < 2; ++k) {
    h = header(10, 2, k ? CUPS_CSPACE_K : CUPS_CSPACE_W, 1);
    const unsigned char kbits[] = {0x80,0x80,0x40,0};
    fixture(path, h, 1, k ? kbits : normal, false);
    r = run(filter, path, "1", "", ppd, false, false);
    CHECK(r.status == 0);
    bitmap(&r, normal, 4, 2, 2);
    release(&r);
  }
  h = header(10, 2, CUPS_CSPACE_K, 8);
  h.cupsBytesPerLine = 12;
  const unsigned char padded[] = {
      255,0,0,0,0,0,0,0,255,0,255,255,
      0,255,0,0,0,0,0,0,0,0,255,255};
  fixture(path, h, 1, padded, false);
  r = run(filter, path, "1", "", ppd, false, false);
  CHECK(r.status == 0);
  bitmap(&r, normal, 4, 2, 2);
  release(&r);

  h = header(4, 4, CUPS_CSPACE_W, 8);
  unsigned char gray[16];
  memset(gray, 128, sizeof(gray));
  fixture(path, h, 1, gray, true);
  const unsigned char ordered[] = {0xaf,0x5f,0xaf,0x5f};
  r = run(filter, path, "1", "HalftoneType=Ordered", ppd, false, false);
  CHECK(r.status == 0);
  bitmap(&r, ordered, 4, 1, 4);
  release(&r);
  const unsigned char floyd[] = {0xaf,0x5f,0xaf,0x5f};
  r = run(filter, path, "1", "HalftoneType=FloydSteinberg", ppd, false, false);
  CHECK(r.status == 0);
  bitmap(&r, floyd, 4, 1, 4);
  release(&r);
  const unsigned char floyd_negative[] = {0x5f,0xaf,0x5f,0xaf};
  r = run(filter, path, "1", "HalftoneType=FloydSteinberg NegativeImage=True",
          ppd, false, false);
  CHECK(r.status == 0);
  bitmap(&r, floyd_negative, 4, 1, 4);
  release(&r);

  h = header(10, 2, CUPS_CSPACE_K, 8);
  fixture(path, h, 3, pattern, true);
  r = run(filter, path, "5", "", ppd, false, false);
  CHECK(r.status == 0);
  CHECK(find(&r, "PRINT 5,1") == NULL);
  CHECK(strstr(r.errors, "PAGE: 3 1") != NULL);
  release(&r);
  h.NumCopies = 0;
  fixture(path, h, 1, pattern, false);
  r = run(filter, path, "7", "", ppd, false, false);
  CHECK(r.status == 0);
  CHECK(find(&r, "PRINT 7,1\r\n") != NULL);
  release(&r);
  h.NumCopies = 3;
  fixture(path, h, 1, pattern, false);
  r = run(filter, path, "5", "PaperType=LabelMark GapsHeight=4 PrintSpeed=6 Darkness=12",
          ppd, false, false);
  CHECK(r.status == 0);
  CHECK(find(&r, "PRINT 3,1\r\n") != NULL);
  CHECK(find(&r, "BLINE 4 mm,0 mm\r\n") != NULL);
  CHECK(find(&r, "SPEED 6\r\nDENSITY 12\r\n") != NULL);
  release(&r);
  r = run(filter, path, "1", "PaperType=Continue", ppd, false, false);
  CHECK(find(&r, "GAP 0 mm,0 mm\r\n") != NULL);
  release(&r);

  FILE *source = fopen(ppd, "r"), *target = fopen(custom_ppd, "w");
  CHECK(source && target);
  char line[1024];
  while (fgets(line, sizeof(line), source)) {
    if (!strncmp(line, "*DefaultDarkness:", 17)) fputs("*DefaultDarkness: 12\n", target);
    else fputs(line, target);
  }
  CHECK(fclose(source) == 0 && fclose(target) == 0);
  r = run(filter, path, "1", "", custom_ppd, false, false);
  CHECK(r.status == 0 && find(&r, "DENSITY 12\r\n") != NULL);
  release(&r);
  r = run(filter, path, "1", "Darkness=6", custom_ppd, false, false);
  CHECK(r.status == 0 && find(&r, "DENSITY 6\r\n") != NULL);
  release(&r);
  r = run(filter, path, "1", "", NULL, false, false);
  CHECK(r.status == 0 && find(&r, "DENSITY 8\r\n") != NULL);
  release(&r);

  const char *bad_options[] = {"PrintSpeed=999999999999999999999", "PrintSpeed=4junk",
    "Darkness=-1", "GapsHeight=11", "PaperType=Unknown", "MirrorImage=maybe",
    "Origin=Rotation90", "HalftoneType=Unknown"};
  for (unsigned i = 0; i < sizeof(bad_options) / sizeof(bad_options[0]); ++i) {
    r = run(filter, path, "1", bad_options[i], ppd, false, false);
    failure(&r);
  }
  r = run(filter, path, "0", "", ppd, false, false);
  failure(&r);
  r = run(filter, path, "1", "", "/nonexistent/2054l.ppd", false, false);
  failure(&r);
  r = run(filter, path, "1", "", ppd, false, true);
  CHECK(r.status == 1 && strstr(r.errors, "ERROR:") != NULL);
  release(&r);
  struct stat st;
  CHECK(stat(path, &st) == 0);
  CHECK(truncate(path, st.st_size - 1) == 0);
  r = run(filter, path, "1", "", ppd, false, false);
  failure(&r);

  h = header(10, 2, CUPS_CSPACE_K, 8);
  h.HWResolution[0] = 300;
  fixture(path, h, 1, pattern, false);
  r = run(filter, path, "1", "", ppd, false, false);
  failure(&r);
  h = header(10, 2, CUPS_CSPACE_RGB, 8);
  h.cupsBitsPerPixel = 8;
  h.cupsBytesPerLine = 10;
  fixture(path, h, 1, pattern, false);
  r = run(filter, path, "1", "", ppd, false, false);
  failure(&r);

  h = header(812, 1218, CUPS_CSPACE_K, 8);
  h.PageSize[0] = 288;
  h.PageSize[1] = 432;
  h.cupsPageSize[0] = 288;
  h.cupsPageSize[1] = 432;
  unsigned char *full = calloc(h.cupsBytesPerLine, h.cupsHeight);
  CHECK(full != NULL);
  full[0] = 255;
  fixture(path, h, 1, full, true);
  r = run(filter, path, "1", "", ppd, false, false);
  CHECK(r.status == 0);
  CHECK(find(&r, "SIZE 101.600 mm,152.400 mm\r\n") != NULL);
  CHECK(find(&r, "BITMAP 0,0,102,1218,1,") != NULL);
  CHECK(r.size > 102u * 1218u);
  release(&r);
  free(full);
  CHECK(unlink(path) == 0);
  CHECK(unlink(custom_ppd) == 0);
  CHECK(rmdir(directory) == 0);
  printf("PASS: %u checks (raster conversion, options, copies, errors, 4x6)\n", checks);
  return 0;
}
