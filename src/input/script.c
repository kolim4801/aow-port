/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_input.h"
#include "platform/aow_platform.h"
#include <stdio.h>
#include <string.h>

struct aow_input_script_command {
    uint64_t tick;
    enum { KEY, CLICK, RCLICK, HEX, ORDER, SCREENSHOT, ASSERT_HASH } kind;
    aow_input_action_type_t order_action;
    int32_t x, y, q, r, layer;
    uint64_t hash;
    char text[AOW_INPUT_TEXT_CAPACITY];
};

static void *grow(void *data, size_t *capacity, size_t element_size)
{
    size_t bytes;
    if (*capacity > SIZE_MAX / 2) return NULL;
    const size_t count = *capacity ? *capacity * 2 : 16;
    if (aow_mul_size_overflow(count, element_size, &bytes)) return NULL;
    void *result = data ? aow_realloc(data, bytes) : aow_malloc(bytes);
    if (result) *capacity = count;
    return result;
}

static char lower_ascii(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + ('a' - 'A')) : c;
}

static bool matches(const char *token, const char *lower)
{
    while (*token && lower_ascii(*token) == *lower) {
        ++token;
        ++lower;
    }
    return !*token && !*lower;
}

static bool number(const char *s, unsigned base, uint64_t limit, uint64_t *out)
{
    if (!*s) return false;
    uint64_t value = 0;
    for (; *s; ++s) {
        const char c = lower_ascii(*s);
        unsigned digit;
        if (c >= '0' && c <= '9') digit = (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') digit = (unsigned)(c - 'a') + 10;
        else return false;
        if (digit >= base || value > (limit - digit) / base) return false;
        value = value * base + digit;
    }
    *out = value;
    return true;
}

static bool coordinate(const char *s, int32_t *out)
{
    const bool negative = *s == '-';
    if (negative || *s == '+') ++s;
    uint64_t value;
    if (!number(s, 10, (uint64_t)INT32_MAX + negative, &value)) return false;
    *out = (int32_t)(negative ? -(int64_t)value : (int64_t)value);
    return true;
}

static aow_input_action_type_t order_type(const char *name)
{
    static const struct {
        const char *name;
        aow_input_action_type_t type;
    } orders[] = {
        {"guard", AOW_INPUT_ACTION_GUARD}, {"wait", AOW_INPUT_ACTION_WAIT},
        {"move", AOW_INPUT_ACTION_SELECT_OR_MOVE}, {"attack", AOW_INPUT_ACTION_ATTACK},
        {"cast", AOW_INPUT_ACTION_CAST_SPELL}, {"cast_spell", AOW_INPUT_ACTION_CAST_SPELL},
        {"end_turn", AOW_INPUT_ACTION_END_TURN}, {"city_build", AOW_INPUT_ACTION_CITY_BUILD},
        {"defend", AOW_INPUT_ACTION_DEFEND}, {"retreat", AOW_INPUT_ACTION_RETREAT},
        {"auto_combat", AOW_INPUT_ACTION_AUTO_COMBAT},
        {"special", AOW_INPUT_ACTION_SPECIAL_ABILITY},
        {"special_ability", AOW_INPUT_ACTION_SPECIAL_ABILITY},
        {"hero", AOW_INPUT_ACTION_HERO_ABILITIES},
        {"hero_ability", AOW_INPUT_ACTION_HERO_ABILITIES},
        {"hero_abilities", AOW_INPUT_ACTION_HERO_ABILITIES},
        {"split_merge", AOW_INPUT_ACTION_SPLIT_MERGE_STACK},
        {"build_explore", AOW_INPUT_ACTION_BUILD_OR_EXPLORE},
        {"layer_switch", AOW_INPUT_ACTION_TOGGLE_LAYER},
        {"end_unit_turn", AOW_INPUT_ACTION_END_UNIT_TURN},
        {"spellbook", AOW_INPUT_ACTION_OPEN_SPELLBOOK},
        {"diplomacy", AOW_INPUT_ACTION_OPEN_DIPLOMACY}
    };
    for (size_t i = 0; i < sizeof(orders) / sizeof(orders[0]); ++i)
        if (matches(name, orders[i].name)) return orders[i].type;
    return AOW_INPUT_ACTION_NONE;
}

static const char *parse_line(aow_input_script_t *script, size_t *capacity,
                              uint64_t *tick, char *line)
{
    char *args[4];
    size_t n = 0;
    const char spaces[] = " \t\r\v\f";
    line[strcspn(line, "#")] = '\0';
    for (;;) {
        line += strspn(line, spaces);
        if (!*line) break;
        if (n == 4) return "too many arguments";
        args[n++] = line;
        line += strcspn(line, spaces);
        if (*line) *line++ = '\0';
    }
    if (!n) return NULL;
    if (n < 2) return "missing argument";
    const char *op = args[0], *arg = args[1];
    struct aow_input_script_command cmd = {.tick = *tick};
    if (matches(op, "click") || matches(op, "rclick")) {
        if (n != 3 || !coordinate(arg, &cmd.x) || !coordinate(args[2], &cmd.y))
            return "expected two signed click coordinates";
        cmd.kind = matches(op, "click") ? CLICK : RCLICK;
        cmd.order_action = cmd.kind == CLICK ? AOW_INPUT_ACTION_SELECT_OR_MOVE
                                             : AOW_INPUT_ACTION_INSPECT_OR_CONTEXT;
    } else if (matches(op, "hex")) {
        if (n < 3 || !coordinate(arg, &cmd.q) || !coordinate(args[2], &cmd.r) ||
            (n == 4 && !coordinate(args[3], &cmd.layer)) || cmd.layer < 0 || cmd.layer > 2)
            return "expected hex q r and optional layer 0..2";
        cmd.kind = HEX;
        cmd.order_action = AOW_INPUT_ACTION_HEX_TARGET;
    } else if (n != 2) {
        return "expected one argument";
    } else if (matches(op, "tick") || matches(op, "wait")) {
        uint64_t value;
        if (!number(arg, 10, UINT64_MAX, &value)) return "invalid tick count";
        if (matches(op, "wait")) {
            if (value > UINT64_MAX - *tick) return "wait overflows tick";
            *tick += value;
        } else {
            if (value < *tick) return "tick goes backwards";
            *tick = value;
        }
        return NULL;
    } else if (matches(op, "key") || matches(op, "screenshot")) {
        const size_t len = strlen(arg);
        if (len >= sizeof(cmd.text)) return "key or path too long";
        cmd.kind = matches(op, "key") ? KEY : SCREENSHOT;
        if (cmd.kind == KEY && !aow_input_key_known(arg)) return "unknown key";
        if (cmd.kind == SCREENSHOT) cmd.order_action = AOW_INPUT_ACTION_SCREENSHOT;
        memcpy(cmd.text, arg, len + 1);
    } else if (matches(op, "order")) {
        cmd.kind = ORDER;
        cmd.order_action = order_type(arg);
        if (cmd.order_action == AOW_INPUT_ACTION_NONE) return "unknown order";
    } else if (matches(op, "assert_hash")) {
        if (arg[0] == '0' && lower_ascii(arg[1]) == 'x') arg += 2;
        if (strlen(arg) > 16 || !number(arg, 16, UINT64_MAX, &cmd.hash))
            return "expected 1..16 hexadecimal digits";
        cmd.kind = ASSERT_HASH;
        cmd.order_action = AOW_INPUT_ACTION_ASSERT_HASH;
    } else {
        return "unknown command";
    }
    if (script->count == *capacity) {
        void *data = grow(script->commands, capacity, sizeof(cmd));
        if (!data) return "cannot allocate script commands";
        script->commands = data;
    }
    script->commands[script->count++] = cmd;
    return NULL;
}

void aow_input_script_free(aow_input_script_t *script)
{
    if (!script) return;
    aow_free(script->commands);
    *script = (aow_input_script_t){0};
}

static bool report(size_t *error_line, char *error, size_t capacity,
                   size_t line, const char *message)
{
    if (error_line) *error_line = line;
    if (error && capacity) snprintf(error, capacity, "%s", message);
    return false;
}

bool aow_input_script_parse(aow_input_script_t *script, const char *text,
                            size_t *error_line, char *error, size_t error_capacity)
{
    if (!script || !text)
        return report(error_line, error, error_capacity, 1, "invalid script");
    const size_t size = strlen(text) + 1;
    char *copy = aow_malloc(size);
    if (!copy) return report(error_line, error, error_capacity, 1, "cannot copy script");
    memcpy(copy, text, size);
    aow_input_script_t tmp = {0};
    size_t capacity = 0, line_no = 0;
    uint64_t tick = 0;
    char *line = copy;
    while (line) {
        ++line_no;
        char *next = strchr(line, '\n');
        if (next) *next++ = '\0';
        const char *message = parse_line(&tmp, &capacity, &tick, line);
        if (message) {
            aow_free(copy);
            aow_input_script_free(&tmp);
            return report(error_line, error, error_capacity, line_no, message);
        }
        line = next;
    }
    aow_free(copy);
    aow_input_script_free(script);
    *script = tmp;
    if (error_line) *error_line = 0;
    if (error && error_capacity) *error = '\0';
    return true;
}

bool aow_input_script_load(aow_input_script_t *script, const char *path,
                           size_t *error_line, char *error, size_t error_capacity)
{
    uint8_t *data;
    size_t size;
    if (!script || !path || !aow_file_read_all(path, 0, &data, &size))
        return report(error_line, error, error_capacity, 0, "cannot read script");
    const uint8_t *nul = memchr(data, 0, size);
    bool ok;
    if (nul) {
        size_t line = 1;
        for (const uint8_t *p = data; p < nul; ++p) line += *p == '\n';
        ok = report(error_line, error, error_capacity, line, "embedded NUL in script");
    } else {
        ok = aow_input_script_parse(script, (const char *)data, error_line, error, error_capacity);
    }
    aow_free(data);
    return ok;
}

bool aow_input_script_is_done(const aow_input_script_t *script)
{
    return !script || script->next >= script->count;
}

size_t aow_input_script_step(aow_input_script_t *script, aow_input_ctx_t *ctx,
                             uint64_t current_tick)
{
    if (!script || !ctx) return 0;
    const size_t start = script->next;
    while (script->next < script->count) {
        const struct aow_input_script_command *cmd = &script->commands[script->next];
        if (cmd->tick > current_tick || ctx->action_count >= AOW_INPUT_ACTION_CAPACITY) break;
        if (cmd->kind == KEY) {
            if (!aow_input_press_key(ctx, cmd->text, AOW_INPUT_SOURCE_SCRIPT,
                                     ctx->active_seat, current_tick)) break;
        } else {
            aow_input_action_t action = {
                .type = cmd->order_action, .x = cmd->x, .y = cmd->y,
                .q = cmd->q, .r = cmd->r, .layer = cmd->layer, .hash = cmd->hash
            };
            memcpy(action.text, cmd->text, sizeof(action.text));
            if (!aow_input_emit(ctx, action, AOW_INPUT_SOURCE_SCRIPT,
                                ctx->active_seat, current_tick)) break;
        }
        ++script->next;
    }
    return script->next - start;
}

void aow_replay_free(aow_replay_t *replay)
{
    if (!replay) return;
    aow_free(replay->frames);
    aow_free(replay->checkpoints);
    *replay = (aow_replay_t){0};
}

void aow_replay_rewind(aow_replay_t *replay)
{
    if (replay) replay->next_frame = 0;
}

static bool valid_frame(const aow_replay_frame_t *frame)
{
    return frame && (unsigned)frame->type < AOW_INPUT_ACTION_COUNT &&
           (unsigned)frame->mode < AOW_INPUT_MODE_COUNT &&
           (unsigned)frame->source <= AOW_INPUT_SOURCE_REPLAY &&
           memchr(frame->text, 0, sizeof(frame->text)) != NULL;
}

bool aow_replay_record_action(aow_replay_t *replay, const aow_input_action_t *action)
{
    if (!replay || !valid_frame(action) || replay->frame_count >= UINT32_MAX) return false;
    const size_t n = replay->frame_count;
    if (n && action->tick < replay->frames[n - 1].tick) return false;
    const aow_replay_frame_t copy = *action;
    if (n == replay->frame_capacity) {
        void *data = grow(replay->frames, &replay->frame_capacity, sizeof(copy));
        if (!data) return false;
        replay->frames = data;
    }
    replay->frames[replay->frame_count++] = copy;
    return true;
}

bool aow_replay_record_checkpoint(aow_replay_t *replay, uint64_t tick, uint64_t hash)
{
    if (!replay || replay->checkpoint_count >= UINT32_MAX) return false;
    if (replay->checkpoint_count == replay->checkpoint_capacity) {
        void *data = grow(replay->checkpoints, &replay->checkpoint_capacity,
                          sizeof(*replay->checkpoints));
        if (!data) return false;
        replay->checkpoints = data;
    }
    replay->checkpoints[replay->checkpoint_count++] = (aow_replay_checkpoint_t){tick, hash};
    return true;
}

size_t aow_replay_play_tick(aow_replay_t *replay, aow_input_ctx_t *ctx, uint64_t tick)
{
    if (!replay || !ctx) return 0;
    const size_t start = replay->next_frame;
    while (replay->next_frame < replay->frame_count) {
        const aow_replay_frame_t *frame = &replay->frames[replay->next_frame];
        if (frame->tick > tick ||
            !aow_input_emit(ctx, *frame, AOW_INPUT_SOURCE_REPLAY, frame->seat_id, tick)) break;
        ++replay->next_frame;
    }
    return replay->next_frame - start;
}

bool aow_replay_verify_checkpoint(const aow_replay_t *replay, uint64_t tick,
                                  uint64_t actual_hash, uint64_t *expected_hash)
{
    if (replay) {
        for (size_t i = 0; i < replay->checkpoint_count; ++i) {
            const aow_replay_checkpoint_t *cp = &replay->checkpoints[i];
            if (cp->tick != tick) continue;
            if (expected_hash) *expected_hash = cp->expected_hash;
            return cp->expected_hash == actual_hash;
        }
    }
    if (expected_hash) *expected_hash = 0;
    return true;
}

static uint32_t float_bits(float value)
{
    uint32_t bits;
    _Static_assert(sizeof(bits) == sizeof(value), "replay requires 32-bit floats");
    if (value == 0.0f) return 0;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

uint64_t aow_replay_hash_action(const aow_input_action_t *action)
{
    if (!action || !memchr(action->text, 0, sizeof(action->text))) return 0;
    uint64_t h = aow_fnv1a64_update_u64_le(aow_fnv1a64_init(), action->tick);
    const uint32_t fields[] = {
        action->type, action->mode, action->source, action->seat_id,
        (uint32_t)action->x, (uint32_t)action->y, float_bits(action->dx), float_bits(action->dy),
        (uint32_t)action->q, (uint32_t)action->r, (uint32_t)action->layer, float_bits(action->zoom)
    };
    for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); ++i)
        h = aow_fnv1a64_update_u32_le(h, fields[i]);
    h = aow_fnv1a64_update_u64_le(h, action->hash);
    return aow_fnv1a64_update_str(h, action->text);
}

