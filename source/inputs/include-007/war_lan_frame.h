#ifndef WAR_LAN_FRAME_H
#define WAR_LAN_FRAME_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Offline outer transport only. Payload is opaque original Ethernet data.
   No sockets, discovery, threads, guest IRQs or carrier changes exist here. */
enum { WAR_LAN_NODES=4,WAR_LAN_SESSION_BYTES=16,WAR_LAN_HEADER=48,
       WAR_LAN_DATAGRAM=1200,WAR_LAN_FRAGMENT=1152,WAR_LAN_FRAME_MAX=1514,
       WAR_LAN_FRAME_MIN=14 };
typedef struct {
    uint8_t session[WAR_LAN_SESSION_BYTES];
    unsigned group,local_node;
} WarLanIdentity;
typedef struct {
    const uint8_t *payload;
    size_t length,offset,total;
    unsigned sender;
    uint64_t sequence,guest_tick;
} WarLanFragment;
typedef struct {
    uint8_t frame[WAR_LAN_FRAME_MAX];
    uint64_t sequence,guest_tick,last_delivered;
    unsigned mask,total;
} WarLanAssembly;
typedef struct { WarLanIdentity identity;WarLanAssembly sender[WAR_LAN_NODES]; } WarLanInbox;
typedef enum { WAR_LAN_REJECTED=0,WAR_LAN_PENDING=1,WAR_LAN_COMPLETE=2 } WarLanResult;

bool war_lan_identity_valid(const WarLanIdentity *identity);
/* Returns exactly one <=1200-byte datagram; offset is 0 or 1152. Session
   identity must be supplied by a future approved backend. No custom auth. */
bool war_lan_encode(const WarLanIdentity *identity,uint64_t sequence,uint64_t guest_tick,
                    const uint8_t *frame,size_t length,size_t offset,
                    uint8_t *out,size_t capacity,size_t *written);
/* View is borrowed only until the caller releases its input datagram. */
bool war_lan_decode(const WarLanIdentity *identity,const uint8_t *data,size_t bytes,
                    WarLanFragment *out);
bool war_lan_inbox_open(WarLanInbox *inbox,const WarLanIdentity *identity);
/* Fixed one-frame assembly per sender. Completed frame pointer is borrowed
   until that sender's next accepted fragment. Copy before queuing to a device.
   New sequence while a frame is incomplete is rejected, never reordered.
   Future backend must expire incomplete assemblies at an explicit deadline. */
WarLanResult war_lan_receive(WarLanInbox *inbox,const uint8_t *data,size_t bytes,
                            const uint8_t **frame,size_t *length,unsigned *sender);
bool war_lan_expire(WarLanInbox *inbox,unsigned sender,uint64_t sequence);
#endif
