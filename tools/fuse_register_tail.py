"""Decode a bounded nontrapping register path from validated user-local MIPS bytes.

Only PC metadata is shipped. Instruction words and generated expressions remain
in the user's private directory. The original MMIO read is always retained.
Unsupported operations, paths or generated-code shapes fail preparation.
"""
import re
import struct

BASE = 0x80000000
READ_PC = 0x800D53C0
EXIT_PC = 0x800D544C
PATH = (0x800D53C4, 0x800D53C8, 0x800D53CC, 0x800D53D0,
        0x800D5428, 0x800D542C, 0x800D5430, 0x800D5440,
        0x800D5444, 0x800D5448)
MAX_SOURCE = 64 * 1024**2
FUNCTIONS = {0x21: 'ADD32', 0x23: 'SUB32', 0x2B: 'unsigned_less',
             0x2A: 'signed_less', 0x2D: 'add64'}


def decode(payload, pc):
    if not isinstance(payload, bytes) or not 0 < len(payload) <= 16 * 1024**2 or \
            type(pc) is not int or pc & 3 or not BASE <= pc <= BASE + len(payload) - 4:
        raise ValueError('Bounded aligned payload instruction required')
    word = struct.unpack_from('<I', payload, pc - BASE)[0]
    op, rs, rt = word >> 26, (word >> 21) & 31, (word >> 16) & 31
    if op == 0:
        rd, shift, function = (word >> 11) & 31, (word >> 6) & 31, word & 63
        if shift or rd == 0 or function not in FUNCTIONS:
            raise ValueError('Unsupported or trapping register instruction')
        return ('arithmetic', rs, rt, rd, FUNCTIONS[function])
    if op in (4, 5):
        immediate = word & 65535
        immediate -= 65536 if immediate & 32768 else 0
        target = pc + 4 + 4 * immediate
        if not BASE <= target < BASE + len(payload):
            raise ValueError('Branch target outside validated payload')
        return ('branch', rs, rt, target, '==' if op == 4 else '!=')
    raise ValueError('Memory, trapping and unsupported instructions are not fused')


