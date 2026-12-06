#pragma once
#include "core/program_item.h"

namespace unst {

// Apps / System / Hidden classification, mirroring the reference behavior
// based only on registry evidence (clean-room, behavior-derived rules).
Category Classify(const ProgramItem& item,
                  bool hasParentKeyName,
                  bool hasReleaseType);

} // namespace unst
