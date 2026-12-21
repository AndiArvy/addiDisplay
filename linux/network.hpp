// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <stop_token>

struct _GSocket;
struct _GIOStream;
struct _GTlsCertificate;

namespace addi::linux_host {

class NetworkError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class StreamSocket {
public:
    explicit StreamSocket(_GSocket* socket);
    ~StreamSocket();
    void encrypt(_GTlsCertificate* certificate, std::stop_token stop);
    std::size_t read(std::span<std::uint8_t> bytes, unsigned timeoutMs);
    void write(std::span<const std::uint8_t> bytes);

private:
    StreamSocket(const StreamSocket&) = delete;
    StreamSocket& operator=(const StreamSocket&) = delete;
    _GSocket* socket_;
    _GIOStream* stream_;
};

class TcpListener {
public:
    TcpListener(unsigned port, bool loopback);
    ~TcpListener();
    std::unique_ptr<StreamSocket> accept(std::chrono::milliseconds timeout);

private:
    TcpListener(const TcpListener&) = delete;
    TcpListener& operator=(const TcpListener&) = delete;
    _GSocket* socket_;
};

}
