#include "kh3ap/core/platform/mom_socket_observer.h"
#include "kh3ap/core/input/controller_preferences_service.h"
#include <cassert>
#include <condition_variable>
#include <mutex>
#include <chrono>

int main() {
    WSADATA data{};
    assert(WSAStartup(MAKEWORD(2, 2), &data) == 0);
    // Reserve an ephemeral test port, then release it for the observer.
    SOCKET reservation = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    assert(bind(reservation, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0);
    int length = sizeof(address);
    assert(getsockname(reservation, reinterpret_cast<sockaddr*>(&address), &length) == 0);
    closesocket(reservation);
    std::mutex mutex;
    std::condition_variable changed;
    bool active{};
    int transitions{};
    auto wait = [&](bool expected, int count) {
        std::unique_lock lock(mutex);
        assert(changed.wait_for(lock, std::chrono::seconds(5), [&] { return active == expected && transitions >= count; }));
    };
    SOCKET client = INVALID_SOCKET;
    {
        // Wine still needs the launch handshake with background input disabled.
        const std::string expected = "KH3AP_MOM_V1 " + std::string(32, 'a') + "\n";
        kh3ap::RuntimeControllerPreferencesConfig config;
        config.background_input_supported = false;
        config.observe_melody_of_memory = [&](std::function<void(bool)> notify) {
            return std::make_shared<kh3ap::RuntimeMoMSocketObserver>(ntohs(address.sin_port),
                    [&, notify = std::move(notify)](bool value) {
                        notify(value);
                        std::lock_guard lock(mutex);
                        active = value;
                        ++transitions;
                        changed.notify_all();
                    }, expected);
        };
        kh3ap::RuntimeControllerPreferencesService preferences{std::move(config)};
        preferences.install_once(false);
        preferences.install_once(false);
        for (int round = 0; round < 2; ++round) {
            client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            assert(connect(client, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0);
            DWORD timeout = 5000;
            setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
            std::string greeting;
            char value{};
            while (greeting.size() < expected.size() && recv(client, &value, 1, 0) == 1) greeting += value;
            assert(greeting == expected);
            wait(true, round * 2 + 1);
            assert(!preferences.background_input_allowed());
            if (round == 0) {
                closesocket(client);
                wait(false, 2);
                assert(!preferences.background_input_allowed());
            }
        }
        // Destruction must wake the blocking active-client wait.
    }
    wait(false, 4);
    closesocket(client);
    WSACleanup();
}
