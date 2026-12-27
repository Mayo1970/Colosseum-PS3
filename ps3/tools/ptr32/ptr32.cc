// GCC plugin for PSL1GHT's ppu-gcc 7.2: pointers take 4 bytes in memory and stay 64-bit in registers.
#include "gcc-plugin.h"
#include "tm.h"
#include "backend.h"
#include "tree.h"
#include "gimple.h"
#include "rtl.h"
#include "ssa.h"
#include "target.h"
#include "memmodel.h"
#include "emit-rtl.h"
#include "stor-layout.h"
#include "explow.h"
#include "expr.h"
#include "gimple-iterator.h"
#include "gimplify.h"
#include "gimplify-me.h"
#include "fold-const.h"
#include "diagnostic-core.h"
#include "tree-cfg.h"
#include "context.h"
#include "tree-pass.h"

int plugin_is_GPL_compatible;
extern unsigned rs6000_pointer_size;
static void (*option_override)(void);

// rs6000's hook sets 64; ptr_mode and the pointer types are derived from the value after this runs.
static void override_ptr32(void)
{
    option_override();
    rs6000_pointer_size = 32;
}

static bool is_symbol(rtx x)
{
    if (GET_CODE(x) == CONST) {
        x = XEXP(x, 0);
    }
    if (GET_CODE(x) == PLUS) {
        x = XEXP(x, 0);
    }
    return GET_CODE(x) == SYMBOL_REF || GET_CODE(x) == LABEL_REF;
}

static void extend_parameters(void);

static const pass_data symbol_pass_data = {
    RTL_PASS, "ptr32sym", OPTGROUP_NONE, TV_NONE, PROP_rtl, 0, 0, 0, 0,
};

// (u32) &symbol expands to a 32-bit move of the symbol, which rs6000 has no pattern for: load it in 64 bits.
class symbol_pass : public rtl_opt_pass {
public:
    symbol_pass(gcc::context* ctxt) : rtl_opt_pass(symbol_pass_data, ctxt) {}
    unsigned int execute(function*)
    {
        rtx_insn *insn, *next;

        for (insn = get_insns(); insn != NULL; insn = next) {
            next = NEXT_INSN(insn);
            rtx set = NONJUMP_INSN_P(insn) ? single_set(insn) : NULL_RTX;

            if (set == NULL_RTX || GET_MODE(SET_SRC(set)) != SImode || !is_symbol(SET_SRC(set))) {
                continue;
            }
            start_sequence();
            rtx reg = gen_reg_rtx(DImode);
            emit_move_insn(reg, convert_memory_address(DImode, SET_SRC(set)));
            emit_move_insn(SET_DEST(set), lowpart_subreg(SImode, reg, DImode));
            rtx_insn* seq = get_insns();
            end_sequence();
            emit_insn_before(seq, insn);
            delete_insn(insn);
        }
        extend_parameters();
        return 0;
    }
};

static bool is_small_int(tree type)
{
    return POINTER_TYPE_P(type) || (INTEGRAL_TYPE_P(type) && TYPE_PRECISION(type) <= 32 && TYPE_PRECISION(type) >= 8);
}

// The entry's copies of the parameters come after NOTE_INSN_FUNCTION_BEG or before it: extend ahead of all insns.
static void extend_parameters(void)
{
    start_sequence();
    for (tree parm = DECL_ARGUMENTS(current_function_decl); parm != NULL_TREE; parm = DECL_CHAIN(parm)) {
        rtx in = DECL_INCOMING_RTL(parm);

        if (in != NULL_RTX && REG_P(in) && HARD_REGISTER_P(in) && REGNO(in) >= 3 && REGNO(in) <= 10 &&
            is_small_int(TREE_TYPE(parm)))
        {
            machine_mode mode = TYPE_MODE(TREE_TYPE(parm));
            rtx reg = gen_rtx_REG(DImode, REGNO(in));

            emit_insn(gen_rtx_SET(reg, gen_rtx_fmt_e(TYPE_UNSIGNED(TREE_TYPE(parm)) || POINTER_TYPE_P(TREE_TYPE(parm)) ? ZERO_EXTEND : SIGN_EXTEND,
                                                     DImode, gen_rtx_REG(mode, REGNO(in)))));
        }
    }
    rtx_insn* seq = get_insns();
    end_sequence();
    if (seq != NULL) {
        rtx_insn* first = BB_HEAD(ENTRY_BLOCK_PTR_FOR_FN(cfun)->next_bb);

        while (!NOTE_INSN_BASIC_BLOCK_P(first)) {
            first = NEXT_INSN(first);
        }
        emit_insn_after(seq, first);
    }
}

