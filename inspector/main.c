// SPDX-License-Identifier: AGPL-3.0-only
#include "scan.h"
#include <stdio.h>
#ifdef OPENPAK_HOST_TEST
#include "hosts.h"
int main(int argc,char **argv) {
    if(argc!=2)return 2;
    openpak_root=argv[1];
    SdCheck checks[CHECK_COUNT];
    scan_card(checks);
    for(int i=0;i<CHECK_COUNT;i++)
        printf("%d|%s|%s|%s\n",checks[i].level,checks[i].label,checks[i].path,checks[i].detail);
    return 0;
}
#else
#include <switch.h>

static void draw(const SdCheck *checks,int selected) {
    const char *names[]={"OK","Info","Review","Fix"};
    const int colors[]={32,36,33,31};
    consoleClear();
    printf("\x1b[36;1m\n  OPENPAK   /   SD INSPECTOR                              BETA 0.1.0\x1b[0m\n");
    printf("  Offline  |  Read only  |  No reports sent\n\n");
    for(int i=0;i<CHECK_COUNT;i++) {
        const SdCheck *c=&checks[i];
        printf("  %s %-27s  \x1b[%dm%-8s\x1b[0m %s\n",i==selected?">":" ",c->label,
            colors[c->level],names[c->level],i==0?c->detail:"");
    }
    const SdCheck *c=&checks[selected];
    printf("\n  \x1b[36;1m%s\x1b[0m\n  %s\n\n  %s\n  %s\n",c->label,c->path,c->detail,c->advice);
    printf("\n  Back up files on a PC before making changes. Never delete backups.\n");
    printf("  NAT error? Check the connection first. Do not remove files for NAT.\n");
    printf("\n  [Up/Down] Select       [A] Scan again       [+] Exit\n");
    consoleUpdate(NULL);
}

int main(void) {
    consoleInit(NULL);
    if(R_FAILED(romfsInit())) {
        printf("Could not load Inspector resources. Reinstall the app. Press + to exit.\n");
        consoleUpdate(NULL);
        padConfigureInput(1,HidNpadStyleSet_NpadStandard);
        PadState pad;padInitializeDefault(&pad);
        while(appletMainLoop()) { padUpdate(&pad);if(padGetButtonsDown(&pad)&HidNpadButton_Plus)break;consoleUpdate(NULL); }
        consoleExit(NULL);return 1;
    }
    padConfigureInput(1,HidNpadStyleSet_NpadStandard);
    PadState pad;padInitializeDefault(&pad);
    SdCheck checks[CHECK_COUNT];
    int selected=0;
    bool scan=true;
    while(appletMainLoop()) {
        padUpdate(&pad);
        u64 down=padGetButtonsDown(&pad);
        if(down&HidNpadButton_Plus)break;
        if(scan || (down&HidNpadButton_A)) {
            consoleClear();printf("\n  Checking SD card...\n");consoleUpdate(NULL);
            scan_card(checks);
            selected=0;
            for(int i=1;i<CHECK_COUNT;i++)if(checks[i].level>checks[selected].level)selected=i;
            scan=false;
        } else if(down&HidNpadButton_AnyUp) selected=(selected+CHECK_COUNT-1)%CHECK_COUNT;
        else if(down&HidNpadButton_AnyDown) selected=(selected+1)%CHECK_COUNT;
        else { consoleUpdate(NULL);continue; }
        draw(checks,selected);
    }
    romfsExit();consoleExit(NULL);return 0;
}
#endif
