"""Source tripwires for TSF locator shortcuts; run with Python directly.

These checks do not emulate TSF or prove callback ordering/accelerator priority.
They ignore comments, string literals and literal #if 0 branches so disabled
example code cannot satisfy registration or dispatch contracts.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[2]


def code_only(source):
    # Preserve offsets and newlines for balanced-brace function extraction.
    tokens = r"""//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'"""
    return re.sub(tokens, lambda m: re.sub(r"[^\n]", " ", m[0]), source, flags=re.S)


def active_code(source):
    """Remove only known constant preprocessor branches, not platform #ifdefs."""
    stack = []
    active = True
    output = []
    for line in code_only(source).splitlines(keepends=True):
        directive = re.match(r"\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)", line)
        if directive:
            kind, expression = directive.groups()
            expression = expression.strip()
            if kind in ("if", "ifdef", "ifndef"):
                known = expression in ("0", "1") if kind == "if" else False
                condition = expression == "1" if known else True
                stack.append((active, known, condition))
                active = active and condition
            elif kind == "else" and stack:
                parent, known, condition = stack[-1]
                active = parent and (not condition if known else True)
            elif kind == "elif" and stack:
                parent, known, condition = stack[-1]
                active = parent and (not condition if known else True)
            elif kind == "endif" and stack:
                active = stack.pop()[0]
            output.append("\n" if line.endswith("\n") else "")
        else:
            output.append(line if active else ("\n" if line.endswith("\n") else ""))
    return "".join(output)


def method(source, name):
    definition = re.search(r"\bWeaselTSF::" + re.escape(name) + r"\s*\([^{};]*\)\s*\{", source)
    if not definition:
        raise AssertionError(f"Active WeaselTSF::{name} definition not found")
    opening = definition.end() - 1
    depth = 1
    for index in range(opening + 1, len(source)):
        depth += (source[index] == "{") - (source[index] == "}")
        if depth == 0:
            return source[definition.start():opening], source[opening + 1:index]
    raise AssertionError(f"Unbalanced WeaselTSF::{name} body")