// -fplugin-arg-ptr32-abi=<file>: every definition ("D name result parameters") and direct call ("C caller callee
// used-result arguments"), for tools/abicheck.py. i: 32 bits or a pointer, l: 64 bits, f: float, s: struct, v: void.
static FILE* abi_file;

static char kind(tree type)
{
    if (VOID_TYPE_P(type)) {
        return 'v';
    }
    if (SCALAR_FLOAT_TYPE_P(type)) {
        return 'f';
    }
    if (POINTER_TYPE_P(type) || INTEGRAL_TYPE_P(type)) {
        return TYPE_PRECISION(type) > 32 ? 'l' : 'i';
    }
    return 's';
}

static const char* asm_name(tree decl)
{
    const char* name = IDENTIFIER_POINTER(DECL_ASSEMBLER_NAME(decl));

    return name[0] == '*' ? name + 1 : name;
}

static void log_definition(function* fun)
{
    fprintf(abi_file, "D %s %c ", asm_name(fun->decl), kind(TREE_TYPE(TREE_TYPE(fun->decl))));
    for (tree parm = DECL_ARGUMENTS(fun->decl); parm != NULL_TREE; parm = DECL_CHAIN(parm)) {
        fputc(kind(TREE_TYPE(parm)), abi_file);
    }
    fputs(stdarg_p(TREE_TYPE(fun->decl)) ? ".\n" : "\n", abi_file);
}

static void log_call(function* fun, gcall* call)
{
    tree callee = gimple_call_fndecl(call);

    if (callee == NULL_TREE || gimple_call_internal_p(call) || DECL_BUILT_IN(callee)) {
        return;
    }
    fprintf(abi_file, "C %s %s %c ", asm_name(fun->decl), asm_name(callee),
            gimple_call_lhs(call) != NULL_TREE ? kind(TREE_TYPE(gimple_call_fntype(call))) : 'v');
    for (unsigned i = 0; i < gimple_call_num_args(call); i++) {
        fputc(kind(TREE_TYPE(gimple_call_arg(call, i))), abi_file);
    }
    fputs(stdarg_p(gimple_call_fntype(call)) ? ".\n" : "\n", abi_file);
}

// -fplugin-arg-ptr32-calls=<file>: "name parameters result" of the functions that some callers declare otherwise.
// The GameCube counts integer and float registers apart; what a call or a void function leaves out stays in r3/f1.
struct signature {
    char* name;
    char* params;
    char result;
    signature* next;
};
static signature* signatures;

static void read_signatures(const char* path)
{
    char name[256], params[64], result;
    FILE* f = fopen(path, "r");

    if (f == NULL) {
        fatal_error(UNKNOWN_LOCATION, "ptr32: cannot read %s", path);
    }
    while (fscanf(f, "%255s %63s %c", name, params, &result) == 3) {
        signature* s = XNEW(signature);

        s->name = xstrdup(name);
        s->params = xstrdup(params);
        s->result = result;
        s->next = signatures;
        signatures = s;
    }
    fclose(f);
}

static signature* find_signature(tree decl)
{
    signature* s;

    for (s = signatures; s != NULL && strcmp(s->name, asm_name(decl)) != 0; s = s->next) {
    }
    return s;
}

