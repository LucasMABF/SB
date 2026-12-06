/**
 * @file native.c
 * @brief Biblioteca Java simulada em C e as instruções instanceof/checkcast.
 *
 * As classes java/... não são lidas de arquivos .class: cada uma é criada aqui
 * (native_define_class) com os métodos da tabela NATIVES, uma lista
 * {classe, método, descritor, função}. Para o resto da VM elas são classes
 * comuns: a resolução e o invokevirtual funcionam igual.
 *
 * O que é simulado (o que os programas de teste usam):
 *   java/lang/Object           construtor
 *   java/lang/String           construtor vazio e as strings do pool (ldc)
 *   java/lang/StringBuffer     construtor, append e toString
 *   java/lang/StringBuilder    o mesmo (o javac 8 o usa em "texto" + valor)
 *   java/lang/System           o campo out
 *   java/io/PrintStream        print e println de int, long, float, double,
 *                              char e String
 *   java/lang/Throwable,       construtores e getMessage, para as exceções
 *   Exception, RuntimeException   criadas pelo programa (throw)
 *
 * Representação: o texto de String e StringBuffer/StringBuilder fica num
 * byte[] em UTF-8 (fields[0]); o StringBuffer guarda também o nº de bytes
 * usados (fields[1]). Throwable guarda a mensagem em fields[0].
 */
#include "handlers.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define TEXT  0     /* fields[0] de String e StringBuffer: o byte[] com o texto */
#define COUNT 1     /* fields[1] de StringBuffer: bytes usados do byte[] */

/* ---------------------------------------------------------------------- */
/* Strings                                                                */
/* ---------------------------------------------------------------------- */

static Object *string_from_bytes(VM *vm, const char *s, size_t n)
{
    Object *str = heap_new_object(vm, class_load(vm, "java/lang/String"));
    Array *bytes = heap_new_array(vm, "[B", (int32_t)n);
    if (n > 0) memcpy(bytes->data, s, n);
    str->fields[TEXT] = ref_of(bytes);
    return str;
}

Object *string_new(VM *vm, const char *utf8)
{
    return string_from_bytes(vm, utf8, strlen(utf8));
}

/* Para os caracteres comuns (inclusive acentos), Modified UTF-8 é igual a UTF-8. */
Object *string_new_mutf8(VM *vm, const u1 *bytes, u2 length)
{
    return string_from_bytes(vm, (const char *)bytes, length);
}

/* byte[] com o texto de um String. */
static const Array *string_bytes(const VM *vm, const Object *s)
{
    return deref(vm, s->fields[TEXT]);
}

void string_to_utf8(const VM *vm, const Object *s, char *buf, size_t n)
{
    const Array *a = string_bytes(vm, s);
    size_t len = (size_t)a->length < n - 1 ? (size_t)a->length : n - 1;
    memcpy(buf, a->data, len);
    buf[len] = '\0';
}

/* ---------------------------------------------------------------------- */
/* Valores no formato do Java                                             */
/* ---------------------------------------------------------------------- */

/*
 * Float.toString / Double.toString: o menor número de dígitos (no mínimo 2)
 * que, lido de volta, dá exatamente o mesmo valor; notação decimal para
 * 1e-3 <= |v| < 1e7 e científica ("1.0E10") fora dessa faixa; sempre um
 * dígito depois do ponto.
 */
static void format_fp(double v, int is_float, char *buf)
{
    if (v != v) { strcpy(buf, "NaN"); return; }
    if (v == INFINITY) { strcpy(buf, "Infinity"); return; }
    if (v == -INFINITY) { strcpy(buf, "-Infinity"); return; }
    if (v == 0) { strcpy(buf, signbit(v) ? "-0.0" : "0.0"); return; }

    char sci[48] = "";
    for (int p = 2; p <= (is_float ? 9 : 17); p++) {
        snprintf(sci, sizeof sci, "%.*e", p - 1, v);
        if (is_float ? strtof(sci, NULL) == (float)v : strtod(sci, NULL) == v) break;
    }
    /* sci = "[-]d.ddde[+-]XX": separa os dígitos e o expoente */
    const char *p = sci;
    int neg = (*p == '-');
    if (neg) p++;
    char digits[24];
    int nd = 0;
    for (; *p && *p != 'e'; p++)
        if (*p >= '0' && *p <= '9' && nd < 23) digits[nd++] = *p;
    int exp = atoi(p + 1);
    while (nd > 1 && digits[nd - 1] == '0') nd--;

    char *o = buf;
    if (neg) *o++ = '-';
    double a = fabs(v);
    if (a >= 1e-3 && a < 1e7) {
        if (exp >= 0) {
            for (int i = 0; i <= exp; i++) *o++ = i < nd ? digits[i] : '0';
            *o++ = '.';
            for (int i = exp + 1; i < nd; i++) *o++ = digits[i];
            if (exp + 1 >= nd) *o++ = '0';
        } else {
            *o++ = '0';
            *o++ = '.';
            for (int i = 0; i < -exp - 1; i++) *o++ = '0';
            for (int i = 0; i < nd; i++) *o++ = digits[i];
        }
        *o = '\0';
    } else {
        *o++ = digits[0];
        *o++ = '.';
        for (int i = 1; i < nd; i++) *o++ = digits[i];
        if (nd == 1) *o++ = '0';
        sprintf(o, "E%d", exp);
    }
}

