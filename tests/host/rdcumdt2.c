/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * UMP vectors and alternate 1 on the fake lower edge bound to the fake host.
 * Host test: the C library is allowed here. Record 0050, section 16.
 */
#include <stdio.h>
#include <string.h>
#include "rdcumdum.h"
#include "rdcumden.h"
#include "rdcuclfb.h"

static int checks, failures;
#define CHECK(x) do { checks++; if (!(x)) { failures++; printf("FAIL %d: %s\n", __LINE__, #x); } } while (0)

static void Put(UCHAR *p, ULONG w)
{
    p[0]=(UCHAR)w; p[1]=(UCHAR)(w>>8); p[2]=(UCHAR)(w>>16); p[3]=(UCHAR)(w>>24);
}
static ULONG Word(const UCHAR *p)
{
    return (ULONG)p[0] | ((ULONG)p[1]<<8) | ((ULONG)p[2]<<16) | ((ULONG)p[3]<<24);
}

static void Codec(void)
{
    static const int sizes[16]={1,1,1,2,2,4,1,1,2,2,2,3,3,4,4,4};
    struct RdcuMdUmp s;
    struct RdcuMdUmpFb gt[8];
    const char *src;
    UCHAR e[4], m[12], group, proto;
    ULONG w[4];
    int t, g, op, n, mode;
    UCHAR block[18]={5,0x26,1,18,0,13,0x26,2,1,0,4,2,0,0x11,0,0,0,0};
    memset(&s,0,sizeof(s));
    for(t=0;t<16;t++) CHECK(RdcuMdUmpWords((UCHAR)t)==sizes[t]);
    CHECK(RdcuMdUmpUp(0,7,32)==0);
    CHECK(RdcuMdUmpUp(64,7,32)==0x80000000UL);
    CHECK(RdcuMdUmpUp(127,7,32)==0xFFFFFFFFUL);
    CHECK(RdcuMdUmpUp(127,7,16)==65535);
    for(mode=1;mode<=2;mode++) for(g=0;g<16;g++) for(op=8;op<=14;op++) {
        memset(&s,0,sizeof(s)); s.proto=(UCHAR)mode;
        e[0]=(UCHAR)((g<<4)|op); e[1]=(UCHAR)((op<<4)|3); e[2]=60; e[3]=100;
        n=RdcuMdUmpFromEvent(&s,e,w);
        CHECK(n==(mode==1?1:2));
        CHECK((w[0]>>28)==(ULONG)(mode==1?2:4));
        n=RdcuMdUmpToMidi(&s,w,m,&group);
        CHECK(group==g && n==((op==12||op==13)?2:3));
        CHECK(m[0]==e[1] && m[1]==e[2]);
        if(op!=12 && op!=13) CHECK(m[2]==e[3]);
    }
    s.proto=2; e[0]=9;e[1]=0x90;e[2]=60;e[3]=0;
    CHECK(RdcuMdUmpFromEvent(&s,e,w)==2 && ((w[0]>>20)&15)==8);
    e[0]=0xB;e[1]=0xB0;e[2]=0;e[3]=3;
    CHECK(RdcuMdUmpFromEvent(&s,e,w)==0);
    e[0]=0xC;e[1]=0xC0;e[2]=7;
    CHECK(RdcuMdUmpFromEvent(&s,e,w)==2 && (w[0]&1));
    CHECK(RdcuMdUmpToMidi(&s,w,m,&group)==8 && m[2]==3 && m[7]==7);
    e[0]=4;e[1]=0xF0;e[2]=1;e[3]=2;
    CHECK(RdcuMdUmpFromEvent(&s,e,w)==2);
    CHECK(RdcuMdUmpToMidi(&s,w,m,&group)==3 && m[0]==0xF0 && m[2]==2);
    e[0]=6;e[1]=3;e[2]=0xF7;e[3]=0;
    CHECK(RdcuMdUmpFromEvent(&s,e,w)==2);
    CHECK(RdcuMdUmpToMidi(&s,w,m,&group)==2 && m[0]==3 && m[1]==0xF7);
    e[0]=3;e[1]=0xF2;e[2]=4;e[3]=5;
    CHECK(RdcuMdUmpFromEvent(&s,e,w)==1);
    CHECK(RdcuMdUmpToMidi(&s,w,m,&group)==3 && m[2]==5);
    memset(&s,0,sizeof(s));
    w[0]=0xF0010101UL;w[1]=0x02000300UL;w[2]=w[3]=0;
    CHECK(RdcuMdUmpToMidi(&s,w,m,&group)==0);
    CHECK(s.ver==0x11 && s.fbs==2 && s.caps==3);
    w[0]=0xF0060100UL;RdcuMdUmpStream(&s,w);CHECK(s.proto==1);
    w[0]=0xF0118103UL;w[1]=0x04020000UL;
    RdcuMdUmpStream(&s,w);CHECK(s.fb[1].active==0x81 && s.fb[1].dir==3 && s.fb[1].first==4 && s.fb[1].num==2);
    w[0]=0xF0120141UL;w[1]=0x42430000UL;RdcuMdUmpStream(&s,w);CHECK(strcmp(s.fb[1].name,"ABC")==0);
    for(t=0;t<18;t++) CHECK(RdcuMdUmpGtbs(block,t,gt,8,&proto)==0);
    CHECK(RdcuMdUmpGtbs(block,18,gt,8,&proto)==1 && proto==2 && gt[0].first==4 && gt[0].num==2);
    CHECK(RdcuMdUmpPorts(&s,gt,1,8,&src)==1 && strcmp(src,"function blocks")==0 && s.fb[0].first==4);
    memset(&s,0,sizeof(s));
    CHECK(RdcuMdUmpPorts(&s,gt,1,8,&src)==1 && strcmp(src,"group terminal blocks")==0);
    CHECK(RdcuMdUmpPorts(&s,gt,0,8,&src)==0);
    /* Short type-26 descriptors and claimed lengths beyond the data. */
    block[0]=2;block[1]=0x26;
    CHECK(RdcuMdUmpGtbs(block,2,gt,8,&proto)==0);
    block[0]=255;CHECK(RdcuMdUmpGtbs(block,18,gt,8,&proto)==0);
}

