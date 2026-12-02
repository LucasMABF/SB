/**
 * @file heap.c
 * @brief Heap: criação de objetos e arrays e as instruções que os manipulam
 *        (new, newarray, anewarray, multianewarray, arraylength, getfield,
 *        putfield, xaload e xastore).
 *
 * Tudo é criado com calloc (os campos e elementos já começam zerados, como a
 * JVMS exige) e ligado na lista vm->heap. Não há coletor de lixo: a lista é
 * liberada inteira no fim da execução.
 *
 * O endereço de cada alocação também vai para uma tabela hash (vm->objects),
 * usada por heap_check_ref para conferir se uma referência é um objeto de
 * verdade antes de usá-la.
 */
#include "handlers.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------- */
/* Registro das alocações (tabela hash com endereçamento aberto)          */
/* ---------------------------------------------------------------------- */

static size_t hash_ref(const void *p, size_t cap)
{
    uint64_t h = (uint64_t)(uintptr_t)p;
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdull;
    h ^= h >> 33;
    return (size_t)(h & (cap - 1));   /* cap é potência de 2 */
}

static void registry_insert(const void **table, size_t cap, const void *p)
{
    size_t i = hash_ref(p, cap);
    while (table[i]) i = (i + 1) & (cap - 1);
    table[i] = p;
}

static void registry_add(VM *vm, const void *p)
{
    if ((vm->objects_count + 1) * 2 > vm->objects_cap) {
        size_t cap = vm->objects_cap ? vm->objects_cap * 2 : 1024;
        const void **table = calloc(cap, sizeof *table);
        if (!table) vm_fatal("OutOfMemoryError: sem memória para o registro do heap");
        for (size_t i = 0; i < vm->objects_cap; i++)
            if (vm->objects[i]) registry_insert(table, cap, vm->objects[i]);
        free(vm->objects);
        vm->objects = table;
        vm->objects_cap = cap;
    }
    registry_insert(vm->objects, vm->objects_cap, p);
    vm->objects_count++;
}

void heap_check_ref(const VM *vm, const void *ref)
{
    if (!ref) return;
    if (vm->objects_cap > 0)
        for (size_t i = hash_ref(ref, vm->objects_cap); vm->objects[i]; i = (i + 1) & (vm->objects_cap - 1))
            if (vm->objects[i] == ref) return;
    vm_fatal("VerifyError: um valor que não é referência foi usado como objeto (bytecode inválido)");
}

static void heap_link(VM *vm, ObjectHeader *h)
{
    h->next_alloc = vm->heap;
    vm->heap = h;
    registry_add(vm, h);
}

Object *heap_new_object(VM *vm, Class *cls)
{
    Object *o = calloc(1, sizeof(Object) + (size_t)cls->instance_slots * sizeof(Slot));
    if (!o) vm_fatal("OutOfMemoryError: não foi possível criar um objeto de %s", cls->name);
    o->hdr.class = cls;
    o->hdr.kind = KIND_OBJECT;
    heap_link(vm, &o->hdr);
    return o;
}

/* Tamanho real de cada elemento, pelo descritor do array ("[I" -> 4). */
static u1 element_size(const char *type)
{
    switch (type[1]) {
    case 'Z': case 'B': return 1;
    case 'C': case 'S': return 2;
    case 'I': case 'F': return 4;
    case 'J': case 'D': return 8;
    default:            return (u1)sizeof(void *);   /* referência: "[L...;" ou "[[..." */
    }
}

Array *heap_new_array(VM *vm, const char *type, int32_t length)
{
    Class *object = class_load(vm, "java/lang/Object");
    const char *interned = vm_intern(vm, type);
    u1 size = element_size(type);
    if ((size_t)length > (SIZE_MAX - sizeof(Array)) / size)
        vm_fatal("OutOfMemoryError: array de %ld elementos", (long)length);
    Array *a = calloc(1, sizeof(Array) + (size_t)length * size);
    if (!a) vm_fatal("OutOfMemoryError: não foi possível criar um array %s de %ld elementos", type, (long)length);
    a->hdr.class = object;
    a->hdr.kind = KIND_ARRAY;
    a->length = length;
    a->type = interned;
    a->elem_size = size;
    heap_link(vm, &a->hdr);
    return a;
}

void heap_free_all(VM *vm)
{
    ObjectHeader *h = vm->heap;
    while (h) {
        ObjectHeader *next = h->next_alloc;
        free(h);
        h = next;
    }
    vm->heap = NULL;
    free(vm->objects);
    vm->objects = NULL;
    vm->objects_count = vm->objects_cap = 0;
}

/* ---------------------------------------------------------------------- */
/* new                                                                    */
/* ---------------------------------------------------------------------- */

