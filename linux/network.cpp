// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#include "network.hpp"

#include <gio/gio.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>

namespace addi::linux_host {
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

template<class T> void unref(T* value) { g_object_unref(value); }

auto context() {
    return std::unique_ptr<GMainContext, decltype(&g_main_context_unref)>(g_main_context_new(), g_main_context_unref);
}

void checkError(GError* error, const char* message) {
    if (!error) return;
    std::string detail = std::string(message) + ": " + error->message;
    g_error_free(error);
    throw NetworkError(detail);
}

void waitFor(GSource* ready, Clock::duration remaining) {
    auto loop = context();
    auto* timeout = g_timeout_source_new(std::chrono::ceil<std::chrono::milliseconds>(remaining).count());
    g_source_set_callback(timeout, [](gpointer) -> gboolean { return G_SOURCE_REMOVE; }, nullptr, nullptr);
    g_source_set_callback(ready, G_SOURCE_FUNC(+[](GObject*, gpointer) -> gboolean { return G_SOURCE_REMOVE; }), nullptr, nullptr);
    g_source_attach(timeout, loop.get());
    g_source_attach(ready, loop.get());
    g_main_context_iteration(loop.get(), true);
    g_source_destroy(timeout);
    g_source_destroy(ready);
    g_source_unref(timeout);
    g_source_unref(ready);
}
}

StreamSocket::StreamSocket(GSocket* socket) : socket_(socket), stream_(nullptr) {
    g_socket_set_option(socket_, IPPROTO_TCP, TCP_NODELAY, 1, nullptr);
    g_socket_set_option(socket_, SOL_SOCKET, SO_SNDBUF, 32768, nullptr);
    g_socket_set_option(socket_, SOL_SOCKET, SO_RCVBUF, 32768, nullptr);
    stream_ = G_IO_STREAM(g_socket_connection_factory_create_connection(socket_));
}

StreamSocket::~StreamSocket() {
    g_socket_close(socket_, nullptr);
    g_object_unref(stream_);
    g_object_unref(socket_);
}

void StreamSocket::encrypt(GTlsCertificate* certificate, std::stop_token stop) {
    GError* error = nullptr;
    auto* secure = g_tls_server_connection_new(stream_, certificate, &error);
    checkError(error, "Create the Wi-Fi TLS connection");
    g_object_unref(stream_);
    stream_ = secure;
    auto loop = context();
    auto cancel = std::unique_ptr<GCancellable, decltype(&unref<GCancellable>)>(g_cancellable_new(), unref<GCancellable>);
    std::stop_callback interrupt(stop, [&] { g_cancellable_cancel(cancel.get()); });
    auto* timeout = g_timeout_source_new_seconds(7);
    g_source_set_callback(timeout, [](gpointer data) -> gboolean {
        g_cancellable_cancel(G_CANCELLABLE(data));
        return G_SOURCE_REMOVE;
    }, cancel.get(), nullptr);
    g_source_attach(timeout, loop.get());
    struct Result { bool done = false; GError* error = nullptr; } result;
    g_main_context_push_thread_default(loop.get());
    g_tls_connection_handshake_async(G_TLS_CONNECTION(stream_), G_PRIORITY_DEFAULT, cancel.get(),
        [](GObject* source, GAsyncResult* response, gpointer data) {
            auto& result = *static_cast<Result*>(data);
            g_tls_connection_handshake_finish(G_TLS_CONNECTION(source), response, &result.error);
            result.done = true;
        }, &result);
    while (!result.done) g_main_context_iteration(loop.get(), true);
    g_main_context_pop_thread_default(loop.get());
    g_source_destroy(timeout);
    g_source_unref(timeout);
    checkError(result.error, "Wi-Fi TLS handshake failed");
    const auto version = g_tls_connection_get_protocol_version(G_TLS_CONNECTION(stream_));
    if (version != G_TLS_PROTOCOL_VERSION_TLS_1_2 && version != G_TLS_PROTOCOL_VERSION_TLS_1_3)
        throw NetworkError("Wi-Fi requires TLS 1.2 or TLS 1.3");
}

