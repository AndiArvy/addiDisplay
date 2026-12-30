// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only

// Only linked into the test host. Replace USB device enumeration and bulk
// transfers with a private socket pair while retaining the full host session.
#include "../linux/usb.hpp"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace addi::linux_host {
namespace {
std::atomic<bool> switched = false;
}

bool UsbDevice::accessory() const { return vendor == 0x18d1 && product == 0x2d00; }

std::vector<UsbDevice> usbDevices() {
    if (!switched) return {{"fake", "startup", "Test Android", 0x2717, 0xff40, "480 Mbps"}};
    // Another phone appeared during re-enumeration. Stay on the original port.
    return {{"other", "unrelated", "Other phone", 0x18d1, 0x2d00, "480 Mbps"},
            {"fake", "accessory", "Accessory", 0x18d1, 0x2d00, "480 Mbps"}};
}

UsbError::UsbError(const std::string& message, int error) : std::runtime_error(message), code(error) {}

Usb::Usb(const UsbDevice& device) : vendor_(device.vendor), product_(device.product) {
    if (device.port != "fake") throw std::runtime_error("USB port changed");
    const auto* socket = std::getenv("ADDI_FAKE_USB_SOCKET");
    if (!socket || (fd_ = dup(std::stoi(socket))) < 0) throw UsbError("No test peer", ENODEV);
}
Usb::~Usb() { close(fd_); }

void Usb::startAccessory() {
    if (vendor_ != 0x2717 || switched.exchange(true)) throw std::runtime_error("Unexpected accessory switch");
}
void Usb::claimAccessory() {
    if (vendor_ != 0x18d1 || !switched) throw std::runtime_error("Unexpected accessory claim");
}

void Usb::write(std::span<const std::uint8_t> data) {
    while (!data.empty()) {
        auto sent = send(fd_, data.data(), std::min(data.size(), input_.size()), MSG_NOSIGNAL);
        if (sent <= 0) throw UsbError("Test write failed", ENODEV);
        data = data.subspan(sent);
    }
}

std::span<const std::uint8_t> Usb::read(unsigned timeoutMs) {
    pollfd fd{fd_, POLLIN, 0};
    if (poll(&fd, 1, timeoutMs) == 0) return {};
    // Force headers and larger statistics packets across several reads.
    const auto size = recv(fd_, input_.data(), 23, 0);
    if (size <= 0) throw UsbError("Test peer disconnected", ENODEV);
    return std::span(input_).first(size);
}
}
