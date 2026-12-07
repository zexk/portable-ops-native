#pragma once

// Saved settings take priority over these first-run and reset defaults.

#include "settings/settings.hpp"

namespace mgs {

inline void settings_defaults(portablekit::settings::Settings &values) {
    using namespace portablekit::settings;
    values.fullscreen = true;
    values.aspect = Aspect::Fill;
#if defined(PORTABLEKIT_ANDROID_APP)
    // Use PSP-height render targets and the framework's single-sample, native-rate defaults.
    values.internal_scale = 1u;
#else
    values.internal_scale = 0u;  // the window's own size
    values.msaa = 4u;
    values.anisotropy = 16u;
    values.detail_distance_percent = 200u;
    values.frame_rate = FrameRate::Display;
    values.interpolation_lead_percent = 100u;
#endif
}

} // namespace mgs
