#pragma once
// WP09D.63D — Captain's 63C.1 visual acceptance: PHANTOM and CLOUD
// must not retain any independent contour/held-peak stroke in OFF.
// Preserve all accepted ON states and the other standalone modes.
namespace scalpel::trace {
inline constexpr bool suppressOffStrokes(bool on,int selected) noexcept {
    return !on&&(selected==0||selected==2);
}
}
