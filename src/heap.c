/**
 * @file heap.c
 * @brief Heap: tabela de referências, criação de objetos e arrays e as
 *        instruções que os manipulam (new, newarray, anewarray,
 *        multianewarray, arraylength, getfield, putfield, xaload e xastore).
 *
 * Tabela de referências: os slots da JVM têm 32 bits (u4), mas um ponteiro em
 * C pode ter 64. Por isso a referência guardada nos slots, nos campos e nos
 * arrays é um índice em vm->refs, que guarda o ponteiro de cada objeto. O
 * índice 0 é o null. A tabela cresce conforme a necessidade.
 *
 * Tudo é criado com calloc (os campos e elementos já começam zerados, como a
 * JVMS exige). Não há coletor de lixo: a tabela é liberada inteira no fim.
 */
#include "handlers.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------- */
/* Tabela de referências                                                  */
/* ---------------------------------------------------------------------- */

/* Coloca o objeto na tabela; o índice dele passa a ser a sua referência. */
static void heap_add(VM *vm, ObjectHeader *h)
{
    if (vm->ref_count == vm->ref_cap) {
        u4 cap = vm->ref_cap ? vm->ref_cap * 2 : 1024;
        void **p = realloc(vm->refs, cap * sizeof *p);
        if (!p) vm_fatal("OutOfMemoryError: sem memória para a tabela de referências");
        vm->refs = p;
        vm->ref_cap = cap;
        if (vm->ref_count == 0) vm->refs[vm->ref_count++] = NULL;   /* referência 0 = null */
    }
    h->ref = vm->ref_count;
    vm->refs[vm->ref_count++] = h;
}

void *deref(const VM *vm, u4 r)
{
    return vm->refs[r];
}

u4 ref_of(const void *obj)
{
    return obj ? ((const ObjectHeader *)obj)->ref : 0;
}

void push_ref(Frame *f, const void *obj)
{
    push(f, ref_of(obj));
}

void *pop_ref(const VM *vm, Frame *f)
{
    return deref(vm, pop(f));
}

void heap_free_all(VM *vm)
{
    for (u4 i = 1; i < vm->ref_count; i++) free(vm->refs[i]);
    free(vm->refs);
    vm->refs = NULL;
    vm->ref_count = vm->ref_cap = 0;
}

/* ---------------------------------------------------------------------- */
/* Criação                                                                */
/* ---------------------------------------------------------------------- */

Object *heap_new_object(VM *vm, Class *cls)
{
    Object *o = calloc(1, sizeof(Object) + (size_t)cls->instance_slots * sizeof(u4));
    if (!o) vm_fatal("OutOfMemoryError: não foi possível criar um objeto de %s", cls->name);
    o->hdr.class = cls;
    o->hdr.kind = KIND_OBJECT;
    heap_add(vm, &o->hdr);
    return o;
}

/* Tamanho de cada elemento, pelo descritor do array ("[I" -> 4). */
static u1 element_size(const char *type)
{
    switch (type[1]) {
    case 'Z': case 'B': return 1;
    case 'C': case 'S': return 2;
    case 'J': case 'D': return 8;
    default:            return 4;   /* int, float e referência ("[L...;" ou "[[...") */
    }
}

Array *heap_new_array(VM *vm, const char *type, int32_t length)
{
    u1 size = element_size(type);
    Array *a = calloc(1, sizeof(Array) + (size_t)length * size);
    if (!a) vm_fatal("OutOfMemoryError: não foi possível criar um array %s de %ld elementos", type, (long)length);
    a->hdr.class = class_load(vm, "java/lang/Object");
    a->hdr.kind = KIND_ARRAY;
    a->length = length;
    a->type = vm_intern(vm, type);
    a->elem_size = size;
    heap_add(vm, &a->hdr);
    return a;
}

/* ---------------------------------------------------------------------- */
/* new                                                                    */
/* ---------------------------------------------------------------------- */

HANDLER(op_new)
{
    (void)op;
    Class *cls = resolve_class(vm, f->method->owner, code_u2(f, 1));
    if (!class_initialize(vm, cls)) return;   /* reexecuta depois do <clinit> */
    /* Os campos começam zerados; o construtor roda em seguida, via invokespecial. */
    push_ref(f, heap_new_object(vm, cls));
    f->pc += 3;
}

/* ---------------------------------------------------------------------- */
/* Criação de arrays                                                      */
/* ---------------------------------------------------------------------- */

static int32_t array_count(Frame *f)
{
    int32_t count = pop_int(f);
    if (count < 0) {
        char msg[32];
        snprintf(msg, sizeof msg, "%ld", (long)count);
        vm_exception("java/lang/NegativeArraySizeException", msg);
    }
    return count;
}

HANDLER(op_newarray)
{
    (void)op;
    static const char *const TYPES[] = {
        [4] = "[Z", [5] = "[C", [6] = "[F", [7] = "[D",
        [8] = "[B", [9] = "[S", [10] = "[I", [11] = "[J"
    };
    push_ref(f, heap_new_array(vm, TYPES[code_u1(f, 1)], array_count(f)));
    f->pc += 2;
}

HANDLER(op_anewarray)
{
    (void)op;
    const char *component = resolve_class_name(f->method->owner, code_u2(f, 1));
    char type[512];
    /* Componente de array: "[I" -> "[[I"; classe: "Carta" -> "[LCarta;" */
    if (component[0] == '[')
        snprintf(type, sizeof type, "[%s", component);
    else
        snprintf(type, sizeof type, "[L%s;", component);
    push_ref(f, heap_new_array(vm, type, array_count(f)));
    f->pc += 3;
}

