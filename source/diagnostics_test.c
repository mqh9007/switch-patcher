#ifndef OPENPAK_HOST_TEST
#define OPENPAK_HOST_TEST
#endif
#define OPENPAK_VERSION "test"
#include "diagnostics.c"
#include <assert.h>
#include <sys/wait.h>

int main(void) {
    diagnostics d = {.enabled = true,
                     .hosts_ok = true,
                     .online = true,
                     .profile = true,
                     .auth = true,
                     .cert = CERT_ACTIVE,
                     .dns = DNS_DISTINCT};
    assert(resolve("127.0.0.1") == 0x7f000001);
    assert(classify(0, 1) == DNS_FAILED && classify(1, 1) == DNS_SAME);
    assert(classify(0x7f000001, 1) == DNS_BLOCKED && classify(1, 2) == DNS_DISTINCT);
    assert(strstr(diag_advice(&d), "Missing UDP"));
    diagnostics skipped = d;
    skipped.replies = LEGACY_NAT_SKIPPED;
    assert(!strcmp(diag_value(&skipped, 5), "Skipped"));
    assert(!strcmp(diag_value(&skipped, 6), "Skipped"));
    assert(!strcmp(diag_value(&skipped, 7), "Skipped"));
    assert(!strcmp(diag_value_ui(&skipped, 7), openpak_tr(STR_DIAG_VAL_SKIPPED)));
    assert(strstr(diag_advice(&skipped), "Peer connectivity is untested"));
    char skipped_report[768];
    diag_report(&skipped, skipped_report, sizeof(skipped_report));
    assert(strstr(skipped_report, "External mapping: Skipped\n"));
    assert(!strstr(skipped_report, "No reply"));
    uint32_t configured = ntohl(inet_addr(NAT_SERVER_IP));
    assert(configured_same(configured, configured));
    assert(!configured_same(configured, 0x01020304));
    assert(!configured_same(0x01020304, 0x01020304));
    assert(!configured_same(0, 0));
    skipped.dns = classify(configured, configured);
    skipped.dns_configured_same = configured_same(configured, configured);
    assert(skipped.dns == DNS_SAME && dns_acceptable(&skipped));
    assert(strstr(diag_advice(&skipped), "Peer connectivity is untested"));
    assert(!strcmp(diag_advice_ui(&skipped), openpak_tr(STR_DIAG_VAL_SKIPPED)));
    skipped.dns = classify(0x01020304, 0x01020304);
    skipped.dns_configured_same = configured_same(0x01020304, 0x01020304);
    assert(skipped.dns == DNS_SAME && !dns_acceptable(&skipped));
    assert(strstr(diag_advice(&skipped), "Check DNS"));
    assert(!strcmp(diag_advice_ui(&skipped), openpak_tr(STR_DIAG_ADV_DNS)));
    skipped.dns = DNS_BLOCKED;
    skipped.dns_configured_same = true;
    assert(!dns_acceptable(&skipped));
    d.reboot = true;
    assert(!strcmp(diag_value(&d, 1), "Skipped"));
    assert(!strcmp(diag_value(&d, 5), "Skipped"));
    assert(!strcmp(diag_value(&d, 8), "Required"));
    d.reboot = false;
    assert(!strcmp(diag_value(&d, 8), "No changes this session"));

    size_t ca_len = 0;
    assert(read_ca_der("romfs/does-not-exist.der", &ca_len) == NULL && ca_len == 0);
    uint8_t *ca = read_ca_der("romfs/ca.der", &ca_len);
    assert(ca && ca_len > 0);
    assert(classify_cert(1033, 1, ca, ca_len, ca, ca_len) == CERT_ACTIVE);
    uint8_t *modified = malloc(ca_len);
    assert(modified);
    memcpy(modified, ca, ca_len);
    modified[ca_len / 2] ^= 0xff;
    assert(classify_cert(1033, 1, modified, ca_len, ca, ca_len) == CERT_INACTIVE);
    free(modified);
    assert(classify_cert(1033, 1, ca, ca_len - 1, ca, ca_len) == CERT_INACTIVE);
    assert(classify_cert(1033, 1, NULL, 0, ca, ca_len) == CERT_INACTIVE);
    assert(classify_cert(1033, 0, ca, ca_len, ca, ca_len) == CERT_INACTIVE);
    assert(classify_cert(1033, 2, ca, ca_len, ca, ca_len) == CERT_INACTIVE);
    assert(classify_cert(1033, 3, ca, ca_len, ca, ca_len) == CERT_INACTIVE);
    assert(classify_cert(1000, 1, ca, ca_len, ca, ca_len) == CERT_INACTIVE);
    assert(classify_cert(1033, 1, ca, ca_len, NULL, ca_len) == CERT_PROBE_ERROR);
    assert(classify_cert(1033, 1, ca, ca_len, ca, 0) == CERT_PROBE_ERROR);
    free(ca);

    diagnostics cert_diag = {.enabled = true, .hosts_ok = true, .cert = CERT_INACTIVE};
    assert(!strcmp(diag_value(&cert_diag, 1), "Not active"));
    assert(!strcmp(diag_value(&cert_diag, 2), "Network unavailable"));
    assert(strstr(diag_advice(&cert_diag), "package3-openpak") != NULL);

    cert_diag.online = true;
    cert_diag.profile = true;
    cert_diag.auth = true;
    cert_diag.dns = DNS_DISTINCT;
    cert_diag.replies = 15;
    assert(strstr(diag_advice(&cert_diag), "package3-openpak") != NULL);
    assert(!strstr(diag_advice(&cert_diag), "passed"));

    char inactive_report[768];
    diag_report(&cert_diag, inactive_report, sizeof(inactive_report));
    assert(strstr(inactive_report, "OpenPak certificate: Not active\n") != NULL);

    cert_diag.cert = CERT_PROBE_ERROR;
    assert(!strcmp(diag_value(&cert_diag, 1), "Probe error"));
    assert(!strstr(diag_advice(&cert_diag), "passed"));

    cert_diag.cert = CERT_SKIPPED;
    assert(!strcmp(diag_value(&cert_diag, 1), "Skipped"));
    assert(!strstr(diag_advice(&cert_diag), "passed"));

    cert_diag.enabled = false;
    cert_diag.cert = CERT_ACTIVE;
    assert(!strcmp(diag_value(&cert_diag, 1), "Skipped"));

    diagnostics asym = {.enabled = true, .hosts_ok = true, .online = true, .replies = 1u | (2u << 2)};
    assert(!strcmp(diag_value(&asym, 5), "10025 only"));
    assert(!strcmp(diag_value(&asym, 6), "10125 only"));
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
    assert(!strstr(report, "192.0.2") && !strstr(report, "4321") && strstr(report, "Varies") &&
           strstr(report, "OpenPak certificate: Active\n"));
    d.changed = false;
    assert(strstr(diag_advice(&d), "passed"));

    openpak_i18n_set(OPENPAK_LANG_DE);
    assert(strcmp(diag_label_ui(0), "OpenPak Hosts-Dateien") == 0);
    assert(strcmp(diag_value_ui(&d, 1), "Aktiv") == 0);
    assert(strstr(diag_advice_ui(&d), "Prüfung bestanden") != NULL);
    diag_report(&d, report, sizeof(report));
    assert(strstr(report, "OpenPak hosts files: Match\n") != NULL);
    assert(strstr(report, "OpenPak certificate: Active\n") != NULL);
    openpak_i18n_set(OPENPAK_LANG_EN);

    puts("diagnostics tests passed");
}
