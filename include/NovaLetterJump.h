#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace nova {

// Positions are bounded by the current input, including when a property is
// stale.
inline bool LetterJumpPosition(std::string_view text,
                               size_t limit,
                               size_t& out) {
  if (text.empty())
    return false;
  size_t value = 0;
  for (char c : text) {
    if (c < '0' || c > '9' || value > limit / 10 ||
        (value == limit / 10 && size_t(c - '0') > limit % 10))
      return false;
    value = value * 10 + (c - '0');
  }
  out = value;
  return true;
}

// Use the same raw-letter click + F20 contract as the Nova candidate panel.
// Api is RimeApi in production; a small fake exercises the complete dispatch in
// tests.
template <typename Api, typename Session>
bool HandleLetterJump(Api* api,
                      Session session,
                      int keycode,
                      unsigned mask,
                      unsigned modifier) {
  // Packed ibus masks from KeyEvent.h: Ctrl=4, Alt=8, CapsLock=2.
  if ((modifier != 4 && modifier != 8 && modifier != 12) ||
      (mask & ~2u) != modifier)
    return false;
  if (keycode >= 'A' && keycode <= 'Z')
    keycode += 'a' - 'A';
  if (keycode < 'a' || keycode > 'z' || api->get_option(session, "ascii_mode"))
    return false;
  const char* input_ptr = api->get_input(session);
  if (!input_ptr || !*input_ptr)
    return false;
  const std::string input(input_ptr);
  auto property = [&](const char* name, std::string& out) {
    char buffer[16384] = {};
    if (!api->get_property(session, name, buffer, sizeof(buffer)) ||
        buffer[sizeof(buffer) - 1] != 0)
      return false;
    out = buffer;
    return true;
  };
  std::string tree;
  if (!property("nova_tree", tree) || tree.empty())
    return false;

  std::string raw, cursor_text;
  property("nova_qp_raw", raw);
  const bool mapped = !raw.empty();
  if (!mapped)
    raw = input;
  size_t cursor = input.size();
  property("nova_cursor", cursor_text);
  if (!cursor_text.empty() &&
      !LetterJumpPosition(cursor_text, input.size(), cursor))
    return true;
  size_t raw_cursor = cursor;
  if (mapped) {
    std::string map_text;
    if (!property("nova_qp_map", map_text))
      return true;
    std::vector<size_t> map;
    size_t start = 0;
    do {
      const size_t end = map_text.find(',', start);
      size_t pos;
      if (!LetterJumpPosition(
              std::string_view(map_text).substr(
                  start, end == std::string::npos ? end : end - start),
              raw.size(), pos) ||
          (!map.empty() && pos < map.back()))
        return true;
      map.push_back(pos);
      if (end == std::string::npos)
        break;
      start = end + 1;
    } while (map.size() <= input.size() + 1);
    if (map.size() != input.size() + 1 || map.front() != 0 ||
        map.back() != raw.size())
      return true;
    raw_cursor = map[cursor];
    std::string caret;
    property("nova_qp_caret", caret);
    const size_t colon = caret.find(':');
    size_t r, c;
    if (!cursor_text.empty() && colon != std::string::npos &&
        LetterJumpPosition(std::string_view(caret).substr(0, colon), raw.size(),
                           r) &&
        LetterJumpPosition(std::string_view(caret).substr(colon + 1),
                           input.size(), c) &&
        c == cursor &&
        (r == map[c] || (c < input.size() && r > map[c] && r < map[c + 1])))
      raw_cursor = r;
  }

  // Skip the letter immediately before the caret so repeated presses advance.
  const size_t first =
      !cursor_text.empty() && raw_cursor > 0 ? raw_cursor - 1 : raw_cursor;
  for (size_t step = 0; step < raw.size(); ++step) {
    const size_t at = (first + raw.size() - 1 - step) % raw.size();
    if (raw[at] != keycode)
      continue;
    const std::string target = std::to_string(at + 1);
    std::string old_caret, old_page;
    property("nova_qp_caret", old_caret);
    property("nova_alt_page", old_page);
    if (mapped) {
      api->set_property(session, "nova_qp_click", target.c_str());
    } else {
      api->set_property(session, "nova_cursor", target.c_str());
      api->set_property(session, "nova_qp_caret", "");
      api->set_property(session, "nova_alt_page", "");
    }
    // Do not pass the original shortcut to the host if refresh fails.
    if (!api->process_key(session, 0xffd1, 0)) {
      api->set_property(session, "nova_cursor", cursor_text.c_str());
      api->set_property(session, "nova_qp_caret", old_caret.c_str());
      api->set_property(session, "nova_alt_page", old_page.c_str());
    }
    if (mapped)
      api->set_property(session, "nova_qp_click", "");
    return true;
  }
  // While composing, a missing letter is a no-op, never a host-app shortcut.
  return true;
}

}  // namespace nova
