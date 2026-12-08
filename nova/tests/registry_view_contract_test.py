"""Static contract checks for the letter-jump registry view fix."""
from pathlib import Path
import re
import unittest

HEADER = Path(__file__).resolve().parents[2] / "include" / "NovaOptions.h"
SOURCE = HEADER.read_text(encoding="utf-8")


def function_body(name):
    match = re.search(r"\binline\s+[^;{}]+\b" + re.escape(name) + r"\s*\([^)]*\)\s*\{", SOURCE)
    if not match:
        raise AssertionError(f"missing function: {name}")
    start = match.end()
    depth = 1
    for i in range(start, len(SOURCE)):
        if SOURCE[i] == "{":
            depth += 1
        elif SOURCE[i] == "}":
            depth -= 1
            if depth == 0:
                return SOURCE[start:i]
    raise AssertionError(f"unclosed function: {name}")


class LetterJumpRegistryViewTests(unittest.TestCase):
    def test_modifier_reads_both_views_and_prefers_64_bit_view(self):
        body = function_body("letter_jump_modifier")
        self.assertRegex(body, r"read_letter_jump_modifier_view\(KEY_WOW64_64KEY, v\)")
        self.assertRegex(body, r"read_letter_jump_modifier_view\(KEY_WOW64_32KEY, v\)")
        self.assertLess(body.index("KEY_WOW64_64KEY"), body.index("KEY_WOW64_32KEY"))
        self.assertIn("return 4;", body)
        reader = function_body("read_letter_jump_modifier_view")
        self.assertIn("KEY_QUERY_VALUE | view", reader)
        self.assertIn("RegQueryValueExW(key, L\"NovaLetterJumpModifier\"", reader)
        self.assertIn("type == REG_DWORD", reader)
        self.assertIn("size == sizeof(value)", reader)

    def test_modifier_writes_both_views_and_keeps_validated_values(self):
        body = function_body("set_letter_jump_modifier")
        self.assertRegex(body, r"write_letter_jump_modifier_view\(KEY_WOW64_64KEY, v\)")
        self.assertRegex(body, r"write_letter_jump_modifier_view\(KEY_WOW64_32KEY, v\)")
        self.assertIn("modifier == 0 || modifier == 4 || modifier == 8 || modifier == 12", body)
        writer = function_body("write_letter_jump_modifier_view")
        self.assertIn("KEY_SET_VALUE | view", writer)
        self.assertIn("RegSetValueExW(key, L\"NovaLetterJumpModifier\", 0, REG_DWORD", writer)

    def test_other_dword_options_keep_default_view_behavior(self):
        read = function_body("reg_dword")
        write = function_body("set_reg_dword")
        self.assertIn("RegGetValueW", read)
        self.assertIn("RegSetKeyValueW", write)
        self.assertNotIn("KEY_WOW64_", read + write)


if __name__ == "__main__":
    unittest.main(verbosity=2)
