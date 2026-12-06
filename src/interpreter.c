/**
 * @file interpreter.c
 * @brief Laço principal e instruções básicas: constantes, load/store, pilha,
 *        aritmética, conversões, comparações, desvios e switches.
 *
 * O byte do opcode é o índice da tabela OPCODES (opcodes.c), que guarda a
 * função que executa a instrução. Instruções da mesma família compartilham a
 * função e recebem o opcode para saber qual variante executar.
 *
 * A pilha de operandos e as variáveis locais guardam u4 (runtime.h): int,
 * float e referência ocupam um; long e double ocupam dois, a parte alta
 * embaixo e a baixa no topo.
 */
#include "handlers.h"
#include "constant_pool.h"
#include "opcodes.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

/* ---------------------------------------------------------------------- */
/* Laço principal                                                         */
/* ---------------------------------------------------------------------- */

void interp_run(VM *vm)
{
    while (vm->frame) {
        Frame *f = vm->frame;
        u1 op = f->method->code[f->pc];
        Handler h = OPCODES[op].handler;
        if (!h)
            vm_fatal("opcode 0x%02X inválido em %s.%s, pc %u", op, f->method->owner->name, f->method->name,
                     (unsigned)f->pc);
        h(vm, f, op);
    }
}

/* ---------------------------------------------------------------------- */
/* Conversões entre u4 e os tipos do Java                                 */
/* ---------------------------------------------------------------------- */

/* float e double: os bits são copiados como estão (IEEE 754), sem conversão de valor. */
float u4_to_float(u4 v)
{
    float x;
    memcpy(&x, &v, sizeof x);
    return x;
}

u4 float_to_u4(float v)
{
    u4 x;
    memcpy(&x, &v, sizeof x);
    return x;
}

int64_t u4_to_long(u4 high, u4 low)
{
    return (int64_t)(((uint64_t)high << 32) | low);
}

double u4_to_double(u4 high, u4 low)
{
    uint64_t bits = ((uint64_t)high << 32) | low;
    double x;
    memcpy(&x, &bits, sizeof x);
    return x;
}

void long_to_u4(int64_t v, u4 *high, u4 *low)
{
    *high = (u4)((uint64_t)v >> 32);
    *low = (u4)(uint64_t)v;
}

void double_to_u4(double v, u4 *high, u4 *low)
{
    uint64_t bits;
    memcpy(&bits, &v, sizeof bits);
    *high = (u4)(bits >> 32);
    *low = (u4)bits;
}

/* ---------------------------------------------------------------------- */
/* Pilha de operandos                                                     */
/* ---------------------------------------------------------------------- */

void push(Frame *f, u4 v) { *f->sp++ = v; }
u4   pop(Frame *f)        { return *--f->sp; }

void    push_int(Frame *f, int32_t v)  { push(f, (u4)v); }
int32_t pop_int(Frame *f)              { return (int32_t)pop(f); }
void    push_float(Frame *f, float v)  { push(f, float_to_u4(v)); }
float   pop_float(Frame *f)            { return u4_to_float(pop(f)); }

void push_long(Frame *f, int64_t v)
{
    u4 high, low;
    long_to_u4(v, &high, &low);
    push(f, high);
    push(f, low);
}

int64_t pop_long(Frame *f)
{
    u4 low = pop(f), high = pop(f);
    return u4_to_long(high, low);
}

void push_double(Frame *f, double v)
{
    u4 high, low;
    double_to_u4(v, &high, &low);
    push(f, high);
    push(f, low);
}

double pop_double(Frame *f)
{
    u4 low = pop(f), high = pop(f);
    return u4_to_double(high, low);
}

/* ---------------------------------------------------------------------- */
/* Operandos da instrução                                                 */
/* ---------------------------------------------------------------------- */

u1 code_u1(const Frame *f, u4 off)
{
    return f->method->code[f->pc + off];
}

u2 code_u2(const Frame *f, u4 off)
{
    return (u2)((code_u1(f, off) << 8) | code_u1(f, off + 1));
}

int32_t code_s4(const Frame *f, u4 off)
{
    return (int32_t)(((u4)code_u1(f, off) << 24) | ((u4)code_u1(f, off + 1) << 16) |
                     ((u4)code_u1(f, off + 2) << 8) | code_u1(f, off + 3));
}

/* ---------------------------------------------------------------------- */
/* Inteiros com a semântica da JVM                                        */
/* ---------------------------------------------------------------------- */

