#include "../python/py_common.h"
#include "../text/unicode.h"
#include <zx.h>

static void push(Value array, Value value) {
  zx_set(array, zx_length(array), value);
}

static Value join(Value parts) {
  return zxv_method1(parts, "join", zx(""));
}

static int length(Value text) {
  int count = 0;
  for (int i = 0; i < zx_length(text); i++, count++) {
    unsigned first = (unsigned)zx_char_code(text, i);
    if (first >= 0xd800 && first <= 0xdbff && i + 1 < zx_length(text)) {
      unsigned second = (unsigned)zx_char_code(text, i + 1);
      if (second >= 0xdc00 && second <= 0xdfff) {
        i++;
      }
    }
  }
  return count;
}

static Value slice(Value text, int start, int end) {
  Value chars = py_to_array(text);
  return join(zxv_method2(chars, "slice", zx(start), zx(end)));
}

static unsigned at(Value chars, int index) {
  if (index < 0 || index >= zx_length(chars)) {
    return 0;
  }
  Value character = zx_get(chars, index);
  unsigned first = (unsigned)zx_char_code(character, 0);
  if (first >= 0xd800 && first <= 0xdbff && zx_length(character) == 2) {
    return 0x10000 + (first - 0xd800) * 1024 + (unsigned)zx_char_code(character, 1) -
           0xdc00;
  }
  return first;
}

static unsigned ch(Value text, int index) {
  return at(py_to_array(text), index);
}

static int space(unsigned cp) {
  return (cp >= 28 && cp <= 31) || zx_text_is_space(cp);
}

static int ascii_space(unsigned cp) {
  return cp == ' ' || (cp >= 9 && cp <= 13);
}

static int blank(Value text) {
  Value chars = py_to_array(text);
  int n = (int)zx_length(chars);
  for (int at = 0; at < n; at++) {
    if (!space((unsigned)zx_char_code(zx_get(chars, at), 0))) {
      return 0;
    }
  }
  return 1;
}

static Value trim(Value text, int left, int right) {
  Value chars = py_to_array(text);
  int start = 0, end = (int)zx_length(chars);
  while (left && start < end && space(at(chars, start))) {
    start++;
  }
  while (right && end > start && space(at(chars, end - 1))) {
    end--;
  }
  return join(zxv_method2(chars, "slice", zx(start), zx(end)));
}

static Value require_text(Value value) {
  if (!zxv_is_string(value)) {
    py_throw("TypeError", "expected a string");
  }
  return value;
}

static int integer(Value value) {
  double n = zx_number(value);
  if (!zxv_is_number(value) || !isfinite(n) || n != floor(n) || n < -2147483647 ||
      n > 2147483647) {
    py_throw("TypeError", "expected an integer");
  }
  return (int)n;
}

static const char *option_names[] = {"width",
                                     "initial_indent",
                                     "subsequent_indent",
                                     "expand_tabs",
                                     "replace_whitespace",
                                     "fix_sentence_endings",
                                     "break_long_words",
                                     "drop_whitespace",
                                     "break_on_hyphens",
                                     "tabsize",
                                     "max_lines",
                                     "placeholder"};

static Value options(Value args, int offset, int positional) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n > (size_t)(offset + positional)) {
    py_throw("TypeError", "too many positional arguments");
  }
  if (offset == 0) {
    py_validate_keywords(kw, n, option_names, 12);
  }
  Value defaults = zx_list(70, "", "", zx_bool(1), zx_bool(1), zx_bool(0), zx_bool(1),
                           zx_bool(1), zx_bool(1), 8, zx_null(), " [...]");
  Value out = zx_object();
  for (int i = 0; i < 12; i++) {
    Value value = zx_get(defaults, i);
    if (offset + i < (int)n) {
      value = zx_get(args, offset + i);
    } else if (!py_absent(kw) &&
               !zx_equal(zx_get(kw, option_names[i]), zx_undefined())) {
      value = zx_get(kw, option_names[i]);
    }
    zx_set(out, option_names[i], value);
  }
  return out;
}

