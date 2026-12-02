/**
 * @file interpreter.c
 * @brief Laço principal e instruções básicas: constantes, load/store, pilha,
 *        aritmética, conversões, comparações, desvios e switches.
 *
 * O byte do opcode é o índice da tabela OPCODES (opcodes.c), que guarda a
 * função que executa a instrução. Instruções da mesma família compartilham a
 * função e recebem o opcode para saber qual variante executar.
 *
 * A aritmética segue a JVMS, e não o C: soma e multiplicação de int "dão a
 * volta" (em C o overflow de signed é indefinido), a divisão por zero lança
 * ArithmeticException e as conversões de float para int saturam.
 */
#include "handlers.h"
#include "constant_pool.h"
#include "opcodes.h"

#include <math.h>
#include <stdint.h>

/* ---------------------------------------------------------------------- */
/* Laço principal                                                         */
/* ---------------------------------------------------------------------- */

void interp_run(VM *vm, const Frame *stop)
{
    while (vm->frame != stop) {
        Frame *f = vm->frame;
        if (f->pc >= f->method->code_length)
            vm_fatal("VerifyError: o pc saiu do código de %s.%s", f->method->owner->name, f->method->name);
        u1 op = f->method->code[f->pc];
        Handler h = OPCODES[op].handler;
        if (!h)
            vm_fatal("VerifyError: opcode 0x%02X inválido em %s.%s, pc %u", op, f->method->owner->name,
                     f->method->name, (unsigned)f->pc);
        h(vm, f, op);
    }
}

/* ---------------------------------------------------------------------- */
/* Pilha de operandos                                                     */
/* ---------------------------------------------------------------------- */

void push(Frame *f, Slot v)
{
    if (f->sp >= f->limit)
        vm_fatal("VerifyError: estouro da pilha de operandos em %s.%s (max_stack = %u)",
                 f->method->owner->name, f->method->name, f->method->max_stack);
    *f->sp++ = v;
}

Slot pop(Frame *f)
{
    if (f->sp <= f->stack)
        vm_fatal("VerifyError: pilha de operandos vazia em %s.%s, pc %u", f->method->owner->name,
                 f->method->name, (unsigned)f->pc);
    return *--f->sp;
}

void push_int(Frame *f, int32_t v)   { Slot s = {0}; s.i = v; push(f, s); }
void push_float(Frame *f, float v)   { Slot s = {0}; s.f = v; push(f, s); }
void push_ref(Frame *f, void *ref)   { Slot s = {0}; s.ref = ref; push(f, s); }
int32_t pop_int(Frame *f)            { return pop(f).i; }
float   pop_float(Frame *f)          { return pop(f).f; }
void   *pop_ref(Frame *f)            { return pop(f).ref; }

/* long e double: o valor no primeiro slot e um slot vazio por cima. */
void push_long(Frame *f, int64_t v)  { Slot s = {0}; s.l = v; push(f, s); push(f, (Slot){0}); }
void push_double(Frame *f, double v) { Slot s = {0}; s.d = v; push(f, s); push(f, (Slot){0}); }
int64_t pop_long(Frame *f)           { pop(f); return pop(f).l; }
double  pop_double(Frame *f)         { pop(f); return pop(f).d; }

/* ---------------------------------------------------------------------- */
/* Operandos da instrução                                                 */
/* ---------------------------------------------------------------------- */

u1 code_u1(Frame *f, u4 off)
{
    u4 len = f->method->code_length;
    if (off >= len || f->pc >= len - off)
        vm_fatal("VerifyError: instrução truncada em %s.%s, pc %u", f->method->owner->name, f->method->name,
                 (unsigned)f->pc);
    return f->method->code[f->pc + off];
}

u2 code_u2(Frame *f, u4 off)
{
    return (u2)((code_u1(f, off) << 8) | code_u1(f, off + 1));
}

int32_t code_s4(Frame *f, u4 off)
{
    u4 v = ((u4)code_u1(f, off) << 24) | ((u4)code_u1(f, off + 1) << 16) |
           ((u4)code_u1(f, off + 2) << 8) | code_u1(f, off + 3);
    return (v <= INT32_MAX) ? (int32_t)v : -(int32_t)(~v) - 1;
}

