/**
 * @file method_area.c
 * @brief Área de métodos: carga das classes sob demanda, ligação (superclasse,
 *        verificação, layout dos campos, Code decodificado uma vez), inicialização
 *        (`<clinit>`) e resolução das referências do pool, guardada em cache.
 *        Também as instruções getstatic e putstatic.
 */
#include "handlers.h"
#include "constant_pool.h"
#include "opcodes.h"
#include "reader.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------- */
/* Registro e busca das classes carregadas                                */
/* ---------------------------------------------------------------------- */

void class_register(VM *vm, Class *cls)
{
    if (vm->class_count == vm->class_cap) {
        size_t cap = vm->class_cap ? vm->class_cap * 2 : 32;
        Class **p = realloc(vm->classes, cap * sizeof *p);
        if (!p) vm_fatal("OutOfMemoryError: sem memória para a área de métodos");
        vm->classes = p;
        vm->class_cap = cap;
    }
    vm->classes[vm->class_count++] = cls;
}

static Class *find_loaded(const VM *vm, const char *name)
{
    for (size_t i = 0; i < vm->class_count; i++)
        if (strcmp(vm->classes[i]->name, name) == 0) return vm->classes[i];
    return NULL;
}

/* ---------------------------------------------------------------------- */
/* Descritores                                                            */
/* ---------------------------------------------------------------------- */

/*
 * "(IJLjava/lang/String;[D)V": I ocupa 1 slot, J 2, uma referência 1 e um
 * array 1 (mesmo de long/double). O retorno de array ou objeto vira 'L'.
 */
int method_parse_descriptor(Method *m)
{
    const char *p = m->descriptor;
    u2 slots = 0;
    if (*p++ != '(') return 0;
    while (*p != ')') {
        int is_array = 0;
        while (*p == '[') {
            is_array = 1;
            p++;
        }
        if (*p == 'L') {
            const char *end = strchr(p, ';');
            if (!end) return 0;
            p = end + 1;
            slots += 1;
        } else if (*p == 'J' || *p == 'D') {
            p++;
            slots += is_array ? 1 : 2;
        } else if (*p && strchr("BCFISZ", *p)) {
            p++;
            slots += 1;
        } else {
            return 0;
        }
    }
    p++;
    m->ret = (*p == '[') ? 'L' : *p;
    m->arg_slots = slots;
    return 1;
}

/* ---------------------------------------------------------------------- */
/* Ligação                                                                */
/* ---------------------------------------------------------------------- */

/* Procura um atributo pelo nome. */
static const attribute_info *find_attribute(const ClassFile *cf, u2 count, const attribute_info *attrs,
                                            const char *name)
{
    for (u2 i = 0; i < count; i++)
        if (strcmp(cp_utf8(cf, attrs[i].attribute_name_index), name) == 0) return &attrs[i];
    return NULL;
}

/*
 * Code (JVMS §4.7.3), decodificado uma vez na carga. Os ponteiros apontam
 * para dentro do atributo, que vive junto com o ClassFile.
 */
static void decode_code(Method *m, const attribute_info *a)
{
    ByteReader r;
    br_init(&r, a->info, a->attribute_length);
    m->max_stack = br_u2(&r);
    m->max_locals = br_u2(&r);
    m->code_length = br_u4(&r);
    m->code = br_bytes(&r, m->code_length);
    m->exception_table_length = br_u2(&r);
    m->exception_table = br_bytes(&r, (size_t)m->exception_table_length * 8);
}

/* Valor inicial de um campo estático com o atributo ConstantValue. */
static void constant_value(VM *vm, Class *cls, const Field *fld, const attribute_info *a)
{
    u2 idx = (u2)((a->info[0] << 8) | a->info[1]);
    const cp_info *e = &cls->cf->constant_pool[idx];
    u4 *slot = &cls->static_fields[fld->offset];
    switch (e->tag) {
    case CONSTANT_Integer: slot[0] = (u4)cp_int_value(e); break;
    case CONSTANT_Float:   slot[0] = float_to_u4(cp_float_value(e)); break;
    case CONSTANT_Long:    long_to_u4(cp_long_value(e), &slot[0], &slot[1]); break;
    case CONSTANT_Double:  double_to_u4(cp_double_value(e), &slot[0], &slot[1]); break;
    case CONSTANT_String: {
        const cp_info *s = &cls->cf->constant_pool[e->info.String.string_index];
        slot[0] = ref_of(string_new_mutf8(vm, s->info.Utf8.bytes, s->info.Utf8.length));
        break;
    }
    default: break;
    }
}

