#pragma once

#include <common.hpp>

namespace exl::util {

    // Reference 39.1
    enum class UserVersion {
        DEFAULT,
        // Reference 39.2
    };

    namespace impl {
        ALWAYS_INLINE UserVersion DetermineUserVersion() {
            // Reference 39.3
            return UserVersion::DEFAULT;
        }
    }
}