// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#include "wifi.hpp"
#include "protocol.hpp"

#include <gio/gio.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QNetworkInterface>
#include <QRegularExpression>
#include <QSysInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <array>
#include <list>
#include <utility>

namespace addi::linux_host {
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr auto credentialMode = QFileDevice::ReadOwner | QFileDevice::WriteOwner;

QByteArray randomBytes(int size) {
    QByteArray bytes(size, Qt::Uninitialized);
    if (RAND_bytes(reinterpret_cast<unsigned char*>(bytes.data()), size) != 1)
        throw NetworkError("Could not generate Wi-Fi pairing credentials.");
    return bytes;
}

using Certificate = std::unique_ptr<X509, decltype(&X509_free)>;

QByteArray makeCertificate() {
    std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(EVP_RSA_gen(2048), EVP_PKEY_free);
    Certificate cert(X509_new(), X509_free);
    constexpr unsigned char name[] = "addiDisplay Wi-Fi";
    const auto serial = randomBytes(16);
    std::unique_ptr<BIGNUM, decltype(&BN_free)> number(
        BN_bin2bn(reinterpret_cast<const unsigned char*>(serial.data()), serial.size(), nullptr), BN_free);
    if (!key || !cert || !number || !BN_to_ASN1_INTEGER(number.get(), X509_get_serialNumber(cert.get())) ||
        !X509_set_version(cert.get(), 2) || !X509_set_pubkey(cert.get(), key.get()) ||
        !X509_gmtime_adj(X509_getm_notBefore(cert.get()), -86400) ||
        !X509_gmtime_adj(X509_getm_notAfter(cert.get()), 5L * 365 * 86400) ||
        !X509_NAME_add_entry_by_txt(X509_get_subject_name(cert.get()), "CN", MBSTRING_ASC, name, -1, -1, 0) ||
        !X509_set_issuer_name(cert.get(), X509_get_subject_name(cert.get())) ||
        !X509_sign(cert.get(), key.get(), EVP_sha256()))
        throw NetworkError("Could not create the Wi-Fi certificate.");

    std::unique_ptr<BIO, decltype(&BIO_free)> pem(BIO_new(BIO_s_mem()), BIO_free);
    if (!pem || !PEM_write_bio_X509(pem.get(), cert.get()) ||
        !PEM_write_bio_PrivateKey(pem.get(), key.get(), nullptr, nullptr, 0, nullptr, nullptr))
        throw NetworkError("Could not encode the Wi-Fi certificate.");
    char* data = nullptr;
    const auto size = BIO_get_mem_data(pem.get(), &data);
    return QByteArray(data, size);
}

bool hex(const std::string& value, std::size_t size) {
    return value.size() == size && value.find_first_not_of("0123456789abcdef") == std::string::npos;
}

void readAuth(StreamSocket& socket, std::span<std::uint8_t> data, std::stop_token stop, Clock::time_point deadline) {
    while (!data.empty()) {
        if (stop.stop_requested() || Clock::now() >= deadline) throw NetworkError("Wi-Fi authentication timed out.");
        data = data.subspan(socket.read(data, 100));
    }
}

quint32 wifiAddress(const QHostAddress& address) {
    if (address.protocol() != QAbstractSocket::IPv4Protocol) return 0;
    const auto ip = address.toIPv4Address();
    const auto first = ip >> 24;
    return first && first != 127 && first < 224 && (ip >> 16) != 0xa9fe ? ip : 0;
}
}