static const char* wanted_params(gcall* call)
{
    tree callee = gimple_call_internal_p(call) ? NULL_TREE : gimple_call_fndecl(call);
    signature* s;

    if (callee == NULL_TREE || DECL_BUILT_IN(callee) || (s = find_signature(callee)) == NULL || s->params[0] == '-') {
        return NULL;
    }
    for (unsigned i = 0; i < gimple_call_num_args(call); i++) {
        char k = kind(TREE_TYPE(gimple_call_arg(call, i)));

        if (k != 'i' && k != 'f') {
            return NULL;
        }
        if (s->params[i] == '\0') {
            return s->params;
        }
        if (s->params[i] != k) {
            return s->params;
        }
    }
    return s->params[gimple_call_num_args(call)] != '\0' ? s->params : NULL;
}

static const pass_data call_pass_data = {
    GIMPLE_PASS, "ptr32call", OPTGROUP_NONE, TV_NONE, PROP_cfg, 0, 0, 0, 0,
};

class call_pass : public gimple_opt_pass {
    enum { REGS = 8 };
    tree left[REGS]; // what the GameCube's r3 to r10 hold when a call passes too little
    tree left_float;
    const char* last_call;

    // A caller may pass more than this function declares, for it to hand on: declare all eight registers.
    void add_parameters(function* fun, int slots)
    {
        tree* end = &DECL_ARGUMENTS(fun->decl);

        while (*end != NULL_TREE) {
            end = &DECL_CHAIN(*end);
        }
        for (; slots < REGS; slots++) {
            tree parm = build_decl(UNKNOWN_LOCATION, PARM_DECL, get_identifier("undeclared"), long_integer_type_node);

            DECL_ARG_TYPE(parm) = long_integer_type_node;
            DECL_CONTEXT(parm) = fun->decl;
            DECL_ARTIFICIAL(parm) = 1;
            layout_decl(parm, 0);
            *end = parm;
            end = &DECL_CHAIN(parm);
        }
    }

    void enter(function* fun)
    {
        edge e = single_succ_edge(ENTRY_BLOCK_PTR_FOR_FN(fun));
        tree parm;
        bool have_float = false, whole = stdarg_p(TREE_TYPE(fun->decl)) == false;
        int n = 0, slots = 0;

        for (parm = DECL_ARGUMENTS(fun->decl); parm != NULL_TREE; parm = DECL_CHAIN(parm), slots++) {
            whole &= kind(TREE_TYPE(parm)) == 'i' || kind(TREE_TYPE(parm)) == 'f';
        }
        if (whole) {
            add_parameters(fun, slots);
        }
        left_float = create_tmp_var(double_type_node, "left_float");
        for (int i = 0; i < REGS; i++) {
            left[i] = create_tmp_var(long_integer_type_node, "left");
        }
        for (parm = DECL_ARGUMENTS(fun->decl); parm != NULL_TREE; parm = DECL_CHAIN(parm)) {
            char k = kind(TREE_TYPE(parm));

            if ((k == 'i' || k == 'l') && n < REGS) {
                assign_on_edge(e, left[n++], parm);
            } else if (k == 'f' && !have_float) {
                assign_on_edge(e, left_float, parm);
                have_float = true;
            }
        }
        for (; n < REGS; n++) {
            gsi_insert_on_edge(e, gimple_build_assign(left[n], build_int_cst(long_integer_type_node, 0)));
        }
        if (!have_float) {
            gsi_insert_on_edge(e, gimple_build_assign(left_float, build_real(double_type_node, dconst0)));
        }
        gsi_commit_edge_inserts();
    }