/* char do Java (UTF-16) em UTF-8. */
static int format_char(u4 c, char *buf)
{
    if (c < 0x80) {
        buf[0] = (char)c;
        return 1;
    }
    if (c < 0x800) {
        buf[0] = (char)(0xC0 | (c >> 6));
        buf[1] = (char)(0x80 | (c & 0x3F));
        return 2;
    }
    buf[0] = (char)(0xE0 | (c >> 12));
    buf[1] = (char)(0x80 | ((c >> 6) & 0x3F));
    buf[2] = (char)(0x80 | (c & 0x3F));
    return 3;
}

/*
 * Texto do valor de tipo `type` (letra do descritor) que começa em `v`. Em
 * `buf` cabem os números; o texto de um String é devolvido em *text sem cópia.
 * Devolve o tamanho do texto.
 */
static size_t value_text(const VM *vm, char type, const u4 *v, char *buf, const char **text)
{
    *text = buf;
    switch (type) {
    case 'C': return (size_t)format_char(v[0], buf);
    case 'J': sprintf(buf, "%lld", (long long)u4_to_long(v[0], v[1])); break;
    case 'F': format_fp(u4_to_float(v[0]), 1, buf); break;
    case 'D': format_fp(u4_to_double(v[0], v[1]), 0, buf); break;
    case 'L': {
        const Object *s = deref(vm, v[0]);
        if (!s) {
            *text = "null";
            return 4;
        }
        const Array *a = string_bytes(vm, s);
        *text = (const char *)a->data;
        return (size_t)a->length;
    }
    default: sprintf(buf, "%ld", (long)(int32_t)v[0]); break;   /* I */
    }
    return strlen(buf);
}

/* ---------------------------------------------------------------------- */
/* Métodos simulados                                                      */
/* ---------------------------------------------------------------------- */

static void n_nop(VM *vm, const u4 *a, u4 *r) { (void)vm; (void)a; (void)r; }

/* new String(): texto vazio */
static void n_string_init(VM *vm, const u4 *a, u4 *r)
{
    (void)r;
    ((Object *)deref(vm, a[0]))->fields[TEXT] = ref_of(heap_new_array(vm, "[B", 0));
}

/* --- StringBuffer e StringBuilder (mesma implementação) --- */

static void n_sb_init(VM *vm, const u4 *a, u4 *r)
{
    (void)r;
    Object *sb = deref(vm, a[0]);
    sb->fields[TEXT] = ref_of(heap_new_array(vm, "[B", 16));
    sb->fields[COUNT] = 0;
}

/* append(x): acrescenta o texto do valor, dobrando o byte[] quando ele enche,
 * e devolve o próprio objeto (para encadear: sb.append(a).append(b)). */
static void sb_append(VM *vm, const u4 *a, u4 *r, char type)
{
    char buf[64];
    const char *text;
    size_t n = value_text(vm, type, &a[1], buf, &text);
    Object *sb = deref(vm, a[0]);
    const Array *bytes = deref(vm, sb->fields[TEXT]);
    u4 count = sb->fields[COUNT];
    if (count + n > (size_t)bytes->length) {
        Array *bigger = heap_new_array(vm, "[B", (int32_t)((count + n) * 2));
        memcpy(bigger->data, bytes->data, count);
        sb->fields[TEXT] = ref_of(bigger);
        bytes = bigger;
    }
    memcpy((char *)bytes->data + count, text, n);
    sb->fields[COUNT] = count + (u4)n;
    r[0] = a[0];
}

static void n_sb_append_s(VM *vm, const u4 *a, u4 *r) { sb_append(vm, a, r, 'L'); }
static void n_sb_append_i(VM *vm, const u4 *a, u4 *r) { sb_append(vm, a, r, 'I'); }
static void n_sb_append_j(VM *vm, const u4 *a, u4 *r) { sb_append(vm, a, r, 'J'); }
static void n_sb_append_f(VM *vm, const u4 *a, u4 *r) { sb_append(vm, a, r, 'F'); }
static void n_sb_append_d(VM *vm, const u4 *a, u4 *r) { sb_append(vm, a, r, 'D'); }
static void n_sb_append_c(VM *vm, const u4 *a, u4 *r) { sb_append(vm, a, r, 'C'); }

