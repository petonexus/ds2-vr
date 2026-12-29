// The launcher owns a random port on IPv4 loopback, only for the lifetime of its page. No external connection.
// An exact Host, a same-origin POST and a per-launch token are all required for a command.
#include <winsock2.h>
#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <map>
#include <stdexcept>

#include "app.h"
#include "core/json.h"

namespace player {
namespace {

struct Socket {
    SOCKET value;
    ~Socket() { if (value != INVALID_SOCKET) closesocket(value); }
};
struct Network {
    Network() {
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data)) throw std::runtime_error("socket");
    }
    ~Network() { WSACleanup(); }
};

std::string Token() {
    std::array<UCHAR, 24> bytes{};
    if (!BCRYPT_SUCCESS(BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG)))
        throw std::runtime_error("random");
    std::string out;
    for (const auto c : bytes) {
        out += "0123456789abcdef"[c >> 4];
        out += "0123456789abcdef"[c & 15];
    }
    return out;
}

bool Send(SOCKET socket, std::string_view data) {
    while (!data.empty()) {
        const int sent = send(socket, data.data(), static_cast<int>(std::min<std::size_t>(65536, data.size())), 0);
        if (sent <= 0) return false;
        data.remove_prefix(sent);
    }
    return true;
}

// A Windows close with unread request bytes can reset the connection before the page reads the refusal.
// Send the refusal and end the response first. Never parse discarded bytes or let them extend the session.
void DiscardAfterRefusal(SOCKET client) {
    const auto until = GetTickCount64() + 100;
    char buffer[4096];
    for (int remaining = 16384; remaining > 0;) {
        const auto now = GetTickCount64();
        if (now >= until) break;
        fd_set read{};
        FD_SET(client, &read);
        timeval wait{0, static_cast<long>((until - now) * 1000)};
        if (select(0, &read, nullptr, nullptr, &wait) <= 0) break;
        const auto n = recv(client, buffer, std::min(remaining, static_cast<int>(sizeof buffer)), 0);
        if (n <= 0) break;
        remaining -= n;
    }
}

std::string Header(std::string_view type, bool ok) {
    std::string header = ok ? "HTTP/1.1 200 OK\r\n" : "HTTP/1.1 403 Forbidden\r\n";
    header += "Connection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
              "Content-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; "
              "connect-src 'self'; img-src 'self'; font-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'\r\n"
              "Referrer-Policy: no-referrer\r\nCross-Origin-Resource-Policy: same-origin\r\nContent-Type: ";
    header += type;
    return header + "\r\n";
}

bool Reply(SOCKET socket, std::string_view type, std::string_view body, bool ok = true) {
    const auto header = Header(type, ok) + "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n";
    const bool sent = Send(socket, header) && Send(socket, body);
    if (!shutdown(socket, SD_SEND) && sent && !ok) DiscardAfterRefusal(socket);
    return ok;
}

// The one authenticated POST owns the entire operation. The closing connection delimits the stream.
// If the page goes away, finish the guarded file operations without further writes to its socket.
bool Stream(App& app, SOCKET client, std::string_view request) {
    bool connected = Send(client, Header("application/x-ndjson", true) + "\r\n");
    const Progress progress{[&](std::string_view stage, std::size_t done, std::size_t total) {
        if (connected) connected = Send(client, core::Json().Add("stage", stage).Add("done", done).Add("total", total).Text() + "\n");
    }};
    const auto result = app.Action(request, progress);
    if (connected) Send(client, result + "\n");
    shutdown(client, SD_SEND);
    return true;
}

bool Answer(App& app, SOCKET client, const std::string& host, const std::string& key) {
    const auto deny = [&] { return Reply(client, "text/plain", "DS2 VR", false); };
    const auto deadline = GetTickCount64() + 4000;
    std::string bytes;
    const auto receive = [&] {
        if (GetTickCount64() > deadline) return false;
        char buffer[4096];
        const int n = recv(client, buffer, sizeof buffer, 0);
        if (n <= 0) return false;
        bytes.append(buffer, static_cast<std::size_t>(n));
        return true;
    };
    std::size_t end;
    while ((end = bytes.find("\r\n\r\n")) == bytes.npos)
        if (bytes.size() > 16384 || !receive()) return false;
    if (end > 16384) return deny();
    const auto first = bytes.find("\r\n");
    const std::string request = bytes.substr(0, first);
    std::map<std::string, std::string> fields;
    for (auto pos = first + 2; pos < end;) {
        const auto next = bytes.find("\r\n", pos);
        const auto split = bytes.find(':', pos);
        if (split >= next || split == pos) return deny();
        auto name = bytes.substr(pos, split - pos);
        for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const auto from = std::min(next, bytes.find_first_not_of(" \t", split + 1));
        if (!fields.emplace(std::move(name), bytes.substr(from, next - from)).second) return deny();
        pos = next + 2;
    }
    if (fields["host"] != host || fields.contains("transfer-encoding")) return deny();
    const auto get = "GET /" + key + "/";
    if (request == get + " HTTP/1.1") return Reply(client, "text/html; charset=utf-8", Page(key, app.Language()));
    int asset = 107;
    if (request == get + "visor.ico HTTP/1.1") return Reply(client, "image/x-icon", Asset(110));
    for (auto font : {"light.ttf", "regular.ttf", "medium.ttf"}) {
        if (request == get + font + " HTTP/1.1") return Reply(client, "font/ttf", Asset(asset));
        ++asset;
    }
    if (request != "POST /" + key + "/action HTTP/1.1" || fields["origin"] != "http://" + host ||
        fields["x-ds2vr"] != key || fields["content-type"] != "application/json") return deny();
    const auto& value = fields["content-length"];
    std::size_t length = 0;
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), length);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || !length || length > 16384) return deny();
    while (bytes.size() < end + 4 + length) if (!receive()) return false;
    if (bytes.size() != end + 4 + length) return deny();
    const auto body = std::string_view(bytes).substr(end + 4);
    if (fields["accept"] == "application/x-ndjson") return Stream(app, client, body);
    return Reply(client, "application/json", app.Action(body));
}

}  // namespace

void Serve(App& app, const std::function<void(const std::wstring&)>& open, const std::function<bool()>& closing) {
    Network network;
    const auto key = Token();
    Socket server{socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)};
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int size = sizeof address;
    const int exclusive = 1;
    if (server.value == INVALID_SOCKET ||
        setsockopt(server.value, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof exclusive) ||
        bind(server.value, reinterpret_cast<sockaddr*>(&address), size) || listen(server.value, 12) ||
        getsockname(server.value, reinterpret_cast<sockaddr*>(&address), &size)) throw std::runtime_error("bind");
    const auto host = "127.0.0.1:" + std::to_string(ntohs(address.sin_port));
    const auto url = "http://" + host + "/" + key + "/";
    open(std::wstring(url.begin(), url.end()));
    auto last = GetTickCount64();
    while (GetTickCount64() - last < 120'000 && !(closing && closing())) {
        fd_set read{};
        FD_SET(server.value, &read);
        timeval wait{1, 0};
        const int ready = select(0, &read, nullptr, nullptr, &wait);
        if (ready < 0) break;
        if (!ready) continue;
        Socket client{accept(server.value, nullptr, nullptr)};
        if (client.value == INVALID_SOCKET) continue;
        const DWORD timeout = 2000;
        for (const auto option : {SO_RCVTIMEO, SO_SNDTIMEO})
            setsockopt(client.value, SOL_SOCKET, option, reinterpret_cast<const char*>(&timeout), sizeof timeout);
        if (Answer(app, client.value, host, key)) last = GetTickCount64();
    }
}

}  // namespace player
