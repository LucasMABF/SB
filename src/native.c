/**
 * @file native.c
 * @brief Biblioteca Java simulada em C e as instruções instanceof/checkcast.
 *
 * As classes java/... não são lidas de arquivos .class: cada uma é criada aqui
 * (native_define_class) com os métodos da tabela NATIVES, uma lista
 * {classe, método, descritor, função}. Para o resto da VM elas são classes
 * comuns: a resolução, o invokevirtual e o instanceof funcionam igual.
 *
 * Representação dos objetos da biblioteca:
 *   String                    fields[0] = char[] com o texto em UTF-16
 *   StringBuilder/Buffer      fields[0] = char[] (capacidade), fields[1] = nº de chars
 *   PrintStream               fields[0] = 1 (System.out) ou 2 (System.err)
 *   Throwable e subclasses    fields[0] = mensagem, fields[1] = stack trace
 */
#include "handlers.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define STRING_VALUE 0
#define SB_VALUE     0
#define SB_COUNT     1
#define STREAM_FD    0

/* ---------------------------------------------------------------------- */
/* Texto em UTF-16 (o formato dos char do Java)                           */
/* ---------------------------------------------------------------------- */

typedef struct {
    u2     *data;
    int32_t len;
    int32_t cap;
} Text;

static void text_push(Text *t, u2 c)
{
    if (t->len == t->cap) {
        int32_t cap = t->cap ? t->cap * 2 : 32;
        u2 *p = realloc(t->data, (size_t)cap * sizeof *p);
        if (!p) vm_fatal("OutOfMemoryError");
        t->data = p;
        t->cap = cap;
    }
    t->data[t->len++] = c;
}

static void text_ascii(Text *t, const char *s)
{
    while (*s) text_push(t, (u1)*s++);
}

static void text_units(Text *t, const u2 *s, int32_t n)
{
    for (int32_t i = 0; i < n; i++) text_push(t, s[i]);
}

/* UTF-8 (strings do C) -> UTF-16. Bytes inválidos viram U+FFFD. */
static void text_utf8(Text *t, const char *s)
{
    const u1 *p = (const u1 *)s;
    while (*p) {
        uint32_t cp;
        int extra;
        if (p[0] < 0x80)              { cp = p[0]; extra = 0; }
        else if ((p[0] & 0xE0) == 0xC0) { cp = p[0] & 0x1F; extra = 1; }
        else if ((p[0] & 0xF0) == 0xE0) { cp = p[0] & 0x0F; extra = 2; }
        else if ((p[0] & 0xF8) == 0xF0) { cp = p[0] & 0x07; extra = 3; }
        else                          { cp = 0xFFFD; extra = 0; }
        p++;
        for (int i = 0; i < extra; i++, p++) {
            if ((*p & 0xC0) != 0x80) { cp = 0xFFFD; break; }
            cp = (cp << 6) | (*p & 0x3F);
        }
        if (cp >= 0x10000) {
            cp -= 0x10000;
            text_push(t, (u2)(0xD800 + (cp >> 10)));
            text_push(t, (u2)(0xDC00 + (cp & 0x3FF)));
        } else {
            text_push(t, (u2)cp);
        }
    }
}

/* UTF-16 -> UTF-8. Pares de surrogates viram um caractere; um surrogate sozinho vira '?'. */
static size_t utf16_to_utf8(const u2 *s, int32_t n, char *out, size_t cap)
{
    size_t k = 0;
    for (int32_t i = 0; i < n; i++) {
        uint32_t cp = s[i];
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < n && s[i + 1] >= 0xDC00 && s[i + 1] <= 0xDFFF) {
            cp = 0x10000 + ((cp - 0xD800) << 10) + (s[i + 1] - 0xDC00u);
            i++;
        } else if (cp >= 0xD800 && cp <= 0xDFFF) {
            cp = '?';
        }
        u1 b[4];
        int len;
        if (cp < 0x80)         { b[0] = (u1)cp; len = 1; }
        else if (cp < 0x800)   { b[0] = (u1)(0xC0 | (cp >> 6)); b[1] = (u1)(0x80 | (cp & 0x3F)); len = 2; }
        else if (cp < 0x10000) { b[0] = (u1)(0xE0 | (cp >> 12)); b[1] = (u1)(0x80 | ((cp >> 6) & 0x3F));
                                 b[2] = (u1)(0x80 | (cp & 0x3F)); len = 3; }
        else                   { b[0] = (u1)(0xF0 | (cp >> 18)); b[1] = (u1)(0x80 | ((cp >> 12) & 0x3F));
                                 b[2] = (u1)(0x80 | ((cp >> 6) & 0x3F)); b[3] = (u1)(0x80 | (cp & 0x3F)); len = 4; }
        if (k + (size_t)len >= cap) break;
        memcpy(out + k, b, (size_t)len);
        k += (size_t)len;
    }
    if (cap > 0) out[k] = '\0';
    return k;
}

static void write_text(FILE *out, const u2 *s, int32_t n)
{
    char buf[1024];
    /* Em blocos, sem cortar um par de surrogates ao meio. */
    for (int32_t i = 0; i < n;) {
        int32_t chunk = n - i < 200 ? n - i : 200;
        if (i + chunk < n && s[i + chunk - 1] >= 0xD800 && s[i + chunk - 1] <= 0xDBFF) chunk--;
        size_t len = utf16_to_utf8(s + i, chunk, buf, sizeof buf);
        fwrite(buf, 1, len, out);
        i += chunk;
    }
}

/* ---------------------------------------------------------------------- */
/* java/lang/String                                                       */
/* ---------------------------------------------------------------------- */

/* char[] de um String; NULL só se o construtor não rodou (bytecode inválido). */
static Array *string_chars(const Object *s)
{
    Array *chars = s->fields[STRING_VALUE].ref;
    if (!chars) vm_fatal("VerifyError: String usado antes do construtor");
    return chars;
}

static Array *sb_value(const Object *sb)
{
    Array *value = sb->fields[SB_VALUE].ref;
    if (!value) vm_fatal("VerifyError: StringBuilder/StringBuffer usado antes do construtor");
    return value;
}

static u2 *units(const Array *a)
{
    return (u2 *)a->data;
}

static Object *string_from_units(VM *vm, const u2 *s, int32_t n)
{
    Object *str = heap_new_object(vm, class_load(vm, "java/lang/String"));
    Array *chars = heap_new_array(vm, "[C", n);
    if (n > 0) memcpy(chars->data, s, (size_t)n * sizeof(u2));
    str->fields[STRING_VALUE].ref = chars;
    return str;
}