static RDCUCL_HOST Host;
static RDCUCL_INST *Inst;
static ULONG Pending, Caps, EpAsked, FbAsked, ConfigAsked, FailMode;
static UCHAR Config[160];
static const UCHAR Midi1[] = {
    0x09,0x02,0x65,0x00,0x02,0x01,0x00,0x80,0x23,0x09,0x04,0x00,0x00,0x00,0x01,0x01,
    0x00,0x00,0x09,0x24,0x01,0x00,0x01,0x09,0x00,0x01,0x01,0x09,0x04,0x01,0x00,0x02,
    0x01,0x03,0x00,0x00,0x07,0x24,0x01,0x00,0x01,0x41,0x00,0x06,0x24,0x02,0x01,0x40,
    0x00,0x06,0x24,0x02,0x02,0x80,0x00,0x09,0x24,0x03,0x01,0x20,0x01,0x80,0x01,0x00,
    0x09,0x24,0x03,0x02,0x10,0x01,0x40,0x01,0x00,0x09,0x05,0x02,0x02,0x40,0x00,0x00,
    0x00,0x00,0x05,0x25,0x01,0x01,0x40,0x09,0x05,0x81,0x02,0x40,0x00,0x00,0x00,0x00,
    0x05,0x25,0x01,0x01,0x20
};
static const UCHAR Alt1[]={9,4,1,1,2,1,3,0,0,7,0x24,1,0,2,7,0,
                         7,5,2,2,64,0,0,4,0x25,2,0,
                         7,5,0x81,2,64,0,0,4,0x25,2,0};