static bool write_frame(aow_writer_t *w, const aow_replay_frame_t *f)
{
    const uint16_t len = (uint16_t)strlen(f->text);
    return aow_writer_write_u64(w, f->tick) &&
           aow_writer_write_u32(w, f->type) && aow_writer_write_u32(w, f->mode) &&
           aow_writer_write_u32(w, f->source) && aow_writer_write_u32(w, f->seat_id) &&
           aow_writer_write_i32(w, f->x) && aow_writer_write_i32(w, f->y) &&
           aow_writer_write_f32(w, f->dx) && aow_writer_write_f32(w, f->dy) &&
           aow_writer_write_i32(w, f->q) && aow_writer_write_i32(w, f->r) &&
           aow_writer_write_i32(w, f->layer) && aow_writer_write_f32(w, f->zoom) &&
           aow_writer_write_u64(w, f->hash) && aow_writer_write_u16(w, len) &&
           aow_writer_write_bytes(w, f->text, len);
}

bool aow_replay_serialize(const aow_replay_t *replay, aow_writer_t *writer)
{
    if (!replay || !writer || replay->frame_count > UINT32_MAX ||
        replay->checkpoint_count > UINT32_MAX || (replay->frame_count && !replay->frames) ||
        (replay->checkpoint_count && !replay->checkpoints)) return false;
    size_t bytes, checkpoints;
    if (aow_mul_size_overflow(replay->checkpoint_count, 16, &checkpoints) ||
        checkpoints > SIZE_MAX - 36) return false;
    bytes = 36 + checkpoints;
    for (size_t i = 0; i < replay->frame_count; ++i) {
        const aow_replay_frame_t *f = &replay->frames[i];
        if (!valid_frame(f) || (i && f->tick < replay->frames[i - 1].tick)) return false;
        const size_t size = 66 + strlen(f->text);
        if (size > SIZE_MAX - bytes) return false;
        bytes += size;
    }
    const size_t offset = aow_writer_size(writer);
    if (bytes > SIZE_MAX - offset || !aow_writer_reserve(writer, offset + bytes) ||
        !aow_writer_write_bytes(writer, "AOWR", 4) ||
        !aow_writer_write_u32(writer, AOW_REPLAY_VERSION) ||
        !aow_writer_write_u32(writer, replay->flags) ||
        !aow_writer_write_u64(writer, replay->rng_seed) ||
        !aow_writer_write_u64(writer, replay->map_hash) ||
        !aow_writer_write_u32(writer, (uint32_t)replay->frame_count) ||
        !aow_writer_write_u32(writer, (uint32_t)replay->checkpoint_count)) return false;
    for (size_t i = 0; i < replay->frame_count; ++i)
        if (!write_frame(writer, &replay->frames[i])) return false;
    for (size_t i = 0; i < replay->checkpoint_count; ++i) {
        const aow_replay_checkpoint_t *cp = &replay->checkpoints[i];
        if (!aow_writer_write_u64(writer, cp->tick) ||
            !aow_writer_write_u64(writer, cp->expected_hash)) return false;
    }
    return true;
}

