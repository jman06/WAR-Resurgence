#ifndef WAR_PACKET_AUDIT_WINDOW_H
#define WAR_PACKET_AUDIT_WINDOW_H
#include <stdbool.h>
#include <stdint.h>

/* Read-only diagnostic budget; this never changes guest/device execution. */
typedef struct WarPacketAuditWindow {
    uint64_t after;
    unsigned limit;
    unsigned reports;
} WarPacketAuditWindow;

static inline bool war_packet_audit_window_take(WarPacketAuditWindow *window,
                                               uint64_t instructions, bool rejected)
{
    if (!window || !window->limit || window->limit > 4096u || window->reports > window->limit)
        return false;
    /* A device failure remains diagnosable after a successful-sample budget. */
    if (rejected) return true;
    if (instructions < window->after || window->reports == window->limit) return false;
    ++window->reports;
    return true;
}
#endif