static Value munge(Value text, Value config) {
  Value chars = py_to_array(text), out = zx_array();
  int column = 0, tabs = zx_truth(zx_get(config, "expand_tabs"));
  int replace = zx_truth(zx_get(config, "replace_whitespace"));
  int tabsize = integer(zx_get(config, "tabsize"));
  for (int at = 0; at < zx_length(chars); at++) {
    Value character = zx_get(chars, at);
    unsigned cp = (unsigned)zx_char_code(character, 0);
    if (cp == '\t' && tabs) {
      int count = tabsize > 0 ? tabsize - column % tabsize : 0;
      for (int i = 0; i < count; i++) {
        push(out, zx(" "));
      }
      column += count;
    } else {
      push(out, replace && ascii_space(cp) ? zx(" ") : character);
      column++;
      if (cp == '\n' || cp == '\r') {
        column = 0;
      }
    }
  }
  return join(out);
}

static int letter(unsigned cp) {
  return (cp == '_' || zx_text_is_alnum(cp)) && !zx_text_is_decimal(cp);
}

static int word(unsigned cp) {
  return cp == '_' || zx_text_is_alnum(cp);
}

static int dash_boundary(Value chars, int index, int end) {
  if (at(chars, index) != '-') {
    return 0;
  }
  /* A run of two or more dashes between words is its own chunk. */
  int next = index;
  while (next < end && at(chars, next) == '-') {
    next++;
  }
  unsigned before = at(chars, index - 1);
  if (next - index >= 2 &&
      (word(before) || (before && strchr("!\"'&.,?", (int)before))) &&
      word(at(chars, next))) {
    return 1;
  }
  return 0;
}

static Value chunks(Value text, Value config) {
  text = munge(text, config);
  Value chars = py_to_array(text);
  int n = (int)zx_length(chars), cursor = 0;
  int hyphens = zx_truth(zx_get(config, "break_on_hyphens"));
  Value out = zx_array();
  while (cursor < n) {
    int start = cursor, whitespace = ascii_space(at(chars, cursor));
    if (hyphens && dash_boundary(chars, cursor, n)) {
      while (cursor < n && at(chars, cursor) == '-') {
        cursor++;
      }
    } else {
      while (cursor < n && ascii_space(at(chars, cursor)) == whitespace) {
        if (!whitespace && hyphens && cursor > start &&
            dash_boundary(chars, cursor, n)) {
          break;
        }
        unsigned cp = at(chars, cursor++);
        if (!whitespace && hyphens && cp == '-' &&
            ((letter(at(chars, cursor - 2)) && letter(at(chars, cursor - 3))) ||
             (letter(at(chars, cursor - 2)) && at(chars, cursor - 3) == '-' &&
              letter(at(chars, cursor - 4)))) &&
            letter(at(chars, cursor)) &&
            (letter(at(chars, cursor + 1)) ||
             (at(chars, cursor + 1) == '-' && letter(at(chars, cursor + 2))))) {
          break;
        }
      }
    }
    push(out, join(zxv_method2(chars, "slice", zx(start), zx(cursor))));
  }
  if (zx_truth(zx_get(config, "fix_sentence_endings"))) {
    for (int i = 1; i < zx_length(out); i++) {
      Value previous = zx_get(out, i - 1);
      int end = length(previous) - 1;
      if (ch(previous, end) == '"' || ch(previous, end) == '\'') {
        end--;
      }
      unsigned last = ch(previous, end), before = ch(previous, end - 1);
      if (zx_equal(zx_get(out, i), zx(" ")) &&
          (last == '.' || last == '!' || last == '?') && before >= 'a' &&
          before <= 'z') {
        zx_set(out, i, "  ");
      }
    }
  }
  return out;
}

