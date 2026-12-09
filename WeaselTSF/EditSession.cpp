#include "stdafx.h"
#include "WeaselTSF.h"
#include "CandidateList.h"
#include <NovaOptions.h>
#include <NovaLetterJumpTrace.h>
#include "ResponseParser.h"

STDMETHODIMP WeaselTSF::DoEditSession(TfEditCookie ec) {
  // get commit string from server
  std::wstring commit;
  weasel::Config config;
  auto context = std::make_shared<weasel::Context>();
  weasel::ResponseParser parser(&commit, context.get(), &_status, &config,
                                &_cand->style());

  bool ok = m_client.GetResponseData(std::ref(parser));

  _novaLetterJumpCandidates =
      ok && _status.composing
          ? nova::tsf::LetterJumpCandidateLetters(
                context->nova.tree, context->nova.input, context->nova.qp_raw,
                context->nova.qp_map)
          : nova::tsf::LetterJumpCandidateSets{};
  // Nova 最高优先级模式:候选集合变了 → 刷新钩子状态(装上/拆掉低层钩子)。
  _RefreshLetterJumpKeyHook();
  _RefreshLetterJumpPreservedKeys();
  _UpdateLanguageBar(_status);

  bool compositionEnded = false;
  if (ok && _status.composing) {
    _pendingUIContext = context;
    _pendingUIStatus = _status;
    _hasPendingUI = true;
  }
  if (ok) {
    _inlinePreedit = config.inline_preedit;
    compositionEnded = false;
    if (!commit.empty()) {
      // Nova trace: 提交（不记录提交内容，只记计数和修饰键掩码）。
      if (nova::trace::Enabled())
        nova::trace::Composition(
            "composition_commit",
            nova::trace::MaskFromIbus(nova::letter_jump_modifier()),
            nova::trace::LetterSetSize(_LetterJumpLetters()));
      // For auto-selecting, commit and preedit can both exist.
      // Commit the old TSF composition. If Rime immediately has a new
      // preedit (top-word input), _EndComposition() drops the local pointer
      // synchronously, so the following state check starts a new TSF
      // composition instead of observing the old one.
      if (!_IsComposing()) {
        _StartComposition(_pEditSessionContext,
                          _fCUASWorkaroundEnabled && !config.inline_preedit);
      }
      _InsertText(_pEditSessionContext, commit);
      // Keep the candidate UI alive while the replacement composition is
      // being created; otherwise the key-down path destroys the old window
      // and the new one cannot be positioned until key-up.
      _EndComposition(_pEditSessionContext, false, !_status.composing);
      compositionEnded = true;
      _committed = TRUE;
    } else {
      _committed = FALSE;
    }
    if (_status.composing && (compositionEnded || !_IsComposing())) {
      _StartComposition(_pEditSessionContext,
                        _fCUASWorkaroundEnabled && !config.inline_preedit);
    } else if (!_status.composing && _IsComposing()) {
      _EndComposition(_pEditSessionContext, true);
    }
    if (_IsComposing() && config.inline_preedit) {
      _ShowInlinePreedit(_pEditSessionContext, context);
    }
  }

  // For a normal update, position the panel before publishing new candidates.
  // After a commit, the replacement composition's extent session flushes the
  // pending UI from _SetCompositionPosition().
  if (ok && _IsComposing() && !compositionEnded)
    _UpdateCompositionWindow(_pEditSessionContext);

  // Wait for the current composition's real text extent before painting new
  // candidates. This avoids one frame at the previous caret position.
  if (!(_status.composing && _IsComposing())) {
    _UpdateUI(*context, _status);
  }

  return TRUE;
}
