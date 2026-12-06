/**
 * @file method_area.c
 * @brief Área de métodos: carga das classes sob demanda, ligação (superclasse,
 *        layout dos campos, Code decodificado uma vez), inicialização
 *        (`<clinit>`) e resolução das referências do pool, guardada em cache.
 *        Também as instruções getstatic e putstatic.
 */
#include "handlers.h"
#include "constant_pool.h"
#include "reader.h"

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
    if (!m->ret || !strchr("VBCDFIJLSZ", m->ret)) return 0;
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
static void decode_code(const Class *cls, Method *m, const attribute_info *a)
{
    ByteReader r;
    br_init(&r, a->info, a->attribute_length);
    m->max_stack = br_u2(&r);
    m->max_locals = br_u2(&r);
    m->code_length = br_u4(&r);
    m->code = br_bytes(&r, m->code_length);
    m->exception_table_length = br_u2(&r);
    m->exception_table = br_bytes(&r, (size_t)m->exception_table_length * 8);

    u2 count = br_u2(&r);
    for (u2 i = 0; i < count && br_ok(&r); i++) {
        u2 name = br_u2(&r);
        u4 len = br_u4(&r);
        const u1 *info = br_bytes(&r, len);
        if (info && len >= 2 && strcmp(cp_utf8(cls->cf, name), "LineNumberTable") == 0) {
            u2 n = (u2)((info[0] << 8) | info[1]);
            if (2 + (u4)n * 4 <= len) {
                m->line_count = n;
                m->line_numbers = info + 2;
            }
        }
    }

    u4 args = m->arg_slots + ((m->access & ACC_STATIC) ? 0u : 1u);
    if (!br_ok(&r) || m->code_length == 0 || m->max_locals < args)
        vm_fatal("ClassFormatError: atributo Code inválido em %s.%s%s", cls->name, m->name, m->descriptor);
}

/* Valor inicial de um campo estático com o atributo ConstantValue. */
static void constant_value(VM *vm, Class *cls, const Field *fld, const attribute_info *a)
{
    if (a->attribute_length != 2) return;
    u2 idx = (u2)((a->info[0] << 8) | a->info[1]);
    const cp_info *e = cp_get(cls->cf, idx, 0);
    if (!e) return;
    Slot *slot = &cls->static_fields[fld->offset];
    switch (e->tag) {
    case CONSTANT_Integer: slot->i = cp_int_value(e); break;
    case CONSTANT_Float:   slot->f = cp_float_value(e); break;
    case CONSTANT_Long:    slot->l = cp_long_value(e); break;
    case CONSTANT_Double:  slot->d = cp_double_value(e); break;
    case CONSTANT_String: {
        const cp_info *s = cp_get(cls->cf, e->info.String.string_index, CONSTANT_Utf8);
        if (s) slot->ref = string_new_mutf8(vm, s->info.Utf8.bytes, s->info.Utf8.length);
        break;
    }
    default: break;
    }
}

/*
 * Carrega a superclasse e as interfaces, calcula o layout dos campos (os de
 * instância continuam a numeração da superclasse, então um campo herdado tem
 * a mesma posição em todas as subclasses) e prepara os métodos.
 */
static void link_class(VM *vm, Class *cls)
{
    ClassFile *cf = cls->cf;

    if (cf->super_class == 0) {
        if (strcmp(cls->name, "java/lang/Object") != 0)
            vm_fatal("ClassFormatError: %s não tem superclasse", cls->name);
    } else {
        cls->super = class_load(vm, cp_class_name(cf, cf->super_class));
        if (cls->super->state == CLASS_LOADED)
            vm_fatal("ClassCircularityError: %s", cls->name);
        if (cls->super->access & ACC_INTERFACE)
            vm_fatal("IncompatibleClassChangeError: %s herda da interface %s", cls->name, cls->super->name);
        if (cls->super->access & ACC_FINAL)
            vm_fatal("VerifyError: %s herda da classe final %s", cls->name, cls->super->name);
    }

    if (cf->interfaces_count > 0) {
        cls->interfaces = calloc(cf->interfaces_count, sizeof *cls->interfaces);
        if (!cls->interfaces) vm_fatal("OutOfMemoryError");
        cls->interfaces_count = cf->interfaces_count;
        for (u2 i = 0; i < cf->interfaces_count; i++) {
            cls->interfaces[i] = class_load(vm, cp_class_name(cf, cf->interfaces[i]));
            if (cls->interfaces[i]->state == CLASS_LOADED)
                vm_fatal("ClassCircularityError: %s", cls->name);
        }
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
        fld->offset = (fld->access & ACC_STATIC) ? next_static++ : next_instance++;
    }
    cls->instance_slots = next_instance;
    cls->static_count = next_static;
    cls->static_fields = calloc(next_static + 1u, sizeof(Slot));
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
            vm_fatal("ClassFormatError: descritor inválido %s em %s.%s", m->descriptor, cls->name, m->name);
        if (m->access & (ACC_ABSTRACT | ACC_NATIVE)) continue;  /* sem Code */
        const attribute_info *code = find_attribute(cf, mi->attributes_count, mi->attributes, "Code");
        if (!code) vm_fatal("ClassFormatError: %s.%s não tem o atributo Code", cls->name, m->name);
        decode_code(cls, m, code);
    }

    const attribute_info *src = find_attribute(cf, cf->attributes_count, cf->attributes, "SourceFile");
    if (src && src->attribute_length == 2)
        cls->source_file = cp_utf8(cf, (u2)((src->info[0] << 8) | src->info[1]));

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
    if (name[0] == '[') vm_fatal("tentativa de carregar o tipo de array %s como classe", name);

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
        if (!frame_push(vm, clinit, FRAME_CLINIT, 0)) vm_fatal("StackOverflowError ao inicializar %s", c->name);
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