static void n_sb_to_string(VM *vm, const u4 *a, u4 *r)
{
    const Object *sb = deref(vm, a[0]);
    const Array *bytes = deref(vm, sb->fields[TEXT]);
    r[0] = ref_of(string_from_bytes(vm, (const char *)bytes->data, sb->fields[COUNT]));
}

/* --- PrintStream (System.out) --- */

static void print_value(const VM *vm, const u4 *a, char type, int newline)
{
    if (type != 'V') {
        char buf[64];
        const char *text;
        size_t n = value_text(vm, type, &a[1], buf, &text);
        fwrite(text, 1, n, stdout);
    }
    if (newline) fputc('\n', stdout);
}

#define PRINT_FN(fn, type, newline) \
    static void fn(VM *vm, const u4 *a, u4 *r) { (void)r; print_value(vm, a, type, newline); }

PRINT_FN(n_print_i, 'I', 0)
PRINT_FN(n_print_j, 'J', 0)
PRINT_FN(n_print_f, 'F', 0)
PRINT_FN(n_print_d, 'D', 0)
PRINT_FN(n_print_c, 'C', 0)
PRINT_FN(n_print_s, 'L', 0)
PRINT_FN(n_println, 'V', 1)
PRINT_FN(n_println_i, 'I', 1)
PRINT_FN(n_println_j, 'J', 1)
PRINT_FN(n_println_f, 'F', 1)
PRINT_FN(n_println_d, 'D', 1)
PRINT_FN(n_println_c, 'C', 1)
PRINT_FN(n_println_s, 'L', 1)

/* --- Throwable --- */

static void n_throwable_init_msg(VM *vm, const u4 *a, u4 *r)
{
    (void)r;
    ((Object *)deref(vm, a[0]))->fields[THROWABLE_MESSAGE] = a[1];
}

static void n_throwable_message(VM *vm, const u4 *a, u4 *r)
{
    r[0] = ((const Object *)deref(vm, a[0]))->fields[THROWABLE_MESSAGE];
}

/* ---------------------------------------------------------------------- */
/* Tabelas: classes e métodos simulados                                   */
/* ---------------------------------------------------------------------- */

typedef struct {
    const char *cls;
    const char *name;
    const char *descriptor;
    NativeFn    fn;
} NativeMethod;

#define SB_METHODS(C) \
    {C, "<init>", "()V", n_sb_init}, \
    {C, "append", "(Ljava/lang/String;)L" C ";", n_sb_append_s}, \
    {C, "append", "(I)L" C ";", n_sb_append_i}, \
    {C, "append", "(J)L" C ";", n_sb_append_j}, \
    {C, "append", "(F)L" C ";", n_sb_append_f}, \
    {C, "append", "(D)L" C ";", n_sb_append_d}, \
    {C, "append", "(C)L" C ";", n_sb_append_c}, \
    {C, "toString", "()Ljava/lang/String;", n_sb_to_string}

#define PRINT_METHODS(name, I, J, F, D, C, S) \
    {"java/io/PrintStream", name, "(I)V", I}, \
    {"java/io/PrintStream", name, "(J)V", J}, \
    {"java/io/PrintStream", name, "(F)V", F}, \
    {"java/io/PrintStream", name, "(D)V", D}, \
    {"java/io/PrintStream", name, "(C)V", C}, \
    {"java/io/PrintStream", name, "(Ljava/lang/String;)V", S}

static const NativeMethod NATIVES[] = {
    {"java/lang/Object", "<init>", "()V", n_nop},
    {"java/lang/String", "<init>", "()V", n_string_init},
    SB_METHODS("java/lang/StringBuffer"),
    SB_METHODS("java/lang/StringBuilder"),
    PRINT_METHODS("print", n_print_i, n_print_j, n_print_f, n_print_d, n_print_c, n_print_s),
    PRINT_METHODS("println", n_println_i, n_println_j, n_println_f, n_println_d, n_println_c, n_println_s),
    {"java/io/PrintStream", "println", "()V", n_println},
    {"java/lang/Throwable", "<init>", "()V", n_nop},
    {"java/lang/Throwable", "<init>", "(Ljava/lang/String;)V", n_throwable_init_msg},
    {"java/lang/Throwable", "getMessage", "()Ljava/lang/String;", n_throwable_message},
};

typedef struct {
    const char *name;
    const char *super;
    u2          own_slots;      /* campos de instância além dos da superclasse */
} SimClass;