static Object *string_from_text(VM *vm, const Text *t)
{
    return string_from_units(vm, t->data, t->len);
}

Object *string_new(VM *vm, const char *utf8)
{
    Text t = {0};
    text_utf8(&t, utf8);
    Object *s = string_from_text(vm, &t);
    free(t.data);
    return s;
}

/* Modified UTF-8 (JVMS §4.4.7): sequências de 1 a 3 bytes, cada uma vira um char. */
Object *string_new_mutf8(VM *vm, const u1 *b, u2 len)
{
    Text t = {0};
    for (u2 i = 0; i < len;) {
        if (b[i] < 0x80) {
            text_push(&t, b[i]);
            i += 1;
        } else if ((b[i] & 0xE0) == 0xC0 && i + 1 < len) {
            text_push(&t, (u2)(((b[i] & 0x1F) << 6) | (b[i + 1] & 0x3F)));
            i += 2;
        } else if ((b[i] & 0xF0) == 0xE0 && i + 2 < len) {
            text_push(&t, (u2)(((b[i] & 0x0F) << 12) | ((b[i + 1] & 0x3F) << 6) | (b[i + 2] & 0x3F)));
            i += 3;
        } else {
            text_push(&t, 0xFFFD);
            i += 1;
        }
    }
    Object *s = string_from_text(vm, &t);
    free(t.data);
    return s;
}

void string_to_utf8(const Object *s, char *buf, size_t n)
{
    const Array *a = string_chars(s);
    utf16_to_utf8(units(a), a->length, buf, n);
}

/* ---------------------------------------------------------------------- */
/* Números no formato do Java                                             */
/* ---------------------------------------------------------------------- */

static void format_long(int64_t v, char *buf)
{
    char tmp[24];
    int k = (int)sizeof tmp - 1;
    uint64_t u = v < 0 ? 0u - (uint64_t)v : (uint64_t)v;
    tmp[k] = '\0';
    do {
        tmp[--k] = (char)('0' + u % 10);
        u /= 10;
    } while (u);
    if (v < 0) tmp[--k] = '-';
    strcpy(buf, tmp + k);
}

/*
 * Float.toString / Double.toString: o menor número de dígitos (no mínimo 2,
 * como no Java: 4.9E-324, e não 5.0E-324) que, lido de volta, dá exatamente o
 * mesmo valor; notação decimal para 1e-3 <= |v| < 1e7 e científica ("1.0E10")
 * fora dessa faixa; sempre um dígito depois do ponto.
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
    /* sci = "[-]d.ddde[+-]XX" */
    const char *p = sci;
    int neg = (*p == '-');
    if (neg) p++;
    char digits[24];
    int nd = 0;
    for (; *p && *p != 'e'; p++)
        if (*p >= '0' && *p <= '9' && nd < 23) digits[nd++] = *p;
    int exp = (*p == 'e') ? atoi(p + 1) : 0;
    while (nd > 1 && digits[nd - 1] == '0') nd--;

    char *o = buf;
    if (neg) *o++ = '-';
    double a = v < 0 ? -v : v;
    if (a >= 1e-3 && a < 1e7) {
        if (exp >= 0) {
            for (int i = 0; i <= exp; i++) *o++ = i < nd ? digits[i] : '0';
            *o++ = '.';
            if (exp + 1 < nd)
                for (int i = exp + 1; i < nd; i++) *o++ = digits[i];
            else
                *o++ = '0';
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
        if (nd > 1)
            for (int i = 1; i < nd; i++) *o++ = digits[i];
        else
            *o++ = '0';
        sprintf(o, "E%d", exp);
    }
}

/* ---------------------------------------------------------------------- */
/* Conversão de valores para texto (print, append, valueOf)               */
/* ---------------------------------------------------------------------- */

static void dotted_name(const char *name, Text *t)
{
    for (; *name; name++) text_push(t, *name == '/' ? '.' : (u1)*name);
}

static int32_t identity_hash(const void *p)
{
    return (int32_t)(((uintptr_t)p >> 4) & 0x7FFFFFFF);
}

/* Object.toString padrão: nome da classe + "@" + hashCode em hexadecimal. */
static void default_to_string(const ObjectHeader *obj, Text *t)
{
    char hex[16];
    if (obj->kind == KIND_ARRAY)
        dotted_name(((const Array *)obj)->type, t);
    else
        dotted_name(obj->class->name, t);
    snprintf(hex, sizeof hex, "@%lx", (unsigned long)identity_hash(obj));
    text_ascii(t, hex);
}

static int is_class(const ObjectHeader *obj, const char *name)
{
    return obj->kind == KIND_OBJECT && strcmp(obj->class->name, name) == 0;
}

/*
 * String.valueOf(obj): "null", o próprio texto de String/StringBuilder, ou o
 * resultado de obj.toString() (que pode ser um método escrito no programa:
 * nesse caso é executado pelo interpretador via vm_call_java).
 */
static int object_to_text(VM *vm, ObjectHeader *obj, Text *t)
{
    if (!obj) {
        text_ascii(t, "null");
        return 1;
    }
    if (is_class(obj, "java/lang/String")) {
        const Array *a = string_chars((Object *)obj);
        text_units(t, units(a), a->length);
        return 1;
    }
    if (obj->kind == KIND_ARRAY) {
        default_to_string(obj, t);
        return 1;
    }
    /* Toda classe herda o toString de java/lang/Object, então m nunca é NULL. */
    Method *m = class_find_method(obj->class, "toString", "()Ljava/lang/String;");
    Slot arg = {0}, ret = {0};
    arg.ref = obj;
    if (!vm_call_java(vm, m, &arg, &ret)) return 0;
    return object_to_text(vm, ret.ref, t);
}

/* Texto de um valor do tipo `type` (letra do descritor), como o Java imprime. */
static int value_to_text(VM *vm, char type, const Slot *v, Text *t)
{
    char buf[64];
    switch (type) {
    case 'C': text_push(t, (u2)v->i); return 1;
    case 'Z': text_ascii(t, v->i ? "true" : "false"); return 1;
    case 'J': format_long(v->l, buf); break;
    case 'F': format_fp(v->f, 1, buf); break;
    case 'D': format_fp(v->d, 0, buf); break;
    case 'L': return object_to_text(vm, v->ref, t);
    default:  snprintf(buf, sizeof buf, "%ld", (long)v->i); break;   /* I, S, B */
    }
    text_ascii(t, buf);
    return 1;
}

/* Lança uma exceção a partir de um nativo: fica em vm->pending e o nativo retorna 0. */
static int raise(VM *vm, const char *class_name, const char *message)
{
    vm->pending = exception_new(vm, class_name, message);
    return 0;
}

