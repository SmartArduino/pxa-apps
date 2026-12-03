// SPDX-License-Identifier: MIT
#include "../repeat.hpp"
#include <array>
#include <cassert>

int main() {
    using media::RepeatMode;
    static_assert(media::next_repeat_mode(RepeatMode::off, true) == RepeatMode::one);
    static_assert(media::next_repeat_mode(RepeatMode::one, true) == RepeatMode::folder);
    static_assert(media::next_repeat_mode(RepeatMode::folder, true) == RepeatMode::off);
    static_assert(media::next_repeat_mode(RepeatMode::one, false) == RepeatMode::off);

    media::RepeatDirectory folder;
    assert(!folder.consider("first.mp4", 100, "second.mp4"));
    assert(!folder.consider("second.mp4", 200, "second.mp4"));
    assert(folder.consider("third.mp4", 300, "second.mp4"));
    assert(folder.consider("fourth.mp4", 400, "third.mp4"));
    assert(folder.first_name == "first.mp4" && folder.first_size == 100);

    media::RepeatDirectory single;
    assert(!single.consider("only.wav", 120, "only.wav"));
    assert(single.first_name == "only.wav" && single.first_size == 120);

    media::RepeatDirectory removed;
    assert(!removed.consider("new.wav", 90, "removed.wav"));
    assert(!removed.consider("other.wav", 90, "removed.wav"));
    assert(removed.first_name == "new.wav");
}