static Value wrap_text(Value config, Value text) {
  int width = integer(zx_get(config, "width"));
  if (width <= 0) {
    py_throw("ValueError", "invalid width (must be > 0)");
  }
  Value first = require_text(zx_get(config, "initial_indent"));
  Value rest = require_text(zx_get(config, "subsequent_indent"));
  Value placeholder = require_text(zx_get(config, "placeholder"));
  Value limit = zx_get(config, "max_lines");
  int max_lines = py_absent(limit) ? 0 : integer(limit);
  if (!py_absent(limit) &&
      length(max_lines > 1 ? rest : first) + length(trim(placeholder, 1, 0)) > width) {
    py_throw("ValueError", "placeholder too large for max width");
  }
  Value parts = chunks(require_text(text), config), lines = zx_array();
  int at = 0, count = (int)zx_length(parts);
  int drop = zx_truth(zx_get(config, "drop_whitespace"));
  while (at < count) {
    Value indent = zx_length(lines) ? rest : first, current = zx_array();
    int available = width - length(indent), used = 0;
    if (drop && zx_length(lines) && blank(zx_get(parts, at))) {
      at++;
    }
    while (at < count && used + length(zx_get(parts, at)) <= available) {
      Value part = zx_get(parts, at++);
      push(current, part);
      used += length(part);
    }
    if (at < count && length(zx_get(parts, at)) > available) {
      Value part = zx_get(parts, at);
      if (zx_truth(zx_get(config, "break_long_words"))) {
        int take = available < 1 ? 1 : available - used;
        if (zx_truth(zx_get(config, "break_on_hyphens")) && length(part) > take) {
          int last = -1, non_dash = 0;
          for (int i = 0; i < take; i++) {
            if (ch(part, i) != '-') {
              non_dash = 1;
            } else if (non_dash && i > 0) {
              last = i;
            }
          }
          if (last > 0) {
            take = last + 1;
          }
        }
        push(current, slice(part, 0, take));
        zx_set(parts, at, slice(part, take, length(part)));
        used += take;
      } else if (!zx_length(current)) {
        push(current, part);
        used += length(part);
        at++;
      }
    }
    if (drop && zx_length(current) && blank(zx_get(current, zx_length(current) - 1))) {
      used -= length(zxv_method0(current, "pop"));
    }
    if (!zx_length(current)) {
      continue;
    }
    int exhausted =
        at == count || (drop && at == count - 1 && blank(zx_get(parts, at)));
    if (py_absent(limit) || zx_length(lines) + 1 < max_lines ||
        (exhausted && used <= available)) {
      push(lines, zx_join(indent, join(current)));
      continue;
    }
    while (zx_length(current)) {
      Value last = zx_get(current, zx_length(current) - 1);
      if (!blank(last) && used + length(placeholder) <= available) {
        push(current, placeholder);
        push(lines, zx_join(indent, join(current)));
        return lines;
      }
      used -= length(zxv_method0(current, "pop"));
    }
    if (zx_length(lines)) {
      Value previous = trim(zx_get(lines, zx_length(lines) - 1), 0, 1);
      if (length(previous) + length(placeholder) <= width) {
        zx_set(lines, zx_length(lines) - 1, zx_join(previous, placeholder));
        return lines;
      }
    }
    push(lines, zx_join(indent, trim(placeholder, 1, 0)));
    return lines;
  }
  return lines;
}

static Value wrap_method(Value config, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *names[] = {"text"};
  py_validate_keywords(kw, n, names, 1);
  if (n > 1) {
    py_throw("TypeError", "expected one text argument");
  }
  return wrap_text(config, py_require_arg(args, n, 0, kw, "text"));
}

static Value fill_method(Value config, Value args) {
  return zxv_method1(wrap_method(config, args), "join", zx("\n"));
}

static Value wrapper(Value context, Value args) {
  (void)context;
  Value config = options(args, 0, 12);
  zx_set(config, "wrap", zxv_bind(wrap_method, config));
  zx_set(config, "fill", zxv_bind(fill_method, config));
  return config;
}

static Value convenience(Value mode, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *names[13];
  names[0] = "text";
  for (int i = 0; i < 12; i++) {
    names[i + 1] = option_names[i];
  }
  py_validate_keywords(kw, n, names, 13);
  Value text = require_text(py_require_arg(args, n, 0, kw, "text"));
  Value config = options(args, 1, 1);
  int operation = (int)zx_number(mode);
  if (operation == 2) {
    if (!py_absent(kw) && !zx_equal(zx_get(kw, "max_lines"), zx_undefined())) {
      py_throw("TypeError", "multiple values for max_lines");
    }
    if (n < 2 && (py_absent(kw) || zx_equal(zx_get(kw, "width"), zx_undefined()))) {
      py_throw("TypeError", "shorten requires width");
    }
    /* shorten first collapses all Unicode whitespace, independently of options. */
    Value chars = py_to_array(text), collapsed = zx_array();
    int pending = 0;
    for (int i = 0; i < zx_length(chars); i++) {
      Value character = zx_get(chars, i);
      if (space((unsigned)zx_char_code(character, 0))) {
        pending = zx_length(collapsed) != 0;
      } else {
        if (pending) {
          push(collapsed, zx(" "));
        }
        pending = 0;
        push(collapsed, character);
      }
    }
    text = join(collapsed);
    zx_set(config, "max_lines", 1);
  }
  Value lines = wrap_text(config, text);
  return operation == 0 ? lines : zxv_method1(lines, "join", zx("\n"));
}