/* ---------------------------------------------------------------------- */
/* java/lang/Object                                                       */
/* ---------------------------------------------------------------------- */

static int n_nop(VM *vm, const Slot *a, Slot *r)            { (void)vm; (void)a; (void)r; return 1; }
static int n_object_hash(VM *vm, const Slot *a, Slot *r)    { (void)vm; r->i = identity_hash(a[0].ref); return 1; }
static int n_object_equals(VM *vm, const Slot *a, Slot *r)  { (void)vm; r->i = a[0].ref == a[1].ref; return 1; }

static int n_object_to_string(VM *vm, const Slot *a, Slot *r)
{
    Text t = {0};
    default_to_string(a[0].ref, &t);
    r->ref = string_from_text(vm, &t);
    free(t.data);
    return 1;
}

/* clone(): cópia rasa. Arrays sempre podem ser clonados; objetos, só se a
 * classe implementa Cloneable. */
static int n_object_clone(VM *vm, const Slot *a, Slot *r)
{
    const ObjectHeader *obj = a[0].ref;
    if (obj->kind == KIND_ARRAY) {
        const Array *src = (const Array *)obj;
        Array *copy = heap_new_array(vm, src->type, src->length);
        memcpy(array_elems(copy), array_elems(src), (size_t)src->length * src->elem_size);
        r->ref = copy;
        return 1;
    }
    if (!class_is_subclass(obj->class, class_load(vm, "java/lang/Cloneable")))
        return raise(vm, "java/lang/CloneNotSupportedException", obj->class->name);
    const Object *src = (const Object *)obj;
    Object *copy = heap_new_object(vm, obj->class);
    memcpy(copy->fields, src->fields, (size_t)obj->class->instance_slots * sizeof(Slot));
    r->ref = copy;
    return 1;
}

/* ---------------------------------------------------------------------- */
/* java/lang/String                                                       */
/* ---------------------------------------------------------------------- */

static int n_string_init(VM *vm, const Slot *a, Slot *r)
{
    (void)r;
    ((Object *)a[0].ref)->fields[STRING_VALUE].ref = heap_new_array(vm, "[C", 0);
    return 1;
}

static int n_string_init_string(VM *vm, const Slot *a, Slot *r)
{
    (void)r;
    if (!a[1].ref) return raise(vm, "java/lang/NullPointerException", NULL);
    /* String é imutável: o novo objeto pode compartilhar o char[] do original. */
    ((Object *)a[0].ref)->fields[STRING_VALUE].ref = string_chars(a[1].ref);
    return 1;
}

static int n_string_init_chars(VM *vm, const Slot *a, Slot *r)
{
    (void)r;
    const Array *src = a[1].ref;
    if (!src) return raise(vm, "java/lang/NullPointerException", NULL);
    Array *copy = heap_new_array(vm, "[C", src->length);
    memcpy(copy->data, src->data, (size_t)src->length * sizeof(u2));
    ((Object *)a[0].ref)->fields[STRING_VALUE].ref = copy;
    return 1;
}

static int n_string_length(VM *vm, const Slot *a, Slot *r)
{
    (void)vm;
    r->i = string_chars(a[0].ref)->length;
    return 1;
}

static int n_string_is_empty(VM *vm, const Slot *a, Slot *r)
{
    (void)vm;
    r->i = string_chars(a[0].ref)->length == 0;
    return 1;
}

static int index_error(VM *vm, const char *class_name, int32_t index, int32_t length)
{
    char msg[96];
    snprintf(msg, sizeof msg, "Index %ld out of bounds for length %ld", (long)index, (long)length);
    return raise(vm, class_name, msg);
}

static int n_string_char_at(VM *vm, const Slot *a, Slot *r)
{
    const Array *s = string_chars(a[0].ref);
    int32_t i = a[1].i;
    if (i < 0 || i >= s->length) return index_error(vm, "java/lang/StringIndexOutOfBoundsException", i, s->length);
    r->i = units(s)[i];
    return 1;
}

static int n_string_equals(VM *vm, const Slot *a, Slot *r)
{
    (void)vm;
    const ObjectHeader *other = a[1].ref;
    r->i = 0;
    if (other && is_class(other, "java/lang/String")) {
        const Array *x = string_chars(a[0].ref), *y = string_chars((const Object *)other);
        r->i = x->length == y->length && memcmp(x->data, y->data, (size_t)x->length * sizeof(u2)) == 0;
    }
    return 1;
}

/* s[0]*31^(n-1) + ... + s[n-1], com int "dando a volta" (usado pelo switch de String). */
static int n_string_hash(VM *vm, const Slot *a, Slot *r)
{
    (void)vm;
    const Array *s = string_chars(a[0].ref);
    uint32_t h = 0;
    for (int32_t i = 0; i < s->length; i++) h = 31 * h + units(s)[i];
    r->i = (h <= INT32_MAX) ? (int32_t)h : -(int32_t)(~h) - 1;
    return 1;
}

static int n_string_compare(VM *vm, const Slot *a, Slot *r)
{
    if (!a[1].ref) return raise(vm, "java/lang/NullPointerException", NULL);
    const Array *x = string_chars(a[0].ref), *y = string_chars(a[1].ref);
    int32_t n = x->length < y->length ? x->length : y->length;
    for (int32_t i = 0; i < n; i++)
        if (units(x)[i] != units(y)[i]) {
            r->i = units(x)[i] - units(y)[i];
            return 1;
        }
    r->i = x->length - y->length;
    return 1;
}

static int n_string_to_string(VM *vm, const Slot *a, Slot *r)
{
    (void)vm;
    r->ref = a[0].ref;
    return 1;
}

static int n_string_concat(VM *vm, const Slot *a, Slot *r)
{
    if (!a[1].ref) return raise(vm, "java/lang/NullPointerException", NULL);
    Text t = {0};
    object_to_text(vm, a[0].ref, &t);
    object_to_text(vm, a[1].ref, &t);
    r->ref = string_from_text(vm, &t);
    free(t.data);
    return 1;
}

static int substring(VM *vm, const Slot *a, Slot *r, int32_t begin, int32_t end)
{
    const Array *s = string_chars(a[0].ref);
    if (begin < 0 || end > s->length || begin > end) {
        char msg[96];
        snprintf(msg, sizeof msg, "begin %ld, end %ld, length %ld", (long)begin, (long)end, (long)s->length);
        return raise(vm, "java/lang/StringIndexOutOfBoundsException", msg);
    }
    r->ref = string_from_units(vm, units(s) + begin, end - begin);
    return 1;
}

