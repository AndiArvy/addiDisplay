// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#pragma once

#include "network.hpp"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace addi::linux_host {

inline constexpr unsigned wifiPort = 27184, wifiDiscoveryPort = 27185;

class WifiIdentity {
public:
    static std::shared_ptr<const WifiIdentity> load(bool reset = false);
    std::string pairingCode(const std::string& address) const;
    ~WifiIdentity();

private:
    WifiIdentity() = default;
    std::string id_, pin_, key_;
    _GTlsCertificate* certificate_ = nullptr;
    friend class WifiServer;
};

std::vector<std::string> wifiAddresses();

struct WifiClient {
    std::shared_ptr<StreamSocket> socket;
    std::string name;
};

class WifiServer {
public:
    WifiServer(std::shared_ptr<const WifiIdentity> identity, std::string token, unsigned divisor, unsigned fps);
    WifiClient take();
    bool discoveryReady() const { return discoveryReady_; }

private:
    void accept(std::stop_token stop);
    void authenticate(std::shared_ptr<StreamSocket> socket, std::stop_token stop);
    void discover(std::stop_token stop);

    std::shared_ptr<const WifiIdentity> identity_;
    std::string token_;
    unsigned divisor_, fps_;
    TcpListener listener_;
    std::mutex mutex_;
    std::weak_ptr<StreamSocket> active_;
    WifiClient pending_;
    std::atomic<bool> failed_ = false, discoveryReady_ = false;
    std::jthread accepting_, discovering_;
};

}