/* ---------------------------------------------------------------------- */
/* Inteiros com a semântica da JVM                                        */
/* ---------------------------------------------------------------------- */

/* Converte o resultado sem sinal para int32/int64 "dando a volta" (complemento de 2). */
static int32_t wrap32(uint32_t u) { return (u <= INT32_MAX) ? (int32_t)u : -(int32_t)(~u) - 1; }
static int64_t wrap64(uint64_t u) { return (u <= INT64_MAX) ? (int64_t)u : -(int64_t)(~u) - 1; }

/* Deslocamento aritmético à direita sem depender do comportamento do C para negativos. */
static int32_t sar32(int32_t v, int s) { return v < 0 ? ~(~v >> s) : v >> s; }
static int64_t sar64(int64_t v, int s) { return v < 0 ? ~(~v >> s) : v >> s; }

/* f2i, d2i, f2l, d2l: NaN vira 0 e valores fora da faixa saturam (JVMS §6.5 d2i). */
static int32_t to_int(double v)
{
    if (v != v) return 0;
    if (v >= 2147483647.0) return INT32_MAX;
    if (v <= -2147483648.0) return INT32_MIN;
    return (int32_t)v;
}

static int64_t to_long(double v)
{
    if (v != v) return 0;
    if (v >= 9223372036854775807.0) return INT64_MAX;
    if (v <= -9223372036854775808.0) return INT64_MIN;
    return (int64_t)v;
}

static void throw_div_zero(VM *vm)
{
    vm_throw_new(vm, "java/lang/ArithmeticException", "/ by zero");
}

/* ---------------------------------------------------------------------- */
/* Constantes                                                             */
/* ---------------------------------------------------------------------- */

HANDLER(op_nop)        { (void)vm; (void)op; f->pc += 1; }
HANDLER(op_aconst_null){ (void)vm; (void)op; push_ref(f, NULL); f->pc += 1; }
HANDLER(op_iconst)     { (void)vm; push_int(f, op - 0x03); f->pc += 1; }          /* iconst_m1 = 0x02 */
HANDLER(op_lconst)     { (void)vm; push_long(f, op - 0x09); f->pc += 1; }
HANDLER(op_fconst)     { (void)vm; push_float(f, (float)(op - 0x0b)); f->pc += 1; }
HANDLER(op_dconst)     { (void)vm; push_double(f, op - 0x0e); f->pc += 1; }

HANDLER(op_bipush)
{
    (void)vm;
    (void)op;
    push_int(f, ((code_u1(f, 1) ^ 0x80) - 0x80));     /* byte com sinal */
    f->pc += 2;
}

HANDLER(op_sipush)
{
    (void)vm;
    (void)op;
    push_int(f, ((code_u2(f, 1) ^ 0x8000) - 0x8000)); /* short com sinal */
    f->pc += 3;
}

/* String do pool: criada uma vez por classe e guardada no cache de resolução. */
static Object *constant_string(VM *vm, Class *cls, u2 idx)
{
    if (cls->resolved[idx]) return cls->resolved[idx];
    const cp_info *u = cp_get(cls->cf, cls->cf->constant_pool[idx].info.String.string_index, CONSTANT_Utf8);
    if (!u) vm_fatal("VerifyError: String inválida em #%u do pool de %s", idx, cls->name);
    Object *s = string_new_mutf8(vm, u->info.Utf8.bytes, u->info.Utf8.length);
    cls->resolved[idx] = s;
    return s;
}