/*
 * Soma, subtração e multiplicação são feitas sem sinal, para "dar a volta"
 * como no Java (em C o overflow de signed é indefinido).
 */
static int32_t wrap32(uint32_t u) { return (int32_t)u; }
static int64_t wrap64(uint64_t u) { return (int64_t)u; }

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

/* ---------------------------------------------------------------------- */
/* Constantes                                                             */
/* ---------------------------------------------------------------------- */

HANDLER(op_nop)        { (void)vm; (void)op; f->pc += 1; }
HANDLER(op_aconst_null){ (void)vm; (void)op; push(f, 0); f->pc += 1; }
HANDLER(op_iconst)     { (void)vm; push_int(f, op - 0x03); f->pc += 1; }          /* iconst_m1 = 0x02 */
HANDLER(op_lconst)     { (void)vm; push_long(f, op - 0x09); f->pc += 1; }
HANDLER(op_fconst)     { (void)vm; push_float(f, (float)(op - 0x0b)); f->pc += 1; }
HANDLER(op_dconst)     { (void)vm; push_double(f, op - 0x0e); f->pc += 1; }

HANDLER(op_bipush)
{
    (void)vm;
    (void)op;
    push_int(f, (int8_t)code_u1(f, 1));      /* byte com sinal */
    f->pc += 2;
}

HANDLER(op_sipush)
{
    (void)vm;
    (void)op;
    push_int(f, (int16_t)code_u2(f, 1));     /* short com sinal */
    f->pc += 3;
}

/* String do pool: criada uma vez por classe e guardada no cache de resolução. */
static Object *constant_string(VM *vm, Class *cls, u2 idx)
{
    if (cls->resolved[idx]) return cls->resolved[idx];
    const cp_info *u = cp_get(cls->cf, cls->cf->constant_pool[idx].info.String.string_index, CONSTANT_Utf8);
    Object *s = string_new_mutf8(vm, u->info.Utf8.bytes, u->info.Utf8.length);
    cls->resolved[idx] = s;
    return s;
}

/* ldc (índice u1) e ldc_w (índice u2): int, float ou String */
HANDLER(op_ldc)
{
    Class *cls = f->method->owner;
    u2 idx = (op == 0x12) ? code_u1(f, 1) : code_u2(f, 1);
    const cp_info *e = &cls->cf->constant_pool[idx];
    switch (e->tag) {
    case CONSTANT_Integer: push_int(f, cp_int_value(e)); break;
    case CONSTANT_Float:   push_float(f, cp_float_value(e)); break;
    case CONSTANT_String:  push_ref(f, constant_string(vm, cls, idx)); break;
    default:
        vm_fatal("ldc com constante %s não é suportado", cp_tag_name(e->tag));
    }
    f->pc += (op == 0x12) ? 2 : 3;
}

