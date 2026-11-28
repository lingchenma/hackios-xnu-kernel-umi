/* Temporary system-bag ABI, explicit diagnostic boot/root opt-in only.
 * Original MKB state events are implemented. Ordinary item-key wrapping and
 * filesystem protection remain unchanged; this is not full data protection.
 */
#ifndef UMI_AKS_NATIVE_H
#define UMI_AKS_NATIVE_H
#include <kern/clock.h>
static struct {
    IOLock *lock;
    task_t controller;
    bool enabled, installed, awaitingLoad, firstEventSent;
    uint32_t failedAttempts;
    uint64_t backoffDeadlineNs;
    UmiLabBag bag;
} umi_native;
static uint64_t umi_native_now_ns(void) {
    uint64_t abs = 0, ns = 0;
    clock_get_uptime(&abs);
    absolutetime_to_nanoseconds(abs, &ns);
    return ns;
}
static uint32_t umi_native_delay_sec(uint32_t failures) {
    if (failures < 3) return 0;
    if (failures >= 12) return 300;
    return 1u << (failures - 3);
}
static uint32_t umi_native_backoff_sec(void) {
    uint64_t now = umi_native_now_ns();
    if (umi_native.backoffDeadlineNs <= now) return 0;
    uint64_t rem = (umi_native.backoffDeadlineNs - now + 999999999ULL) / 1000000000ULL;
    return rem > UINT32_MAX ? UINT32_MAX : (uint32_t)rem;
}
static void umi_native_record_failure(void) {
    if (umi_native.failedAttempts < UINT32_MAX) umi_native.failedAttempts++;
    uint32_t delay = umi_native_delay_sec(umi_native.failedAttempts);
    umi_native.backoffDeadlineNs = delay ? umi_native_now_ns() + (uint64_t)delay * 1000000000ULL : 0;
}
static void umi_native_clear_failures(void) {
    umi_native.failedAttempts = 0;
    umi_native.backoffDeadlineNs = 0;
}
static bool umi_native_init(void) {
    umi_native.lock=IOLockAlloc();
    if(!umi_native.lock)return false;
    int lab=0,boot=0;
    if(PE_parse_boot_argn("umi_aks_lab",&lab,sizeof(lab)) && lab==1 &&
       PE_parse_boot_argn("umi_aks_system_boot",&boot,sizeof(boot)) && boot==1) {
        /* The service is locked before registerService: there is no interval
         * in which early clients see a disabled passcode while loading waits. */
        umi_native.enabled=true;umi_native.awaitingLoad=true;
        IOLog("UMI AKS native: boot starts locked awaiting persisted system bag\n");
    }
    return true;
}
static UmiLabBag *umi_native_local(UmiAksLab *s,uint64_t handle) {
    for(unsigned i=0;i<4;i++)if(s->bags[i].handle && s->bags[i].handle==handle)return &s->bags[i];
    return NULL;
}
static uint32_t umi_native_flags(void) {
    if(!umi_native.enabled)return 6;
    if(!umi_native.installed)return umi_native.awaitingLoad?1:6;
    if(lab_bag_no_passcode(umi_native.bag.blob,LAB_BAG_SIZE))return 6;
    return (umi_native.bag.unlocked?0:1)|(umi_native.bag.everUnlocked?4:0);
}
static size_t umi_native_state(uint8_t der[128]) {
    if(umi_native.installed) {
        return lab_state_der_ex(&umi_native.bag,umi_native.failedAttempts,umi_native_backoff_sec(),der);
    }
    size_t n=2;
    n=lab_der_field(der,n,"sb",0);n=lab_der_field(der,n,"sr",0);
    n=lab_der_field(der,n,"ss",umi_native.awaitingLoad?1:6);n=lab_der_field(der,n,"sas",0);
    n=lab_der_field(der,n,"sfa",0);n=lab_der_field(der,n,"sgs",0);
    n=lab_der_field(der,n,"sls",umi_native.awaitingLoad?1:3);n=lab_der_field(der,n,"sgpe",0);
    n=lab_der_field(der,n,"srcd",0);der[0]=0x31;der[1]=(uint8_t)(n-2);return n;
}
/* Called with the per-client lock held. Lock order: client, then system. */
static bool umi_native_method(UmiAksLab *s,uint32_t sel,IOExternalMethodArguments *a,
                              bool admin,bool deviceEntitled,IOReturn *answer,uint32_t *events) {
    if(!umi_native.lock)return false;
    IOLockLock(umi_native.lock);
    bool handled=true;
    uint32_t before=umi_native_flags();
    *events=0;
    IOReturn ret=kIOReturnBadArgument;
    const uint64_t *v=a->scalarInput;uint64_t *out=a->scalarOutput;
    uint8_t oldpass[LAB_MAX_SECRET]={0},newpass[LAB_MAX_SECRET]={0};
    uint8_t master[32]={0},uuid[16]={0},blob[LAB_BAG_SIZE]={0},der[128]={0};
    UmiLabBag *bag=NULL,*candidate=NULL;
    if(sel==0x7c) {
        int boot=0;
        if(!admin||current_task()!=s->owner||!PE_parse_boot_argn("umi_aks_lab",&boot,sizeof(boot))||boot!=1){ret=kIOReturnNotPrivileged;goto done;}
        if(a->scalarInputCount!=2||!v||v[0]!=0x554d4e41||v[1]>2||a->structureInputSize||a->scalarOutputCount)goto done;
        if(v[1]) {
            if(umi_native.enabled) {
                if(v[1]!=2 || umi_native.controller || !umi_native.awaitingLoad || umi_native.installed) {
                    ret=kIOReturnBusy;goto done;
                }
                /* A root controller may adopt the pending boot, never reset it
                 * to fresh/passwordless mode when persistence is missing. */
                task_reference(s->owner);umi_native.controller=s->owner;
                ret=kIOReturnSuccess;goto done;
            }
            task_reference(s->owner);umi_native.controller=s->owner;umi_native.enabled=true;
            umi_native.awaitingLoad=v[1]==2;umi_native.firstEventSent=false;
            ret=kIOReturnSuccess;goto done;
        }
        if(!umi_native.enabled||umi_native.controller!=s->owner)
        {
            ret=kIOReturnNotPrivileged;goto done;
        }
        task_deallocate(umi_native.controller);
        umi_native.controller=NULL;
        umi_native.enabled=false;
        umi_native.installed=false;
        umi_native.awaitingLoad=false;
        umi_native_clear_failures();
        lab_wipe(&umi_native.bag,sizeof(umi_native.bag));
        ret=kIOReturnSuccess;
        goto done;
    }
    if(!umi_native.enabled){handled=false;goto done;}
    /* Deliberately retain the prior ordinary item-key path. This mode tests
     * system-bag management, not migration of the existing system keychain. */
    if((sel==0xa||sel==0xb) && (!a->scalarInputCount||!v||
        ((v[0]&0xffff0000)!=0x554d0000&&(v[0]&0xffff0000)!=0x554e0000))) {handled=false;goto done;}
    if(!(sel==2||sel==3||sel==4||sel==5||sel==6||sel==7||sel==8||sel==9||sel==0xa||sel==0xb||sel==0xc||
         sel==0xd||sel==0xe||sel==0xf||sel==0x11||sel==0x17||sel==0x20||sel==0x23||sel==0x69)) {handled=false;goto done;}
    if(current_task()!=s->owner){ret=kIOReturnNotPrivileged;goto done;}
    if(a->scalarInputCount&&!v)goto done;
    if(sel==2 && a->scalarInputCount==6 && v[0]!=0){handled=false;goto done;}
    /* SpringBoard's original entitlement permits device lock/unlock only.
     * It does not permit controlling this experiment, replacing a bag, or
     * exporting its serialization. Never trust a process name or client input. */
    if(!(sel==7||sel==0xe||sel==0x11||sel==0x17||sel==0x23) && !admin &&
       !(deviceEntitled && a->scalarInputCount && v[0]==0 && (sel==8||sel==9||sel==0x20))) {
        ret=kIOReturnNotPrivileged;goto done;
    }
    if(sel==2||sel==6){ret=umi_lab_method(s,sel,a);goto done;}
    if(sel==0xe) {
        if(a->scalarInputCount>1||(a->scalarInputCount&&v[0])||a->structureInputSize||!out||a->scalarOutputCount!=1)goto done;
        /* Original keybagd --init loads only on 0xe00002f0 (NotFound). */
        if(umi_native.awaitingLoad){ret=kIOReturnNotFound;goto done;}
        out[0]=0;ret=kIOReturnSuccess;goto done;
    }
    if(!a->scalarInputCount)goto done;
    if(v[0]) {
        bag=umi_native_local(s,v[0]);
        if(!bag){ret=kIOReturnNotFound;goto done;}
    } else if(umi_native.installed)
    {bag=&umi_native.bag;}
    if(sel==0xf) {
        /* Missing persisted credentials must never become a fresh passwordless bag. */
        if(umi_native.awaitingLoad){ret=kIOReturnNotReady;goto done;}
        if(a->scalarInputCount!=11||!out||a->scalarOutputCount!=1||a->structureInputSize||
           (v[1]!=0&&v[1]!=4)||v[2]!=0xff||v[7]||v[8]||v[9]||v[10]) {
            IOLog("UMI AKS native: sel=0xf rejected args count=%u flags=%llu mask=%llu ext=%d\n",
                  a->scalarInputCount,v[1],v[2],!!(v[7]||v[8]||v[9]||v[10]));
            goto done;
        }
        uint64_t oldLen=v[4],newLen=v[6];
        if(oldLen>LAB_MAX_SECRET||newLen>LAB_MAX_SECRET)goto done;
        if(newLen){
            ret=lab_secret(v[5],newLen,newpass);
            if(ret)goto done;
        }
        if(bag) {
            if(lab_bag_no_passcode(bag->blob,LAB_BAG_SIZE)) {
                if(oldLen){ret=kIOReturnNotPermitted;goto done;}
                if(!newLen){ret=kIOReturnBadArgument;goto done;}
                if(lab_open_bag(bag->blob,LAB_BAG_SIZE,NULL,0,master)){ret=kIOReturnError;goto done;}
            } else {
                if(!v[0]&&umi_native_backoff_sec()){ret=kIOReturnNotReady;goto done;}
                if(!oldLen){if(!v[0])umi_native_record_failure();ret=kIOReturnNotPermitted;goto done;}
                ret=lab_secret(v[3],oldLen,oldpass);if(ret)goto done;
                if(lab_open_bag(bag->blob,LAB_BAG_SIZE,oldpass,oldLen,master)) {
                    if(!v[0])umi_native_record_failure();
                    ret=kIOReturnNotPermitted;goto done;
                }
                if(!v[0])umi_native_clear_failures();
            }
            memcpy(uuid,bag->blob+48,16);
        } else {
            if(v[0]||oldLen){ret=kIOReturnNotPermitted;goto done;}
            if(!newLen){ret=kIOReturnBadArgument;goto done;}
            lab_random(master,32);lab_random(uuid,16);
        }
        for(unsigned i=0;i<4;i++)if(!s->bags[i].handle){candidate=&s->bags[i];break;}
        if(!candidate||s->sequence>=0xfffe){ret=kIOReturnNoResources;goto done;}
        if(lab_seal_bag(newLen?newpass:NULL,newLen,uuid,master,blob)){ret=kIOReturnError;goto done;}
        candidate->handle=0x554e0000|++s->sequence;
        candidate->unlocked=candidate->everUnlocked=true;
        memcpy(candidate->blob,blob,sizeof(blob));memcpy(candidate->master,master,32);
        out[0]=candidate->handle;ret=kIOReturnSuccess;
        IOLog("UMI AKS native: staged %s candidate; active bag unchanged\n",newLen?"passcode":"passwordless");goto done;
    }
    if(sel==5) {
        if(a->scalarInputCount!=4||!v[0]||!bag||v[1]||a->structureInputSize||a->scalarOutputCount) {
            IOLog("UMI AKS native: sel=0x5 rejected count=%u h=0x%llx kind=%llu bag=%d\n",
                  a->scalarInputCount,(unsigned long long)v[0],v[1],bag!=NULL);
            goto done;
        }
        bool noPass=lab_bag_no_passcode(bag->blob,LAB_BAG_SIZE);
        bool unlocked=noPass?true:(v[3]!=0);
        if(noPass) {
            if(v[3]){ret=kIOReturnNotPermitted;goto done;}
            if(lab_open_bag(bag->blob,LAB_BAG_SIZE,NULL,0,master)){ret=kIOReturnNotPermitted;goto done;}
        } else if(unlocked) {
            ret=lab_secret(v[2],v[3],newpass);if(ret)goto done;
            if(lab_open_bag(bag->blob,LAB_BAG_SIZE,newpass,v[3],master)){ret=kIOReturnNotPermitted;goto done;}
        } else if(v[2])goto done;
        UmiLabBag replacement={};memcpy(replacement.blob,bag->blob,LAB_BAG_SIZE);
        replacement.unlocked=unlocked;
        replacement.everUnlocked=unlocked;
        if(unlocked)memcpy(replacement.master,master,32);
        lab_wipe(&umi_native.bag,sizeof(umi_native.bag));umi_native.bag=replacement;
        lab_wipe(&replacement,sizeof(replacement));umi_native.installed=true;umi_native.awaitingLoad=false;
        umi_native_clear_failures();ret=kIOReturnSuccess;
        IOLog("UMI AKS native: installed system candidate; locked=%d no_pass=%d\n",!unlocked,noPass);goto done;
    }
    if(sel==0x69) {
        /* Verify the installed secret after save/install. This is not an
         * effaceable-storage roll or protection against old serialized bags. */
        if(a->scalarInputCount!=3||a->structureInputSize||a->scalarOutputCount||!bag) {
            IOLog("UMI AKS native: sel=0x69 rejected count=%u bag=%d\n",a->scalarInputCount,bag!=NULL);
            goto done;
        }
        if(lab_bag_no_passcode(bag->blob,LAB_BAG_SIZE)) {
            if(v[2]){ret=kIOReturnNotPermitted;goto done;}
            ret=lab_open_bag(bag->blob,LAB_BAG_SIZE,NULL,0,master)?kIOReturnNotPermitted:kIOReturnSuccess;
            goto done;
        }
        ret=lab_secret(v[1],v[2],newpass);if(ret)goto done;
        ret=lab_open_bag(bag->blob,LAB_BAG_SIZE,newpass,v[2],master)?kIOReturnNotPermitted:kIOReturnSuccess;
        goto done;
    }
    if(v[0]) {ret=umi_lab_method(s,sel,a);goto done;}
    if(sel==7) {
        if(a->scalarInputCount!=1||a->structureInputSize||!out||a->scalarOutputCount!=1)goto done;
        out[0]=umi_native_flags();ret=kIOReturnSuccess;goto done;
    }
    if(sel==0x11||sel==0x23) {
        if(a->scalarInputCount!=1||a->structureInputSize||a->scalarOutputCount)goto done;
        ret=lab_answer(a,der,umi_native_state(der));goto done;
    }
    if(sel==4){ret=kIOReturnNotPermitted;goto done;}
    if(sel==3||sel==0x17) {
        if(a->scalarInputCount!=1||a->structureInputSize||a->scalarOutputCount)goto done;
        if(!bag){ret=kIOReturnNotReady;goto done;}
        ret=lab_answer(a,sel==3?bag->blob:bag->blob+48,sel==3?LAB_BAG_SIZE:16);goto done;
    }
    if(sel==8||sel==0x20||sel==0xd) {
        if(a->scalarInputCount!=1||a->structureInputSize||a->scalarOutputCount)goto done;
        if(bag&&!lab_bag_no_passcode(bag->blob,LAB_BAG_SIZE)){lab_wipe(bag->master,32);bag->unlocked=false;}
        ret=kIOReturnSuccess;goto done;
    }
    if(sel==9||sel==0xc) {
        if(a->scalarInputCount!=3||a->structureInputSize||a->scalarOutputCount)goto done;
        if(!bag){ret=umi_native.awaitingLoad?kIOReturnNotReady:(!v[2])?kIOReturnSuccess:kIOReturnNotPermitted;goto done;}
        if(lab_bag_no_passcode(bag->blob,LAB_BAG_SIZE)) {
            if(v[2]){ret=kIOReturnNotPermitted;goto done;}
            if(lab_open_bag(bag->blob,LAB_BAG_SIZE,NULL,0,master)){ret=kIOReturnError;goto done;}
            memcpy(bag->master,master,32);bag->unlocked=bag->everUnlocked=true;ret=kIOReturnSuccess;goto done;
        }
        if(umi_native_backoff_sec()){ret=kIOReturnNotReady;goto done;}
        ret=lab_secret(v[1],v[2],newpass);
        if(ret||lab_open_bag(bag->blob,LAB_BAG_SIZE,newpass,v[2],master)) {
            umi_native_record_failure();ret=kIOReturnNotPermitted;goto done;
        }
        umi_native_clear_failures();
        memcpy(bag->master,master,32);bag->unlocked=bag->everUnlocked=true;ret=kIOReturnSuccess;goto done;
    }
done:
    /* The original MKB event ABI is state-changed and FIRST unlock, not a
     * lock/unlock pair. Deliver after dropping both locks; observers re-query
     * the current state. No notification on rejected authentication. */
    if(handled && ret==kIOReturnSuccess) {
        if(before!=umi_native_flags())*events|=1;
        if(umi_native.enabled && umi_native.installed && umi_native.bag.everUnlocked && !umi_native.firstEventSent) {
            umi_native.firstEventSent=true;*events|=2;
        }
    }
    lab_wipe(oldpass,sizeof(oldpass));lab_wipe(newpass,sizeof(newpass));lab_wipe(master,sizeof(master));
    lab_wipe(uuid,sizeof(uuid));lab_wipe(blob,sizeof(blob));lab_wipe(der,sizeof(der));
    IOLockUnlock(umi_native.lock);*answer=ret;return handled;
}
#endif