HANDLER(op_new)
{
    (void)op;
    Class *cls = resolve_class(vm, f->method->owner, code_u2(f, 1));
    if (cls->access & (ACC_INTERFACE | ACC_ABSTRACT))
        vm_fatal("InstantiationError: %s", cls->name);
    if (!class_initialize(vm, cls)) return;   /* reexecuta depois do <clinit> */
    /* Os campos começam zerados; o construtor roda em seguida, via invokespecial. */
    push_ref(f, heap_new_object(vm, cls));
    f->pc += 3;
}

/* ---------------------------------------------------------------------- */
/* Criação de arrays                                                      */
/* ---------------------------------------------------------------------- */

static void throw_negative_size(VM *vm, int32_t count)
{
    char msg[32];
    snprintf(msg, sizeof msg, "%ld", (long)count);
    vm_throw_new(vm, "java/lang/NegativeArraySizeException", msg);
}

HANDLER(op_newarray)
{
    (void)op;
    static const char *const TYPES[] = {
        [4] = "[Z", [5] = "[C", [6] = "[F", [7] = "[D",
        [8] = "[B", [9] = "[S", [10] = "[I", [11] = "[J"
    };
    u1 atype = code_u1(f, 1);
    if (atype < 4 || atype > 11) vm_fatal("VerifyError: newarray com atype %u inválido", atype);
    int32_t count = pop_int(f);
    if (count < 0) {
        throw_negative_size(vm, count);
        return;
    }
    push_ref(f, heap_new_array(vm, TYPES[atype], count));
    f->pc += 2;
}

HANDLER(op_anewarray)
{
    (void)op;
    const char *component = resolve_class_name(f->method->owner, code_u2(f, 1));
    char type[512];
    /* Componente de array: "[I" -> "[[I"; classe: "Carta" -> "[LCarta;" */
    int n = component[0] == '[' ? snprintf(type, sizeof type, "[%s", component)
                                : snprintf(type, sizeof type, "[L%s;", component);
    if (n < 0 || (size_t)n >= sizeof type) vm_fatal("nome de classe longo demais: %s", component);
    int32_t count = pop_int(f);
    if (count < 0) {
        throw_negative_size(vm, count);
        return;
    }
    push_ref(f, heap_new_array(vm, type, count));
    f->pc += 3;
}

/* Cria recursivamente uma matriz: cada nível é um array de referências para o próximo. */
static Array *new_multi(VM *vm, const char *type, const int32_t *counts, int dims)
{
    Array *a = heap_new_array(vm, type, counts[0]);
    if (dims > 1)
        for (int32_t i = 0; i < counts[0]; i++)
            ((Array **)array_elems(a))[i] = new_multi(vm, type + 1, counts + 1, dims - 1);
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
    int32_t counts[255];
    for (int i = dims - 1; i >= 0; i--) counts[i] = pop_int(f);
    for (int i = 0; i < dims; i++)
        if (counts[i] < 0) {
            throw_negative_size(vm, counts[i]);
            return;
        }
    push_ref(f, new_multi(vm, type, counts, dims));
    f->pc += 4;
}

HANDLER(op_arraylength)
{
    (void)op;
    ObjectHeader *ref = pop_ref(f);
    heap_check_ref(vm, ref);
    if (!ref) {
        vm_throw_new(vm, "java/lang/NullPointerException", "arraylength de um array null");
        return;
    }
    if (ref->kind != KIND_ARRAY) vm_fatal("VerifyError: arraylength de algo que não é array");
    push_int(f, ((Array *)ref)->length);
    f->pc += 1;
}

/* ---------------------------------------------------------------------- */
/* xaload / xastore                                                       */
/* ---------------------------------------------------------------------- */

/*
 * Tipo de elemento que cada instrução aceita, indexado por (op - base):
 * i l f d a b c s. "b" vale para byte[] e boolean[]; "a" para "[L" e "[[".
 */
static int element_matches(const Array *a, int which)
{
    static const char TYPES[] = "IJFDaBCS";
    char t = a->type[1];
    if (TYPES[which] == 'a') return t == 'L' || t == '[';
    if (TYPES[which] == 'B') return t == 'B' || t == 'Z';
    return t == TYPES[which];
}

/*
 * Desempilha o índice e o array e confere null, limites e o tipo do elemento.
 * Devolve NULL se lançou exceção.
 */
static Array *array_access(VM *vm, Frame *f, int which, int32_t *index)
{
    *index = pop_int(f);
    ObjectHeader *ref = pop_ref(f);
    heap_check_ref(vm, ref);
    if (!ref) {
        vm_throw_new(vm, "java/lang/NullPointerException", "acesso a um array null");
        return NULL;
    }
    Array *a = (Array *)ref;
    if (ref->kind != KIND_ARRAY || !element_matches(a, which))
        vm_fatal("VerifyError: instrução de array incompatível com %s", ref->kind == KIND_ARRAY ? a->type : "objeto");
    if (*index < 0 || *index >= a->length) {
        char msg[96];
        snprintf(msg, sizeof msg, "Index %ld out of bounds for length %ld", (long)*index, (long)a->length);
        vm_throw_new(vm, "java/lang/ArrayIndexOutOfBoundsException", msg);
        return NULL;
    }
    return a;
}