std::size_t StreamSocket::read(std::span<std::uint8_t> bytes, unsigned timeoutMs) {
    auto* input = G_POLLABLE_INPUT_STREAM(g_io_stream_get_input_stream(stream_));
    const auto deadline = Clock::now() + std::chrono::milliseconds(timeoutMs);
    for (;;) {
        GError* error = nullptr;
        const auto count = g_pollable_input_stream_read_nonblocking(input, bytes.data(), bytes.size(), nullptr, &error);
        if (count > 0) return count;
        if (count == 0) throw NetworkError("Android disconnected.");
        if (!g_error_matches(error, G_IO_ERROR, G_IO_ERROR_WOULD_BLOCK)) checkError(error, "Read Android stream");
        g_error_free(error);
        const auto remaining = deadline - Clock::now();
        if (remaining <= 0ns) return 0;
        waitFor(g_pollable_input_stream_create_source(input, nullptr), remaining);
    }
}

void StreamSocket::write(std::span<const std::uint8_t> bytes) {
    auto* output = G_POLLABLE_OUTPUT_STREAM(g_io_stream_get_output_stream(stream_));
    const auto deadline = Clock::now() + 2s;
    while (!bytes.empty()) {
        GError* error = nullptr;
        const auto count = g_pollable_output_stream_write_nonblocking(output, bytes.data(), bytes.size(), nullptr, &error);
        if (count <= 0) {
            if (!g_error_matches(error, G_IO_ERROR, G_IO_ERROR_WOULD_BLOCK)) checkError(error, "Write Android stream");
            g_clear_error(&error);
            const auto remaining = deadline - Clock::now();
            if (remaining <= 0ns) throw NetworkError("Android stopped reading the stream.");
            waitFor(g_pollable_output_stream_create_source(output, nullptr), remaining);
        } else {
            bytes = bytes.subspan(count);
        }
    }
}

TcpListener::TcpListener(unsigned port, bool loopback) {
    GError* error = nullptr;
    auto socket = std::unique_ptr<GSocket, decltype(&unref<GSocket>)>(
        g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_STREAM, G_SOCKET_PROTOCOL_TCP, &error), unref<GSocket>);
    checkError(error, "Create the TCP listener");
    auto* ip = loopback ? g_inet_address_new_loopback(G_SOCKET_FAMILY_IPV4) : g_inet_address_new_any(G_SOCKET_FAMILY_IPV4);
    auto* address = g_inet_socket_address_new(ip, port);
    g_object_unref(ip);
    g_socket_bind(socket.get(), address, true, &error);
    g_object_unref(address);
    const auto label = std::string(loopback ? "ADB" : "Wi-Fi") + " TCP port " + std::to_string(port);
    checkError(error, label.c_str());
    g_socket_set_listen_backlog(socket.get(), 8);
    g_socket_listen(socket.get(), &error);
    checkError(error, label.c_str());
    g_socket_set_blocking(socket.get(), false);
    socket_ = socket.release();
}

TcpListener::~TcpListener() { g_object_unref(socket_); }

std::unique_ptr<StreamSocket> TcpListener::accept(std::chrono::milliseconds timeout) {
    GError* error = nullptr;
    if (!g_socket_condition_timed_wait(socket_, G_IO_IN, timeout.count() * 1000, nullptr, &error)) {
        if (!g_error_matches(error, G_IO_ERROR, G_IO_ERROR_TIMED_OUT)) checkError(error, "Wait for Android");
        g_error_free(error);
        return {};
    }
    auto* client = g_socket_accept(socket_, nullptr, &error);
    if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_WOULD_BLOCK)) {
        g_error_free(error);
        return {};
    }
    checkError(error, "Accept Android connection");
    return std::make_unique<StreamSocket>(client);
}

}