static int n_string_substring1(VM *vm, const Slot *a, Slot *r)
{
    return substring(vm, a, r, a[1].i, string_chars(a[0].ref)->length);
}

static int n_string_substring2(VM *vm, const Slot *a, Slot *r)
{
    return substring(vm, a, r, a[1].i, a[2].i);
}

static int n_string_index_of(VM *vm, const Slot *a, Slot *r)
{
    (void)vm;
    const Array *s = string_chars(a[0].ref);
    r->i = -1;
    for (int32_t i = 0; i < s->length; i++)
        if (units(s)[i] == a[1].i) {
            r->i = i;
            break;
        }
    return 1;
}

/* String.valueOf(x): texto do valor no formato do Java. */
static int value_of(VM *vm, const Slot *a, Slot *r, char type)
{
    Text t = {0};
    int ok = value_to_text(vm, type, &a[0], &t);
    if (ok) r->ref = string_from_text(vm, &t);
    free(t.data);
    return ok;
}

static int n_value_of_i(VM *vm, const Slot *a, Slot *r) { return value_of(vm, a, r, 'I'); }
static int n_value_of_j(VM *vm, const Slot *a, Slot *r) { return value_of(vm, a, r, 'J'); }
static int n_value_of_f(VM *vm, const Slot *a, Slot *r) { return value_of(vm, a, r, 'F'); }
static int n_value_of_d(VM *vm, const Slot *a, Slot *r) { return value_of(vm, a, r, 'D'); }
static int n_value_of_c(VM *vm, const Slot *a, Slot *r) { return value_of(vm, a, r, 'C'); }
static int n_value_of_z(VM *vm, const Slot *a, Slot *r) { return value_of(vm, a, r, 'Z'); }
static int n_value_of_l(VM *vm, const Slot *a, Slot *r) { return value_of(vm, a, r, 'L'); }

/* ---------------------------------------------------------------------- */
/* java/lang/StringBuilder e java/lang/StringBuffer (mesma implementação) */
/* ---------------------------------------------------------------------- */

/* Acrescenta texto, dobrando a capacidade do char[] quando ela acaba. */
static void sb_append_units(VM *vm, Object *sb, const u2 *s, int32_t n)
{
    const Array *value = sb_value(sb);
    int32_t count = sb->fields[SB_COUNT].i;
    if (count + n > value->length) {
        int32_t cap = value->length * 2 + 2;
        if (cap < count + n) cap = count + n;
        Array *bigger = heap_new_array(vm, "[C", cap);
        memcpy(bigger->data, value->data, (size_t)count * sizeof(u2));
        sb->fields[SB_VALUE].ref = bigger;
        value = bigger;
    }
    memcpy(units(value) + count, s, (size_t)n * sizeof(u2));
    sb->fields[SB_COUNT].i = count + n;
}

static int sb_init_capacity(VM *vm, Object *sb, int32_t cap)
{
    if (cap < 0) {
        char msg[32];
        snprintf(msg, sizeof msg, "%ld", (long)cap);
        return raise(vm, "java/lang/NegativeArraySizeException", msg);
    }
    sb->fields[SB_VALUE].ref = heap_new_array(vm, "[C", cap);
    sb->fields[SB_COUNT].i = 0;
    return 1;
}

static int n_sb_init(VM *vm, const Slot *a, Slot *r)     { (void)r; return sb_init_capacity(vm, a[0].ref, 16); }
static int n_sb_init_cap(VM *vm, const Slot *a, Slot *r) { (void)r; return sb_init_capacity(vm, a[0].ref, a[1].i); }

static int n_sb_init_string(VM *vm, const Slot *a, Slot *r)
{
    (void)r;
    if (!a[1].ref) return raise(vm, "java/lang/NullPointerException", NULL);
    const Array *s = string_chars(a[1].ref);
    if (!sb_init_capacity(vm, a[0].ref, s->length + 16)) return 0;
    sb_append_units(vm, a[0].ref, units(s), s->length);
    return 1;
}

/* append(x): acrescenta o texto do valor e devolve o próprio objeto (encadeamento). */
static int sb_append(VM *vm, const Slot *a, Slot *r, char type)
{
    Text t = {0};
    int ok = value_to_text(vm, type, &a[1], &t);
    if (ok) {
        sb_append_units(vm, a[0].ref, t.data, t.len);
        r->ref = a[0].ref;
    }
    free(t.data);
    return ok;
}

static int n_sb_append_i(VM *vm, const Slot *a, Slot *r) { return sb_append(vm, a, r, 'I'); }
static int n_sb_append_j(VM *vm, const Slot *a, Slot *r) { return sb_append(vm, a, r, 'J'); }
static int n_sb_append_f(VM *vm, const Slot *a, Slot *r) { return sb_append(vm, a, r, 'F'); }
static int n_sb_append_d(VM *vm, const Slot *a, Slot *r) { return sb_append(vm, a, r, 'D'); }
static int n_sb_append_c(VM *vm, const Slot *a, Slot *r) { return sb_append(vm, a, r, 'C'); }
static int n_sb_append_z(VM *vm, const Slot *a, Slot *r) { return sb_append(vm, a, r, 'Z'); }
static int n_sb_append_l(VM *vm, const Slot *a, Slot *r) { return sb_append(vm, a, r, 'L'); }

static int n_sb_to_string(VM *vm, const Slot *a, Slot *r)
{
    const Object *sb = a[0].ref;
    r->ref = string_from_units(vm, units(sb_value(sb)), sb->fields[SB_COUNT].i);
    return 1;
}

static int n_sb_length(VM *vm, const Slot *a, Slot *r)
{
    (void)vm;
    r->i = ((Object *)a[0].ref)->fields[SB_COUNT].i;
    return 1;
}

/* ---------------------------------------------------------------------- */
/* java/io/PrintStream (System.out e System.err)                          */
/* ---------------------------------------------------------------------- */

static int print_value(VM *vm, const Slot *a, char type, int newline)
{
    FILE *out = ((Object *)a[0].ref)->fields[STREAM_FD].i == 2 ? stderr : stdout;
    Text t = {0};
    int ok = 1;
    if (type == '[') {                       /* print(char[]): os caracteres do array */
        const Array *chars = a[1].ref;
        if (!chars) return raise(vm, "java/lang/NullPointerException", NULL);
        text_units(&t, units(chars), chars->length);
    } else if (type != 'V') {
        ok = value_to_text(vm, type, &a[1], &t);
    }
    if (ok) {
        if (out == stderr) fflush(stdout);   /* mantém a ordem entre as duas saídas */
        write_text(out, t.data, t.len);
        if (newline) fputc('\n', out);
    }
    free(t.data);
    return ok;
}

