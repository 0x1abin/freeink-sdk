// Compare the combined call to the public two-pass contract using real FreeType.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "FtFont.h"
using freeink::font::FtFont;
struct Source {
  std::vector<uint8_t> bytes;
  size_t reads = 0;
  size_t bytesRead = 0;
};
unsigned long readFont(void* ctx, unsigned long offset, unsigned char* buffer, unsigned long count) {
  auto& s = *static_cast<Source*>(ctx);
  if (offset > s.bytes.size() || count > s.bytes.size() - offset) return 0;
  if (count) {
    ++s.reads;
    s.bytesRead += count;
    std::memcpy(buffer, s.bytes.data() + offset, count);
  }
  return count;
}
int main(int argc, char** argv) {
  assert(argc == 2);
  FILE* file = std::fopen(argv[1], "rb");
  assert(file);
  std::fseek(file, 0, SEEK_END);
  Source source;
  source.bytes.resize(std::ftell(file));
  std::rewind(file);
  assert(std::fread(source.bytes.data(), 1, source.bytes.size(), file) == source.bytes.size());
  std::fclose(file);
  size_t legacyReads = 0, combinedReads = 0, legacyBytes = 0, combinedBytes = 0;
  for (bool streamed : {false, true}) {
    for (int weight : {400, 700})
      for (bool italic : {false, true}) {
        FtFont font;
        assert(streamed ? font.initStream(readFont, &source, source.bytes.size(), 16, weight, italic)
                        : font.init(source.bytes.data(), source.bytes.size(), 16, weight, italic));
        for (auto hint : {FtFont::HintingMode::Default, FtFont::HintingMode::None, FtFont::HintingMode::Auto,
                          FtFont::HintingMode::Light, FtFont::HintingMode::Native})
          for (bool mono : {false, true}) {
            FtFont::RenderOptions options;
            options.hinting = hint;
            options.monochrome = mono;
            options.stemDarkening = true;
            assert(font.setRenderOptions(options));
            for (uint32_t size : {12u * 64 + 21, 17u * 64 + 32, 25u * 64}) {
              for (uint32_t cp : {32u, 65u, 86u, 102u, 106u, 233u, 0xFB01u}) {
                auto gid = font.glyphId(cp);
                if (!gid) continue;
                // Warm size/hinter setup before comparing streamed glyph reads.
                assert(font.rasterizeGlyph26_6(gid, size));
                source.reads = source.bytesRead = 0;
                FtFont::GlyphMetrics expected;
                const bool expectedValid = font.metricsGlyph26_6(gid, size, expected);
                const auto* bitmap = font.rasterizeGlyph26_6(gid, size);
                assert(bitmap);
                const auto expectedBitmap = *bitmap;
                const size_t pixels = size_t(bitmap->width) * bitmap->height;
                std::vector<uint8_t> expectedPixels;
                if (pixels) expectedPixels.assign(bitmap->pixels, bitmap->pixels + pixels);
                const auto expectedFailure = font.lastGlyphFailure();
                const auto expectedError = font.lastGlyphError();
                if (streamed) {
                  legacyReads += source.reads;
                  legacyBytes += source.bytesRead;
                }
                source.reads = source.bytesRead = 0;
                FtFont::GlyphMetrics actual;
                bool valid = false;
                bitmap = font.rasterizeGlyphWithMetrics26_6(gid, size, actual, valid);
                assert(bitmap && valid == expectedValid);
                assert(actual.advance26_6 == expected.advance26_6 && actual.left == expected.left &&
                       actual.top == expected.top && actual.width == expected.width &&
                       actual.height == expected.height);
                assert(bitmap->width == expectedBitmap.width && bitmap->height == expectedBitmap.height &&
                       bitmap->xoff == expectedBitmap.xoff && bitmap->yoff == expectedBitmap.yoff &&
                       bitmap->advance == expectedBitmap.advance);
                assert(!pixels || std::memcmp(bitmap->pixels, expectedPixels.data(), pixels) == 0);
                assert(font.lastGlyphFailure() == expectedFailure && font.lastGlyphError() == expectedError);
                if (streamed) {
                  combinedReads += source.reads;
                  combinedBytes += source.bytesRead;
                }
              }
            }
          }
        FtFont::GlyphMetrics metrics;
        bool valid = true;
        assert(!font.rasterizeGlyphWithMetrics26_6(UINT32_MAX, 1024, metrics, valid) && !valid);
        assert(metrics.advance26_6 == 0);
      }
  }
  assert(combinedReads < legacyReads && combinedBytes < legacyBytes);
  std::printf("Combined raster parity OK: %s; streamed reads %zu -> %zu, bytes %zu -> %zu\n", argv[1], legacyReads,
              combinedReads, legacyBytes, combinedBytes);
}