static const SimClass CLASSES[] = {
    {"java/lang/Object",           NULL,                  0},
    {"java/lang/String",           "java/lang/Object",    1},   /* byte[] */
    {"java/lang/StringBuffer",     "java/lang/Object",    2},   /* byte[], nº de bytes */
    {"java/lang/StringBuilder",    "java/lang/Object",    2},
    {"java/lang/System",           "java/lang/Object",    0},
    {"java/io/PrintStream",        "java/lang/Object",    0},
    {"java/lang/Throwable",        "java/lang/Object",    1},   /* mensagem */
    {"java/lang/Exception",        "java/lang/Throwable", 0},
    {"java/lang/RuntimeException", "java/lang/Exception", 0},
};

Class *native_define_class(VM *vm, const char *name)
{
    const SimClass *sc = NULL;
    for (size_t i = 0; i < sizeof CLASSES / sizeof CLASSES[0]; i++)
        if (strcmp(CLASSES[i].name, name) == 0) sc = &CLASSES[i];
    if (!sc) return NULL;

    Class *super = sc->super ? class_load(vm, sc->super) : NULL;
    Class *cls = calloc(1, sizeof *cls);
    if (!cls) vm_fatal("OutOfMemoryError");
    cls->name = sc->name;
    cls->access = ACC_PUBLIC;
    cls->super = super;
    cls->instance_slots = (u2)((super ? super->instance_slots : 0) + sc->own_slots);
    cls->state = CLASS_INITIALIZED;      /* não há <clinit> */
    class_register(vm, cls);             /* antes de criar objetos (System.out) */

    u2 count = 0;
    for (size_t i = 0; i < sizeof NATIVES / sizeof NATIVES[0]; i++)
        if (strcmp(NATIVES[i].cls, name) == 0) count++;
    cls->methods = calloc(count + 1u, sizeof *cls->methods);
    cls->static_fields = calloc(1, sizeof(u4));
    if (!cls->methods || !cls->static_fields) vm_fatal("OutOfMemoryError");
    for (size_t i = 0; i < sizeof NATIVES / sizeof NATIVES[0]; i++) {
        const NativeMethod *nm = &NATIVES[i];
        if (strcmp(nm->cls, name) != 0) continue;
        Method *m = &cls->methods[cls->methods_count++];
        m->name = nm->name;
        m->descriptor = nm->descriptor;
        m->owner = cls;
        m->native = nm->fn;
        m->access = ACC_PUBLIC | ACC_NATIVE;
        method_parse_descriptor(m);
    }

    /* System.out: o único campo estático simulado. */
    if (strcmp(name, "java/lang/System") == 0) {
        cls->fields = calloc(1, sizeof *cls->fields);
        if (!cls->fields) vm_fatal("OutOfMemoryError");
        cls->fields_count = 1;
        cls->fields[0].name = "out";
        cls->fields[0].descriptor = "Ljava/io/PrintStream;";
        cls->fields[0].access = ACC_PUBLIC | ACC_STATIC | ACC_FINAL;
        cls->fields[0].owner = cls;
        cls->static_fields[0] = ref_of(heap_new_object(vm, class_load(vm, "java/io/PrintStream")));
    }
    return cls;
}

/* ---------------------------------------------------------------------- */
/* instanceof e checkcast                                                 */
/* ---------------------------------------------------------------------- */

/*
 * O objeto pode ser atribuído ao tipo `name`? Um objeto, se a classe dele é
 * `name` ou uma subclasse; um array, se `name` é o mesmo tipo de array ou
 * java/lang/Object.
 */
static int instance_of(VM *vm, const ObjectHeader *obj, const char *name)
{
    if (obj->kind == KIND_ARRAY)
        return strcmp(((const Array *)obj)->type, name) == 0 || strcmp(name, "java/lang/Object") == 0;
    if (name[0] == '[') return 0;
    return class_is_subclass(obj->class, class_load(vm, name));
}

HANDLER(op_instanceof)
{
    (void)op;
    const char *name = resolve_class_name(f->method->owner, code_u2(f, 1));
    const ObjectHeader *obj = pop_ref(vm, f);
    push_int(f, obj ? instance_of(vm, obj, name) : 0);   /* null nunca é instância */
    f->pc += 3;
}

HANDLER(op_checkcast)
{
    (void)op;
    const char *name = resolve_class_name(f->method->owner, code_u2(f, 1));
    const ObjectHeader *obj = deref(vm, f->sp[-1]);       /* checkcast não tira o objeto da pilha */
    if (obj && !instance_of(vm, obj, name)) {
        char msg[600];
        snprintf(msg, sizeof msg, "%s cannot be cast to %s",
                 obj->kind == KIND_ARRAY ? ((const Array *)obj)->type : obj->class->name, name);
        for (char *c = msg; *c; c++)
            if (*c == '/') *c = '.';
        vm_exception("java/lang/ClassCastException", msg);
    }
    f->pc += 3;
}
