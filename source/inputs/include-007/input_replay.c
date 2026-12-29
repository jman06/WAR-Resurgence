#include "input_replay.h"
#include <stdio.h>
#include <string.h>

static bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

static int read_line(FILE *stream, char *line, size_t capacity)
{
    size_t length = 0;
    for (;;) {
        const int byte = fgetc(stream);
        if (byte == EOF) {
            if (ferror(stream)) return -1;
            line[length] = 0;
            return length ? 1 : 0;
        }
        if (!byte || length >= capacity - 1) return -1;
        line[length++] = (char)byte;
        if (byte == '\n') { line[length] = 0; return 1; }
    }
}

static bool number(const char **cursor, unsigned base, uint64_t maximum, uint64_t *out)
{
    const char *p = *cursor;
    while (space(*p)) ++p;
    uint64_t value = 0;
    unsigned count = 0;
    while (*p && !space(*p)) {
        unsigned digit;
        if (*p >= '0' && *p <= '9') digit = (unsigned)(*p - '0');
        else if (*p >= 'a' && *p <= 'f') digit = (unsigned)(*p - 'a') + 10;
        else if (*p >= 'A' && *p <= 'F') digit = (unsigned)(*p - 'A') + 10;
        else return false;
        if (digit >= base || digit > maximum || value > (maximum - digit) / base) return false;
        value = value * base + digit;
        ++p; ++count;
    }
    if (!count) return false;
    *cursor = p; *out = value;
    return true;
}

bool war_input_replay_load(WarInputReplay *replay, const char *path)
{
    if (!replay || !path) return false;
    FILE *stream = fopen(path, "rb");
    if (!stream) return false;
    WarInputReplay parsed = {0};
    parsed.current = war_input((WarInput){0});
    bool valid = true;
    unsigned lines = 0;
    char line[256];
    int line_status;
    while ((line_status = read_line(stream, line, sizeof line)) > 0) {
        if (++lines > 2u*WAR_INPUT_REPLAY_LIMIT) { valid = false; break; }
        const char *p = line;
        while (space(*p)) ++p;
        if (!*p || *p == '#') continue;
        uint64_t threshold, player, system, x, y;
        if (parsed.count >= WAR_INPUT_REPLAY_LIMIT ||
            !number(&p, 10, UINT64_MAX, &threshold) || !number(&p, 16, UINT16_MAX, &player) ||
            !number(&p, 16, UINT16_MAX, &system) || !number(&p, 10, 255, &x) || !number(&p, 10, 255, &y)) {
            valid = false; break;
        }
        while (space(*p)) ++p;
        if (*p || (player & ~WAR_PLAYER1_MASK) || (system & ~WAR_SYSTEM_MASK) ||
            (parsed.count && threshold <= parsed.events[parsed.count - 1].instructions)) {
            valid = false; break;
        }
        parsed.events[parsed.count++] = (WarInputEvent){threshold,
            {(uint16_t)~player, (uint8_t)x, (uint8_t)y, (uint16_t)~system}};
    }
    if (line_status < 0 || ferror(stream) || !parsed.count) valid = false;
    if (fclose(stream) != 0) valid = false;
    if (valid) *replay = parsed; /* Commit only after the complete file validates. */
    return valid;
}

bool war_input_replay_sample(WarInputReplay *replay, uint64_t instructions, CabinetInput *input)
{
    if (!replay || !input || replay->count > WAR_INPUT_REPLAY_LIMIT || replay->next > replay->count) return false;
    bool changed = false;
    if (replay->next < replay->count && instructions >= replay->events[replay->next].instructions) {
        replay->current = replay->events[replay->next++].input;
        changed = true;
    }
    *input = replay->current;
    return changed;
}