/* ldc (índice u1) e ldc_w (índice u2): int, float ou String */
HANDLER(op_ldc)
{
    Class *cls = f->method->owner;
    u2 idx = (op == 0x12) ? code_u1(f, 1) : code_u2(f, 1);
    const cp_info *e = cp_get(cls->cf, idx, 0);
    if (!e) vm_fatal("VerifyError: ldc com índice #%u inválido em %s", idx, cls->name);
    switch (e->tag) {
    case CONSTANT_Integer: push_int(f, cp_int_value(e)); break;
    case CONSTANT_Float:   push_float(f, cp_float_value(e)); break;
    case CONSTANT_String:  push_ref(f, constant_string(vm, cls, idx)); break;
    case CONSTANT_Class:
        vm_fatal("ldc de uma classe (%s.class) não é suportado", cp_class_name(cls->cf, idx));
        break;
    default:
        vm_fatal("ldc com constante %s não é suportado", cp_tag_name(e->tag));
    }
    f->pc += (op == 0x12) ? 2 : 3;
}

HANDLER(op_ldc2_w)
{
    (void)vm;
    (void)op;
    const cp_info *e = cp_get(f->method->owner->cf, code_u2(f, 1), 0);
    if (e && e->tag == CONSTANT_Long)
        push_long(f, cp_long_value(e));
    else if (e && e->tag == CONSTANT_Double)
        push_double(f, cp_double_value(e));
    else
        vm_fatal("VerifyError: ldc2_w sem um Long/Double em %s", f->method->owner->name);
    f->pc += 3;
}

/* ---------------------------------------------------------------------- */
/* Variáveis locais                                                       */
/* ---------------------------------------------------------------------- */

/* Tipo nas famílias load/store: 0 int, 1 long, 2 float, 3 double, 4 referência */
static u4 type_slots(int type)
{
    return (type == 1 || type == 3) ? 2 : 1;
}

static Slot *local(Frame *f, u4 index, u4 count)
{
    if (index + count > f->method->max_locals)
        vm_fatal("VerifyError: variável local %u fora do limite em %s.%s (max_locals = %u)", (unsigned)index,
                 f->method->owner->name, f->method->name, f->method->max_locals);
    return &f->locals[index];
}

static void load(Frame *f, u4 index, int type)
{
    u4 n = type_slots(type);
    Slot *l = local(f, index, n);
    for (u4 i = 0; i < n; i++) push(f, l[i]);
}

static void store(Frame *f, u4 index, int type)
{
    u4 n = type_slots(type);
    Slot *l = local(f, index, n);
    if (n == 2) l[1] = pop(f);
    l[0] = pop(f);
}

/* iload lload fload dload aload <índice u1> (0x15 - 0x19) */
HANDLER(op_load)    { (void)vm; load(f, code_u1(f, 1), op - 0x15); f->pc += 2; }
/* iload_0 ... aload_3 (0x1a - 0x2d): tipo = (op - 0x1a) / 4, índice = (op - 0x1a) % 4 */
HANDLER(op_load_n)  { (void)vm; load(f, (op - 0x1a) % 4, (op - 0x1a) / 4); f->pc += 1; }
/* istore lstore fstore dstore astore <índice u1> (0x36 - 0x3a) */
HANDLER(op_store)   { (void)vm; store(f, code_u1(f, 1), op - 0x36); f->pc += 2; }
/* istore_0 ... astore_3 (0x3b - 0x4e) */
HANDLER(op_store_n) { (void)vm; store(f, (op - 0x3b) % 4, (op - 0x3b) / 4); f->pc += 1; }

/* Soma uma constante a uma variável local int (iinc e wide iinc). */
static void add_to_local(Frame *f, u4 index, int32_t c)
{
    int32_t old = local(f, index, 1)->i;
    local(f, index, 1)->i = wrap32((uint32_t)old + (uint32_t)c);
}

HANDLER(op_iinc)
{
    (void)vm;
    (void)op;
    add_to_local(f, code_u1(f, 1), (code_u1(f, 2) ^ 0x80) - 0x80);
    f->pc += 3;
}

/* ---------------------------------------------------------------------- */
/* Pilha (operam em slots, então valem para as duas formas da JVMS)       */
/* ---------------------------------------------------------------------- */

HANDLER(op_pop)  { (void)vm; (void)op; pop(f); f->pc += 1; }
HANDLER(op_pop2) { (void)vm; (void)op; pop(f); pop(f); f->pc += 1; }

HANDLER(op_dup)
{
    (void)vm; (void)op;
    Slot a = pop(f);
    push(f, a); push(f, a);
    f->pc += 1;
}