/* ldc2_w: long ou double */
HANDLER(op_ldc2_w)
{
    (void)vm;
    (void)op;
    const cp_info *e = &f->method->owner->cf->constant_pool[code_u2(f, 1)];
    if (e->tag == CONSTANT_Long)
        push_long(f, cp_long_value(e));
    else
        push_double(f, cp_double_value(e));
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

/* Copia a variável (1 ou 2 slots) para a pilha, na mesma ordem. */
static void load(Frame *f, u4 index, int type)
{
    for (u4 i = 0; i < type_slots(type); i++) push(f, f->locals[index + i]);
}

static void store(Frame *f, u4 index, int type)
{
    if (type_slots(type) == 2) f->locals[index + 1] = pop(f);
    f->locals[index] = pop(f);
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
    f->locals[index] += (u4)c;
}

HANDLER(op_iinc)
{
    (void)vm;
    (void)op;
    add_to_local(f, code_u1(f, 1), (int8_t)code_u1(f, 2));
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
    u4 a = pop(f);
    push(f, a); push(f, a);
    f->pc += 1;
}

HANDLER(op_dup_x1)          /* ..., b, a -> ..., a, b, a */
{
    (void)vm; (void)op;
    u4 a = pop(f), b = pop(f);
    push(f, a); push(f, b); push(f, a);
    f->pc += 1;
}

HANDLER(op_dup_x2)          /* ..., c, b, a -> ..., a, c, b, a */
{
    (void)vm; (void)op;
    u4 a = pop(f), b = pop(f), c = pop(f);
    push(f, a); push(f, c); push(f, b); push(f, a);
    f->pc += 1;
}

HANDLER(op_dup2)            /* ..., b, a -> ..., b, a, b, a */
{
    (void)vm; (void)op;
    u4 a = pop(f), b = pop(f);
    push(f, b); push(f, a); push(f, b); push(f, a);
    f->pc += 1;
}

HANDLER(op_dup2_x1)         /* ..., c, b, a -> ..., b, a, c, b, a */
{
    (void)vm; (void)op;
    u4 a = pop(f), b = pop(f), c = pop(f);
    push(f, b); push(f, a); push(f, c); push(f, b); push(f, a);
    f->pc += 1;
}

HANDLER(op_dup2_x2)         /* ..., d, c, b, a -> ..., b, a, d, c, b, a */
{
    (void)vm; (void)op;
    u4 a = pop(f), b = pop(f), c = pop(f), d = pop(f);
    push(f, b); push(f, a); push(f, d); push(f, c); push(f, b); push(f, a);
    f->pc += 1;
}

HANDLER(op_swap)            /* ..., b, a -> ..., a, b */
{
    (void)vm; (void)op;
    u4 a = pop(f), b = pop(f);
    push(f, a); push(f, b);
    f->pc += 1;
}

/* ---------------------------------------------------------------------- */
/* Aritmética e lógica (0x60 - 0x83)                                      */
/* ---------------------------------------------------------------------- */

static void int_op(Frame *f, u1 op)
{
    int32_t b = pop_int(f), a = pop_int(f), r;
    switch (op) {
    case 0x60: r = wrap32((uint32_t)a + (uint32_t)b); break;   /* iadd */
    case 0x64: r = wrap32((uint32_t)a - (uint32_t)b); break;   /* isub */
    case 0x68: r = wrap32((uint32_t)a * (uint32_t)b); break;   /* imul */
    case 0x6c:                                                  /* idiv */
        if (b == 0) vm_exception("java/lang/ArithmeticException", "/ by zero");
        r = (a == INT32_MIN && b == -1) ? a : a / b;
        break;
    case 0x70:                                                  /* irem */
        if (b == 0) vm_exception("java/lang/ArithmeticException", "/ by zero");
        r = (b == -1) ? 0 : a % b;
        break;
    case 0x78: r = wrap32((uint32_t)a << (b & 31)); break;     /* ishl */
    case 0x7a: r = a >> (b & 31); break;                        /* ishr */
    case 0x7c: r = wrap32((uint32_t)a >> (b & 31)); break;     /* iushr */
    case 0x7e: r = a & b; break;                                /* iand */
    case 0x80: r = a | b; break;                                /* ior */
    default:   r = a ^ b; break;                                /* ixor */
    }
    push_int(f, r);
    f->pc += 1;
}

static void long_op(Frame *f, u1 op)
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
        if (b == 0) vm_exception("java/lang/ArithmeticException", "/ by zero");
        r = (a == INT64_MIN && b == -1) ? a : a / b;
        break;
    case 0x71:                                                  /* lrem */
        if (b == 0) vm_exception("java/lang/ArithmeticException", "/ by zero");
        r = (b == -1) ? 0 : a % b;
        break;
    case 0x79: r = wrap64((uint64_t)a << (s & 63)); break;     /* lshl */
    case 0x7b: r = a >> (s & 63); break;                        /* lshr */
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
    (void)vm;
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
        int_op(f, op);
        return;
    default:
        long_op(f, op);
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
    case 0x85: push_long(f, pop_int(f)); break;                     /* i2l */
    case 0x86: push_float(f, (float)pop_int(f)); break;             /* i2f */
    case 0x87: push_double(f, pop_int(f)); break;                   /* i2d */
    case 0x88: push_int(f, (int32_t)pop_long(f)); break;            /* l2i */
    case 0x89: push_float(f, (float)pop_long(f)); break;            /* l2f */
    case 0x8a: push_double(f, (double)pop_long(f)); break;          /* l2d */
    case 0x8b: push_int(f, to_int(pop_float(f))); break;            /* f2i */
    case 0x8c: push_long(f, to_long(pop_float(f))); break;          /* f2l */
    case 0x8d: push_double(f, pop_float(f)); break;                 /* f2d */
    case 0x8e: push_int(f, to_int(pop_double(f))); break;           /* d2i */
    case 0x8f: push_long(f, to_long(pop_double(f))); break;         /* d2l */
    case 0x90: push_float(f, (float)pop_double(f)); break;          /* d2f */
    case 0x91: push_int(f, (int8_t)pop_int(f)); break;              /* i2b */
    case 0x92: push_int(f, (uint16_t)pop_int(f)); break;            /* i2c */
    default:   push_int(f, (int16_t)pop_int(f)); break;             /* i2s */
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

/* Desvio condicional com offset s2 (relativo ao pc): pula se `cond`, senão segue. */
static void branch_if(Frame *f, int cond)
{
    if (cond)
        f->pc += (u4)(int16_t)code_u2(f, 1);
    else
        f->pc += 3;
}

/* Resultado da comparação de a com b: bit 1 menor, bit 2 igual, bit 4 maior. */
static int relation(int32_t a, int32_t b)
{
    return a < b ? 1 : (a == b ? 2 : 4);
}

/* Bits de relation() aceitos por eq ne lt ge gt le, nessa ordem de opcode. */
static const int ACCEPT[] = { 2, 1 | 4, 1, 2 | 4, 4, 1 | 2 };

/* ifeq ifne iflt ifge ifgt ifle: compara com zero */
HANDLER(op_if)
{
    (void)vm;
    branch_if(f, ACCEPT[op - 0x99] & relation(pop_int(f), 0));
}

/* if_icmpeq ... if_icmple: compara dois ints */
HANDLER(op_if_icmp)
{
    (void)vm;
    int32_t b = pop_int(f), a = pop_int(f);
    branch_if(f, ACCEPT[op - 0x9f] & relation(a, b));
}

HANDLER(op_if_acmp)     /* if_acmpeq, if_acmpne */
{
    (void)vm;
    u4 b = pop(f), a = pop(f);
    branch_if(f, (op == 0xa5) == (a == b));
}

HANDLER(op_ifnull)      /* ifnull, ifnonnull */
{
    (void)vm;
    branch_if(f, (op == 0xc6) == (pop(f) == 0));
}

HANDLER(op_goto)   { (void)vm; (void)op; branch_if(f, 1); }
HANDLER(op_goto_w) { (void)vm; (void)op; f->pc += (u4)code_s4(f, 1); }

/* jsr/ret: sub-rotinas dos compiladores antigos (finally antes do Java 7). */
HANDLER(op_jsr)
{
    (void)vm; (void)op;
    push(f, f->pc + 3);    /* returnAddress */
    branch_if(f, 1);
}

HANDLER(op_jsr_w)
{
    (void)vm; (void)op;
    push(f, f->pc + 5);
    f->pc += (u4)code_s4(f, 1);
}

HANDLER(op_ret) { (void)vm; (void)op; f->pc = f->locals[code_u1(f, 1)]; }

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
    if (key < low || key > high)
        f->pc += (u4)def;
    else
        f->pc += (u4)code_s4(f, base + 12 + 4 * (u4)(key - low));
}