/* ---------------------------------------------------------------------- */
/* Verificação (JVMS §4.10, etapa da ligação)                             */
/* ---------------------------------------------------------------------- */

static int32_t be32(const u1 *p)
{
    return (int32_t)(((u4)p[0] << 24) | ((u4)p[1] << 16) | ((u4)p[2] << 8) | p[3]);
}

/*
 * Tamanho em bytes da instrução no pc, pelo tipo de operando da tabela
 * OPCODES. Devolve 0 se o opcode não existe ou se um switch é inválido.
 */
static uint64_t instruction_size(const Method *m, u4 pc)
{
    const u1 *code = m->code;
    u1 op = code[pc];
    if (!OPCODES[op].mnemonic) return 0;
    switch (OPCODES[op].kind) {
    case OPK_NONE:
        return 1;
    case OPK_LOCAL: case OPK_BYTE: case OPK_CP_U1: case OPK_NEWARRAY:
        return 2;
    case OPK_SHORT: case OPK_CP_U2: case OPK_BRANCH2: case OPK_IINC:
        return 3;
    case OPK_MULTIANEWARRAY:
        return 4;
    case OPK_BRANCH4: case OPK_INVOKEINTERFACE: case OPK_INVOKEDYNAMIC:
        return 5;
    case OPK_WIDE:                                   /* wide iinc tem 6 bytes; os demais, 4 */
        return (pc + 1 < m->code_length && code[pc + 1] == 0x84) ? 6 : 4;
    case OPK_TABLESWITCH:
    case OPK_LOOKUPSWITCH: {
        /* Padding até múltiplo de 4, depois default e (low, high) ou npairs. */
        u4 base = pc + 1 + (3 - pc % 4);
        if ((uint64_t)base + 12 > m->code_length) return 0;
        if (op == 0xaa) {
            int64_t low = be32(code + base + 4), high = be32(code + base + 8);
            if (high < low) return 0;
            return (base - pc) + 12 + 4 * (uint64_t)(high - low + 1);
        }
        int32_t npairs = be32(code + base + 4);
        if (npairs < 0) return 0;
        return (base - pc) + 8 + 8 * (uint64_t)npairs;
    }
    }
    return 0;
}

/*
 * Verificação, como no projeto anterior: os metadados da classe (só
 * java/lang/Object não tem superclasse, a superclasse de uma interface é
 * java/lang/Object e ninguém herda de uma classe final) e o bytecode de cada
 * método (tamanho do código, cada instrução inteira dentro do código e a
 * tabela de exceções apontando para dentro do código).
 */
static void verify_class(const Class *cls)
{
    const ClassFile *cf = cls->cf;
    if (cf->super_class == 0) {
        if (strcmp(cls->name, "java/lang/Object") != 0) vm_fatal("VerifyError: %s não tem superclasse", cls->name);
    } else if ((cls->access & ACC_INTERFACE) && strcmp(cls->super->name, "java/lang/Object") != 0) {
        vm_fatal("VerifyError: a interface %s deve ter java/lang/Object como superclasse", cls->name);
    } else if (cls->super->access & ACC_FINAL) {
        vm_fatal("VerifyError: %s não pode herdar da classe final %s", cls->name, cls->super->name);
    }

    for (u2 i = 0; i < cls->methods_count; i++) {
        const Method *m = &cls->methods[i];
        if (m->access & (ACC_ABSTRACT | ACC_NATIVE)) continue;    /* sem Code */
        if (!m->code || m->code_length == 0 || m->code_length >= 65536 ||
            (m->exception_table_length > 0 && !m->exception_table))
            vm_fatal("VerifyError: código inválido em %s.%s", cls->name, m->name);

        for (u4 pc = 0; pc < m->code_length;) {
            uint64_t size = instruction_size(m, pc);
            if (size == 0 || pc + size > m->code_length)
                vm_fatal("VerifyError: instrução inválida ou fora do código em %s.%s, pc %u", cls->name, m->name,
                         (unsigned)pc);
            pc += (u4)size;
        }

        const u1 *e = m->exception_table;
        for (u2 k = 0; k < m->exception_table_length; k++, e += 8) {
            u4 start = (u4)((e[0] << 8) | e[1]), end = (u4)((e[2] << 8) | e[3]);
            u4 handler = (u4)((e[4] << 8) | e[5]);
            if (start >= end || end > m->code_length || handler >= m->code_length)
                vm_fatal("VerifyError: tabela de exceções aponta para fora do código em %s.%s", cls->name, m->name);
        }
    }
}