    // A void function whose result some callers use returns what its last call left.
    void return_left(function* fun, char result)
    {
        tree value = result == 'f' ? left_float : left[0], type = TREE_TYPE(value);
        tree decl = build_decl(UNKNOWN_LOCATION, RESULT_DECL, NULL_TREE, type);
        basic_block bb;

        DECL_ARTIFICIAL(decl) = 1;
        DECL_IGNORED_P(decl) = 1;
        DECL_CONTEXT(decl) = fun->decl;
        layout_decl(decl, 0);
        DECL_RESULT(fun->decl) = decl;
        TREE_TYPE(fun->decl) = build_function_type(type, TYPE_ARG_TYPES(TREE_TYPE(fun->decl)));
        FOR_EACH_BB_FN(bb, fun) {
            gimple_stmt_iterator gsi = gsi_last_bb(bb);

            if (!gsi_end_p(gsi) && gimple_code(gsi_stmt(gsi)) == GIMPLE_RETURN) {
                gimple_return_set_retval(as_a<greturn*>(gsi_stmt(gsi)), value);
            }
        }
    }

    void assign_on_edge(edge e, tree to, tree parm)
    {
        tree copy = create_tmp_var(TREE_TYPE(parm));

        gsi_insert_on_edge(e, gimple_build_assign(copy, parm));
        gsi_insert_on_edge(e, gimple_build_assign(to, NOP_EXPR, copy));
    }

    void keep_result(gimple_stmt_iterator* gsi, gcall* call, bool want_float)
    {
        tree fntype = gimple_call_fntype(call), type = TREE_TYPE(fntype), lhs = gimple_call_lhs(call), value;
        char k = kind(type);

        if (gimple_call_noreturn_p(call) || stmt_ends_bb_p(call) || k == 's' || k == 'l') {
            return;
        }
        if (k == 'v') {
            signature* callee = gimple_call_fndecl(call) != NULL_TREE ? find_signature(gimple_call_fndecl(call)) : NULL;

            value = want_float || (callee != NULL && callee->result == 'f') ? left_float : left[0];
            gimple_call_set_fntype(call, build_function_type(TREE_TYPE(value), TYPE_ARG_TYPES(fntype)));
            gimple_call_set_lhs(call, value);
            return;
        }
        value = create_tmp_var(lhs != NULL_TREE ? TREE_TYPE(lhs) : type);
        gimple_call_set_lhs(call, value);
        if (lhs != NULL_TREE) {
            gsi_insert_after(gsi, gimple_build_assign(lhs, value), GSI_NEW_STMT);
        }
        gsi_insert_after(gsi, gimple_build_assign(k == 'f' ? left_float : left[0], NOP_EXPR, value), GSI_NEW_STMT);
    }

    tree join(gimple_stmt_iterator* gsi, tree high, tree low)
    {
        gimple_seq before = NULL;
        tree type = long_unsigned_type_node, pair;

        high = fold_build2(LSHIFT_EXPR, type, fold_convert(type, high), build_int_cst(integer_type_node, 32));
        low = fold_convert(type, fold_convert(unsigned_type_node, low));
        pair = fold_convert(long_integer_type_node, fold_build2(BIT_IOR_EXPR, type, high, low));
        pair = force_gimple_operand(pair, &before, true, NULL_TREE);
        gsi_insert_seq_before(gsi, before, GSI_SAME_STMT);
        return pair;
    }