HANDLER(op_dup_x1)          /* ..., b, a -> ..., a, b, a */
{
    (void)vm; (void)op;
    Slot a = pop(f), b = pop(f);
    push(f, a); push(f, b); push(f, a);
    f->pc += 1;
}

HANDLER(op_dup_x2)          /* ..., c, b, a -> ..., a, c, b, a */
{
    (void)vm; (void)op;
    Slot a = pop(f), b = pop(f), c = pop(f);
    push(f, a); push(f, c); push(f, b); push(f, a);
    f->pc += 1;
}

HANDLER(op_dup2)            /* ..., b, a -> ..., b, a, b, a */
{
    (void)vm; (void)op;
    Slot a = pop(f), b = pop(f);
    push(f, b); push(f, a); push(f, b); push(f, a);
    f->pc += 1;
}

HANDLER(op_dup2_x1)         /* ..., c, b, a -> ..., b, a, c, b, a */
{
    (void)vm; (void)op;
    Slot a = pop(f), b = pop(f), c = pop(f);
    push(f, b); push(f, a); push(f, c); push(f, b); push(f, a);
    f->pc += 1;
}

HANDLER(op_dup2_x2)         /* ..., d, c, b, a -> ..., b, a, d, c, b, a */
{
    (void)vm; (void)op;
    Slot a = pop(f), b = pop(f), c = pop(f), d = pop(f);
    push(f, b); push(f, a); push(f, d); push(f, c); push(f, b); push(f, a);
    f->pc += 1;
}

HANDLER(op_swap)            /* ..., b, a -> ..., a, b */
{
    (void)vm; (void)op;
    Slot a = pop(f), b = pop(f);
    push(f, a); push(f, b);
    f->pc += 1;
}

/* ---------------------------------------------------------------------- */
/* Aritmética e lógica (0x60 - 0x83)                                      */
/* ---------------------------------------------------------------------- */

static void int_op(VM *vm, Frame *f, u1 op)
{
    int32_t b = pop_int(f), a = pop_int(f), r;
    switch (op) {
    case 0x60: r = wrap32((uint32_t)a + (uint32_t)b); break;   /* iadd */
    case 0x64: r = wrap32((uint32_t)a - (uint32_t)b); break;   /* isub */
    case 0x68: r = wrap32((uint32_t)a * (uint32_t)b); break;   /* imul */
    case 0x6c:                                                  /* idiv */
        if (b == 0) { throw_div_zero(vm); return; }
        r = (a == INT32_MIN && b == -1) ? a : a / b;
        break;
    case 0x70:                                                  /* irem */
        if (b == 0) { throw_div_zero(vm); return; }
        r = (b == -1) ? 0 : a % b;
        break;
    case 0x78: r = wrap32((uint32_t)a << (b & 31)); break;     /* ishl */
    case 0x7a: r = sar32(a, b & 31); break;                     /* ishr */
    case 0x7c: r = wrap32((uint32_t)a >> (b & 31)); break;     /* iushr */
    case 0x7e: r = a & b; break;                                /* iand */
    case 0x80: r = a | b; break;                                /* ior */
    default:   r = a ^ b; break;                                /* ixor */
    }
    push_int(f, r);
    f->pc += 1;
}

