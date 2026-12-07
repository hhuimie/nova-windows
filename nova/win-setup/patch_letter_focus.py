"""Apply syllable-focus lifecycle and focused-Space candidate selection to Nova Lua."""
from pathlib import Path
import argparse

OLD = '''    local cursor = tonumber(env.engine.context:get_property("nova_cursor") or "")
    if not cursor then return nil end
    cursor = math.max(cursor - seg._start - 1, 0)
'''
NEW = '''    local context = env.engine.context
    local cursor = tonumber(context:get_property("nova_cursor") or "")
    if not cursor then return nil end
    -- nova_jump_before is valid only for this exact input and cursor.
    local before = context:get_property("nova_jump_before") == context.input .. "|" .. tostring(cursor)
    cursor = math.max(cursor - seg._start - (before and 0 or 1), 0)
'''


PATCHES = [
    ("nova_sentences.lua", OLD, NEW),
    ("nova_tree_keys.lua", "local function clear(ctx)\n",
     'local function clear(ctx)\n    ctx:set_property("nova_jump_before", "")\n'),
    ("nova_tree_keys.lua", "local function set_cursor(ctx, cursor, focused)\n",
     'local function set_cursor(ctx, cursor, focused)\n    ctx:set_property("nova_jump_before", "")\n'),
    ("nova_tree_keys.lua", "local function shift_properties(ctx, at, removed, inserted, aux)\n",
     'local function shift_properties(ctx, at, removed, inserted, aux)\n    ctx:set_property("nova_jump_before", "")\n'),
    ("nova_quanpin.lua", "local function set_raw_cursor(ctx, units, r, focused)\n",
     'local function set_raw_cursor(ctx, units, r, focused, keep_jump_focus)\n'
     '    if not keep_jump_focus then ctx:set_property("nova_jump_before", "") end\n'),
    ("nova_quanpin.lua",
     "        set_raw_cursor(ctx, units, math.min(math.max(0, click), raw_length), true)\n",
     "        set_raw_cursor(ctx, units, math.min(math.max(0, click), raw_length), true, true)\n"),
    ("nova_tree_keys.lua", "local function choose(env, seg, blocks, chosen, alt)\n",
     "local function choose(env, seg, blocks, chosen, alt, keep_composing)\n"),
    ("nova_tree_keys.lua", "    if from == 0 and alt.to == #input then\n",
     "    if not keep_composing and from == 0 and alt.to == #input then\n"),
    ("nova_tree_keys.lua",
     "    if code ~= SPACE and list_open(ctx) then return 2 end\n    if code == SPACE then\n",
     "    if code ~= SPACE and list_open(ctx) then return 2 end\n"
     "    if code == SPACE and focused and not list_open(ctx) then\n"
     "        local blocks, focus = parse_tree(tree)\n"
     "        local chosen, alt = find_choice(blocks, focus, 1)\n"
     "        if focus and alt then choose(env, seg, blocks, chosen, alt, true) end\n"
     "        return 1\n"
     "    end\n"
     "    if code == SPACE then\n"),
]


def patch(data_directory):
    updates = {}
    for filename, old_text, new_text in PATCHES:
        path = Path(data_directory) / "lua" / filename
        source = updates.get(path)
        if source is None:
            source = path.read_bytes()
        old, new = old_text.encode(), new_text.encode()
        if source.count(new) == 1:
            # Several replacements retain their old function signature prefix.
            remaining = source.replace(new, b"", 1)
            if old not in remaining:
                continue
        if source.count(old) != 1:
            raise ValueError(f"Unsupported {filename} focus implementation; refusing an ambiguous patch")
        updates[path] = source.replace(old, new, 1)
    for path, data in updates.items():
        path.write_bytes(data)
    return bool(updates)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data_directory")
    args = parser.parse_args()
    print("Syllable-start focus patch:", "applied" if patch(args.data_directory) else "already applied")