/*
 * Carrega a superclasse e as interfaces, calcula o layout dos campos (os de
 * instância continuam a numeração da superclasse, então um campo herdado tem
 * a mesma posição em todas as subclasses; long e double ocupam duas posições)
 * e prepara os métodos.
 */
static void link_class(VM *vm, Class *cls)
{
    ClassFile *cf = cls->cf;

    if (cf->super_class != 0) cls->super = class_load(vm, cp_class_name(cf, cf->super_class));

    if (cf->interfaces_count > 0) {
        cls->interfaces = calloc(cf->interfaces_count, sizeof *cls->interfaces);
        if (!cls->interfaces) vm_fatal("OutOfMemoryError");
        cls->interfaces_count = cf->interfaces_count;
        for (u2 i = 0; i < cf->interfaces_count; i++)
            cls->interfaces[i] = class_load(vm, cp_class_name(cf, cf->interfaces[i]));
    }

    /* Campos */
    cls->fields = calloc(cf->fields_count + 1u, sizeof *cls->fields);
    if (!cls->fields) vm_fatal("OutOfMemoryError");
    cls->fields_count = cf->fields_count;
    u2 next_instance = cls->super ? cls->super->instance_slots : 0;
    u2 next_static = 0;
    for (u2 i = 0; i < cf->fields_count; i++) {
        Field *fld = &cls->fields[i];
        fld->name = cp_utf8(cf, cf->fields[i].name_index);
        fld->descriptor = cp_utf8(cf, cf->fields[i].descriptor_index);
        fld->access = cf->fields[i].access_flags;
        fld->owner = cls;
        u2 size = descriptor_is_wide(fld->descriptor) ? 2 : 1;
        if (fld->access & ACC_STATIC) {
            fld->offset = next_static;
            next_static += size;
        } else {
            fld->offset = next_instance;
            next_instance += size;
        }
    }
    cls->instance_slots = next_instance;
    cls->static_fields = calloc(next_static + 1u, sizeof(u4));
    if (!cls->static_fields) vm_fatal("OutOfMemoryError");
    for (u2 i = 0; i < cf->fields_count; i++) {
        if (!(cls->fields[i].access & ACC_STATIC)) continue;
        const attribute_info *a = find_attribute(cf, cf->fields[i].attributes_count, cf->fields[i].attributes,
                                                 "ConstantValue");
        if (a) constant_value(vm, cls, &cls->fields[i], a);
    }

    /* Métodos */
    cls->methods = calloc(cf->methods_count + 1u, sizeof *cls->methods);
    if (!cls->methods) vm_fatal("OutOfMemoryError");
    cls->methods_count = cf->methods_count;
    for (u2 i = 0; i < cf->methods_count; i++) {
        Method *m = &cls->methods[i];
        const member_info *mi = &cf->methods[i];
        m->name = cp_utf8(cf, mi->name_index);
        m->descriptor = cp_utf8(cf, mi->descriptor_index);
        m->access = mi->access_flags;
        m->owner = cls;
        if (!method_parse_descriptor(m))
            vm_fatal("descritor inválido %s em %s.%s", m->descriptor, cls->name, m->name);
        const attribute_info *code = find_attribute(cf, mi->attributes_count, mi->attributes, "Code");
        if (code) decode_code(m, code);    /* métodos abstratos não têm Code */
    }

    verify_class(cls);

    cls->resolved = calloc(cf->constant_pool_count, sizeof *cls->resolved);
    if (!cls->resolved) vm_fatal("OutOfMemoryError");
    cls->state = CLASS_LINKED;
}

/* ---------------------------------------------------------------------- */
/* Carga                                                                  */
/* ---------------------------------------------------------------------- */