def generate(payload, pcs=PATH, entry=READ_PC, exit_pc=EXIT_PC):
    if not isinstance(pcs, tuple) or not 2 <= len(pcs) <= 64 or \
            len(set(pcs)) != len(pcs) or any(type(pc) is not int for pc in pcs):
        raise ValueError('Bounded unique execution path required')
    for endpoint in (entry, exit_pc):
        if type(endpoint) is not int or endpoint & 3 or not BASE <= endpoint < BASE + len(payload):
            raise ValueError('Invalid private path endpoint')
    nodes = [decode(payload, pc) for pc in pcs]
    used, written = set(), set()
    for node in nodes:
        used.update(node[1:3])
        if node[0] == 'arithmetic':
            used.add(node[3]); written.add(node[3])
    def reg(index):
        return f'v{index}' if index else 'UINT64_C(0)'
    def arithmetic(node):
        _, rs, rt, rd, operation = node
        left, right = reg(rs), reg(rt)
        if operation in ('ADD32', 'SUB32'):
            expression = f'{operation}({left},{right})'
        elif operation == 'unsigned_less':
            expression = f'{left}<{right}?1u:0u'
        elif operation == 'signed_less':
            expression = f'SIGNED({left})<SIGNED({right})?1u:0u'
        else:
            expression = f'{left}+{right}'
        return f'    {reg(rd)}={expression};'
    lines = [f'    gpr v{index}=ctx->r{index};' for index in sorted(used - {0})]
    index = 0
    final_branch = False
    while index < len(nodes):
        node = nodes[index]
        if node[0] == 'arithmetic':
            lines.append(arithmetic(node))
            if index + 1 < len(pcs) and pcs[index + 1] != pcs[index] + 4:
                raise ValueError('Arithmetic path is not sequential')
            index += 1
            continue
        if index + 1 >= len(nodes) or pcs[index + 1] != pcs[index] + 4 or nodes[index + 1][0] != 'arithmetic':
            raise ValueError('One nontrapping delay slot required')
        _, rs, rt, target, comparison = node
        lines.append(f'    const bool branch{index}={reg(rs)}{comparison}{reg(rt)};')
        lines.append(arithmetic(nodes[index + 1]))
        fallthrough = pcs[index] + 8
        if index + 2 == len(nodes):
            if {target, fallthrough} != {entry, exit_pc}:
                raise ValueError('Final branch must choose repeat or exit')
            lines.append(f'    const bool again={"" if target == entry else "!"}branch{index};')
            final_branch = True
        else:
            following = pcs[index + 2]
            if following == target:
                lines.append(f'    if(!branch{index})return false;')
            elif following == fallthrough:
                lines.append(f'    if(branch{index})return false;')
            else:
                raise ValueError('Selected execution path is not a branch successor')
        index += 2
    if not final_branch:
        raise ValueError('Bounded loop must end with a checked branch')
    observations = ' ||\n       '.join(f'war_step_has_observation(0x{pc:08x}u)' for pc in pcs)
    assignments = '\n'.join(f'    ctx->r{index}=v{index};' for index in sorted(written))
    return f'''/* Generated privately from validated user-owned instructions. */
#ifndef WAR_FIFO_POLL_TAIL741_H
#define WAR_FIFO_POLL_TAIL741_H
#include "recomp.h"
#include "fast_step_clock.h"
#include "step_observation_sites.h"
static bool fifo741_used;
bool war_fifo_tail_used741(void){{return fifo741_used;}}
#if defined(__GNUC__)
__attribute__((always_inline))
#endif
static inline bool war_fifo_poll_tail741(recomp_context *ctx,bool *repeat)
{{
    if(!ctx || !repeat)return false;
{chr(10).join(lines)}
    const WarFastStepClock *clock=&war_fast_step_clock;
#if !defined(WAR_NATIVE_FAST_CLOCK_OWNER) || !WAR_NATIVE_FAST_CLOCK_OWNER
    if(!clock->instructions || !clock->deadline || !clock->pc || !clock->timer ||
       !clock->status || !clock->cause || !clock->profile || !clock->next_irq_poll ||
       !clock->exception_active)return false;
#endif
    const uint64_t before=*clock->instructions,boundary=*clock->deadline;
    if(before>boundary || UINT64_C({len(pcs)})>boundary-before)return false;
    if({observations})return false;
    const uint64_t after=before+UINT64_C({len(pcs)});
    if(!clock->deferred_count || !*clock->deferred_count){{
        const uint32_t ticks=(uint32_t)((after>>1)-(before>>1));
        const uint32_t old=clock->timer->count,distance=clock->timer->compare-old;
        if(distance && distance<=ticks)clock->timer->interrupt_pending=true;
        clock->timer->count=old+ticks;
    }}
    *clock->instructions=after;*clock->pc=0x{pcs[-1]:08x}u;
{assignments}
    fifo741_used=true;
    *repeat=again;return true;
}}
#endif
'''


def transform(text, payload, original):
    if not isinstance(text, str) or len(text) > MAX_SOURCE:
        raise ValueError('Bounded generated source required')
    if f'L_{READ_PC:08X}:' not in text:
        return text, 0
    if 'fifo_poll_tail741.h' in text or text.count(f'L_{READ_PC:08X}:') != 1 or \
            text.count(f'L_{EXIT_PC:08X}:') != 1 or text.count('#include "funcs.h"') != 1:
        raise ValueError('Unique fresh FIFO source shape required')
    # Locate the translator's retained original MMIO read by PC and operation.
    anchor = re.compile(r'    // 0x' + f'{READ_PC:08X}' +
                        r': lw[^\r\n]*\n    ctx->r\d+ = MEM_W\(ctx->r\d+, 0[Xx][0-9A-Fa-f]+\);')
    matches = list(anchor.finditer(text))
    if len(matches) != 1:
        raise ValueError('One original FIFO read required')
    read = struct.unpack_from('<I', payload, READ_PC - BASE)[0]
    if read >> 26 != 35:
        raise ValueError('Original MMIO load instruction required')
    rs, rt, offset = (read >> 21) & 31, (read >> 16) & 31, read & 65535
    expected = f'ctx->r{rt} = MEM_W(ctx->r{rs}, 0X{offset:X});'
    if expected not in matches[0][0]:
        raise ValueError('Generated read differs from validated original instruction')
    helper = generate(payload)
    (original / 'fifo_poll_tail741.h').write_text(helper, encoding='utf-8', newline='\n')
    insertion = f'''
    {{
        bool repeat741;
        if(war_fifo_poll_tail741(ctx,&repeat741)) {{
            if(repeat741)goto L_{READ_PC:08X};
            goto L_{EXIT_PC:08X};
        }}
    }}'''
    position = matches[0].end()
    result = text[:position] + insertion + text[position:]
    result = result.replace('#include "funcs.h"', '#include "funcs.h"\n#include "fifo_poll_tail741.h"', 1)
    return result, 1