#define PRINT_FN(fn, type, newline) \
    static int fn(VM *vm, const Slot *a, Slot *r) { (void)r; return print_value(vm, a, type, newline); }

PRINT_FN(n_print_i, 'I', 0)
PRINT_FN(n_print_j, 'J', 0)
PRINT_FN(n_print_f, 'F', 0)
PRINT_FN(n_print_d, 'D', 0)
PRINT_FN(n_print_c, 'C', 0)
PRINT_FN(n_print_z, 'Z', 0)
PRINT_FN(n_print_l, 'L', 0)
PRINT_FN(n_print_chars, '[', 0)
PRINT_FN(n_println, 'V', 1)
PRINT_FN(n_println_chars, '[', 1)
PRINT_FN(n_println_i, 'I', 1)
PRINT_FN(n_println_j, 'J', 1)
PRINT_FN(n_println_f, 'F', 1)
PRINT_FN(n_println_d, 'D', 1)
PRINT_FN(n_println_c, 'C', 1)
PRINT_FN(n_println_z, 'Z', 1)
PRINT_FN(n_println_l, 'L', 1)

/* ---------------------------------------------------------------------- */
/* java/lang/System                                                       */
/* ---------------------------------------------------------------------- */

static int n_system_exit(VM *vm, const Slot *a, Slot *r)
{
    (void)r;
    fflush(stdout);
    vm_exit(vm, a[0].i);
    return 1;
}

static int n_system_millis(VM *vm, const Slot *a, Slot *r)
{
    (void)vm;
    (void)a;
    r->l = (int64_t)time(NULL) * 1000;
    return 1;
}

/* System.arraycopy(src, srcPos, dest, destPos, length) */
static int n_system_arraycopy(VM *vm, const Slot *a, Slot *r)
{
    (void)r;
    ObjectHeader *src = a[0].ref, *dst = a[2].ref;
    int32_t sp = a[1].i, dp = a[3].i, n = a[4].i;
    if (!src || !dst) return raise(vm, "java/lang/NullPointerException", NULL);
    if (src->kind != KIND_ARRAY || dst->kind != KIND_ARRAY)
        return raise(vm, "java/lang/ArrayStoreException", "arraycopy: o argumento não é um array");
    Array *s = (Array *)src, *d = (Array *)dst;
    int s_ref = s->type[1] == 'L' || s->type[1] == '[';
    int d_ref = d->type[1] == 'L' || d->type[1] == '[';
    if (s_ref != d_ref || (!s_ref && s->type[1] != d->type[1]))
        return raise(vm, "java/lang/ArrayStoreException", "arraycopy: tipos de array incompatíveis");
    if (sp < 0 || dp < 0 || n < 0 || sp > s->length - n || dp > d->length - n)
        return raise(vm, "java/lang/ArrayIndexOutOfBoundsException", "arraycopy: índices fora dos limites");
    memmove((u1 *)d->data + (size_t)dp * d->elem_size, (u1 *)s->data + (size_t)sp * s->elem_size,
            (size_t)n * s->elem_size);
    return 1;
}

/* ---------------------------------------------------------------------- */
/* java/lang/Math                                                         */
/* ---------------------------------------------------------------------- */

static double max_d(double x, double y)
{
    if (x != x || y != y) return NAN;
    if (x == 0 && y == 0) return signbit(x) ? y : x;   /* max(-0.0, 0.0) = 0.0 */
    return x > y ? x : y;
}

static double min_d(double x, double y)
{
    if (x != x || y != y) return NAN;
    if (x == 0 && y == 0) return signbit(x) ? x : y;
    return x < y ? x : y;
}

static int n_abs_i(VM *vm, const Slot *a, Slot *r)  { (void)vm; r->i = a[0].i == INT32_MIN ? INT32_MIN : (a[0].i < 0 ? -a[0].i : a[0].i); return 1; }
static int n_abs_j(VM *vm, const Slot *a, Slot *r)  { (void)vm; r->l = a[0].l == INT64_MIN ? INT64_MIN : (a[0].l < 0 ? -a[0].l : a[0].l); return 1; }
static int n_abs_f(VM *vm, const Slot *a, Slot *r)  { (void)vm; r->f = fabsf(a[0].f); return 1; }
static int n_abs_d(VM *vm, const Slot *a, Slot *r)  { (void)vm; r->d = fabs(a[0].d); return 1; }
static int n_max_i(VM *vm, const Slot *a, Slot *r)  { (void)vm; r->i = a[0].i > a[1].i ? a[0].i : a[1].i; return 1; }
static int n_min_i(VM *vm, const Slot *a, Slot *r)  { (void)vm; r->i = a[0].i < a[1].i ? a[0].i : a[1].i; return 1; }
static int n_max_j(VM *vm, const Slot *a, Slot *r)  { (void)vm; r->l = a[0].l > a[2].l ? a[0].l : a[2].l; return 1; }
static int n_min_j(VM *vm, const Slot *a, Slot *r)  { (void)vm; r->l = a[0].l < a[2].l ? a[0].l : a[2].l; return 1; }
static int n_max_d(VM *vm, const Slot *a, Slot *r)  { (void)vm; r->d = max_d(a[0].d, a[2].d); return 1; }
static int n_min_d(VM *vm, const Slot *a, Slot *r)  { (void)vm; r->d = min_d(a[0].d, a[2].d); return 1; }
static int n_sqrt(VM *vm, const Slot *a, Slot *r)   { (void)vm; r->d = sqrt(a[0].d); return 1; }
static int n_pow(VM *vm, const Slot *a, Slot *r)    { (void)vm; r->d = pow(a[0].d, a[2].d); return 1; }

/* ---------------------------------------------------------------------- */
/* java/lang/Throwable                                                    */
/* ---------------------------------------------------------------------- */

/* O stack trace é gravado na criação, como o fillInStackTrace do Java. */
static int throwable_init(VM *vm, Object *exc, Object *message)
{
    char trace[4096];
    exc->fields[THROWABLE_MESSAGE].ref = message;
    stack_trace(vm, trace, sizeof trace);
    exc->fields[THROWABLE_TRACE].ref = string_new(vm, trace);
    return 1;
}

static int n_throwable_init(VM *vm, const Slot *a, Slot *r)     { (void)r; return throwable_init(vm, a[0].ref, NULL); }
static int n_throwable_init_msg(VM *vm, const Slot *a, Slot *r) { (void)r; return throwable_init(vm, a[0].ref, a[1].ref); }