/* iaload laload faload daload aaload baload caload saload (0x2e - 0x35) */
HANDLER(op_xaload)
{
    int32_t i;
    const Array *a = array_access(vm, f, op - 0x2e, &i);
    if (!a) return;
    switch (op) {
    case 0x2e: push_int(f, ((int32_t *)array_elems(a))[i]); break;
    case 0x2f: push_long(f, ((int64_t *)array_elems(a))[i]); break;
    case 0x30: push_float(f, ((float *)array_elems(a))[i]); break;
    case 0x31: push_double(f, ((double *)array_elems(a))[i]); break;
    case 0x32: push_ref(f, ((void **)array_elems(a))[i]); break;
    case 0x33: push_int(f, ((int8_t *)array_elems(a))[i]); break;    /* byte e boolean */
    case 0x34: push_int(f, ((uint16_t *)array_elems(a))[i]); break;  /* char: sem sinal */
    default:   push_int(f, ((int16_t *)array_elems(a))[i]); break;   /* short */
    }
    f->pc += 1;
}

/* iastore lastore fastore dastore aastore bastore castore sastore (0x4f - 0x56) */
HANDLER(op_xastore)
{
    if (op == 0x50 || op == 0x52) pop(f);   /* long/double: o slot vazio fica no topo */
    Slot v = pop(f);
    int32_t i;
    const Array *a = array_access(vm, f, op - 0x4f, &i);
    if (!a) return;
    switch (op) {
    case 0x4f: ((int32_t *)array_elems(a))[i] = v.i; break;
    case 0x50: ((int64_t *)array_elems(a))[i] = v.l; break;
    case 0x51: ((float *)array_elems(a))[i] = v.f; break;
    case 0x52: ((double *)array_elems(a))[i] = v.d; break;
    case 0x53:
        /* O valor precisa ser compatível com o tipo do array (ArrayStoreException). */
        heap_check_ref(vm, v.ref);
        if (v.ref) {
            const char *component = a->type + 1;
            char name[512];
            if (component[0] == 'L') {
                snprintf(name, sizeof name, "%.*s", (int)strlen(component) - 2, component + 1);
                component = name;
            }
            if (!instance_of(vm, v.ref, component)) {
                vm_throw_new(vm, "java/lang/ArrayStoreException", component);
                return;
            }
        }
        ((void **)array_elems(a))[i] = v.ref;
        break;
    case 0x54:
        /* boolean[] guarda só o bit menos significativo (JVMS bastore) */
        ((int8_t *)array_elems(a))[i] = (int8_t)(a->type[1] == 'Z' ? (v.i & 1) : (((v.i & 0xFF) ^ 0x80) - 0x80));
        break;
    case 0x55: ((uint16_t *)array_elems(a))[i] = (uint16_t)(v.i & 0xFFFF); break;
    default:   ((int16_t *)array_elems(a))[i] = (int16_t)(((v.i & 0xFFFF) ^ 0x8000) - 0x8000); break;
    }
    f->pc += 1;
}

/* ---------------------------------------------------------------------- */
/* getfield / putfield                                                    */
/* ---------------------------------------------------------------------- */

static Field *instance_field(VM *vm, Frame *f)
{
    Field *fld = resolve_field(vm, f->method->owner, code_u2(f, 1));
    if (fld->access & ACC_STATIC)
        vm_fatal("IncompatibleClassChangeError: %s.%s é estático", fld->owner->name, fld->name);
    return fld;
}

/* Testa a referência: null lança NullPointerException (devolve NULL). */
static Object *field_object(VM *vm, ObjectHeader *ref, const Field *fld)
{
    heap_check_ref(vm, ref);
    if (!ref) {
        char msg[300];
        snprintf(msg, sizeof msg, "acesso ao campo %s de um objeto null", fld->name);
        vm_throw_new(vm, "java/lang/NullPointerException", msg);
        return NULL;
    }
    if (ref->kind != KIND_OBJECT || fld->offset >= ref->class->instance_slots)
        vm_fatal("VerifyError: campo %s.%s acessado em um objeto de outro tipo", fld->owner->name, fld->name);
    return (Object *)ref;
}

HANDLER(op_getfield)
{
    (void)op;
    const Field *fld = instance_field(vm, f);
    Object *o = field_object(vm, pop_ref(f), fld);
    if (!o) return;
    push(f, o->fields[fld->offset]);
    if (descriptor_is_wide(fld->descriptor)) push(f, (Slot){0});
    f->pc += 3;
}

HANDLER(op_putfield)
{
    (void)op;
    const Field *fld = instance_field(vm, f);
    if (descriptor_is_wide(fld->descriptor)) pop(f);
    Slot v = pop(f);
    Object *o = field_object(vm, pop_ref(f), fld);
    if (!o) return;
    o->fields[fld->offset] = v;
    f->pc += 3;
}