static void long_op(VM *vm, Frame *f, u1 op)
{
    /* Nos deslocamentos o segundo operando é int; nos demais, long. */
    int shift = (op == 0x79 || op == 0x7b || op == 0x7d);
    int32_t s = shift ? pop_int(f) : 0;
    int64_t b = shift ? 0 : pop_long(f);
    int64_t a = pop_long(f), r;
    switch (op) {
    case 0x61: r = wrap64((uint64_t)a + (uint64_t)b); break;   /* ladd */
    case 0x65: r = wrap64((uint64_t)a - (uint64_t)b); break;   /* lsub */
    case 0x69: r = wrap64((uint64_t)a * (uint64_t)b); break;   /* lmul */
    case 0x6d:                                                  /* ldiv */
        if (b == 0) { throw_div_zero(vm); return; }
        r = (a == INT64_MIN && b == -1) ? a : a / b;
        break;
    case 0x71:                                                  /* lrem */
        if (b == 0) { throw_div_zero(vm); return; }
        r = (b == -1) ? 0 : a % b;
        break;
    case 0x79: r = wrap64((uint64_t)a << (s & 63)); break;     /* lshl */
    case 0x7b: r = sar64(a, s & 63); break;                     /* lshr */
    case 0x7d: r = wrap64((uint64_t)a >> (s & 63)); break;     /* lushr */
    case 0x7f: r = a & b; break;                                /* land */
    case 0x81: r = a | b; break;                                /* lor */
    default:   r = a ^ b; break;                                /* lxor */
    }
    push_long(f, r);
    f->pc += 1;
}

/* float e double seguem a IEEE 754: divisão por zero dá infinito ou NaN. */
HANDLER(op_math)
{
    switch (op) {
    case 0x62: { float b = pop_float(f), a = pop_float(f); push_float(f, a + b); break; }
    case 0x66: { float b = pop_float(f), a = pop_float(f); push_float(f, a - b); break; }
    case 0x6a: { float b = pop_float(f), a = pop_float(f); push_float(f, a * b); break; }
    case 0x6e: { float b = pop_float(f), a = pop_float(f); push_float(f, a / b); break; }
    case 0x72: { float b = pop_float(f), a = pop_float(f); push_float(f, fmodf(a, b)); break; }
    case 0x63: { double b = pop_double(f), a = pop_double(f); push_double(f, a + b); break; }
    case 0x67: { double b = pop_double(f), a = pop_double(f); push_double(f, a - b); break; }
    case 0x6b: { double b = pop_double(f), a = pop_double(f); push_double(f, a * b); break; }
    case 0x6f: { double b = pop_double(f), a = pop_double(f); push_double(f, a / b); break; }
    case 0x73: { double b = pop_double(f), a = pop_double(f); push_double(f, fmod(a, b)); break; }
    case 0x74: push_int(f, wrap32(0u - (uint32_t)pop_int(f))); break;     /* ineg */
    case 0x75: push_long(f, wrap64(0u - (uint64_t)pop_long(f))); break;   /* lneg */
    case 0x76: push_float(f, -pop_float(f)); break;                       /* fneg */
    case 0x77: push_double(f, -pop_double(f)); break;                     /* dneg */
    case 0x60: case 0x64: case 0x68: case 0x6c: case 0x70:
    case 0x78: case 0x7a: case 0x7c: case 0x7e: case 0x80: case 0x82:
        int_op(vm, f, op);
        return;
    default:
        long_op(vm, f, op);
        return;
    }
    f->pc += 1;
}

/* ---------------------------------------------------------------------- */
/* Conversões (0x85 - 0x93)                                               */
/* ---------------------------------------------------------------------- */

HANDLER(op_convert)
{
    (void)vm;
    switch (op) {
    case 0x85: push_long(f, pop_int(f)); break;                                   /* i2l */
    case 0x86: push_float(f, (float)pop_int(f)); break;                           /* i2f */
    case 0x87: push_double(f, pop_int(f)); break;                                 /* i2d */
    case 0x88: push_int(f, wrap32((uint32_t)(uint64_t)pop_long(f))); break;       /* l2i */
    case 0x89: push_float(f, (float)pop_long(f)); break;                          /* l2f */
    case 0x8a: push_double(f, (double)pop_long(f)); break;                        /* l2d */
    case 0x8b: push_int(f, to_int(pop_float(f))); break;                          /* f2i */
    case 0x8c: push_long(f, to_long(pop_float(f))); break;                        /* f2l */
    case 0x8d: push_double(f, pop_float(f)); break;                               /* f2d */
    case 0x8e: push_int(f, to_int(pop_double(f))); break;                         /* d2i */
    case 0x8f: push_long(f, to_long(pop_double(f))); break;                       /* d2l */
    case 0x90: push_float(f, (float)pop_double(f)); break;                        /* d2f */
    case 0x91: push_int(f, ((pop_int(f) & 0xFF) ^ 0x80) - 0x80); break;           /* i2b */
    case 0x92: push_int(f, pop_int(f) & 0xFFFF); break;                           /* i2c */
    default:   push_int(f, ((pop_int(f) & 0xFFFF) ^ 0x8000) - 0x8000); break;     /* i2s */
    }
    f->pc += 1;
}