class PreservedKeySourceContracts(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.sink = active_code((ROOT / "WeaselTSF/KeyEventSink.cpp").read_text(encoding="utf-8-sig"))
        cls.lifecycle = active_code((ROOT / "WeaselTSF/WeaselTSF.cpp").read_text(encoding="utf-8-sig"))

    def body(self, name):
        return method(self.sink, name)[1]

    def test_helper_does_not_reference_undeclared_context(self):
        signature, body = method(self.sink, "_ProcessKeyEvent")
        if re.search(r"\bpContext\b", body):
            self.assertRegex(signature + body, r"(?:ITfContext\s*\*|(?:com_ptr|CComPtr)\s*<\s*ITfContext\s*>)\s*pContext\b",
                             "_ProcessKeyEvent uses pContext without declaring it")

    def test_preserve_registration_is_active_not_a_disabled_example(self):
        body = self.body("_InitPreservedKey")
        registration = body
        if "_SyncPreservedKey" in body:
            self.assertIn("_SetPreservedKeyRegistration", self.body("_SyncPreservedKey"))
            registration += self.body("_SetPreservedKeyRegistration")
        self.assertRegex(registration, r"->\s*PreserveKey\s*\(",
                         "No active PreserveKey call reachable from initialization")
        self.assertNotRegex(body, r"^\s*return\s+(?:TRUE|true)\s*;",
                            "An immediate success return makes registration unreachable")

    def test_unpreserve_registration_is_active(self):
        body = self.body("_UninitPreservedKey")
        if "_SetPreservedKeyRegistration" in body:
            body += self.body("_SetPreservedKeyRegistration")
        self.assertRegex(body, r"->\s*UnpreserveKey\s*\(")

    def test_registration_lifetime_precedes_thread_manager_release(self):
        self.assertIn("_InitPreservedKey()", method(self.lifecycle, "ActivateEx")[1])
        body = method(self.lifecycle, "Deactivate")[1]
        self.assertLess(body.index("_UninitPreservedKey()"), body.index("_pThreadMgr ="))

    def test_callback_is_not_constant_false(self):
        body = self.body("OnPreservedKey")
        assignments = re.findall(r"\*\s*pfEaten\s*=\s*([^;]+);", body)
        dynamic_result = any(value.strip() not in ("FALSE", "false", "0") for value in assignments)
        delegates_result = re.search(r"\b(?:_?ProcessKeyEvent|_Handle\w+)\s*\([^;]*\bpfEaten\b", body)
        self.assertTrue(dynamic_result or delegates_result, "OnPreservedKey always declines every shortcut")

    def test_unknown_guid_defaults_to_not_eaten_before_dispatch(self):
        body = self.body("OnPreservedKey")
        default = re.search(r"\*\s*pfEaten\s*=\s*(?:FALSE|false|0)\s*;", body)
        self.assertIsNotNone(default, "Unknown GUIDs need a not-eaten default")
        guid_check = re.search(r"\b(?:IsEqualGUID|IsEqualIID|\w*(?:Decode|Find|Lookup)\w*)\s*\([^;{}]*\brguid\b", body, flags=re.I)
        self.assertIsNotNone(guid_check, "Dispatch must recognize rguid, not eat every preserved key")
        self.assertLess(default.start(), guid_check.start())
        self.assertRegex(body, r"\breturn\s+S_OK\s*;\s*$")

    def test_null_context_returns_before_key_processing(self):
        body = self.body("OnPreservedKey")
        guard = re.search(
            r"if\s*\([^{};]*(?:!\s*pContext\b|pContext\s*==\s*(?:nullptr|NULL)|(?:nullptr|NULL)\s*==\s*pContext)[^{};]*\)\s*(?:\{\s*)?return\s+S_OK\s*;",
            body)
        self.assertIsNotNone(guard, "Null TSF contexts must be declined before processing")
        processing = re.search(r"\b(?:ProcessKeyEvent|_ProcessKeyEvent|_UpdateComposition)\s*\(", body)
        self.assertIsNotNone(processing, "Recognized keys must reach processing/composition update")
        self.assertLess(guard.end(), processing.start())

    def test_registration_has_only_selected_group_and_keeps_failed_ownership(self):
        body = self.body("_SetPreservedKeyRegistration")
        self.assertIn("selectedModifier == kLetterJumpModifiers[modifier]", body)
        self.assertIn("registered == wanted", body)
        self.assertIn("SUCCEEDED(hr)", body)
        self.assertIn("!wanted && hr == CONNECT_E_NOCONNECTION", body)
        self.assertNotIn("memset", self.body("_InitPreservedKey") + self.body("_UninitPreservedKey"))
        self.assertNotIn("return FALSE", body)

    def test_logical_composing_and_context_gate_not_tsf_pointer(self):
        for name in ("OnPreservedKey", "_SyncPreservedKey"):
            with self.subTest(name=name):
                body = self.body(name)
                self.assertIn("_status.composing", body)
                self.assertIn("_status.ascii_mode", body)
                self.assertIn("_IsKeyboardOpen()", body)
                self.assertIn("_IsKeyboardDisabled()", body)
                self.assertIn("_pEditSessionContext", body)
                self.assertNotIn("_IsComposing()", body)

    def test_matching_pending_is_shared_by_normal_and_preserved_paths(self):
        ordinary = self.body("_HandleKeyEvent")
        for token in ("pending.context == pContext", "pending.vkey == wParam",
                      "pending.lparam == lParam", "*pfEaten = pending.eaten",
                      "!pending.realSeen", "pending.realSeen = !test"):
            self.assertIn(token, ordinary)
        self.assertRegex(ordinary, r"\(!test\s*\|\|\s*pending\.messageTime\s*==\s*messageTime\)",
                         "Real must consume its pending Test even after an edit-session message pump")
        preserved = self.body("OnPreservedKey")
        for token in ("_testKeyDown.context == pContext", "_testKeyDown.vkey == vkey",
                      "_testKeyDown.messageTime == messageTime", "_testKeyDown.eaten"):
            self.assertIn(token, preserved)
        self.assertLess(preserved.index("IsEqualGUID"), preserved.index("_ResetKeyEventPending()"))
        for name, args in (("OnTestKeyDown", "false, true"), ("OnKeyDown", "false, false"),
                           ("OnTestKeyUp", "true, true"), ("OnKeyUp", "true, false")):
            self.assertIn("_HandleKeyEvent(pContext, wParam, lParam, pfEaten, " + args + ")", self.body(name))

    def test_sync_uses_existing_ui_thread_hooks_not_background_reconnect(self):
        files = {name: active_code((ROOT / ("WeaselTSF/" + name)).read_text(encoding="utf-8-sig"))
                 for name in ("EditSession.cpp", "Composition.cpp", "Compartment.cpp", "ThreadMgrEventSink.cpp")}
        for file, name in (("EditSession.cpp", "DoEditSession"),
                           ("Composition.cpp", "_AbortComposition"),
                           ("Compartment.cpp", "_HandleCompartment"),
                           ("ThreadMgrEventSink.cpp", "OnSetFocus")):
            self.assertIn("_SyncPreservedKey()", method(files[file], name)[1])
        for name in ("OnSetThreadFocus", "OnKillThreadFocus", "Deactivate"):
            body = method(self.lifecycle, name)[1]
            self.assertTrue("_ResetKeyEventPending()" in body or "_AbortComposition()" in body)
        self.assertNotIn("_SyncPreservedKey", method(self.lifecycle, "_Reconnect")[1])

    def test_detectors_reject_reported_regressions_without_editing_production(self):
        cases = (
            ("test_helper_does_not_reference_undeclared_context",
             "void WeaselTSF::_ProcessKeyEvent(WPARAM w, LPARAM l, BOOL* eaten) { _UpdateComposition(pContext); }"),
            ("test_preserve_registration_is_active_not_a_disabled_example",
             "BOOL WeaselTSF::_InitPreservedKey() { return TRUE;\n#if 0\nmgr->PreserveKey();\n#endif\n}"),
            ("test_callback_is_not_constant_false",
             "HRESULT WeaselTSF::OnPreservedKey(ITfContext* pContext, REFGUID rguid, BOOL* pfEaten) { *pfEaten = FALSE; return S_OK; }"),
        )
        for check, source in cases:
            with self.subTest(check=check):
                contract = PreservedKeySourceContracts(check)
                contract.sink = active_code(source)
                with self.assertRaises(AssertionError):
                    getattr(contract, check)()

    def test_source_filter_ignores_disabled_calls_and_comments(self):
        source = "// fake->PreserveKey();\n#if 0\nfake->PreserveKey();\n#else\nreal->UnpreserveKey();\n#endif\n"
        code = active_code(source)
        self.assertNotIn("PreserveKey", code)
        self.assertIn("UnpreserveKey", code)


if __name__ == "__main__":
    unittest.main(verbosity=2)
