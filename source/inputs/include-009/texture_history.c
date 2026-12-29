#include "texture_history.h"
#include <stdlib.h>
#include <string.h>

#ifndef WAR_TXH_CALLOC
#define WAR_TXH_CALLOC calloc
#endif
#ifndef WAR_TXH_FREE
#define WAR_TXH_FREE free
#endif

typedef struct { unsigned unit; size_t address; uint32_t before, after; } TextureUpdate;
struct WarTextureHistory {
    TextureUpdate updates[WAR_TXH_MAX_UPDATES];
    size_t count, cursor;
    bool recording, replaying;
    WarTextureView record_view, replay_view;
};

static bool valid_view(const WarTextureView *view)
{
    if (!view) return false;
    uintptr_t first[WAR_TXH_UNITS], last[WAR_TXH_UNITS];
    for (unsigned unit = 0; unit < WAR_TXH_UNITS; ++unit) {
        const size_t bytes = view->bytes[unit];
        if (!view->ram[unit] || bytes < 4 || bytes > WAR_TXH_MAX_BYTES ||
            (bytes & (bytes - 1))) return false;
        first[unit] = (uintptr_t)view->ram[unit];
        if (first[unit] > UINTPTR_MAX - bytes) return false;
        last[unit] = first[unit] + bytes;
    }
    return last[0] <= first[1] || last[1] <= first[0];
}

static bool valid_address(const WarTextureView *view, unsigned unit, size_t address)
{
    return unit < WAR_TXH_UNITS && !(address & 3u) &&
           address <= view->bytes[unit] - 4u;
}

static bool same_view(const WarTextureView *first, const WarTextureView *second)
{
    for (unsigned unit = 0; unit < WAR_TXH_UNITS; ++unit)
        if (first->ram[unit] != second->ram[unit] || first->bytes[unit] != second->bytes[unit])
            return false;
    return true;
}

static uint32_t read_word(const uint8_t *ram, size_t address)
{
    uint32_t value = 0;
    for (unsigned byte = 0; byte < 4; ++byte)
        value |= (uint32_t)ram[address + byte] << (byte * 8u);
    return value;
}

static void write_word(uint8_t *ram, size_t address, uint32_t value)
{
    for (unsigned byte = 0; byte < 4; ++byte)
        ram[address + byte] = (uint8_t)(value >> (byte * 8u));
}

WarTextureHistory *war_txh_create(void)
{
    return WAR_TXH_CALLOC(1, sizeof(WarTextureHistory));
}

bool war_txh_destroy(WarTextureHistory **owner)
{
    if (!owner) return false;
    WarTextureHistory *history = *owner;
    if (history && history->replaying) return false;
    *owner = NULL;
    WAR_TXH_FREE(history);
    return true;
}

size_t war_txh_count(const WarTextureHistory *history)
{
    return history ? history->count : 0;
}

bool war_txh_write(WarTextureHistory *history, const WarTextureView *view,
                   unsigned unit, size_t address, uint32_t value)
{
    if (!history || history->replaying || !valid_view(view) ||
        !valid_address(view, unit, address) ||
        (history->recording && !same_view(&history->record_view, view))) return false;
    const uint32_t before = read_word(view->ram[unit], address);
    if (before == value) return true;
    if (history->count >= WAR_TXH_MAX_UPDATES) return false;
    history->record_view = *view;
    history->recording = true;
    history->updates[history->count++] = (TextureUpdate){unit, address, before, value};
    write_word(view->ram[unit], address, value);
    return true;
}

bool war_txh_rewind(WarTextureHistory *history, const WarTextureView *view)
{
    if (!history || history->replaying || history->count > WAR_TXH_MAX_UPDATES ||
        !valid_view(view) ||
        (history->recording && !same_view(&history->record_view, view))) return false;
    const size_t base = view->bytes[0] / 4u;
    const size_t words = base + view->bytes[1] / 4u;
    uint32_t *latest = WAR_TXH_CALLOC(words, sizeof *latest);
    uint8_t *seen = WAR_TXH_CALLOC(words, sizeof *seen);
    bool valid = latest && seen;
    for (size_t i = 0; valid && i < history->count; ++i) {
        const TextureUpdate *update = &history->updates[i];
        if (!valid_address(view, update->unit, update->address)) { valid = false; break; }
        const size_t index = (update->unit ? base : 0) + update->address / 4u;
        if (seen[index] && latest[index] != update->before) { valid = false; break; }
        latest[index] = update->after;
        seen[index] = 1;
    }
    /* Repeated addresses are checked against their latest value in O(n + RAM).
     * No hash collision behavior or unbounded validation allocation. */
    for (size_t index = 0; valid && index < words; ++index) {
        if (!seen[index]) continue;
        const unsigned unit = index < base ? 0u : 1u;
        const size_t address = (index < base ? index : index - base) * 4u;
        if (read_word(view->ram[unit], address) != latest[index]) valid = false;
    }
    WAR_TXH_FREE(seen);
    WAR_TXH_FREE(latest);
    if (!valid) return false;
    history->replay_view = *view;
    for (size_t i = history->count; i > 0; --i) {
        const TextureUpdate *update = &history->updates[i - 1];
        write_word(view->ram[update->unit], update->address, update->before);
    }
    history->cursor = 0;
    history->replaying = true;
    return true;
}

static bool same_replay_view(const WarTextureHistory *history, const WarTextureView *view)
{
    if (!history || !history->replaying || !valid_view(view)) return false;
    return same_view(&history->replay_view, view);
}

bool war_txh_advance(WarTextureHistory *history, const WarTextureView *view, size_t epoch)
{
    if (!same_replay_view(history, view) || epoch < history->cursor || epoch > history->count)
        return false;
    while (history->cursor < epoch) {
        const TextureUpdate *update = &history->updates[history->cursor++];
        write_word(view->ram[update->unit], update->address, update->after);
    }
    return true;
}

bool war_txh_restore(WarTextureHistory *history, const WarTextureView *view)
{
    if (!history || !war_txh_advance(history, view, history->count)) return false;
    history->replaying = false;
    history->recording = false;
    history->count = history->cursor = 0;
    memset(&history->record_view, 0, sizeof history->record_view);
    memset(&history->replay_view, 0, sizeof history->replay_view);
    return true;
}

bool war_txh_discard(WarTextureHistory *history)
{
    if (!history || history->replaying) return false;
    history->count = history->cursor = 0;
    history->recording = false;
    memset(&history->record_view, 0, sizeof history->record_view);
    return true;
}