/* ---------------------------------------------------------------------- */
/* Comparações                                                            */
/* ---------------------------------------------------------------------- */

HANDLER(op_lcmp)
{
    (void)vm; (void)op;
    int64_t b = pop_long(f), a = pop_long(f);
    push_int(f, (a > b) - (a < b));
    f->pc += 1;
}

/* fcmpl e dcmpl dão -1 com NaN; fcmpg e dcmpg dão 1. */
static int fp_compare(double a, double b, int nan_result)
{
    if (a != a || b != b) return nan_result;
    return (a > b) - (a < b);
}

HANDLER(op_fcmp)
{
    (void)vm;
    float b = pop_float(f), a = pop_float(f);
    push_int(f, fp_compare(a, b, op == 0x95 ? -1 : 1));
    f->pc += 1;
}

HANDLER(op_dcmp)
{
    (void)vm;
    double b = pop_double(f), a = pop_double(f);
    push_int(f, fp_compare(a, b, op == 0x97 ? -1 : 1));
    f->pc += 1;
}

/* ---------------------------------------------------------------------- */
/* Desvios                                                                */
/* ---------------------------------------------------------------------- */

/* Os offsets são relativos ao pc da instrução de desvio. */
static void branch(Frame *f, int64_t offset)
{
    int64_t target = (int64_t)f->pc + offset;
    if (target < 0 || target >= (int64_t)f->method->code_length)
        vm_fatal("VerifyError: desvio para fora do código em %s.%s, pc %u", f->method->owner->name,
                 f->method->name, (unsigned)f->pc);
    f->pc = (u4)target;
}

/* Desvio condicional com offset s2: pula se `cond`, senão segue (3 bytes). */
static void branch_if(Frame *f, int cond)
{
    int16_t off = (int16_t)((code_u2(f, 1) ^ 0x8000) - 0x8000);
    if (cond)
        branch(f, off);
    else
        f->pc += 3;
}

/* ifeq ifne iflt ifge ifgt ifle: compara com zero */
HANDLER(op_if)
{
    (void)vm;
    int32_t v = pop_int(f);
    static const int8_t LT = 1, EQ = 2, GT = 4;
    static const int8_t MASK[] = { 2, 1 | 4, 1, 2 | 4, 4, 1 | 2 };  /* eq ne lt ge gt le */
    int8_t rel = v < 0 ? LT : (v == 0 ? EQ : GT);
    branch_if(f, (MASK[op - 0x99] & rel) != 0);
}

/* if_icmpeq ... if_icmple: compara dois ints */
HANDLER(op_if_icmp)
{
    (void)vm;
    int32_t b = pop_int(f), a = pop_int(f);
    static const int8_t LT = 1, EQ = 2, GT = 4;
    static const int8_t MASK[] = { 2, 1 | 4, 1, 2 | 4, 4, 1 | 2 };
    int8_t rel = a < b ? LT : (a == b ? EQ : GT);
    branch_if(f, (MASK[op - 0x9f] & rel) != 0);
}

HANDLER(op_if_acmp)     /* if_acmpeq, if_acmpne */
{
    (void)vm;
    const void *b = pop_ref(f), *a = pop_ref(f);
    branch_if(f, (op == 0xa5) == (a == b));
}

HANDLER(op_ifnull)      /* ifnull, ifnonnull */
{
    (void)vm;
    const void *a = pop_ref(f);
    branch_if(f, (op == 0xc6) == (a == NULL));
}

HANDLER(op_goto)   { (void)vm; (void)op; branch_if(f, 1); }
HANDLER(op_goto_w) { (void)vm; (void)op; branch(f, code_s4(f, 1)); }