    gcall* rebuild(gimple_stmt_iterator* gsi, gcall* call, const char* params)
    {
        auto_vec<tree> args, types;
        unsigned next_int = 0, next_float = 0, ints = 0, given = gimple_call_num_args(call);

        for (const char* p = params; *p != '\0'; p++) {
            unsigned* next = *p == 'f' ? &next_float : &next_int;

            if (*p == 'l') { // the caller passes the two halves
                args.safe_push(join(gsi, gimple_call_arg(call, next_int), gimple_call_arg(call, next_int + 1)));
                types.safe_push(long_integer_type_node);
                next_int += 2;
                ints += 2;
                continue;
            }
            tree arg = NULL_TREE;
            bool missing = false;

            while (*next < given && kind(TREE_TYPE(gimple_call_arg(call, *next))) != *p) {
                ++*next;
            }
            if (*next < given) {
                arg = gimple_call_arg(call, (*next)++);
            } else if (*p == 'f') {
                arg = left_float;
            } else {
                arg = create_tmp_var(unsigned_type_node);
                gsi_insert_before(gsi, ints < REGS ? gimple_build_assign(arg, NOP_EXPR, left[ints])
                                                   : gimple_build_assign(arg, build_int_cst(unsigned_type_node, 0)),
                                  GSI_SAME_STMT);
                missing = true;
            }
            if (abi_file != NULL && (missing || arg == left_float)) {
                fprintf(abi_file, "M %s %s %u %s\n", asm_name(cfun->decl), asm_name(gimple_call_fndecl(call)),
                        args.length(), last_call);
            }
            ints += *p != 'f';
            args.safe_push(arg);
            types.safe_push(TREE_TYPE(arg));
        }
        gcall* fixed = gimple_build_call_vec(gimple_call_fn(call), args);
        gimple_call_set_fntype(fixed, build_function_type_array(TREE_TYPE(gimple_call_fntype(call)), types.length(),
                                                                types.address()));
        gimple_call_set_lhs(fixed, gimple_call_lhs(call));
        gimple_set_location(fixed, gimple_location(call));
        gimple_set_block(fixed, gimple_block(call));
        gsi_replace(gsi, fixed, false);
        return fixed;
    }

public:
    call_pass(gcc::context* ctxt) : gimple_opt_pass(call_pass_data, ctxt) {}
    unsigned int execute(function* fun)
    {
        basic_block bb;
        signature* own = find_signature(fun->decl);
        char result = own != NULL && VOID_TYPE_P(TREE_TYPE(TREE_TYPE(fun->decl))) ? own->result : '-';
        bool found = result != '-';

        if (abi_file != NULL) {
            log_definition(fun);
        }
        FOR_EACH_BB_FN(bb, fun) {
            for (gimple_stmt_iterator gsi = gsi_start_bb(bb); !gsi_end_p(gsi); gsi_next(&gsi)) {
                gcall* call = dyn_cast<gcall*>(gsi_stmt(gsi));

                found |= call != NULL && wanted_params(call) != NULL;
            }
        }
        if (!found) {
            return 0;
        }
        enter(fun);
        last_call = "-";
        FOR_EACH_BB_FN(bb, fun) {
            for (gimple_stmt_iterator gsi = gsi_start_bb(bb); !gsi_end_p(gsi); gsi_next(&gsi)) {
                gcall* call = dyn_cast<gcall*>(gsi_stmt(gsi));
                const char* params = call != NULL ? wanted_params(call) : NULL;

                if (params != NULL) {
                    call = rebuild(&gsi, call, params);
                }
                if (call != NULL && !gimple_call_internal_p(call) && !gimple_call_builtin_p(call)) {
                    keep_result(&gsi, call, result == 'f');
                    last_call = gimple_call_fndecl(call) != NULL_TREE ? asm_name(gimple_call_fndecl(call)) : "?";
                }
            }
        }
        if (result != '-') {
            return_left(fun, result);
        }
        return 0;
    }
};

static const pass_data result_pass_data = {
    GIMPLE_PASS, "ptr32ret", OPTGROUP_NONE, TV_NONE, PROP_cfg | PROP_ssa, 0, 0, 0, TODO_update_ssa_only_virtuals,
};