std::shared_ptr<const WifiIdentity> WifiIdentity::load(bool reset) {
    const auto folder = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    if (folder.isEmpty() || !QDir().mkpath(folder)) throw NetworkError("Could not create the Wi-Fi settings directory.");
    const auto path = folder + "/wifi-identity.json";
    QLockFile lock(path + ".lock");
    if (!lock.tryLock(500)) throw NetworkError("Could not lock Wi-Fi settings. Close other addiDisplay instances and retry.");
    QFile file(path);
    const bool create = reset || !file.exists();
    QJsonObject data;
    if (create) {
        data = {{"id", QString::fromLatin1(randomBytes(16).toHex())},
                {"key", QString::fromLatin1(randomBytes(32).toHex())},
                {"certificate", QString::fromLatin1(makeCertificate())}};
    } else {
        if (!file.open(QIODevice::ReadOnly) || !file.setPermissions(credentialMode) || file.size() > 16384)
            throw NetworkError("Could not read private Wi-Fi credentials. Reset Wi-Fi pairing in Settings.");
        data = QJsonDocument::fromJson(file.readAll()).object();
    }

    auto identity = std::shared_ptr<WifiIdentity>(new WifiIdentity);
    identity->id_ = data.value("id").toString().toStdString();
    const auto key = data.value("key").toString().toStdString();
    const auto pem = data.value("certificate").toString().toLatin1();
    std::unique_ptr<BIO, decltype(&BIO_free)> input(BIO_new_mem_buf(pem.constData(), pem.size()), BIO_free);
    Certificate cert(input ? PEM_read_bio_X509(input.get(), nullptr, nullptr, nullptr) : nullptr, X509_free);
    unsigned pinSize = 0;
    std::array<unsigned char, 32> pin{};
    if (!hex(identity->id_, 32) || !hex(key, 64) || !cert ||
        X509_cmp_current_time(X509_get0_notBefore(cert.get())) >= 0 ||
        X509_cmp_current_time(X509_get0_notAfter(cert.get())) <= 0 ||
        !X509_digest(cert.get(), EVP_sha256(), pin.data(), &pinSize) || pinSize != pin.size())
        throw NetworkError("Wi-Fi credentials are invalid or expired. Reset Wi-Fi pairing in Settings.");
    identity->key_ = QByteArray::fromHex(QByteArray::fromStdString(key)).toStdString();
    identity->pin_ = QByteArray(reinterpret_cast<const char*>(pin.data()), pin.size()).toHex().toStdString();
    GError* error = nullptr;
    identity->certificate_ = g_tls_certificate_new_from_pem(pem.constData(), pem.size(), &error);
    if (!identity->certificate_) {
        const bool missing = g_error_matches(error, G_TLS_ERROR, G_TLS_ERROR_UNAVAILABLE);
        g_clear_error(&error);
        throw NetworkError(missing ? "Install glib-networking to enable encrypted Wi-Fi." :
                           "Could not load the Wi-Fi certificate. Reset Wi-Fi pairing in Settings.");
    }
    if (create) {
        QSaveFile target(path);
        const auto contents = QJsonDocument(data).toJson(QJsonDocument::Compact);
        if (!target.open(QIODevice::WriteOnly) || !target.setPermissions(credentialMode) ||
            target.write(contents) != contents.size() || !target.commit())
            throw NetworkError("Could not save private Wi-Fi credentials.");
    }
    return identity;
}

WifiIdentity::~WifiIdentity() {
    if (certificate_) g_object_unref(certificate_);
    OPENSSL_cleanse(key_.data(), key_.size());
}

std::string WifiIdentity::pairingCode(const std::string& address) const {
    if (!wifiAddress(QHostAddress(QString::fromStdString(address)))) return {};
    return "addidisplay://pair?v=1&host=" + address + "&port=" + std::to_string(wifiPort) + "&id=" + id_ +
           "&pin=" + pin_ + "&key=" + QByteArray::fromStdString(key_).toHex().toStdString();
}

std::vector<std::string> wifiAddresses() {
    std::vector<std::string> addresses;
    for (const auto& interface : QNetworkInterface::allInterfaces()) {
        const auto flags = interface.flags();
        if (!(flags & QNetworkInterface::IsUp) || !(flags & QNetworkInterface::IsRunning)) continue;
        for (const auto& entry : interface.addressEntries()) {
            const auto ip = wifiAddress(entry.ip());
            if (ip) addresses.push_back(QHostAddress(ip).toString().toStdString());
        }
    }
    std::ranges::sort(addresses);
    addresses.erase(std::unique(addresses.begin(), addresses.end()), addresses.end());
    return addresses;
}

WifiServer::WifiServer(std::shared_ptr<const WifiIdentity> identity, std::string token, unsigned divisor, unsigned fps)
    : identity_(std::move(identity)), token_(std::move(token)), divisor_(divisor), fps_(fps), listener_(wifiPort, false),
      accepting_([this](std::stop_token stop) { accept(stop); }), discovering_([this](std::stop_token stop) { discover(stop); }) {}

WifiClient WifiServer::take() {
    if (failed_) throw NetworkError("The Wi-Fi listener stopped. Reconnecting…");
    std::lock_guard lock(mutex_);
    return std::exchange(pending_, {});
}