/* jsr/ret: sub-rotinas dos compiladores antigos (finally antes do Java 7). */
HANDLER(op_jsr)
{
    (void)vm; (void)op;
    push_int(f, (int32_t)(f->pc + 3));    /* returnAddress */
    branch_if(f, 1);
}

HANDLER(op_jsr_w)
{
    (void)vm; (void)op;
    push_int(f, (int32_t)(f->pc + 5));
    branch(f, code_s4(f, 1));
}

static void ret_to(Frame *f, u4 index)
{
    int32_t target = local(f, index, 1)->i;
    if (target < 0 || (u4)target >= f->method->code_length)
        vm_fatal("VerifyError: ret para fora do código em %s.%s", f->method->owner->name, f->method->name);
    f->pc = (u4)target;
}

HANDLER(op_ret) { (void)vm; (void)op; ret_to(f, code_u1(f, 1)); }

/* ---------------------------------------------------------------------- */
/* Switches                                                               */
/* ---------------------------------------------------------------------- */

/* Depois do opcode, 0-3 bytes de padding alinham os operandos em múltiplo de 4,
 * contado a partir do início do código do método. */
static u4 switch_base(const Frame *f)
{
    return 1 + (3 - f->pc % 4);
}

HANDLER(op_tableswitch)
{
    (void)vm; (void)op;
    u4 base = switch_base(f);
    int32_t def = code_s4(f, base), low = code_s4(f, base + 4), high = code_s4(f, base + 8);
    int32_t key = pop_int(f);
    if (high < low) vm_fatal("VerifyError: tableswitch com faixa %ld a %ld", (long)low, (long)high);
    if (key < low || key > high) {
        branch(f, def);
        return;
    }
    uint64_t pos = base + 12 + 4 * (uint64_t)((int64_t)key - low);
    if (pos > f->method->code_length) vm_fatal("VerifyError: tableswitch truncado");
    branch(f, code_s4(f, (u4)pos));
}

HANDLER(op_lookupswitch)
{
    (void)vm; (void)op;
    u4 base = switch_base(f);
    int32_t def = code_s4(f, base), npairs = code_s4(f, base + 4);
    int32_t key = pop_int(f);
    if (npairs < 0 || (u4)npairs > f->method->code_length / 8) vm_fatal("VerifyError: lookupswitch inválido");
    for (int32_t i = 0; i < npairs; i++) {
        u4 pair = base + 8 + 8 * (u4)i;
        if (code_s4(f, pair) == key) {
            branch(f, code_s4(f, pair + 4));
            return;
        }
    }
    branch(f, def);
}

/* ---------------------------------------------------------------------- */
/* wide, monitores e reservados                                           */
/* ---------------------------------------------------------------------- */

/* wide <load/store/ret> u2 índice (4 bytes) ou wide iinc u2 índice s2 constante (6 bytes) */
HANDLER(op_wide)
{
    (void)vm; (void)op;
    u1 inner = code_u1(f, 1);
    u2 index = code_u2(f, 2);
    if (inner == 0x84) {
        add_to_local(f, index, (code_u2(f, 4) ^ 0x8000) - 0x8000);
        f->pc += 6;
        return;
    }
    if (inner == 0xa9) {
        ret_to(f, index);
        return;
    }
    if (inner >= 0x15 && inner <= 0x19)
        load(f, index, inner - 0x15);
    else if (inner >= 0x36 && inner <= 0x3a)
        store(f, index, inner - 0x36);
    else
        vm_fatal("VerifyError: wide com o opcode 0x%02X", inner);
    f->pc += 4;
}

/* Sem threads: monitorenter/monitorexit só testam a referência. */
HANDLER(op_monitor)
{
    (void)op;
    if (!pop_ref(f)) {
        vm_throw_new(vm, "java/lang/NullPointerException", "synchronized em uma referência null");
        return;
    }
    f->pc += 1;
}

HANDLER(op_unsupported)
{
    (void)vm;
    vm_fatal("opcode reservado %s (0x%02X) em %s.%s", OPCODES[op].mnemonic, op, f->method->owner->name,
             f->method->name);
}