static Class *load_from_file(VM *vm, const char *name)
{
    size_t len = strlen(vm->classpath) + strlen(name) + 8;
    char *path = malloc(len);
    if (!path) vm_fatal("OutOfMemoryError");
    snprintf(path, len, "%s/%s.class", vm->classpath, name);

    char err[512];
    ClassFile *cf = classfile_load(path, err, sizeof err);
    free(path);
    if (!cf) vm_fatal("NoClassDefFoundError: %s (%s)", name, err);

    /* O arquivo X.class precisa conter a classe X. */
    if (strcmp(cp_class_name(cf, cf->this_class), name) != 0) {
        char actual[256];
        snprintf(actual, sizeof actual, "%s", cp_class_name(cf, cf->this_class));
        classfile_free(cf);
        vm_fatal("NoClassDefFoundError: %s (nome errado: %s)", name, actual);
    }

    Class *cls = calloc(1, sizeof *cls);
    if (!cls) {
        classfile_free(cf);
        vm_fatal("OutOfMemoryError");
    }
    cls->name = cp_class_name(cf, cf->this_class);
    cls->cf = cf;
    cls->access = cf->access_flags;
    cls->state = CLASS_LOADED;
    /* Registrada antes da ligação: se algo falhar, classes_free_all a libera. */
    class_register(vm, cls);
    link_class(vm, cls);
    return cls;
}

Class *class_load(VM *vm, const char *name)
{
    Class *cls = find_loaded(vm, name);
    if (cls) return cls;

    /* A biblioteca Java (java/...) é simulada em C (native.c). */
    if (strncmp(name, "java/", 5) == 0) {
        cls = native_define_class(vm, name);
        if (!cls) vm_fatal("NoClassDefFoundError: %s (classe da biblioteca Java não simulada)", name);
        return cls;
    }
    return load_from_file(vm, name);
}

/* ---------------------------------------------------------------------- */
/* Inicialização                                                          */
/* ---------------------------------------------------------------------- */

static Method *own_method(const Class *cls, const char *name, const char *descriptor)
{
    for (u2 i = 0; i < cls->methods_count; i++)
        if (strcmp(cls->methods[i].name, name) == 0 && strcmp(cls->methods[i].descriptor, descriptor) == 0)
            return &cls->methods[i];
    return NULL;
}

/*
 * Sobe a hierarquia a partir de `cls` empilhando o <clinit> de cada classe
 * ainda não inicializada. Como cada frame novo fica acima do anterior, o da
 * superclasse roda primeiro, como a JVMS exige. O retorno do <clinit> marca a
 * classe como inicializada (op_return, em frames.c).
 */
int class_initialize(VM *vm, Class *cls)
{
    int pushed = 0;
    for (Class *c = cls; c && c->state < CLASS_INITIALIZING; c = c->super) {
        c->state = CLASS_INITIALIZING;
        Method *clinit = own_method(c, "<clinit>", "()V");
        if (!clinit) {
            c->state = CLASS_INITIALIZED;
            continue;
        }
        frame_push(vm, clinit, FRAME_CLINIT, 0);
        pushed = 1;
    }
    return !pushed;
}

/* ---------------------------------------------------------------------- */
/* Busca de métodos e campos                                              */
/* ---------------------------------------------------------------------- */

Method *class_find_method(const Class *cls, const char *name, const char *descriptor)
{
    for (const Class *c = cls; c; c = c->super) {
        Method *m = own_method(c, name, descriptor);
        if (m) return m;
    }
    /* Métodos das interfaces (default ou abstratos). */
    for (const Class *c = cls; c; c = c->super)
        for (u2 i = 0; i < c->interfaces_count; i++) {
            Method *m = class_find_method(c->interfaces[i], name, descriptor);
            if (m) return m;
        }
    return NULL;
}

/* JVMS §5.4.3.2: a própria classe, depois as interfaces, depois a superclasse. */
static Field *class_find_field(const Class *cls, const char *name, const char *descriptor)
{
    for (const Class *c = cls; c; c = c->super) {
        for (u2 i = 0; i < c->fields_count; i++)
            if (strcmp(c->fields[i].name, name) == 0 && strcmp(c->fields[i].descriptor, descriptor) == 0)
                return &c->fields[i];
        for (u2 i = 0; i < c->interfaces_count; i++) {
            Field *f = class_find_field(c->interfaces[i], name, descriptor);
            if (f) return f;
        }
    }
    return NULL;
}