static int n_throwable_message(VM *vm, const Slot *a, Slot *r)
{
    (void)vm;
    r->ref = ((Object *)a[0].ref)->fields[THROWABLE_MESSAGE].ref;
    return 1;
}

/* "java.lang.ArithmeticException: / by zero" (ou só o nome, sem mensagem) */
static void throwable_text(const Object *exc, Text *t)
{
    dotted_name(exc->hdr.class->name, t);
    const Object *msg = exc->fields[THROWABLE_MESSAGE].ref;
    if (msg) {
        text_ascii(t, ": ");
        text_units(t, units(string_chars(msg)), string_chars(msg)->length);
    }
}

static int n_throwable_to_string(VM *vm, const Slot *a, Slot *r)
{
    Text t = {0};
    throwable_text(a[0].ref, &t);
    r->ref = string_from_text(vm, &t);
    free(t.data);
    return 1;
}

static int n_throwable_print(VM *vm, const Slot *a, Slot *r)
{
    (void)vm;
    (void)r;
    const Object *exc = a[0].ref;
    Text t = {0};
    throwable_text(exc, &t);
    text_push(&t, '\n');
    const Object *trace = exc->fields[THROWABLE_TRACE].ref;
    if (trace) text_units(&t, units(string_chars(trace)), string_chars(trace)->length);
    fflush(stdout);
    write_text(stderr, t.data, t.len);
    free(t.data);
    return 1;
}

/* ---------------------------------------------------------------------- */
/* Tabelas: classes e métodos simulados                                   */
/* ---------------------------------------------------------------------- */

typedef struct {
    const char *cls;
    const char *name;
    const char *descriptor;
    NativeFn    fn;          /* NULL = método abstrato (interfaces) */
    int         is_static;
} NativeMethod;

#define SB_METHODS(C) \
    {C, "<init>", "()V", n_sb_init, 0}, \
    {C, "<init>", "(I)V", n_sb_init_cap, 0}, \
    {C, "<init>", "(Ljava/lang/String;)V", n_sb_init_string, 0}, \
    {C, "append", "(Ljava/lang/String;)L" C ";", n_sb_append_l, 0}, \
    {C, "append", "(Ljava/lang/Object;)L" C ";", n_sb_append_l, 0}, \
    {C, "append", "(Ljava/lang/CharSequence;)L" C ";", n_sb_append_l, 0}, \
    {C, "append", "(I)L" C ";", n_sb_append_i, 0}, \
    {C, "append", "(J)L" C ";", n_sb_append_j, 0}, \
    {C, "append", "(F)L" C ";", n_sb_append_f, 0}, \
    {C, "append", "(D)L" C ";", n_sb_append_d, 0}, \
    {C, "append", "(C)L" C ";", n_sb_append_c, 0}, \
    {C, "append", "(Z)L" C ";", n_sb_append_z, 0}, \
    {C, "toString", "()Ljava/lang/String;", n_sb_to_string, 0}, \
    {C, "length", "()I", n_sb_length, 0}

#define PRINT_METHODS(name, I, J, F, D, C, Z, L) \
    {"java/io/PrintStream", name, "(I)V", I, 0}, \
    {"java/io/PrintStream", name, "(J)V", J, 0}, \
    {"java/io/PrintStream", name, "(F)V", F, 0}, \
    {"java/io/PrintStream", name, "(D)V", D, 0}, \
    {"java/io/PrintStream", name, "(C)V", C, 0}, \
    {"java/io/PrintStream", name, "(Z)V", Z, 0}, \
    {"java/io/PrintStream", name, "(Ljava/lang/String;)V", L, 0}, \
    {"java/io/PrintStream", name, "(Ljava/lang/Object;)V", L, 0}

static const NativeMethod NATIVES[] = {
    {"java/lang/Object", "<init>", "()V", n_nop, 0},
    {"java/lang/Object", "registerNatives", "()V", n_nop, 1},
    {"java/lang/Object", "hashCode", "()I", n_object_hash, 0},
    {"java/lang/Object", "equals", "(Ljava/lang/Object;)Z", n_object_equals, 0},
    {"java/lang/Object", "toString", "()Ljava/lang/String;", n_object_to_string, 0},
    {"java/lang/Object", "clone", "()Ljava/lang/Object;", n_object_clone, 0},

    {"java/lang/String", "<init>", "()V", n_string_init, 0},
    {"java/lang/String", "<init>", "(Ljava/lang/String;)V", n_string_init_string, 0},
    {"java/lang/String", "<init>", "([C)V", n_string_init_chars, 0},
    {"java/lang/String", "length", "()I", n_string_length, 0},
    {"java/lang/String", "isEmpty", "()Z", n_string_is_empty, 0},
    {"java/lang/String", "charAt", "(I)C", n_string_char_at, 0},
    {"java/lang/String", "equals", "(Ljava/lang/Object;)Z", n_string_equals, 0},
    {"java/lang/String", "hashCode", "()I", n_string_hash, 0},
    {"java/lang/String", "compareTo", "(Ljava/lang/String;)I", n_string_compare, 0},
    {"java/lang/String", "toString", "()Ljava/lang/String;", n_string_to_string, 0},
    {"java/lang/String", "concat", "(Ljava/lang/String;)Ljava/lang/String;", n_string_concat, 0},
    {"java/lang/String", "substring", "(I)Ljava/lang/String;", n_string_substring1, 0},
    {"java/lang/String", "substring", "(II)Ljava/lang/String;", n_string_substring2, 0},
    {"java/lang/String", "indexOf", "(I)I", n_string_index_of, 0},
    {"java/lang/String", "valueOf", "(I)Ljava/lang/String;", n_value_of_i, 1},
    {"java/lang/String", "valueOf", "(J)Ljava/lang/String;", n_value_of_j, 1},
    {"java/lang/String", "valueOf", "(F)Ljava/lang/String;", n_value_of_f, 1},
    {"java/lang/String", "valueOf", "(D)Ljava/lang/String;", n_value_of_d, 1},
    {"java/lang/String", "valueOf", "(C)Ljava/lang/String;", n_value_of_c, 1},
    {"java/lang/String", "valueOf", "(Z)Ljava/lang/String;", n_value_of_z, 1},
    {"java/lang/String", "valueOf", "(Ljava/lang/Object;)Ljava/lang/String;", n_value_of_l, 1},

    SB_METHODS("java/lang/StringBuilder"),
    SB_METHODS("java/lang/StringBuffer"),

    PRINT_METHODS("print", n_print_i, n_print_j, n_print_f, n_print_d, n_print_c, n_print_z, n_print_l),
    PRINT_METHODS("println", n_println_i, n_println_j, n_println_f, n_println_d, n_println_c, n_println_z,
                  n_println_l),
    {"java/io/PrintStream", "println", "()V", n_println, 0},
    {"java/io/PrintStream", "print", "([C)V", n_print_chars, 0},
    {"java/io/PrintStream", "println", "([C)V", n_println_chars, 0},

    {"java/lang/System", "exit", "(I)V", n_system_exit, 1},
    {"java/lang/System", "currentTimeMillis", "()J", n_system_millis, 1},
    {"java/lang/System", "arraycopy", "(Ljava/lang/Object;ILjava/lang/Object;II)V", n_system_arraycopy, 1},

    {"java/lang/Math", "abs", "(I)I", n_abs_i, 1},
    {"java/lang/Math", "abs", "(J)J", n_abs_j, 1},
    {"java/lang/Math", "abs", "(F)F", n_abs_f, 1},
    {"java/lang/Math", "abs", "(D)D", n_abs_d, 1},
    {"java/lang/Math", "max", "(II)I", n_max_i, 1},
    {"java/lang/Math", "max", "(JJ)J", n_max_j, 1},
    {"java/lang/Math", "max", "(DD)D", n_max_d, 1},
    {"java/lang/Math", "min", "(II)I", n_min_i, 1},
    {"java/lang/Math", "min", "(JJ)J", n_min_j, 1},
    {"java/lang/Math", "min", "(DD)D", n_min_d, 1},
    {"java/lang/Math", "sqrt", "(D)D", n_sqrt, 1},
    {"java/lang/Math", "pow", "(DD)D", n_pow, 1},

    {"java/lang/Throwable", "<init>", "()V", n_throwable_init, 0},
    {"java/lang/Throwable", "<init>", "(Ljava/lang/String;)V", n_throwable_init_msg, 0},
    {"java/lang/Throwable", "getMessage", "()Ljava/lang/String;", n_throwable_message, 0},
    {"java/lang/Throwable", "getLocalizedMessage", "()Ljava/lang/String;", n_throwable_message, 0},
    {"java/lang/Throwable", "toString", "()Ljava/lang/String;", n_throwable_to_string, 0},
    {"java/lang/Throwable", "printStackTrace", "()V", n_throwable_print, 0},

    /* Interfaces: métodos abstratos, para que a resolução os encontre. */
    {"java/lang/Runnable", "run", "()V", NULL, 0},
    {"java/lang/Comparable", "compareTo", "(Ljava/lang/Object;)I", NULL, 0},
};

