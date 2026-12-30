/* One emulated board per process. The parent owns a local, randomly named
   mapping. No sockets or blocking operations on the emulation thread.
   Match tools/lan.py: two single-writer/single-reader queues on Windows x64. */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
enum { LAN_SLOTS=64, LAN_CAP=1532, LAN_MAX=1514 };
typedef struct { volatile int32_t length; uint8_t data[LAN_CAP]; } LanSlot;
_Static_assert(sizeof(LanSlot)==1536,"LAN layout");
static LanSlot *lan_slots;
static unsigned lan_sent, lan_received;
static uint8_t lan_rx[1536];
static uint64_t lan_delay;
static bool lan_checked;

static void lan_attach(void)
{
    if (lan_checked) return;
    lan_checked=true;
#ifdef _WIN32
    const char *name=getenv("WAR_LAN_MAP");
    if (!name || strncmp(name,"Local\\WAR-LAN-",14)) return;
    HANDLE map=OpenFileMappingA(FILE_MAP_WRITE,FALSE,name);
    if (!map) return;
    lan_slots=(LanSlot*)MapViewOfFile(map,FILE_MAP_WRITE,0,0,2*LAN_SLOTS*sizeof(LanSlot));
    CloseHandle(map);
#endif
}

static void lan_store(LanSlot *slot,int32_t n)
{
#ifdef _WIN32
    InterlockedExchange((volatile LONG*)&slot->length,n);
#else
    slot->length=n;
#endif
}

static void lan_transmit(const uint8_t *packet)
{
    unsigned count=(packet[2]|((unsigned)packet[3]<<8))&0x7ffu;
    if (count<6 || count>1536) return;
    unsigned n=(count&~1u)-6+((count&1u) || (packet[count-1]&0x20u));
    LanSlot *slot=&lan_slots[lan_sent%LAN_SLOTS];
    if (n<14 || n>LAN_MAX || slot->length) return;
    memcpy(slot->data,packet+4,n);
    lan_store(slot,(int32_t)n);
    ++lan_sent;
}

static uint32_t lan_fcs(const uint8_t *data,unsigned n)
{
    uint32_t crc=~0u;
    for (unsigned i=0;i<n;++i) {
        crc^=data[i];
        for (unsigned b=0;b<8;++b) crc=(crc>>1)^((crc&1u)?0xedb88320u:0);
    }
    return ~crc;
}

static void lan_poll(VegasBus *bus,uint64_t steps)
{
    if (steps<lan_delay) { lan_delay-=steps; return; }
    lan_delay=25000;
    uint16_t *regs=bus->smc_registers[2];
    const uint16_t control=bus->smc_registers[0][2];
    if (!(control&0x100u) || !(regs[2]&0x8000u)) return;
    LanSlot *slot=&lan_slots[LAN_SLOTS+lan_received%LAN_SLOTS];
    unsigned n=(unsigned)slot->length;
    if (!n) return;
    if (n>=14 && n<=LAN_MAX) {
        memset(lan_rx,0,sizeof lan_rx);
        uint8_t *frame=lan_rx+4;
        memcpy(frame,slot->data,n);
        if (!(control&0x200u)) {
            uint32_t crc=lan_fcs(frame,n);
            memcpy(frame+n,&crc,4);
            n+=4;
        }
        unsigned bytes=(n&~1u)+6;
        lan_rx[0]=!memcmp(frame,"\xff\xff\xff\xff\xff\xff",6)?0x40:(frame[0]&1);
        lan_rx[1]=(n&1u)?0x10:0;
        lan_rx[2]=(uint8_t)bytes;
        lan_rx[3]=(uint8_t)(bytes>>8);
        lan_rx[bytes-1]=(n&1u)?0x20:0;
        regs[2]=(regs[2]&0xffu)|0x0100u; /* RX packet 1, TX packet 0 */
        regs[6]|=1u;
    }
    lan_store(slot,0);
    ++lan_received;
}