int class_is_subclass(const Class *cls, const Class *target)
{
    for (const Class *c = cls; c; c = c->super) {
        if (c == target) return 1;
        for (u2 i = 0; i < c->interfaces_count; i++)
            if (class_is_subclass(c->interfaces[i], target)) return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------------- */
/* Resolução do pool (com cache em cls->resolved)                         */
/* ---------------------------------------------------------------------- */

const char *resolve_class_name(const Class *from, u2 idx)
{
    return cp_class_name(from->cf, idx);
}

Class *resolve_class(VM *vm, Class *from, u2 idx)
{
    if (!from->resolved[idx]) from->resolved[idx] = class_load(vm, resolve_class_name(from, idx));
    return from->resolved[idx];
}

/* Field/Method/InterfaceMethodref: nome da classe, do membro e o descritor. */
static void ref_parts(const Class *from, u2 idx, const char **cls, const char **name, const char **descriptor)
{
    const cp_info *e = &from->cf->constant_pool[idx];
    const cp_info *nat = &from->cf->constant_pool[e->info.Ref.name_and_type_index];
    *cls = cp_class_name(from->cf, e->info.Ref.class_index);
    *name = cp_utf8(from->cf, nat->info.NameAndType.name_index);
    *descriptor = cp_utf8(from->cf, nat->info.NameAndType.descriptor_index);
}

Field *resolve_field(VM *vm, Class *from, u2 idx)
{
    if (from->resolved[idx]) return from->resolved[idx];
    const char *cls_name, *name, *descriptor;
    ref_parts(from, idx, &cls_name, &name, &descriptor);
    Field *fld = class_find_field(class_load(vm, cls_name), name, descriptor);
    if (!fld) vm_fatal("NoSuchFieldError: %s.%s %s", cls_name, name, descriptor);
    from->resolved[idx] = fld;
    return fld;
}

Method *resolve_method(VM *vm, Class *from, u2 idx)
{
    if (from->resolved[idx]) return from->resolved[idx];
    const char *cls_name, *name, *descriptor;
    ref_parts(from, idx, &cls_name, &name, &descriptor);
    /* Métodos chamados em arrays (ex.: clone) são os de java/lang/Object. */
    const Class *cls = class_load(vm, cls_name[0] == '[' ? "java/lang/Object" : cls_name);
    Method *m = class_find_method(cls, name, descriptor);
    if (!m) vm_fatal("NoSuchMethodError: %s.%s%s", cls_name, name, descriptor);
    from->resolved[idx] = m;
    return m;
}

/* ---------------------------------------------------------------------- */
/* getstatic / putstatic                                                  */
/* ---------------------------------------------------------------------- */

HANDLER(op_getstatic)
{
    (void)op;
    const Field *fld = resolve_field(vm, f->method->owner, code_u2(f, 1));
    if (!class_initialize(vm, fld->owner)) return;   /* reexecuta depois do <clinit> */
    const u4 *slot = &fld->owner->static_fields[fld->offset];
    push(f, slot[0]);
    if (descriptor_is_wide(fld->descriptor)) push(f, slot[1]);
    f->pc += 3;
}

HANDLER(op_putstatic)
{
    (void)op;
    const Field *fld = resolve_field(vm, f->method->owner, code_u2(f, 1));
    if (!class_initialize(vm, fld->owner)) return;
    u4 *slot = &fld->owner->static_fields[fld->offset];
    if (descriptor_is_wide(fld->descriptor)) slot[1] = pop(f);
    slot[0] = pop(f);
    f->pc += 3;
}

/* ---------------------------------------------------------------------- */
/* Liberação                                                              */
/* ---------------------------------------------------------------------- */

void classes_free_all(VM *vm)
{
    for (size_t i = 0; i < vm->class_count; i++) {
        Class *c = vm->classes[i];
        free(c->interfaces);
        free(c->methods);
        free(c->fields);
        free(c->static_fields);
        free(c->resolved);
        classfile_free(c->cf);
        free(c);
    }
    free(vm->classes);
    vm->classes = NULL;
    vm->class_count = vm->class_cap = 0;
}
