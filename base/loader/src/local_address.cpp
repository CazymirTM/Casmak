#include "ol_loader/local_address.hpp"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>

namespace ol::loader {

std::string localAddress() {
    ifaddrs *all = nullptr;
    if (getifaddrs(&all) != 0) {
        return {};
    }
    std::string found;
    for (const ifaddrs *each = all; each && found.empty(); each = each->ifa_next) {
        const bool isUp = (each->ifa_flags & IFF_UP) != 0 && (each->ifa_flags & IFF_LOOPBACK) == 0;
        if (!isUp || !each->ifa_addr || each->ifa_addr->sa_family != AF_INET) {
            continue;
        }
        const uint32_t number = ntohl(reinterpret_cast<const sockaddr_in *>(each->ifa_addr)->sin_addr.s_addr);
        constexpr uint32_t ownPart = 0xa9fe; /* 169.254: it has no address from the network yet */
        if (number == 0 || number >> 16U == ownPart) {
            continue;
        }
        for (const uint32_t shift : {24U, 16U, 8U, 0U}) {
            found += (found.empty() ? "" : ".") + std::to_string((number >> shift) & 0xff);
        }
    }
    freeifaddrs(all);
    return found;
}

} // namespace ol::loader