static bool read_frame(aow_reader_t *r, aow_replay_frame_t *f)
{
    uint32_t type, mode, source;
    uint16_t len;
    if (!aow_reader_read_u64(r, &f->tick) ||
        !aow_reader_read_u32(r, &type) || type >= AOW_INPUT_ACTION_COUNT ||
        !aow_reader_read_u32(r, &mode) || mode >= AOW_INPUT_MODE_COUNT ||
        !aow_reader_read_u32(r, &source) || source > AOW_INPUT_SOURCE_REPLAY ||
        !aow_reader_read_u32(r, &f->seat_id) ||
        !aow_reader_read_i32(r, &f->x) || !aow_reader_read_i32(r, &f->y) ||
        !aow_reader_read_f32(r, &f->dx) || !aow_reader_read_f32(r, &f->dy) ||
        !aow_reader_read_i32(r, &f->q) || !aow_reader_read_i32(r, &f->r) ||
        !aow_reader_read_i32(r, &f->layer) || !aow_reader_read_f32(r, &f->zoom) ||
        !aow_reader_read_u64(r, &f->hash) || !aow_reader_read_u16(r, &len) ||
        len >= sizeof(f->text) || !aow_reader_read_bytes(r, f->text, len) ||
        memchr(f->text, 0, len)) return false;
    f->type = (aow_input_action_type_t)type;
    f->mode = (aow_input_mode_t)mode;
    f->source = (aow_input_source_t)source;
    f->text[len] = '\0';
    return true;
}

