// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

#include "usb.hpp"
#include "protocol.hpp"

#include <cerrno>
#include <filesystem>
#include <fcntl.h>
#include <fstream>
#include <linux/usb/ch9.h>
#include <linux/usbdevice_fs.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace addi::linux_host {
namespace {

unsigned number(const std::filesystem::path& file, bool hex = false) {
    std::ifstream input(file);
    unsigned value = 0;
    if (hex) input >> std::hex;
    input >> value;
    return value;
}

bool supported(unsigned vendor, unsigned product) {
    // The startup identities reviewed for the existing Windows USB package.
    return (vendor == 0x2717 && (product == 0xff40 || product == 0xff48)) ||
           (vendor == 0x2d95 && (product == 0x6002 || product == 0x6003)) ||
           (vendor == 0x18d1 && (product == 0x2d00 || product == 0x2d01));
}

std::string padded(unsigned n) {
    auto value = std::to_string(n);
    return std::string(3 - std::min<std::size_t>(value.size(), 3), '0') + value;
}

int checked(int result, const char* operation) {
    if (result < 0) throw UsbError(operation, errno);
    return result;
}
}

bool UsbDevice::accessory() const {
    return vendor == 0x18d1 && (product == 0x2d00 || product == 0x2d01);
}

std::vector<UsbDevice> usbDevices() {
    std::vector<UsbDevice> devices;
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator("/sys/bus/usb/devices", error)) {
        const auto& path = entry.path();
        const auto vendor = number(path / "idVendor", true);
        const auto product = number(path / "idProduct", true);
        if (!supported(vendor, product)) continue;
        const auto bus = number(path / "busnum"), address = number(path / "devnum");
        if (!bus || !address) continue;

        std::string name;
        std::ifstream model(path / "product");
        std::getline(model, name);
        if (name.empty()) name = "Android device";
        const auto speed = number(path / "speed");
        devices.push_back({path.filename().string(), "/dev/bus/usb/" + padded(bus) + "/" + padded(address),
                           name, vendor, product, speed ? std::to_string(speed) + " Mbps" : ""});
    }
    std::ranges::sort(devices, {}, &UsbDevice::port);
    return devices;
}

UsbError::UsbError(const std::string& message, int error)
    : std::runtime_error(message + ": " + std::error_code(error, std::generic_category()).message()), code(error) {}

Usb::Usb(const UsbDevice& device)
    : fd_(checked(open(device.node.c_str(), O_RDWR | O_CLOEXEC), "Open USB device")),
      vendor_(device.vendor), product_(device.product) {
    try {
        std::array<std::uint8_t, USB_DT_DEVICE_SIZE> descriptor{};
        if (checked(pread(fd_, descriptor.data(), descriptor.size(), 0), "Read USB device descriptor") != USB_DT_DEVICE_SIZE ||
            get(descriptor, 8, 2) != vendor_ || get(descriptor, 10, 2) != product_)
            throw std::runtime_error("USB device changed during discovery");
    } catch (...) {
        close(fd_);
        throw;
    }
}

Usb::~Usb() { close(fd_); }

int Usb::control(unsigned type, unsigned request, unsigned index, std::span<std::uint8_t> bytes) {
    usbdevfs_ctrltransfer transfer{static_cast<__u8>(type), static_cast<__u8>(request), 0,
        static_cast<__u16>(index), static_cast<__u16>(bytes.size()), 800, bytes.data()};
    return checked(ioctl(fd_, USBDEVFS_CONTROL, &transfer), "AOA control transfer");
}

void Usb::startAccessory() {
    std::array<std::uint8_t, 2> protocol{};
    if (control(0xc0, 51, 0, protocol) != 2 || get(protocol, 0, 2) == 0)
        throw std::runtime_error("Android Open Accessory protocol unavailable");

    const std::array<std::string, 6> identity{
        "addiDisplay", "USB Display", "addiDisplay direct USB display", "1", "", "addiDisplay-USB-v1"
    };
    for (unsigned index = 0; index < identity.size(); ++index) {
        const auto& value = identity[index];
        std::vector<std::uint8_t> bytes(value.begin(), value.end());
        bytes.push_back(0);
        if (control(0x40, 52, index, bytes) != static_cast<int>(bytes.size()))
            throw std::runtime_error("Short AOA identity transfer");
    }
    try {
        control(0x40, 53, 0, {});
    } catch (const UsbError& error) {
        // Some phones drop off the bus before completing the status stage.
        if (error.code != ENODEV && error.code != ESHUTDOWN) throw;
    }
}

void Usb::claimAccessory() {
    // USB core selects the first configuration when the device enumerates.
    // Parse the active configuration and leave the ADB interface alone.
    std::array<std::uint8_t, 1> active{};
    if (control(0x80, USB_REQ_GET_CONFIGURATION, 0, active) != 1 || !active[0])
        throw std::runtime_error("USB accessory is unconfigured");

    std::vector<std::uint8_t> descriptors(65535);
    auto size = checked(pread(fd_, descriptors.data(), descriptors.size(), USB_DT_DEVICE_SIZE),
                        "Read USB configuration descriptors");
    bool configuration = false, accessoryInterface = false;
    for (int offset = 0; offset + 2 <= size;) {
        const auto* desc = descriptors.data() + offset;
        const int length = desc[0];
        if (length < 2 || offset + length > size) break;
        if (desc[1] == USB_DT_CONFIG && length >= USB_DT_CONFIG_SIZE) {
            if (configuration) break;
            configuration = desc[5] == active[0];
        }
        if (configuration && desc[1] == USB_DT_INTERFACE && length >= USB_DT_INTERFACE_SIZE)
            accessoryInterface = desc[2] == 0 && desc[3] == 0 && desc[5] == USB_CLASS_VENDOR_SPEC;
        if (accessoryInterface && desc[1] == USB_DT_ENDPOINT && length >= USB_DT_ENDPOINT_SIZE &&
            (desc[3] & USB_ENDPOINT_XFERTYPE_MASK) == USB_ENDPOINT_XFER_BULK) {
            if (desc[2] & USB_DIR_IN) in_ = desc[2];
            else out_ = desc[2];
        }
        offset += length;
    }

    if (!in_ || !out_) throw std::runtime_error("Accessory bulk endpoints not found");
    unsigned interface = 0;
    checked(ioctl(fd_, USBDEVFS_CLAIMINTERFACE, &interface), "Claim USB accessory interface");
}

void Usb::write(std::span<const std::uint8_t> data) {
    while (!data.empty()) {
        const auto count = std::min(data.size(), input_.size());
        usbdevfs_bulktransfer transfer{out_, static_cast<unsigned>(count), 1000,
                                      const_cast<std::uint8_t*>(data.data())};
        if (checked(ioctl(fd_, USBDEVFS_BULK, &transfer), "Write USB accessory data") != static_cast<int>(count))
            throw std::runtime_error("Short USB accessory write");
        data = data.subspan(count);
    }
}

std::span<const std::uint8_t> Usb::read(unsigned timeoutMs) {
    usbdevfs_bulktransfer transfer{in_, static_cast<unsigned>(input_.size()), timeoutMs, input_.data()};
    int size = ioctl(fd_, USBDEVFS_BULK, &transfer);
    if (size < 0 && (errno == ETIMEDOUT || errno == EINTR)) return {};
    checked(size, "Read USB accessory data");
    return std::span(input_).first(size);
}

}
