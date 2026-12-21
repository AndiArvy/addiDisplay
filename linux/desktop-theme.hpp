// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#pragma once

#include <functional>
#include <memory>
#include <optional>

namespace addi::linux_host {

class DesktopTheme {
public:
    DesktopTheme(bool gnome, std::function<void()> changed);
    ~DesktopTheme();
    std::optional<bool> prefersDark() const;

private:
    struct State;
    std::unique_ptr<State> state_;
};

}
