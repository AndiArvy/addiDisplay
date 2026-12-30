// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace addi::linux_host {

struct UsbDevice {
    std::string port, node, name;
    unsigned vendor, product;
    std::string speed;
    bool accessory() const;
};

std::vector<UsbDevice> usbDevices();

class UsbError : public std::runtime_error {
public:
    int code;
    UsbError(const std::string& message, int error);
};

// The device is owned by the session worker. One reader and one writer may
// use its bulk endpoints concurrently. Join them before closing the fd.
class Usb {
public:
    explicit Usb(const UsbDevice& device);
    ~Usb();
    Usb(const Usb&) = delete;
    Usb& operator=(const Usb&) = delete;

    void startAccessory();
    void claimAccessory();
    void write(std::span<const std::uint8_t> data);
    std::span<const std::uint8_t> read(unsigned timeoutMs);

private:
    int fd_;
    unsigned in_ = 0, out_ = 0;
    unsigned vendor_, product_;
    std::array<std::uint8_t, 16384> input_{};

    int control(unsigned type, unsigned request, unsigned index, std::span<std::uint8_t> bytes);
};

}
