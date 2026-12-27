#ifndef ZIRAN_PY_NAMES_H
#define ZIRAN_PY_NAMES_H

#include "py_name_data.h"
#include <stdio.h>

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
  /* A five-digit hexadecimal offset addresses a block of 32 code points.
   * Lowercase letters encode the shared prefix length, followed by the
   * remaining uppercase name. Each 'z' contributes 25 and continues. */
  if (point > 0x10ffff || !py_name_pages[point / 4096]) {
    return 0;
  }
  unsigned block = (py_name_pages[point / 4096] - 1) * 128 + point / 32 % 128;
  unsigned pos = 0;
  for (unsigned i = block * 5; i < block * 5 + 5; i++) {
    char digit = py_name_offsets[i / 4000][i % 4000];
    pos = pos * 16 + (digit <= '9' ? digit - '0' : digit - 'A' + 10);
  }
  if (!pos) {
    return 0;
  }
  for (unsigned index = 0; index <= point % 32; index++) {
    unsigned length = 0;
    char prefix;
    do {
      prefix = py_name_suffixes[pos / 4000][pos % 4000];
      pos++;
      length += prefix - 'a';
    } while (prefix == 'z');
    while (py_name_suffixes[pos / 4000][pos % 4000] < 'a') {
      name[length++] = py_name_suffixes[pos / 4000][pos % 4000];
      pos++;
    }
    name[length] = 0;
  }
  return name[0] != 0;
}

#endif
