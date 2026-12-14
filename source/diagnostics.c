#include "diagnostics.h"
#include <arpa/inet.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#ifndef OPENPAK_HOST_TEST
#include "netfetch.h"
#include <curl/curl.h>
#include <switch.h>
#endif

const char *const diag_labels[DIAG_ROWS] = {"OpenPak hosts files",   "NAT server DNS", "Network profile",
                                            "Sign-in configuration", "UDP server 1",   "UDP server 2",
                                            "External mapping",      "Reboot"};

const char *diag_value(const diagnostics *d, int row) {
    static const char *const dns[] = {"Skipped", "Lookup failed", "Same address", "Distinct addresses",
                                      "Blocked address"};
    static const char *const ports[] = {"No reply", "10025 only", "10125 only", "10025 and 10125"};
    if (row == 0)
        return !d->enabled ? "OpenPak inactive" : d->hosts_ok ? "Match" : "Check rules";
    if (row == 7)
        return d->reboot ? "Required" : "No changes this session";
    if (d->reboot || !d->enabled)
        return "Skipped";
    if (!d->online)
        return "Network unavailable";
    switch (row) {
    case 1:
        return dns[d->dns];
    case 2:
        return d->profile ? "Reached" : "Unavailable";
    case 3:
        return d->auth ? "Reached" : "Unavailable";
    case 4:
    case 5:
        return d->udp_error ? "Probe error" : ports[(d->replies >> (2 * (row - 4))) & 3];
    default:
        return d->changed ? "Varies by destination" : d->replies == 15 ? "Stable in test" : "Inconclusive";
    }
}

const char *diag_advice(const diagnostics *d) {
    if (!d->enabled)
        return "Select OpenPak from the network list and reboot before testing.";
    if (d->reboot)
        return "Reboot before testing again. The console loads host rules at startup.";
    if (!d->hosts_ok)
        return "Check for changed or competing hosts files. Repair the rules and reboot.";
    if (!d->online)
        return "Connect to the internet and retry.";
    if (d->dns != DNS_DISTINCT)
        return "Check DNS filters and competing network tools, then reboot and retry.";
    if (!d->profile || !d->auth)
        return "Check status.openpak.org and retry on another network.";
    if (d->udp_error)
        return "Could not run the UDP test. Reconnect and retry.";
    if (d->replies != 15)
        return "Missing UDP replies. Check service status and compare another network.";
    if (d->changed)
        return "NAT may restrict peer connections. Compare another network or ask your ISP.";
    return "Checks passed. If joining fails, verify your account link and try another network.";
}

// Only fixed labels and categorical results leave the test. No raw errors or addresses.
void diag_report(const diagnostics *d, char *out, size_t cap) {
    int n = snprintf(out, cap, "Switch Patcher %s\n", OPENPAK_VERSION);
    for (int i = 0; i < DIAG_ROWS && n >= 0 && (size_t)n < cap; i++) {
        int added = snprintf(out + n, cap - n, "%s: %s\n", diag_labels[i], diag_value(d, i));
        if (added < 0)
            break;
        n += added;
    }
}

static uint32_t resolve(const char *name) {
    struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_DGRAM}, *list = NULL;
    if (getaddrinfo(name, NULL, &hints, &list) != 0 || !list)
        return 0;
    uint32_t ip = ((struct sockaddr_in *)list->ai_addr)->sin_addr.s_addr;
    freeaddrinfo(list);
    return ntohl(ip);
}

static enum dns_result classify(uint32_t a, uint32_t b) {
    if (!a || !b)
        return DNS_FAILED;
    if ((a >> 24) == 127 || (b >> 24) == 127)
        return DNS_BLOCKED;
    return a == b ? DNS_SAME : DNS_DISTINCT;
}

// All four destinations share one source socket. Never send to a DNS answer.
// Type 1 returns the external port and address seen by that particular endpoint.
static void probe(diagnostics *d, const uint32_t servers[2]) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        d->udp_error = true;
        return;
    }
    struct sockaddr_in dst[4] = {0};
    uint32_t request[4] = {htonl(1)}, first[2] = {0};
    for (int i = 0; i < 4; i++) {
        dst[i].sin_family = AF_INET;
        dst[i].sin_addr.s_addr = servers[i / 2];
        dst[i].sin_port = htons(i % 2 ? 10125 : 10025);
    }
    for (int round = 0; round < 2 && d->replies != 15; round++) {
        for (int i = 0; i < 4; i++) {
            if (d->replies & (1u << i))
                continue;
            if (sendto(fd, request, sizeof(request), 0, (struct sockaddr *)&dst[i], sizeof(dst[i])) !=
                sizeof(request))
                d->udp_error = true;
        }
        // Bound both the packet count and wait time, including malformed replies.
        for (int j = 0; j < 12 && d->replies != 15; j++) {
            struct pollfd p = {.fd = fd, .events = POLLIN};
            int ready = poll(&p, 1, 200);
            if (!ready) {
                if (j >= 3)
                    break;
                continue;
            }
            if (ready < 0 || !(p.revents & POLLIN)) {
                d->udp_error = true;
                break;
            }
            struct sockaddr_in src = {0};
            socklen_t len = sizeof(src);
            uint32_t reply[5];
            if (recvfrom(fd, reply, sizeof(reply), 0, (struct sockaddr *)&src, &len) != 16 ||
                reply[0] != request[0] || !reply[1] || ntohl(reply[1]) > 65535 || !reply[2])
                continue;
            for (int i = 0; i < 4; i++) {
                if (src.sin_addr.s_addr != dst[i].sin_addr.s_addr || src.sin_port != dst[i].sin_port ||
                    (d->replies & (1u << i)))
                    continue;
                if (!d->replies)
                    memcpy(first, reply + 1, sizeof(first));
                else if (memcmp(first, reply + 1, sizeof(first)))
                    d->changed = true;
                d->replies |= 1u << i;
            }
        }
    }
    close(fd);
}

#ifndef OPENPAK_HOST_TEST
static bool reachable(const char *url, const char *key) {
    char err[128];
    size_t len;
    char *body = openpak_http_get(url, 256 * 1024, &len, err, sizeof(err));
    bool ok = body && strstr(body, key);
    free(body);
    return ok;
}

void diag_run(diagnostics *d) {
    if (!d->enabled || d->reboot || !openpak_connected() || R_FAILED(socketInitializeDefault()))
        return;
    d->online = true;
    if (curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK) {
        d->profile = reachable("https://openpak.org/api/v1/network/profile?platform=switch", "\"redirect\"");
        d->auth = reachable("https://openpak.org/api/v1/auth/config", "\"turnstile\"");
        curl_global_cleanup();
    }
    uint32_t a = resolve("nncs1-lp1.n.n.srv.nintendo.net");
    uint32_t b = resolve("nncs2-lp1.n.n.srv.nintendo.net");
    d->dns = classify(a, b);
    uint32_t servers[] = {inet_addr("145.241.199.19"), inet_addr("145.241.228.207")};
    probe(d, servers);
    socketExit();
}
#endif
