// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <memory>
#include <string>

namespace addi::linux_host {
enum class Position { right, left, above, below };

// An unconfirmed change is reverted only if the session layout is still ours.
class LayoutPreview {
public:
    LayoutPreview(const std::string& connector, Position position);
    ~LayoutPreview();
    void keep();
    void revert();
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