typedef struct {
    const char *name;
    const char *super;
    u2          own_slots;      /* campos de instância além dos da superclasse */
    u2          access;
    const char *interfaces[3];  /* interfaces implementadas (o resto NULL) */
} SimClass;

#define NO_IFACES {NULL, NULL, NULL}
#define EXC(name, super) {name, super, 0, ACC_PUBLIC, NO_IFACES}
#define IFACE(name) {name, "java/lang/Object", 0, ACC_PUBLIC | ACC_INTERFACE | ACC_ABSTRACT, NO_IFACES}
#define CHAR_SEQUENCE {"java/lang/CharSequence", "java/io/Serializable", NULL}

static const SimClass CLASSES[] = {
    {"java/lang/Object",        NULL,               0, ACC_PUBLIC, NO_IFACES},
    {"java/lang/String",        "java/lang/Object", 1, ACC_PUBLIC | ACC_FINAL,
     {"java/lang/CharSequence", "java/lang/Comparable", "java/io/Serializable"}},
    {"java/lang/StringBuilder", "java/lang/Object", 2, ACC_PUBLIC | ACC_FINAL, CHAR_SEQUENCE},
    {"java/lang/StringBuffer",  "java/lang/Object", 2, ACC_PUBLIC | ACC_FINAL, CHAR_SEQUENCE},
    {"java/lang/System",        "java/lang/Object", 0, ACC_PUBLIC | ACC_FINAL, NO_IFACES},
    {"java/io/PrintStream",     "java/lang/Object", 1, ACC_PUBLIC, NO_IFACES},
    {"java/lang/Math",          "java/lang/Object", 0, ACC_PUBLIC | ACC_FINAL, NO_IFACES},
    {"java/lang/Throwable",     "java/lang/Object", 2, ACC_PUBLIC, {"java/io/Serializable", NULL, NULL}},
    EXC("java/lang/Exception", "java/lang/Throwable"),
    EXC("java/lang/Error", "java/lang/Throwable"),
    EXC("java/lang/RuntimeException", "java/lang/Exception"),
    EXC("java/lang/ArithmeticException", "java/lang/RuntimeException"),
    EXC("java/lang/NullPointerException", "java/lang/RuntimeException"),
    EXC("java/lang/ClassCastException", "java/lang/RuntimeException"),
    EXC("java/lang/NegativeArraySizeException", "java/lang/RuntimeException"),
    EXC("java/lang/ArrayStoreException", "java/lang/RuntimeException"),
    EXC("java/lang/IndexOutOfBoundsException", "java/lang/RuntimeException"),
    EXC("java/lang/ArrayIndexOutOfBoundsException", "java/lang/IndexOutOfBoundsException"),
    EXC("java/lang/StringIndexOutOfBoundsException", "java/lang/IndexOutOfBoundsException"),
    EXC("java/lang/IllegalArgumentException", "java/lang/RuntimeException"),
    EXC("java/lang/NumberFormatException", "java/lang/IllegalArgumentException"),
    EXC("java/lang/IllegalStateException", "java/lang/RuntimeException"),
    EXC("java/lang/UnsupportedOperationException", "java/lang/RuntimeException"),
    EXC("java/lang/InterruptedException", "java/lang/Exception"),
    EXC("java/lang/CloneNotSupportedException", "java/lang/Exception"),
    EXC("java/io/IOException", "java/lang/Exception"),
    EXC("java/lang/VirtualMachineError", "java/lang/Error"),
    EXC("java/lang/StackOverflowError", "java/lang/VirtualMachineError"),
    EXC("java/lang/OutOfMemoryError", "java/lang/VirtualMachineError"),
    IFACE("java/lang/Runnable"),
    IFACE("java/lang/Comparable"),
    IFACE("java/lang/Cloneable"),
    IFACE("java/lang/CharSequence"),
    IFACE("java/io/Serializable"),
};

