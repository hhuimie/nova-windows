#pragma once

namespace nova::tsf {

enum LetterJumpModifier : unsigned {
  kNoModifier = 0,
  kControl = 1,
  kAlt = 2,
  kShift = 4,
  kWindows = 8,
  kAltGr = 16,
};

inline bool ExactLetterJumpModifier(unsigned configured, unsigned physical) {
  return (configured == kControl || configured == kAlt ||
          configured == (kControl | kAlt)) &&
         physical == configured;
}

inline bool CanDispatchPreservedLetterJump(bool owned, bool authorized,
                                            unsigned ownerModifier,
                                            unsigned physicalModifier) {
  return owned && authorized &&
         ExactLetterJumpModifier(ownerModifier, physicalModifier);
}

}  // namespace nova::tsf