const char *resolve_class_name(Class *from, u2 idx)
{
    const cp_info *e = cp_get(from->cf, idx, CONSTANT_Class);
    if (!e) vm_fatal("VerifyError: #%u do pool de %s não é uma classe", idx, from->name);
    return cp_utf8(from->cf, e->info.Class.name_index);
}

Class *resolve_class(VM *vm, Class *from, u2 idx)
{
    const char *name = resolve_class_name(from, idx);
    if (from->resolved[idx]) return from->resolved[idx];
    Class *cls = class_load(vm, name);
    from->resolved[idx] = cls;
    return cls;
}

/* Field/Method/InterfaceMethodref: nome da classe, do membro e o descritor. */
static void ref_parts(const Class *from, u2 idx, int want_method,
                      const char **cls, const char **name, const char **descriptor)
{
    const cp_info *e = cp_get(from->cf, idx, 0);
    int ok = e && (want_method ? (e->tag == CONSTANT_Methodref || e->tag == CONSTANT_InterfaceMethodref)
                               : e->tag == CONSTANT_Fieldref);
    const cp_info *nat = ok ? cp_get(from->cf, e->info.Ref.name_and_type_index, CONSTANT_NameAndType) : NULL;
    if (!nat)
        vm_fatal("VerifyError: #%u do pool de %s não é um %s", idx, from->name, want_method ? "Methodref" : "Fieldref");
    *cls = cp_class_name(from->cf, e->info.Ref.class_index);
    *name = cp_utf8(from->cf, nat->info.NameAndType.name_index);
    *descriptor = cp_utf8(from->cf, nat->info.NameAndType.descriptor_index);
}

Field *resolve_field(VM *vm, Class *from, u2 idx)
{
    if (idx < from->cf->constant_pool_count && from->resolved[idx]) return from->resolved[idx];
    const char *cls_name, *name, *descriptor;
    ref_parts(from, idx, 0, &cls_name, &name, &descriptor);
    Field *fld = class_find_field(class_load(vm, cls_name), name, descriptor);
    if (!fld) vm_fatal("NoSuchFieldError: %s.%s %s", cls_name, name, descriptor);
    from->resolved[idx] = fld;
    return fld;
}

Method *resolve_method(VM *vm, Class *from, u2 idx)
{
    if (idx < from->cf->constant_pool_count && from->resolved[idx]) return from->resolved[idx];
    const char *cls_name, *name, *descriptor;
    ref_parts(from, idx, 1, &cls_name, &name, &descriptor);
    /* Métodos chamados em arrays (ex.: hashCode) são os de java/lang/Object. */
    const Class *cls = class_load(vm, cls_name[0] == '[' ? "java/lang/Object" : cls_name);
    Method *m = class_find_method(cls, name, descriptor);
    if (!m) vm_fatal("NoSuchMethodError: %s.%s%s", cls_name, name, descriptor);
    from->resolved[idx] = m;
    return m;
}

/* ---------------------------------------------------------------------- */
/* getstatic / putstatic                                                  */
/* ---------------------------------------------------------------------- */

static Field *static_field(VM *vm, Frame *f)
{
    Field *fld = resolve_field(vm, f->method->owner, code_u2(f, 1));
    if (!(fld->access & ACC_STATIC))
        vm_fatal("IncompatibleClassChangeError: %s.%s não é estático", fld->owner->name, fld->name);
    return fld;
}

HANDLER(op_getstatic)
{
    (void)op;
    Field *fld = static_field(vm, f);
    if (!class_initialize(vm, fld->owner)) return;   /* reexecuta depois do <clinit> */
    push(f, fld->owner->static_fields[fld->offset]);
    if (descriptor_is_wide(fld->descriptor)) push(f, (Slot){0});
    f->pc += 3;
}

HANDLER(op_putstatic)
{
    (void)op;
    Field *fld = static_field(vm, f);
    if (!class_initialize(vm, fld->owner)) return;
    if (descriptor_is_wide(fld->descriptor)) pop(f);
    fld->owner->static_fields[fld->offset] = pop(f);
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