void WifiServer::accept(std::stop_token stop) {
    struct Worker { std::atomic<bool> done = false; std::jthread thread; };
    std::list<Worker> workers;
    try {
        while (!stop.stop_requested()) {
            workers.remove_if([](const auto& worker) { return worker.done.load(); });
            auto client = listener_.accept(100ms);
            if (!client || workers.size() >= 4) continue;
            auto& worker = workers.emplace_back();
            worker.thread = std::jthread([this, &worker, socket = std::shared_ptr<StreamSocket>(std::move(client))](std::stop_token stop) {
                try { authenticate(socket, stop); } catch (const std::exception&) {}
                worker.done = true;
            });
        }
    } catch (const std::exception&) {
        failed_ = true;
    }
    for (auto& worker : workers) worker.thread.request_stop();
}

void WifiServer::authenticate(std::shared_ptr<StreamSocket> socket, std::stop_token stop) {
    socket->encrypt(identity_->certificate_, stop);
    const auto deadline = Clock::now() + 5s;
    std::array<std::uint8_t, 38> auth{};
    readAuth(*socket, auth, stop, deadline);
    const auto length = get(auth, 36, 2);
    const bool valid = std::equal(auth.begin(), auth.begin() + 4, "ADW1") &&
        CRYPTO_memcmp(auth.data() + 4, identity_->key_.data(), 32) == 0;
    OPENSSL_cleanse(auth.data() + 4, 32);
    const std::array<std::uint8_t, 1> invalid{2}, busy{1};
    if (!length || length > 128) { socket->write(invalid); return; }
    std::array<std::uint8_t, 128> nameBytes{};
    readAuth(*socket, std::span(nameBytes).first(length), stop, deadline);
    if (!valid) { socket->write(invalid); return; }
    bool occupied;
    {
        std::lock_guard lock(mutex_);
        occupied = !active_.expired();
        if (!occupied) active_ = socket;
    }
    if (occupied) { socket->write(busy); return; }

    auto name = QString::fromUtf8(reinterpret_cast<const char*>(nameBytes.data()), length);
    name.remove(QRegularExpression("[\\p{C}]")).truncate(64);
    name = name.trimmed();
    std::array<std::uint8_t, 41> prelude{};
    std::ranges::copy(token_, prelude.begin() + 1);
    put(prelude, 33, divisor_, 4);
    put(prelude, 37, fps_, 4);
    socket->write(prelude);
    std::lock_guard lock(mutex_);
    pending_ = {std::move(socket), name.isEmpty() ? "Android device" : name.toStdString()};
}

void WifiServer::discover(std::stop_token stop) {
    const auto unref = [](GSocket* socket) { g_object_unref(socket); };
    std::unique_ptr<GSocket, decltype(unref)> socket(
        g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_DATAGRAM, G_SOCKET_PROTOCOL_UDP, nullptr), unref);
    if (!socket) return;
    auto* ip = g_inet_address_new_any(G_SOCKET_FAMILY_IPV4);
    auto* address = g_inet_socket_address_new(ip, wifiDiscoveryPort);
    g_object_unref(ip);
    const bool bound = g_socket_bind(socket.get(), address, false, nullptr);
    g_object_unref(address);
    if (!bound) return;
    g_socket_set_blocking(socket.get(), false);
    discoveryReady_ = true;
    const auto reply = QJsonDocument(QJsonObject{{"service", "addiDisplay"}, {"version", 1},
        {"id", QString::fromStdString(identity_->id_)}, {"name", QSysInfo::machineHostName()}, {"port", int(wifiPort)}})
        .toJson(QJsonDocument::Compact);
    constexpr std::string_view request = "ADDI_WIFI_DISCOVER_V1";
    std::array<char, 64> bytes{};
    while (!stop.stop_requested()) {
        GError* error = nullptr;
        if (!g_socket_condition_timed_wait(socket.get(), G_IO_IN, 100000, nullptr, &error)) {
            const bool timeout = g_error_matches(error, G_IO_ERROR, G_IO_ERROR_TIMED_OUT);
            g_clear_error(&error);
            if (timeout) continue;
            break;
        }
        GSocketAddress* sender = nullptr;
        const auto size = g_socket_receive_from(socket.get(), &sender, bytes.data(), bytes.size(), nullptr, nullptr);
        if (sender) {
            if (size == static_cast<gssize>(request.size()) && std::equal(request.begin(), request.end(), bytes.begin()))
                g_socket_send_to(socket.get(), sender, reply.constData(), reply.size(), nullptr, nullptr);
            g_object_unref(sender);
        }
    }
    discoveryReady_ = false;
}

}