HANDLER(op_lookupswitch)
{
    (void)vm; (void)op;
    u4 base = switch_base(f);
    int32_t def = code_s4(f, base), npairs = code_s4(f, base + 4);
    int32_t key = pop_int(f);
    for (int32_t i = 0; i < npairs; i++) {
        u4 pair = base + 8 + 8 * (u4)i;
        if (code_s4(f, pair) == key) {
            f->pc += (u4)code_s4(f, pair + 4);
            return;
        }
    }
    f->pc += (u4)def;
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
    if (inner == 0x84) {                         /* iinc */
        add_to_local(f, index, (int16_t)code_u2(f, 4));
        f->pc += 6;
    } else if (inner == 0xa9) {                  /* ret */
        f->pc = f->locals[index];
    } else if (inner >= 0x15 && inner <= 0x19) { /* xload */
        load(f, index, inner - 0x15);
        f->pc += 4;
    } else if (inner >= 0x36 && inner <= 0x3a) { /* xstore */
        store(f, index, inner - 0x36);
        f->pc += 4;
    } else {
        vm_fatal("VerifyError: o opcode 0x%02X não pode ser usado com wide", inner);
    }
}

/* Sem threads: monitorenter/monitorexit só tiram a referência da pilha. */
HANDLER(op_monitor)
{
    (void)vm; (void)op;
    pop(f);
    f->pc += 1;
}

HANDLER(op_unsupported)
{
    (void)vm;
    vm_fatal("opcode reservado %s (0x%02X) em %s.%s", OPCODES[op].mnemonic, op, f->method->owner->name,
             f->method->name);
}