/* PrintStream de System.out (fd 1) ou System.err (fd 2). */
static Object *print_stream(VM *vm, int fd)
{
    Object *ps = heap_new_object(vm, class_load(vm, "java/io/PrintStream"));
    ps->fields[STREAM_FD].i = fd;
    return ps;
}

Class *native_define_class(VM *vm, const char *name)
{
    const SimClass *sc = NULL;
    for (size_t i = 0; i < sizeof CLASSES / sizeof CLASSES[0] && !sc; i++)
        if (strcmp(CLASSES[i].name, name) == 0) sc = &CLASSES[i];
    if (!sc) return NULL;

    Class *super = sc->super ? class_load(vm, sc->super) : NULL;
    Class *cls = calloc(1, sizeof *cls);
    if (!cls) vm_fatal("OutOfMemoryError");
    cls->name = sc->name;
    cls->access = sc->access;
    cls->super = super;
    cls->instance_slots = (u2)((super ? super->instance_slots : 0) + sc->own_slots);
    cls->state = CLASS_INITIALIZED;      /* não há <clinit> */
    class_register(vm, cls);             /* antes de criar objetos (ex.: System.out) */

    while (cls->interfaces_count < 3 && sc->interfaces[cls->interfaces_count]) cls->interfaces_count++;
    if (cls->interfaces_count > 0) {
        cls->interfaces = calloc(cls->interfaces_count, sizeof *cls->interfaces);
        if (!cls->interfaces) vm_fatal("OutOfMemoryError");
        for (u2 i = 0; i < cls->interfaces_count; i++) cls->interfaces[i] = class_load(vm, sc->interfaces[i]);
    }

    u2 count = 0;
    for (size_t i = 0; i < sizeof NATIVES / sizeof NATIVES[0]; i++)
        if (strcmp(NATIVES[i].cls, name) == 0) count++;
    cls->methods = calloc(count + 1u, sizeof *cls->methods);
    cls->static_fields = calloc(2, sizeof(Slot));
    if (!cls->methods || !cls->static_fields) vm_fatal("OutOfMemoryError");
    for (size_t i = 0; i < sizeof NATIVES / sizeof NATIVES[0]; i++) {
        const NativeMethod *nm = &NATIVES[i];
        if (strcmp(nm->cls, name) != 0) continue;
        Method *m = &cls->methods[cls->methods_count++];
        m->name = nm->name;
        m->descriptor = nm->descriptor;
        m->owner = cls;
        m->native = nm->fn;
        m->access = (u2)(ACC_PUBLIC | (nm->is_static ? ACC_STATIC : 0) | (nm->fn ? ACC_NATIVE : ACC_ABSTRACT));
        if (!method_parse_descriptor(m)) vm_fatal("descritor inválido na tabela de nativos: %s", m->descriptor);
    }

    /* System.out e System.err são os únicos campos estáticos simulados. */
    if (strcmp(name, "java/lang/System") == 0) {
        static const char *const NAMES[] = {"out", "err"};
        cls->fields = calloc(2, sizeof *cls->fields);
        if (!cls->fields) vm_fatal("OutOfMemoryError");
        cls->fields_count = 2;
        cls->static_count = 2;
        for (u2 i = 0; i < 2; i++) {
            cls->fields[i].name = NAMES[i];
            cls->fields[i].descriptor = "Ljava/io/PrintStream;";
            cls->fields[i].access = ACC_PUBLIC | ACC_STATIC | ACC_FINAL;
            cls->fields[i].owner = cls;
            cls->fields[i].offset = i;
            cls->static_fields[i].ref = print_stream(vm, i + 1);
        }
    }
    return cls;
}

/* ---------------------------------------------------------------------- */
/* instanceof e checkcast                                                 */
/* ---------------------------------------------------------------------- */

/* "Lpkg/X;" -> "pkg/X" */
static void element_class(const char *desc, char *buf, size_t n)
{
    snprintf(buf, n, "%.*s", (int)strlen(desc) - 2, desc + 1);
}

/* Tipos que todo array implementa. */
static int array_supertype(const char *name)
{
    return strcmp(name, "java/lang/Object") == 0 || strcmp(name, "java/lang/Cloneable") == 0 ||
           strcmp(name, "java/io/Serializable") == 0;
}

/* O tipo de array `src` pode ser atribuído ao tipo `dst`? (ambos "[...") */
static int array_assignable(VM *vm, const char *src, const char *dst)
{
    if (strcmp(src, dst) == 0) return 1;
    const char *s = src + 1, *d = dst + 1;      /* tipos dos elementos */
    if (*d == 'L') {
        char dname[512], sname[512];
        element_class(d, dname, sizeof dname);
        if (*s == '[') return array_supertype(dname);
        if (*s != 'L') return 0;               /* elementos primitivos: só o mesmo tipo */
        element_class(s, sname, sizeof sname);
        return class_is_subclass(class_load(vm, sname), class_load(vm, dname));
    }
    if (*d == '[' && *s == '[') return array_assignable(vm, s, d);
    return 0;
}

int instance_of(VM *vm, const ObjectHeader *obj, const char *name)
{
    if (obj->kind == KIND_ARRAY)
        return name[0] == '[' ? array_assignable(vm, ((const Array *)obj)->type, name) : array_supertype(name);
    if (name[0] == '[') return 0;
    return class_is_subclass(obj->class, class_load(vm, name));
}

HANDLER(op_instanceof)
{
    (void)op;
    const char *name = resolve_class_name(f->method->owner, code_u2(f, 1));
    const ObjectHeader *obj = pop_ref(f);
    heap_check_ref(vm, obj);
    push_int(f, obj ? instance_of(vm, obj, name) : 0);   /* null nunca é instância */
    f->pc += 3;
}

HANDLER(op_checkcast)
{
    (void)op;
    const char *name = resolve_class_name(f->method->owner, code_u2(f, 1));
    const ObjectHeader *obj = pop_ref(f);
    heap_check_ref(vm, obj);
    push_ref(f, (void *)obj);                          /* checkcast não tira o objeto da pilha */
    if (obj && !instance_of(vm, obj, name)) {
        Text from = {0}, to = {0};
        char a[256], b[256], msg[600];
        dotted_name(obj->kind == KIND_ARRAY ? ((const Array *)obj)->type : obj->class->name, &from);
        dotted_name(name, &to);
        utf16_to_utf8(from.data, from.len, a, sizeof a);
        utf16_to_utf8(to.data, to.len, b, sizeof b);
        free(from.data);
        free(to.data);
        snprintf(msg, sizeof msg, "class %s cannot be cast to class %s", a, b);
        vm_throw_new(vm, "java/lang/ClassCastException", msg);
        return;
    }
    f->pc += 3;
}
