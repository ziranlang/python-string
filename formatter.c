#include "../python/py_common.h"
#include "../text/unicode.h"
#include <zx.h>

/* The two format iterators deliberately parse a single item on each call.
 * A malformed later field must not prevent consumption of the valid prefix. */
static int scalar(Value chars, int index) {
  if (index >= zx_length(chars)) {
    return -1;
  }
  Value unit = zx_get(chars, index);
  int first = (int)zx_char_code(unit, 0);
  if (zx_length(unit) == 2) {
    return 0x10000 + (first - 0xd800) * 1024 + (int)zx_char_code(unit, 1) - 0xdc00;
  }
  return first;
}

static Value span(Value chars, int start, int end) {
  return zx_method(zx_method(chars, "slice", start, end), "join", "");
}

static Value key(Value chars, int start, int end) {
  if (start == end) {
    return zx("");
  }
  double number = 0;
  for (int i = start; i < end; i++) {
    int c = scalar(chars, i);
    if (!zx_text_is_decimal(c)) {
      return span(chars, start, end);
    }
    /* Adjacent decimal sets (including mathematical digits) are groups of ten. */
    int zero = c;
    while (zx_text_is_decimal(zero - 1)) {
      zero--;
    }
    number = number * 10 + (c - zero) % 10;
    if (number >= 9223372036854775808.0) {
      py_throw("ValueError", "Too many decimal digits in format string");
    }
  }
  return zx(number);
}

static int name_end(Value chars, int i) {
  while (i < zx_length(chars) && scalar(chars, i) != '.' && scalar(chars, i) != '[') {
    i++;
  }
  return i;
}

static Value field_step(Value state, Value chars, int cursor) {
  int attr = scalar(chars, cursor) == '.';
  int start = cursor + 1, end;
  if (attr) {
    cursor = end = name_end(chars, start);
  } else if (scalar(chars, cursor) == '[') {
    end = start;
    while (end < zx_length(chars) && scalar(chars, end) != ']') {
      end++;
    }
    if (end == zx_length(chars)) {
      py_throw("ValueError", "Missing ']' in format string");
    }
    cursor = end + 1;
  } else {
    py_throw("ValueError", "Only '.' or '[' may follow ']' in format field specifier");
  }
  if (start == end) {
    py_throw("ValueError", "Empty attribute in format string");
  }
  zx_set(state, "cursor", cursor);
  Value part = attr ? span(chars, start, end) : key(chars, start, end);
  return py_tuple_from_array(zx_list(zx_bool(attr), part));
}

static Value format_step(Value state, Value chars, int cursor) {
  int size = zx_length(chars), start = cursor;
  while (cursor < size && scalar(chars, cursor) != '{' &&
         scalar(chars, cursor) != '}') {
    cursor++;
  }
  int brace = scalar(chars, cursor);
  if (cursor == size || scalar(chars, cursor + 1) == brace) {
    int escape = cursor < size;
    zx_set(state, "cursor", cursor + 2 * escape);
    return py_tuple_from_array(
        zx_list(span(chars, start, cursor + escape), zx_null(), zx_null(), zx_null()));
  }
  if (brace == '}') {
    py_throw("ValueError", "Single '}' encountered in format string");
  }
  Value literal = span(chars, start, cursor);
  start = ++cursor;
  if (cursor == size) {
    py_throw("ValueError", "Single '{' encountered in format string");
  }
  while (cursor < size) {
    int c = scalar(chars, cursor);
    if (c == '!' || c == ':' || c == '}') {
      break;
    }
    if (c == '{') {
      py_throw("ValueError", "unexpected '{' in field name");
    }
    if (c == '[') {
      while (cursor < size && scalar(chars, cursor) != ']') {
        cursor++;
      }
      if (cursor == size) {
        break;
      }
    }
    cursor++;
  }
  if (cursor == size) {
    py_throw("ValueError", "expected '}' before end of string");
  }
  Value name = span(chars, start, cursor), conversion = zx_null(), spec = zx("");
  if (scalar(chars, cursor) == '!') {
    if (++cursor == size) {
      py_throw("ValueError", "end of string while looking for conversion specifier");
    }
    conversion = zx_get(chars, cursor++);
    if (cursor < size && scalar(chars, cursor) != ':' && scalar(chars, cursor) != '}') {
      py_throw("ValueError", "expected ':' after conversion specifier");
    }
  }
  if (scalar(chars, cursor) == ':') {
    start = ++cursor;
    int depth = 0;
    while (cursor < size) {
      int c = scalar(chars, cursor);
      if (c == '{') {
        depth++;
      }
      if (c == '}') {
        if (!depth) {
          break;
        }
        depth--;
      }
      cursor++;
    }
    spec = span(chars, start, cursor);
  }
  if (cursor == size) {
    py_throw("ValueError", "unmatched '{' in format spec");
  }
  zx_set(state, "cursor", cursor + 1);
  return py_tuple_from_array(zx_list(literal, name, spec, conversion));
}

static Value advance(Value state, Value args) {
  (void)args;
  int at = (int)zx_number(zx_get(state, "cursor"));
  Value chars = zx_get(state, "chars");
  if (at >= zx_length(chars)) {
    return zx_props("done", zx_bool(1));
  }
  Value value = zx_truth(zx_get(state, "field")) ? field_step(state, chars, at)
                                                 : format_step(state, chars, at);
  return zx_props("done", zx_bool(0), "value", value);
}

static Value parse(Value field, Value args) {
  Value kw;
  size_t count = py_split_args(args, &kw);
  Value input = zx_get(args, 0);
  if (count != 1 || !py_absent(kw) || !zxv_is_string(input)) {
    py_throw("TypeError", "expected one format string");
  }
  Value chars = py_to_array(input);
  int at = zx_truth(field) ? name_end(chars, 0) : 0;
  Value state = zx_props("cursor", at, "chars", chars, "field", field);
  Value iterator = zx_props("next", zxv_bind(advance, state));
  return zx_truth(field) ? py_tuple_from_array(zx_list(key(chars, 0, at), iterator))
                         : iterator;
}

static void zx_module_init(void) {
  zxv_export("formatter_parser", zxv_bind(parse, zx_bool(0)),
             "(format: string) => Iterator<[string, string | null, string | null, "
             "string | null]>");
  zxv_export(
      "formatter_field_name_split", zxv_bind(parse, zx_bool(1)),
      "(field: string) => [string | number, Iterator<[boolean, string | number]>]");
}
