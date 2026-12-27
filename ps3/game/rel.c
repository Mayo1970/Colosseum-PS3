// The game's REL modules, linked from the disc as OSLink does. They are data tables; the only code, _prolog and
// _epilog, stores table addresses in main.dol's variables, so a small interpreter runs it.
#include <string.h>

#include <dolphin/os.h>

#define GC_DATA_START 0x802663A0u // as tools/layout.py: main.dol's data keeps its distances
#define GC_DATA_END 0x8047E740u
#define GC_DATA_DELTA 0x70060000u
#define MAX_STEPS 100000
#define EXEC 1u

enum { ADDR32 = 1, ADDR16 = 3, ADDR16_LO, ADDR16_HI, ADDR16_HA, REL24 = 10, NOP = 201, SECTION, END };

typedef struct Section {
    u32 offset, size;
} Section;

typedef struct Import {
    u32 id, offset;
} Import;

typedef struct Rel {
    u16 offset;
    u8 type, section;
    u32 addend;
} Rel;

typedef struct Module {
    u32 id, next, prev, sections, section_info, name, name_size, version;
    u32 bss_size, rel, imp, imp_size;
    u8 prolog_section, epilog_section, unresolved_section, bss_section;
    u32 prolog, epilog, unresolved;
} Module;

// The main.dol functions that the modules point at, by GameCube address (build/relfuncs.c, tools/relfuncs.py).
typedef struct Function {
    u32 address;
    void (*native)(void);
} Function;
extern const Function ps3_rel_functions[];
extern const u32 ps3_rel_function_count;

static u8* ptr(u32 address)
{
    return (u8*) (__UINTPTR_TYPE__) address;
}

static u32 addr(const void* p)
{
    return (u32) (__UINTPTR_TYPE__) p;
}

static u32 native_address(u32 gc)
{
    u32 lo = 0, hi = ps3_rel_function_count;

    if (gc >= GC_DATA_START && gc < GC_DATA_END) {
        return gc - GC_DATA_DELTA;
    }
    while (lo < hi) {
        u32 mid = (lo + hi) / 2;

        if (ps3_rel_functions[mid].address < gc) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    if (lo < ps3_rel_function_count && ps3_rel_functions[lo].address == gc &&
        ps3_rel_functions[lo].native != NULL)
    {
        return addr((const void*) ps3_rel_functions[lo].native);
    }
    OSReport("rel: main.dol address %08x has no native counterpart\n", gc);
    return 0;
}

static void relocate(Module* m, u32 id, const Rel* r)
{
    Section* s = (Section*) ptr(m->section_info);
    u8* at = NULL;

    for (; r->type != END; r++) {
        u32 value;

        at += r->offset;
        if (r->type == SECTION) {
            at = ptr(s[r->section].offset & ~EXEC);
            continue;
        }
        if (r->type == NOP) {
            continue;
        }
        value = id == 0 ? native_address(r->addend) : (s[r->section].offset & ~EXEC) + r->addend;
        switch (r->type) {
        case ADDR32:
            memcpy(at, &value, 4);
            break;
        case ADDR16:
        case ADDR16_LO:
            *(u16*) at = (u16) value;
            break;
        case ADDR16_HI:
            *(u16*) at = (u16) (value >> 16);
            break;
        case ADDR16_HA:
            *(u16*) at = (u16) ((value + 0x8000) >> 16);
            break;
        default:
            OSReport("rel: module %u has a relocation of type %u\n", m->id, r->type);
        }
    }
}

BOOL OSLink(OSModuleInfo* module, void* bss)
{
    Module* m = (Module*) module;
    u32 base = addr(module), i;
    Section* s;
    Import* imp;

    m->section_info += base;
    m->rel += base;
    m->imp += base;
    s = (Section*) ptr(m->section_info);
    for (i = 1; i < m->sections; i++) {
        if (s[i].offset != 0) {
            s[i].offset += base;
        } else if (s[i].size != 0) {
            m->bss_section = (u8) i;
            s[i].offset = addr(bss);
            memset(bss, 0, s[i].size);
        }
    }
    m->prolog += m->prolog_section != 0 ? s[m->prolog_section].offset & ~EXEC : 0;
    m->epilog += m->epilog_section != 0 ? s[m->epilog_section].offset & ~EXEC : 0;
    m->unresolved += m->unresolved_section != 0 ? s[m->unresolved_section].offset & ~EXEC : 0;
    imp = (Import*) ptr(m->imp);
    for (i = 0; i < m->imp_size / sizeof(Import); i++) {
        if (imp[i].id == 0 || imp[i].id == m->id) {
            relocate(m, imp[i].id, (const Rel*) ptr(base + imp[i].offset));
        } else {
            OSReport("rel: module %u imports module %u\n", m->id, imp[i].id);
        }
    }
    OSReport("rel: module %u linked at %p\n", m->id, (void*) module);
    return TRUE;
}

BOOL OSUnlinkModule(OSModuleInfo* module)
{
    return TRUE;
}

// Runs a module's function until it returns: what ProDG's -O0 emits for stores of addresses.
void ps3_rel_call(u32 entry)
{
    static u32 stack[256] __attribute__((aligned(16)));
    u32 r[32] = { 0 }, lr = 0, pc = entry, steps;

    r[1] = addr(&stack[240]);
    for (steps = 0; steps < MAX_STEPS; steps++) {
        u32 op = *(const u32*) ptr(pc);
        u32 d = op >> 21 & 31, a = op >> 16 & 31, b = op >> 11 & 31;
        u32 imm = (u32) (s16) op, base = a != 0 ? r[a] : 0;

        pc += 4;
        switch (op >> 26) {
        case 14:
            r[d] = base + imm;
            continue;
        case 15:
            r[d] = base + (imm << 16);
            continue;
        case 24:
            r[a] = r[d] | (op & 0xFFFF);
            continue;
        case 32:
            r[d] = *(const u32*) ptr(base + imm);
            continue;
        case 36:
            *(u32*) ptr(base + imm) = r[d];
            continue;
        case 37:
            *(u32*) ptr(r[a] + imm) = r[d];
            r[a] += imm;
            continue;
        case 18:
            if ((op & 3) == 0) {
                pc = pc - 4 + (u32) ((s32) (op << 6) >> 6);
                continue;
            }
            break;
        case 19:
            if (op == 0x4E800020) {
                if (lr == 0) {
                    return;
                }
                pc = lr;
                continue;
            }
            break;
        case 31:
            switch (op >> 1 & 0x3FF) {
            case 444:
                r[a] = r[d] | r[b];
                continue;
            case 266:
                r[d] = r[a] + r[b];
                continue;
            case 339:
                r[d] = lr;
                continue;
            case 467:
                lr = r[d];
                continue;
            }
            break;
        }
        OSReport("rel: instruction %08x at %08x is not covered\n", op, pc - 4);
        return;
    }
    OSReport("rel: the function at %08x does not return\n", entry);
}
