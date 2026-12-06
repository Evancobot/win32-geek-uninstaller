#include "core/classifier.h"

#include "infra/string_utils.h"

namespace unst {

Category Classify(const ProgramItem& item,
                  bool hasParentKeyName,
                  bool hasReleaseType) {
    // Entries without a display name can only be shown in Hidden.
    if (strutil::Trim(item.displayName).empty()) {
        return Category::Hidden;
    }
    if (item.systemComponent || hasParentKeyName) {
        return Category::System;
    }
    if (hasReleaseType) {
        // Security updates / hotfixes carry ReleaseType and are hidden by default.
        return Category::Hidden;
    }
    return Category::Apps;
}

} // namespace unst