static RDCUCL_PIPE *Pipe(ULONG addr)
{
    ULONG k;
    for(k=0;k<FAKE_PIPES;k++) if(FakeLe.Pipes[k].InUse && FakeLe.Pipes[k].Address==addr) return &FakeLe.Pipes[k];
    return NULL;
}
static void Device(RDCUCL_HOST *host, PVOID unused)
{
    RDCUCL_PIPE *p=Pipe(2);
    RDCUCL_XFER *x;
    ULONG w;
    (void)host;(void)unused;
    if(FailMode==1) return;
    if(FailMode==2 && p && p->Head) { FakeLeKeep(p); return; }
    if(p && p->Head) {
        x=p->Head;w=Word((const UCHAR *)x->Buffer);
        if(w==RDCUMD_UMP_EP_DISCOVERY0) {Pending=1;EpAsked++;}
        if(w==RDCUMD_UMP_FB_DISCOVERY0) {Pending=2;FbAsked++;}
        if(w==RDCUMD_UMP_CONFIG_MIDI1) {Pending=3;ConfigAsked++;}
        FakeLeComplete(p,RDCUCL_OK,x->Length);
    }
    p=Pipe(0x81);
    if(p && p->Head) {
        UCHAR *b=(UCHAR *)p->Head->Buffer;
        memset(b,0,64);
        if(Pending==1 && Caps) {Put(b,0xF0010101UL);Put(b+4,0x02000000UL|(Caps<<8));}
        if(Pending==2) {
            Put(b,0xF0118002UL);Put(b+4,0x00010000UL);
            Put(b+16,0xF0118103UL);Put(b+20,0x04020000UL);
        }
        if(Pending==3) Put(b,0xF0060100UL);
        w=Pending==2?32:Pending && Caps?16:0; Pending=0;
        FakeLeComplete(p,RDCUCL_OK,w);
    }
}
static void Work(void)
{
    ULONG nb;
    ClFhEnter(&Host,CLFH_ENT_WORK);RdcuMdClass.Work(Inst,&nb);ClFhLeave(&Host,CLFH_ENT_WORK);
}
static void ResetBegin(PVOID c)
{
    (void)c;ClFhEnter(&Host,CLFH_ENT_RESET_BEGIN);RdcuMdClass.ResetBegin(Inst);ClFhLeave(&Host,CLFH_ENT_RESET_BEGIN);
}
static RDCUCL_STATUS ResetRestore(PVOID c)
{
    RDCUCL_STATUS st;
    (void)c;ClFhEnter(&Host,CLFH_ENT_RESET_RESTORE);st=RdcuMdClass.ResetRestore(Inst);ClFhLeave(&Host,CLFH_ENT_RESET_RESTORE);return st;
}
static void ResetEnd(PVOID c,RDCUCL_STATUS st)
{
    (void)c;ClFhEnter(&Host,CLFH_ENT_RESET_END);RdcuMdClass.ResetEnd(Inst,st);ClFhLeave(&Host,CLFH_ENT_RESET_END);
}
static RDCUCL_STATUS Control(const UCHAR *setup,PVOID buffer,ULONG want,ULONG *bytes)
{
    static const UCHAR block[18]={5,0x26,1,18,0,13,0x26,2,1,0,4,2,0,0x11,0,0,0,0};
    if(setup[1]==6 && setup[3]==0x26 && want>=18) {
        memcpy(buffer,block,18);*bytes=18;return RDCUCL_OK;
    }
    *bytes=0;return RDCUCL_E_STALL;
}
static void Engine(ULONG enable, ULONG caps)
{
    RDCUMD_INFO info;
    RDCUCL_PIPE *in, *out;
    RDCUCL_STATUS st;
    ULONG used, used2, before, i, port = caps ? 1 : 0;
    UCHAR data[5000], got[16];
    ClFhReset();ClFhHostInit(&Host,RdcuMdClass.Settings,RdcuMdClass.SettingCount);
    FakeLeReset();ClFbBind();
    memcpy(Config,Midi1,sizeof(Midi1));memcpy(Config+sizeof(Midi1),Alt1,sizeof(Alt1));
    Config[2]=(UCHAR)(sizeof(Midi1)+sizeof(Alt1));Config[3]=0;
    FakeLe.Config=Config;FakeLe.ConfigLength=sizeof(Midi1)+sizeof(Alt1);FakeLe.IfMask=3;
    ClFhConfigStore(&Host,0,enable);
    FakeLe.ControlAnswer=Control;FailMode=0;
    Host.WaitHook=Device;Caps=caps;Pending=EpAsked=FbAsked=ConfigAsked=0;Inst=NULL;
    ClFhEnter(&Host,CLFH_ENT_ATTACH);
    st=RdcuMdClass.Attach(&Host,FakeLeDev(),1,&Inst);
    ClFhLeave(&Host,CLFH_ENT_ATTACH);
    CHECK(st==RDCUCL_OK && Inst!=NULL);
    if(!Inst)return;
    ClFhSetContext(CLFH_CTX_WORK);RdcuMdGetInfo(Inst,&info);
    if(enable!=1) {
        CHECK(info.Alternate==0 && !info.Ump && info.Outputs==1 && info.Inputs==1);
        CHECK(EpAsked==0 && FbAsked==0 && ConfigAsked==0);
    } else {
        CHECK(info.Alternate==1 && info.Ump && FakeLe.Dev.Alt[1]==1);
        CHECK(EpAsked==1 && FbAsked==(caps?1UL:0UL) && ConfigAsked==((caps&1)?1UL:0UL));
        CHECK(info.Names==(caps?2UL:1UL) && info.OutputMask==(caps?2UL:1UL) && info.InputMask==(caps?3UL:1UL));
        if(caps) CHECK(RdcuMdSetState(Inst,FALSE,0,RDCUMD_RUN)==RDCUCL_E_PARAM);
        CHECK(RdcuMdSetState(Inst,FALSE,port,RDCUMD_RUN)==RDCUCL_OK);
        CHECK(RdcuMdSetState(Inst,TRUE,port,RDCUMD_RUN)==RDCUCL_OK);
        Host.WaitHook=NULL;Work();in=Pipe(0x81);out=Pipe(2);
        CHECK(in && out && in->Queued==2);
        if(in && out) {
            Put((UCHAR *)in->Head->Buffer,0x25903C64UL);
            CHECK(FakeLeComplete(in,RDCUCL_OK,4));
            ClFhSetContext(CLFH_CTX_WORK);
            CHECK(RdcuMdRead(Inst,port,got,sizeof(got),&used)==RDCUCL_OK && used==3 && got[0]==0x90);
            before=FakeLe.PipeResets;
            CHECK(FakeLeComplete(in,RDCUCL_E_STALL,0));Work();
            CHECK(FakeLe.PipeResets==before+1 && in->Queued==2);
            for(i=0;i<sizeof(data);i++)data[i]=(UCHAR)(i%3==0?0x90:i%3==1?60:100);
            ClFhSetContext(CLFH_CTX_WORK);
            CHECK(RdcuMdWrite(Inst,port,data,sizeof(data),&used)==RDCUCL_OK && used==RDCUMD_RING);
            CHECK(out->Head!=NULL);
            if(out->Head) CHECK((((UCHAR *)out->Head->Buffer)[3]>>4)==((caps&1)?2:4));
            CHECK(RdcuMdWrite(Inst,port,data,sizeof(data),&used2)==RDCUCL_OK && used2<sizeof(data));
            CHECK(RdcuMdWrite(Inst,port,data,sizeof(data),&used)==RDCUCL_OK && used==0);
        }
    }
    if(enable==1) {
        Host.WaitHook=Device;
        FakeLe.ResetBegin=ResetBegin;FakeLe.ResetRestore=ResetRestore;FakeLe.ResetEnd=ResetEnd;
        before=ConfigAsked;
        ClFhEnter(&Host,CLFH_ENT_WORK);
        if(ClFhDevResetBegin(&Host)) {
            CHECK(RdcuClDevReset(FakeLeDev(),RDCUCL_RESET_PORT)==RDCUCL_OK);
            ClFhDevResetEnd(&Host);
        } else CHECK(0);
        ClFhLeave(&Host,CLFH_ENT_WORK);
        CHECK(ConfigAsked==before+((caps&1)?1UL:0UL));
        ClFhSetContext(CLFH_CTX_WORK);RdcuMdGetInfo(Inst,&info);
        CHECK(info.Names==(caps?2UL:1UL) && info.OutputMask==(caps?2UL:1UL) && info.InputMask==(caps?3UL:1UL));
    }
    Host.WaitHook=NULL;
    ClFhEnter(&Host,CLFH_ENT_DETACH);RdcuMdClass.Detach(Inst);ClFhLeave(&Host,CLFH_ENT_DETACH);Inst=NULL;
    for(i=0;i<FAKE_PIPES;i++)CHECK(!FakeLe.Pipes[i].InUse);
    CHECK(ClFhMemLive==0 && FakeLe.Violations==0 && ClFhViolations()==0);
}
static void DiscoveryFailure(ULONG mode)
{
    RDCUCL_STATUS st;
    ULONG i;
    ClFhReset();ClFhHostInit(&Host,RdcuMdClass.Settings,RdcuMdClass.SettingCount);
    FakeLeReset();ClFbBind();
    memcpy(Config,Midi1,sizeof(Midi1));memcpy(Config+sizeof(Midi1),Alt1,sizeof(Alt1));
    Config[2]=(UCHAR)(sizeof(Midi1)+sizeof(Alt1));Config[3]=0;
    FakeLe.Config=Config;FakeLe.ConfigLength=sizeof(Midi1)+sizeof(Alt1);FakeLe.IfMask=3;
    ClFhConfigStore(&Host,0,1);Host.WaitHook=Device;Caps=3;FailMode=mode;Inst=NULL;
    if(mode==1)FakeLe.PipeCancelStatus=RDCUCL_E_IO;
    ClFhEnter(&Host,CLFH_ENT_ATTACH);
    st=RdcuMdClass.Attach(&Host,FakeLeDev(),1,&Inst);
    ClFhLeave(&Host,CLFH_ENT_ATTACH);
    CHECK(st==(mode==1?RDCUCL_E_IO:RDCUCL_E_KEPT) && Inst==NULL);
    for(i=0;i<FAKE_PIPES;i++)CHECK(!FakeLe.Pipes[i].InUse);
    CHECK(ClFhMemLive==(mode==2?1:0));
    CHECK(FakeLe.Violations==0 && ClFhViolations()==0);
    Host.WaitHook=NULL;FailMode=0;
}
#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcumdt2Body)
{
    Codec();Engine(0,3);Engine(1,3);Engine(1,2);Engine(1,0);Engine(2,3);DiscoveryFailure(1);DiscoveryFailure(2);
    printf("rdcumdt2: %d checks, %d failures\n",checks,failures);
    return failures?1:0;
}