/* Cria recursivamente uma matriz: cada nível é um array de referências para o próximo. */
static Array *new_multi(VM *vm, const char *type, const int32_t *counts, int dims)
{
    Array *a = heap_new_array(vm, type, counts[0]);
    if (dims > 1)
        for (int32_t i = 0; i < counts[0]; i++)
            ((u4 *)array_elems(a))[i] = ref_of(new_multi(vm, type + 1, counts + 1, dims - 1));
    return a;
}

HANDLER(op_multianewarray)
{
    (void)op;
    const char *type = resolve_class_name(f->method->owner, code_u2(f, 1));
    int dims = code_u1(f, 3);
    int depth = 0;
    while (type[depth] == '[') depth++;
    if (dims < 1 || dims > depth) vm_fatal("VerifyError: multianewarray com %d dimensões para %s", dims, type);
    /* A primeira dimensão foi empilhada primeiro, então sai por último. */
    int32_t counts[255] = {0};
    for (int i = dims - 1; i >= 0; i--) counts[i] = array_count(f);
    push_ref(f, new_multi(vm, type, counts, dims));
    f->pc += 4;
}

HANDLER(op_arraylength)
{
    (void)op;
    const Array *a = pop_ref(vm, f);
    if (!a) vm_exception("java/lang/NullPointerException", NULL);
    push_int(f, a->length);
    f->pc += 1;
}

/* ---------------------------------------------------------------------- */
/* xaload / xastore                                                       */
/* ---------------------------------------------------------------------- */

/* Desempilha o índice e o array e confere null e os limites. */
static Array *array_access(const VM *vm, Frame *f, int32_t *index)
{
    *index = pop_int(f);
    Array *a = pop_ref(vm, f);
    if (!a) vm_exception("java/lang/NullPointerException", NULL);
    if (*index < 0 || *index >= a->length) {
        char msg[96];
        snprintf(msg, sizeof msg, "Index %ld out of bounds for length %ld", (long)*index, (long)a->length);
        vm_exception("java/lang/ArrayIndexOutOfBoundsException", msg);
    }
    return a;
}

/* iaload laload faload daload aaload baload caload saload (0x2e - 0x35) */
HANDLER(op_xaload)
{
    int32_t i;
    const Array *a = array_access(vm, f, &i);
    void *e = array_elems(a);
    switch (op) {
    case 0x2f: push_long(f, ((int64_t *)e)[i]); break;              /* long */
    case 0x31: push_double(f, ((double *)e)[i]); break;             /* double */
    case 0x33: push_int(f, ((int8_t *)e)[i]); break;                /* byte e boolean */
    case 0x34: push_int(f, ((uint16_t *)e)[i]); break;              /* char: sem sinal */
    case 0x35: push_int(f, ((int16_t *)e)[i]); break;               /* short */
    default:   push(f, ((u4 *)e)[i]); break;                        /* int, float, referência */
    }
    f->pc += 1;
}

/* iastore lastore fastore dastore aastore bastore castore sastore (0x4f - 0x56) */
HANDLER(op_xastore)
{
    int32_t i;
    switch (op) {
    case 0x50: {                                                    /* long */
        int64_t v = pop_long(f);
        ((int64_t *)array_elems(array_access(vm, f, &i)))[i] = v;
        break;
    }
    case 0x52: {                                                    /* double */
        double v = pop_double(f);
        ((double *)array_elems(array_access(vm, f, &i)))[i] = v;
        break;
    }
    default: {
        u4 v = pop(f);
        const Array *a = array_access(vm, f, &i);
        void *e = array_elems(a);
        if (op == 0x54)                                            /* byte e boolean */
            ((int8_t *)e)[i] = (int8_t)(a->type[1] == 'Z' ? (v & 1) : v);
        else if (op == 0x55 || op == 0x56)                          /* char e short */
            ((uint16_t *)e)[i] = (uint16_t)v;
        else                                                        /* int, float, referência */
            ((u4 *)e)[i] = v;
    }
    }
    f->pc += 1;
}

/* ---------------------------------------------------------------------- */
/* getfield / putfield                                                    */
/* ---------------------------------------------------------------------- */

/* Campo de instância do Fieldref da instrução. */
static const Field *instance_field(VM *vm, const Frame *f)
{
    const Field *fld = resolve_field(vm, f->method->owner, code_u2(f, 1));
    if (fld->access & ACC_STATIC)
        vm_fatal("IncompatibleClassChangeError: %s.%s é estático", fld->owner->name, fld->name);
    return fld;
}

/* Objeto do topo da pilha: null lança NullPointerException, e o campo precisa existir nele. */
static Object *field_object(const VM *vm, Frame *f, const Field *fld)
{
    Object *o = pop_ref(vm, f);
    if (!o) vm_exception("java/lang/NullPointerException", NULL);
    if (fld->offset >= o->hdr.class->instance_slots)
        vm_fatal("NoSuchFieldError: %s.%s não existe em %s", fld->owner->name, fld->name, o->hdr.class->name);
    return o;
}

HANDLER(op_getfield)
{
    (void)op;
    const Field *fld = instance_field(vm, f);
    const Object *o = field_object(vm, f, fld);
    push(f, o->fields[fld->offset]);
    if (descriptor_is_wide(fld->descriptor)) push(f, o->fields[fld->offset + 1]);
    f->pc += 3;
}

HANDLER(op_putfield)
{
    (void)op;
    const Field *fld = instance_field(vm, f);
    u4 v[2];
    int n = descriptor_is_wide(fld->descriptor) ? 2 : 1;
    for (int i = n - 1; i >= 0; i--) v[i] = pop(f);
    Object *o = field_object(vm, f, fld);
    for (int i = 0; i < n; i++) o->fields[fld->offset + i] = v[i];
    f->pc += 3;
}
