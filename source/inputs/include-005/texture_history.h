#ifndef WAR_TEXTURE_HISTORY_H
#define WAR_TEXTURE_HISTORY_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Component prototype only. The caller must complete earlier GPU sampling
 * before a texture write and keep the two owned RAM buffers alive. */
enum { WAR_TXH_UNITS = 2, WAR_TXH_MAX_BYTES = 4194304, WAR_TXH_MAX_UPDATES = 65536 };
typedef struct WarTextureHistory WarTextureHistory;
typedef struct { uint8_t *ram[WAR_TXH_UNITS]; size_t bytes[WAR_TXH_UNITS]; } WarTextureView;

WarTextureHistory *war_txh_create(void);
/* Refuse destruction during replay; clear the owning handle after release. */
bool war_txh_destroy(WarTextureHistory **owner);
size_t war_txh_count(const WarTextureHistory *history);
/* Only aligned, bounded 32-bit writes are journaled. False changes nothing.
 * The first changed write binds both RAM buffers and sizes until discard or
 * restore. They must remain exclusive and alive throughout that lifetime. */
bool war_txh_write(WarTextureHistory *history, const WarTextureView *view,
                   unsigned unit, size_t address, uint32_t value);
/* Validate all updates and current final RAM before changing any byte. */
bool war_txh_rewind(WarTextureHistory *history, const WarTextureView *view);
/* Replay changes up to the epoch captured with an earlier rendering job. */
bool war_txh_advance(WarTextureHistory *history, const WarTextureView *view, size_t epoch);
/* Restore final live RAM after successful replay OR a rendering failure. */
bool war_txh_restore(WarTextureHistory *history, const WarTextureView *view);
/* Discard only after a successful framebuffer/counter commit. */
bool war_txh_discard(WarTextureHistory *history);
#endif