bool aow_replay_deserialize(aow_replay_t *replay, aow_reader_t *reader)
{
    if (!replay || !reader) return false;
    aow_reader_t r = *reader;
    aow_replay_t tmp = {0};
    char magic[4];
    uint32_t version, frames, checkpoints;
    if (!aow_reader_read_bytes(&r, magic, 4) || memcmp(magic, "AOWR", 4) ||
        !aow_reader_read_u32(&r, &version) || version != AOW_REPLAY_VERSION ||
        !aow_reader_read_u32(&r, &tmp.flags) || !aow_reader_read_u64(&r, &tmp.rng_seed) ||
        !aow_reader_read_u64(&r, &tmp.map_hash) || !aow_reader_read_u32(&r, &frames) ||
        !aow_reader_read_u32(&r, &checkpoints)) return false;

    const size_t remaining = aow_reader_remaining(&r);
    if (checkpoints > remaining / 16 || frames > (remaining - (size_t)checkpoints * 16) / 66)
        return false;
    for (uint32_t i = 0; i < frames; ++i) {
        aow_replay_frame_t frame = {0};
        if (!read_frame(&r, &frame) || !aow_replay_record_action(&tmp, &frame)) goto fail;
    }
    for (uint32_t i = 0; i < checkpoints; ++i) {
        uint64_t tick, hash;
        if (!aow_reader_read_u64(&r, &tick) || !aow_reader_read_u64(&r, &hash) ||
            !aow_replay_record_checkpoint(&tmp, tick, hash)) goto fail;
    }
    if (aow_reader_remaining(&r)) goto fail;
    aow_replay_free(replay);
    *replay = tmp;
    *reader = r;
    return true;

fail:
    aow_replay_free(&tmp);
    return false;
}

bool aow_replay_save(const aow_replay_t *replay, const char *path)
{
    if (!path) return false;
    aow_writer_t writer;
    aow_writer_init(&writer);
    const bool ok = aow_replay_serialize(replay, &writer) &&
                    aow_file_write_all(path, aow_writer_data(&writer), aow_writer_size(&writer));
    aow_writer_destroy(&writer);
    return ok;
}

bool aow_replay_load(aow_replay_t *replay, const char *path)
{
    uint8_t *data;
    size_t size;
    if (!replay || !path || !aow_file_read_all(path, 0, &data, &size)) return false;
    aow_reader_t reader;
    aow_reader_init(&reader, data, size);
    const bool ok = aow_replay_deserialize(replay, &reader);
    aow_free(data);
    return ok;
}
