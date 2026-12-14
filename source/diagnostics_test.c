#define OPENPAK_HOST_TEST
#define OPENPAK_VERSION "test"
#include "diagnostics.c"
#include <assert.h>
#include <sys/wait.h>

int main(int argc, char **argv) {
    diagnostics d = {.enabled = true,
                     .hosts_ok = true,
                     .online = true,
                     .profile = true,
                     .auth = true,
                     .dns = DNS_DISTINCT};
    if (argc == 2 && !strcmp(argv[1], "--live")) {
        uint32_t live[] = {inet_addr("145.241.199.19"), inet_addr("145.241.228.207")};
        probe(&d, live);
        printf("OpenPak UDP mask %u, error %d\n", d.replies, d.udp_error);
        return d.replies != 15;
    }
    assert(resolve("127.0.0.1") == 0x7f000001);
    assert(classify(0, 1) == DNS_FAILED && classify(1, 1) == DNS_SAME);
    assert(classify(0x7f000001, 1) == DNS_BLOCKED && classify(1, 2) == DNS_DISTINCT);
    assert(strstr(diag_advice(&d), "Missing UDP"));
    d.reboot = true;
    assert(!strcmp(diag_value(&d, 4), "Skipped"));
    d.reboot = false;
    uint32_t servers[] = {inet_addr("127.0.0.1"), inet_addr("127.0.0.2")};
    int fd[4];
    for (int i = 0; i < 4; i++) {
        struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(i % 2 ? 10125 : 10025)};
        addr.sin_addr.s_addr = servers[i / 2];
        fd[i] = socket(AF_INET, SOCK_DGRAM, 0);
        assert(bind(fd[i], (struct sockaddr *)&addr, sizeof(addr)) == 0);
    }
    pid_t pid = fork();
    assert(pid >= 0);
    if (!pid) {
        alarm(5);
        struct sockaddr_in src;
        socklen_t len = sizeof(src);
        uint16_t port = 0;
        for (int i = 0; i < 4; i++) {
            uint32_t packet[4];
            assert(recvfrom(fd[i], packet, sizeof(packet), 0, (struct sockaddr *)&src, &len) == 16);
            assert(packet[0] == htonl(1) && (!port || port == src.sin_port));
            port = src.sin_port;
            packet[1] = htonl(i == 3 ? 43211 : 43210);
            packet[2] = inet_addr("192.0.2.1");
            assert(sendto(fd[i], packet, 16, 0, (struct sockaddr *)&src, len) == 16);
        }
        _exit(0);
    }
    probe(&d, servers);
    int status;
    assert(waitpid(pid, &status, 0) == pid && status == 0);
    assert(!d.udp_error && d.replies == 15 && d.changed);
    assert(strstr(diag_advice(&d), "restrict"));
    char report[768];
    diag_report(&d, report, sizeof(report));
    assert(!strstr(report, "192.0.2") && !strstr(report, "4321") && strstr(report, "Varies"));
    d.changed = false;
    assert(strstr(diag_advice(&d), "passed"));
    puts("diagnostics tests passed");
}
