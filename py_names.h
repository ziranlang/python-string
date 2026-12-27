#ifndef ZIRAN_PY_NAMES_H
#define ZIRAN_PY_NAMES_H

#include "py_name_data.h"
#include <stdio.h>

/* Tokens expand to the original prefix markers and name fragments. They
 * never span a group boundary, so looking up a name decodes at most 32 entries. */
typedef struct {
  unsigned pos;
  const char *rest;
} PyNameReader;

static char py_name_next(PyNameReader *reader) {
  if (!*reader->rest) {
    unsigned pos = reader->pos++;
    unsigned code = py_name_suffixes[pos / 3990][pos % 3990];
    reader->rest = py_name_tokens + py_token_offsets[code];
  }
  return *reader->rest++;
}

/* Return the Unicode name known to CPython, excluding aliases and named
 * sequences. The caller owns a buffer of at least 96 bytes. */
static int py_character_name(unsigned point, char name[96]) {
  if (point >= 0xac00 && point <= 0xd7a3) {
    static const char *const leading[] = {"G", "GG", "N", "D",  "DD", "R", "M",
                                          "B", "BB", "S", "SS", "",   "J", "JJ",
                                          "C", "K",  "T", "P",  "H"};
    static const char *const vowel[] = {"A",   "AE", "YA", "YAE", "EO", "E",  "YEO",
                                        "YE",  "O",  "WA", "WAE", "OE", "YO", "U",
                                        "WEO", "WE", "WI", "YU",  "EU", "YI", "I"};
    static const char *const trailing[] = {"",   "G",  "GG", "GS", "N",  "NJ", "NH",
                                           "D",  "L",  "LG", "LM", "LB", "LS", "LT",
                                           "LP", "LH", "M",  "B",  "BS", "S",  "SS",
                                           "NG", "J",  "C",  "K",  "T",  "P",  "H"};
    unsigned n = point - 0xac00;
    snprintf(name, 96, "HANGUL SYLLABLE %s%s%s", leading[n / 588], vowel[n / 28 % 21],
             trailing[n % 28]);
    return 1;
  }
  if (point >= 0xe0100 && point <= 0xe01ef) {
    snprintf(name, 96, "VARIATION SELECTOR-%u", point - 0xe0100 + 17);
    return 1;
  }
  for (unsigned i = 0; i < sizeof py_unified_ranges / sizeof py_unified_ranges[0];
       i++) {
    if (point >= py_unified_ranges[i][0] && point <= py_unified_ranges[i][1]) {
      snprintf(name, 96, "CJK UNIFIED IDEOGRAPH-%04X", point);
      return 1;
    }
  }
  /* A three-byte little-endian offset addresses a block of 32 code points.
   * Lowercase letters encode the shared prefix length, followed by the
   * remaining uppercase name. Each 'z' contributes 25 and continues. */
  if (point > 0x10ffff || !py_name_pages[point / 4096]) {
    return 0;
  }
  unsigned block = (py_name_pages[point / 4096] - 1) * 128 + point / 32 % 128;
  unsigned offset = block * 3;
  const unsigned char *entry = &py_name_offsets[offset / 3990][offset % 3990];
  unsigned pos = entry[0] | (unsigned)entry[1] << 8 | (unsigned)entry[2] << 16;
  if (!pos) {
    return 0;
  }
  PyNameReader reader = {pos, ""};
  char ch = py_name_next(&reader);
  for (unsigned index = 0; index <= point % 32; index++) {
    unsigned length = 0;
    while (ch == 'z') {
      length += 25;
      ch = py_name_next(&reader);
    }
    length += ch - 'a';
    ch = py_name_next(&reader);
    while (ch < 'a') {
      name[length++] = ch;
      ch = py_name_next(&reader);
    }
    name[length] = 0;
  }
  return name[0] != 0;
}

#endif