// The game declares one function with several types. ELFv1 callers trust the 64-bit extension of a result, so a
// small result is read as 64 bits and converted here; extend_parameters does the same for arguments.
class result_pass : public gimple_opt_pass {
public:
    result_pass(gcc::context* ctxt) : gimple_opt_pass(result_pass_data, ctxt) {}
    unsigned int execute(function* fun)
    {
        basic_block bb;

        FOR_EACH_BB_FN(bb, fun) {
            for (gimple_stmt_iterator gsi = gsi_start_bb(bb); !gsi_end_p(gsi); gsi_next(&gsi)) {
                gcall* call = dyn_cast<gcall*>(gsi_stmt(gsi));
                tree lhs, fntype, args, wide;

                if (call != NULL && abi_file != NULL) {
                    log_call(fun, call);
                }
                if (call == NULL || gimple_call_internal_p(call) || (lhs = gimple_call_lhs(call)) == NULL_TREE ||
                    gimple_call_builtin_p(call) || stmt_ends_bb_p(call))
                {
                    continue;
                }
                fntype = gimple_call_fntype(call);
                if (!is_small_int(TREE_TYPE(fntype))) {
                    continue;
                }
                args = TYPE_ARG_TYPES(fntype);
                gimple_call_set_fntype(call, build_function_type(long_integer_type_node, args));
                gimple_call_set_tail(call, false);
                wide = make_ssa_name(long_integer_type_node, call);
                gimple_call_set_lhs(call, wide);
                gassign* conv;
                if (TREE_CODE(lhs) == SSA_NAME) {
                    conv = gimple_build_assign(lhs, NOP_EXPR, wide);
                } else {
                    tree narrow = make_ssa_name(TREE_TYPE(lhs));
                    conv = gimple_build_assign(narrow, NOP_EXPR, wide);
                    gsi_insert_after(&gsi, conv, GSI_NEW_STMT);
                    conv = gimple_build_assign(lhs, narrow);
                }
                gsi_insert_after(&gsi, conv, GSI_NEW_STMT);
                update_stmt(call);
            }
        }
        return 0;
    }
};

static const pass_data size_pass_data = {
    RTL_PASS, "ptr32toc", OPTGROUP_NONE, TV_NONE, PROP_rtl, 0, 0, 0, 0,
};

// TOC entries are 8 bytes and their output reads POINTER_SIZE, so the "final" pass runs with 64.
class size_pass : public rtl_opt_pass {
    unsigned size;
public:
    size_pass(gcc::context* ctxt, unsigned bits) : rtl_opt_pass(size_pass_data, ctxt), size(bits) {}
    unsigned int execute(function*)
    {
        rs6000_pointer_size = size;
        return 0;
    }
};

int plugin_init(struct plugin_name_args* args, struct plugin_gcc_version*)
{
    struct register_pass_info pass;

    for (int i = 0; i < args->argc; i++) {
        if (strcmp(args->argv[i].key, "abi") == 0) {
            abi_file = fopen(args->argv[i].value, "w");
        } else if (strcmp(args->argv[i].key, "calls") == 0) {
            read_signatures(args->argv[i].value);
        }
    }
    option_override = targetm.target_option.override;
    targetm.target_option.override = override_ptr32;
    pass.pass = new symbol_pass(g);
    pass.reference_pass_name = "expand";
    pass.ref_pass_instance_number = 1;
    pass.pos_op = PASS_POS_INSERT_AFTER;
    register_callback(args->base_name, PLUGIN_PASS_MANAGER_SETUP, NULL, &pass);
    pass.pass = new call_pass(g);
    pass.reference_pass_name = "cfg";
    register_callback(args->base_name, PLUGIN_PASS_MANAGER_SETUP, NULL, &pass);
    pass.pass = new result_pass(g);
    pass.reference_pass_name = "optimized";
    register_callback(args->base_name, PLUGIN_PASS_MANAGER_SETUP, NULL, &pass);
    pass.reference_pass_name = "final";
    pass.pass = new size_pass(g, 64);
    pass.pos_op = PASS_POS_INSERT_BEFORE;
    register_callback(args->base_name, PLUGIN_PASS_MANAGER_SETUP, NULL, &pass);
    pass.pass = new size_pass(g, 32);
    pass.pos_op = PASS_POS_INSERT_AFTER;
    register_callback(args->base_name, PLUGIN_PASS_MANAGER_SETUP, NULL, &pass);
    return 0;
}
