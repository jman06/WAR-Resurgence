/* Two isolated processes exercise the actual SMC data port, MMU and IRQ. */
#include <assert.h>
#include <stdio.h>
#include "vegas_bus.c"

static VegasBus board;
static void put(unsigned reg,uint64_t value)
{
    assert(smc_access(&board,reg,true,&value));
}

static unsigned get(unsigned reg)
{
    uint64_t value=0;
    assert(smc_access(&board,reg,false,&value));
    return (unsigned)value;
}

int main(int argc,char **argv)
{
    assert(argc==2);
    unsigned id=(unsigned)atoi(argv[1]);
    put(7,0);
    assert(lan_slots);
    put(0,0x401);
    put(2,0x300);
    put(7,1);
    put(6,0x800);
    put(7,2);
    put(6,0x100);
    for (unsigned i=0;i<130;++i) {
        unsigned n=i%3==0?1514:60+(i&1);
        put(0,0x20);
        put(3,0x4002);
        put(4,(n&~1u)+6);
        for (unsigned j=0;j<n/2;++j) put(4,id+i+j);
        put(4,(n&1)?(0x2000u|id):0);
        put(0,0xc0);
        smc_advance(&board,400000);
        assert(board.smc_registers[0][1]==0x4001);
        for (unsigned j=0;j<5000 && !(get(6)&1);++j) {
            Sleep(1);
            smc_advance(&board,50000);
        }
        assert((get(6)&0x101)==0x101 && !(get(2)&0x8000));
        put(3,0xe000);
        assert((get(4)&0x1000)==((n&1)?0x1000u:0));
        assert(get(4)==(n&~1u)+6);
        for (unsigned j=0;j<n/2;++j) assert(get(4)==3-id+i+j);
        assert(get(4)==((n&1)?(0x2000u|(3-id)):0));
        put(0,0x80);
        assert(!(get(6)&1) && (get(2)&0x8000));
    }
    return 0;
}