static Value dedent(Value context, Value args) {
  (void)context;
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *names[] = {"text"};
  py_validate_keywords(kw, n, names, 1);
  Value text = require_text(py_require_arg(args, n, 0, kw, "text"));
  if (n > 1) {
    py_throw("TypeError", "dedent expects one string");
  }
  Value lines = zxv_method1(text, "split", zx("\n"));
  Value margin = zx_undefined();
  for (int i = 0; i < zx_length(lines); i++) {
    Value line = zx_get(lines, i);
    int at = 0, end = length(line);
    while (at < end && (ch(line, at) == ' ' || ch(line, at) == '\t')) {
      at++;
    }
    if (at == end) {
      zx_set(lines, i, "");
    } else if (zx_equal(margin, zx_undefined())) {
      margin = slice(line, 0, at);
    } else {
      int common = 0, limit = length(margin);
      while (common < at && common < limit && ch(line, common) == ch(margin, common)) {
        common++;
      }
      margin = slice(margin, 0, common);
    }
  }
  if (!zx_equal(margin, zx_undefined()) && length(margin)) {
    for (int i = 0; i < zx_length(lines); i++) {
      Value line = zx_get(lines, i);
      zx_set(lines, i, slice(line, length(margin), length(line)));
    }
  }
  return zxv_method1(lines, "join", zx("\n"));
}

static Value indent(Value context, Value args) {
  (void)context;
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *names[] = {"text", "prefix", "predicate"};
  py_validate_keywords(kw, n, names, 3);
  Value text = require_text(py_require_arg(args, n, 0, kw, "text"));
  Value prefix = require_text(py_require_arg(args, n, 1, kw, "prefix"));
  Value predicate = py_arg(args, n, 2, kw, "predicate", zx_null());
  if (n > 3) {
    py_throw("TypeError", "indent expects text, prefix and optional predicate");
  }
  Value chars = py_to_array(text), parts = zx_array();
  int start = 0, count = (int)zx_length(chars);
  for (int at = 0; at < count; at++) {
    unsigned cp = (unsigned)zx_char_code(zx_get(chars, at), 0);
    int boundary = cp == '\n' || cp == '\r' || cp == '\v' || cp == '\f' ||
                   (cp >= 28 && cp <= 30) || cp == 0x85 || cp == 0x2028 || cp == 0x2029;
    if (!boundary && at != count - 1) {
      continue;
    }
    if (cp == '\r' && at + 1 < count && ch(text, at + 1) == '\n') {
      at++;
    }
    Value line = slice(text, start, at + 1);
    int selected =
        py_absent(predicate) ? !blank(line) : zx_truth(zxv_invoke(predicate, line));
    if (selected) {
      push(parts, prefix);
    }
    push(parts, line);
    start = at + 1;
  }
  return join(parts);
}

static void zx_module_init(void) {
  zxv_export("wrap", zxv_bind(convenience, zx(0)),
             "(text: string, width?: number, options?: any) => string[]");
  zxv_export("fill", zxv_bind(convenience, zx(1)),
             "(text: string, width?: number, options?: any) => string");
  zxv_export("shorten", zxv_bind(convenience, zx(2)),
             "(text: string, width: number, options?: any) => string");
  zxv_export("dedent", zxv_bind(dedent, zx_null()), "(text: string) => string");
  zxv_export("indent", zxv_bind(indent, zx_null()),
             "(text: string, prefix: string, predicate?: any) => string");
  zxv_export("TextWrapper", zxv_bind(wrapper, zx_null()), "(width?: any) => any");
}
