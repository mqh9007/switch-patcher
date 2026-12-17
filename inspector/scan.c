// SPDX-License-Identifier: AGPL-3.0-only
#include "scan.h"
#include "hosts.h"
#include "installtrust.h"
#include "system.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

const char *openpak_root="";
#define HOSTS "/atmosphere/hosts/"
static SdCheck hosts_check(const char *label,const char *path) {
    SdCheck c={CHECK_INFO,label,path,"No OpenPak rules found here.",
        "This can be normal before setup or while Nintendo is selected."};
    char full[512],line[1024];
    snprintf(full,sizeof(full),"%s%s",openpak_root,path);
    FILE *f=fopen(full,"rb");
    if(!f && errno==ENOENT)return c;
    bool inside=false,seen=false,extra=false,bad=!f,rules=false;
    size_t bytes=0;
    while(f && fgets(line,sizeof(line),f)) {
        size_t n=strlen(line);
        bytes+=n;
        if(bytes>0x8000 || !n || (n==sizeof(line)-1 && line[n-1]!='\n')) { bad=true;break; }
        line[strcspn(line,"\r\n")]=0;
        char *p=line+strspn(line," \t");
        if(!strcmp(p,OPENPAK_BEGIN)) { if(seen)bad=true; inside=seen=true; }
        else if(!strcmp(p,OPENPAK_END)) { if(!inside)bad=true;inside=false; }
        else if(*p && *p!='#' && *p!=';') {
            if(inside)rules=true;
            else extra=true;
        }
    }
    if(f) { if(ferror(f))bad=true;fclose(f); }
    if(bad || inside || (seen && !rules) || extra) {
        c.level=CHECK_REVIEW;
        c.detail=extra?"Other host rules may compete with OpenPak.":"Unreadable file, size issue or incomplete OpenPak block.";
        c.advice="Back up hosts. Reapply OpenPak with Switch Patcher, then reboot.";
    } else if(seen) {
        c.level=CHECK_OK;c.detail="One complete OpenPak block, no extra active lines.";
        c.advice="This checks the file structure only. Test your connection separately.";
    }
    return c;
}

static SdCheck profiles(void) {
    SdCheck c={CHECK_OK,"Other hosts",HOSTS,"No competing profile filenames found.","Keep any .bak files."};
    char path[512];snprintf(path,sizeof(path),"%s%s",openpak_root,HOSTS);
    DIR *d=opendir(path);
    if(!d && errno==ENOENT)return c;
    if(d) {
        for(struct dirent *e;(e=readdir(d));) {
            const char *s=e->d_name;
            size_t n=strlen(s);
            if(!strcasecmp(s,"sysmmc.txt") || (n>11 && !strncasecmp(s,"emummc_",7) && !strcasecmp(s+n-4,".txt"))) {
                c.level=CHECK_REVIEW;c.detail="sysmmc.txt or an emummc_*.txt profile exists.";
                c.advice="Keep a backup. Reapply OpenPak to park competing profiles.";
                break;
            }
        }
        closedir(d);
    } else {
        c.level=CHECK_REVIEW;c.detail="Cannot read hosts directory.";c.advice="Check the SD card on a PC.";
    }
    return c;
}

static bool has_client_cert_fallback(void) {
    char cert[512],key[512];
    snprintf(cert,sizeof(cert),"%s/atmosphere/config/openpak/ssl_client.pem",openpak_root);
    snprintf(key,sizeof(key),"%s/atmosphere/config/openpak/ssl_client_key.pem",openpak_root);
    FILE *fc=fopen(cert,"rb"),*fk=fopen(key,"rb");
    bool ok=fc!=NULL && fk!=NULL;
    if(fc)fclose(fc);
    if(fk)fclose(fk);
    return ok;
}

static SdCheck identity_setting(void) {
    SdCheck c={CHECK_INFO,"PRODINFO sign-in","/exosphere.ini","No active PRODINFO blanking setting detected.",
        "This check reads configuration only. It cannot verify authentication."};
    char path[512],line[512];
    snprintf(path,sizeof(path),"%s%s",openpak_root,c.path);
    FILE *f=fopen(path,"rb");
    if(!f && errno==ENOENT)return c;
    bool section=false,failed=!f,blanked=false;
    size_t count=0;
    while(f && fgets(line,sizeof(line),f)) {
        if(++count>1024 || (strlen(line)==sizeof(line)-1 && !strchr(line,'\n'))) { failed=true;break; }
        line[strcspn(line,";#\r\n")]=0;
        char *p=line+strspn(line," \t");
        if(*p=='[')section=!strncmp(p,"[exosphere]",11);
        char key[64],value[16];
        if(section && sscanf(p,"%63[^= \t] = %15s",key,value)==2 &&
           (!strcmp(key,"blank_prodinfo_emummc") || !strcmp(key,"blank_prodinfo_sysmmc")) && !strcmp(value,"1"))
            blanked=true;
    }
    if(f) { if(ferror(f))failed=true;fclose(f); }
    if(failed) {
        c.level=CHECK_REVIEW;c.detail="Cannot read the full configuration.";c.advice="Check the file on a PC.";
    } else if(blanked) {
        if(has_client_cert_fallback()) {
            c.level=CHECK_OK;c.detail="PRODINFO blanking is enabled; OpenPak fallback client certificate is installed.";
            c.advice="Leave PRODINFO blanking enabled. OpenPak handles sign-in automatically.";
        } else {
            c.level=CHECK_REVIEW;c.detail="PRODINFO blanking is on without an OpenPak fallback client certificate.";
            c.advice="Reapply OpenPak with Switch Patcher v0.4.0+ to install the fallback certificate.";
        }
    }
    return c;
}

void scan_card(SdCheck checks[CHECK_COUNT]) {
    static char fw[64],loader[256],loader_path[320];
    bool supported=openpak_firmware_supported(fw,sizeof(fw));
    checks[0]=(SdCheck){supported?CHECK_OK:CHECK_REVIEW,"System firmware","System Settings",fw,
        supported?"Supported by this build.":"Check the supported firmware list before enabling OpenPak."};
    checks[1]=inspect_stock();
    checks[2]=inspect_package();
    checks[3]=inspect_boot();
    checks[4]=inspect_overlay();
    if(openpak_loader_override(loader,sizeof(loader))) {
        for(char *p=loader;*p;++p)if((unsigned char)*p<32 || (unsigned char)*p>126)*p='?';
        snprintf(loader_path,sizeof(loader_path),"/atmosphere/kips/%s",loader);
        checks[5]=(SdCheck){CHECK_REVIEW,"Loader override",loader_path,"A Loader override can stop OpenPak titles launching.",
            "Back up the named KIP. Check with its maintainer before disabling it."};
    } else checks[5]=(SdCheck){CHECK_INFO,"Loader override","/atmosphere/kips","No matching Loader override detected.",
        "Other modules are outside this check."};
    checks[6]=hosts_check("Default hosts",HOSTS "default.txt");
    checks[7]=hosts_check("emuMMC hosts",HOSTS "emummc.txt");
    checks[8]=profiles();
    checks[9]=identity_setting();
}
