/**
 * @file frames.c
 * @brief Pilha de frames: criação e liberação dos frames, as instruções de
 *        chamada (invoke*) e de retorno, a escolha do método virtual e o
 *        athrow (busca na tabela de exceções).
 *
 * Ciclo de uma chamada (docs/PROJETO_JVM.md, slide 9):
 *   1. O invoke copia o this e os argumentos do topo da pilha do chamador para
 *      as variáveis locais de um frame novo, que passa a ser o atual (pc = 0).
 *   2. O pc do chamador continua apontando para o invoke. Assim, se uma
 *      exceção voltar até ele, a busca na tabela de exceções usa o pc certo.
 *   3. O return tira o resultado, libera o frame, empilha o resultado no
 *      chamador e só então avança o pc dele (return_advance = tamanho do invoke).
 */
#include "handlers.h"

#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------- */
/* Criação e liberação                                                    */
/* ---------------------------------------------------------------------- */

/*
 * Um único bloco por frame: o cabeçalho e os slots (locais + pilha de
 * operandos). max_locals e max_stack vêm do atributo Code, então o tamanho é
 * conhecido antes e a pilha nunca precisa crescer.
 */
Frame *frame_push(VM *vm, Method *m, FrameKind kind, u1 return_advance)
{
    if (!m->code) vm_fatal("o método %s.%s%s não tem código (abstrato?)", m->owner->name, m->name, m->descriptor);
    if (vm->depth >= MAX_FRAMES) vm_exception("java/lang/StackOverflowError", NULL);

    size_t n = (size_t)m->max_locals + m->max_stack;
    Frame *fr = calloc(1, sizeof(Frame) + n * sizeof(u4));
    if (!fr) vm_fatal("OutOfMemoryError: sem memória para um frame");
    fr->caller = vm->frame;
    fr->method = m;
    fr->kind = kind;
    fr->return_advance = return_advance;
    fr->locals = fr->slots;
    fr->stack = fr->sp = fr->slots + m->max_locals;
    vm->frame = fr;
    vm->depth++;
    return fr;
}

void frame_pop(VM *vm)
{
    Frame *fr = vm->frame;
    vm->frame = fr->caller;
    vm->depth--;
    free(fr);
}

/* ---------------------------------------------------------------------- */
/* Chamadas                                                               */
/* ---------------------------------------------------------------------- */

/*
 * Chama `m` com o this (se houver) e os argumentos que estão no topo da pilha
 * de `f`. `length` é o tamanho da instrução invoke (3 ou 5 bytes).
 */
static void invoke(VM *vm, Frame *f, Method *m, u1 length)
{
    u2 nargs = (u2)(m->arg_slots + ((m->access & ACC_STATIC) ? 0 : 1));
    u4 *args = f->sp - nargs;

    /* Biblioteca simulada: roda na hora, sem frame. */
    if (m->native) {
        u4 ret[2] = {0, 0};
        m->native(vm, args, ret);
        f->sp = args;
        if (m->ret != 'V') push(f, ret[0]);
        if (m->ret == 'J' || m->ret == 'D') push(f, ret[1]);
        f->pc += length;
        return;
    }

    Frame *callee = frame_push(vm, m, FRAME_INVOKE, length);
    /* this em locals[0]; long e double ocupam dois slots na pilha, como nas locais. */
    memcpy(callee->locals, args, nargs * sizeof(u4));
    f->sp = args;
}

/* Objeto que recebe a chamada (abaixo dos argumentos); null lança NullPointerException. */
static ObjectHeader *receiver(const VM *vm, const Frame *f, const Method *m)
{
    ObjectHeader *obj = deref(vm, f->sp[-(int)m->arg_slots - 1]);
    if (!obj) vm_exception("java/lang/NullPointerException", NULL);
    return obj;
}

/*
 * invokevirtual / invokeinterface: o método executado depende da classe real
 * do objeto. A busca sobe a hierarquia a partir dela e acha a versão mais
 * específica (a sobrescrita); métodos privados não são virtuais.
 */
static void invoke_virtual(VM *vm, Frame *f, Method *m, u1 length)
{
    if (m->access & ACC_STATIC)
        vm_fatal("IncompatibleClassChangeError: %s.%s é estático", m->owner->name, m->name);
    const ObjectHeader *obj = receiver(vm, f, m);
    Method *target = m;
    if (!(m->access & ACC_PRIVATE)) {
        target = class_find_method(obj->class, m->name, m->descriptor);
        if (!target) vm_fatal("AbstractMethodError: %s.%s%s", obj->class->name, m->name, m->descriptor);
    }
    invoke(vm, f, target, length);
}

HANDLER(op_invokevirtual)
{
    (void)op;
    invoke_virtual(vm, f, resolve_method(vm, f->method->owner, code_u2(f, 1)), 3);
}

HANDLER(op_invokeinterface)
{
    (void)op;
    /* u2 índice, u1 count, u1 zero: 5 bytes no total */
    invoke_virtual(vm, f, resolve_method(vm, f->method->owner, code_u2(f, 1)), 5);
}

/*
 * invokespecial: construtores (<init>), métodos privados e super.metodo().
 * Não há escolha pela classe real do objeto. No caso de super.metodo(), a
 * busca começa na superclasse da classe atual (semântica de ACC_SUPER).
 */
HANDLER(op_invokespecial)
{
    (void)op;
    Method *m = resolve_method(vm, f->method->owner, code_u2(f, 1));
    const Class *current = f->method->owner;
    if (strcmp(m->name, "<init>") != 0 && (current->access & ACC_SUPER) && current->super &&
        m->owner != current && class_is_subclass(current->super, m->owner)) {
        Method *sm = class_find_method(current->super, m->name, m->descriptor);
        if (sm) m = sm;
    }
    if (m->access & ACC_STATIC)
        vm_fatal("IncompatibleClassChangeError: %s.%s é estático", m->owner->name, m->name);
    receiver(vm, f, m);
    invoke(vm, f, m, 3);
}

HANDLER(op_invokestatic)
{
    (void)op;
    Method *m = resolve_method(vm, f->method->owner, code_u2(f, 1));
    if (!(m->access & ACC_STATIC))
        vm_fatal("IncompatibleClassChangeError: %s.%s não é estático", m->owner->name, m->name);
    /* Chamar um método estático é um "uso ativo": a classe precisa estar inicializada. */
    if (!class_initialize(vm, m->owner)) return;   /* reexecuta depois do <clinit> */
    invoke(vm, f, m, 3);
}

HANDLER(op_invokedynamic)
{
    (void)vm;
    (void)op;
    vm_fatal("invokedynamic não é suportado (em %s.%s): lambdas e a concatenação de strings do Java 9+ "
             "usam essa instrução. Compile com javac --release 8 e sem lambdas.",
             f->method->owner->name, f->method->name);
}

/* ---------------------------------------------------------------------- */
/* Retorno                                                                */
/* ---------------------------------------------------------------------- */

/* ireturn lreturn freturn dreturn areturn return (0xac - 0xb1) */
HANDLER(op_return)
{
    (void)vm;
    u4 v[2] = {0, 0};
    int n = (op == 0xad || op == 0xaf) ? 2 : (op == 0xb1 ? 0 : 1);   /* lreturn/dreturn: dois slots */
    for (int i = n - 1; i >= 0; i--) v[i] = pop(f);

    FrameKind kind = f->kind;
    u1 advance = f->return_advance;
    Class *owner = f->method->owner;
    frame_pop(vm);
    Frame *caller = vm->frame;

    if (kind == FRAME_INVOKE) {
        for (int i = 0; i < n; i++) push(caller, v[i]);
        caller->pc += advance;      /* agora sim o chamador passa do invoke */
    } else if (kind == FRAME_CLINIT) {
        /* O chamador reexecuta a instrução que pediu a inicialização. */
        owner->state = CLASS_INITIALIZED;
    }
}

/* ---------------------------------------------------------------------- */
/* athrow                                                                 */
/* ---------------------------------------------------------------------- */

static u2 be16(const u1 *p)
{
    return (u2)((p[0] << 8) | p[1]);
}

/*
 * Procura na tabela de exceções do método um handler que cubra o pc atual
 * (start_pc <= pc < end_pc) e aceite a exceção: catch_type 0 aceita qualquer
 * uma (finally); senão, a classe da exceção precisa ser a do catch ou uma
 * subclasse dela. As entradas são testadas na ordem da tabela.
 */
static int find_handler(VM *vm, const Frame *f, const Object *exc, u4 *handler_pc)
{
    const u1 *e = f->method->exception_table;
    for (u2 i = 0; i < f->method->exception_table_length; i++, e += 8) {
        u2 start = be16(e), end = be16(e + 2), handler = be16(e + 4), catch_type = be16(e + 6);
        if (f->pc < start || f->pc >= end) continue;
        if (catch_type != 0 && !class_is_subclass(exc->hdr.class, resolve_class(vm, f->method->owner, catch_type)))
            continue;
        *handler_pc = handler;
        return 1;
    }
    return 0;
}

/*
 * athrow: a partir do frame atual, procura um handler. Se achar, limpa a pilha
 * de operandos, empilha a exceção e desvia para o handler. Se não, o frame é
 * desempilhado e a busca continua no chamador (cujo pc ainda aponta para o
 * invoke). Se nenhum frame trata a exceção, a JVM imprime e encerra.
 */
HANDLER(op_athrow)
{
    (void)op;
    const Object *exc = pop_ref(vm, f);
    if (!exc) vm_exception("java/lang/NullPointerException", NULL);

    while (vm->frame) {
        Frame *cur = vm->frame;
        u4 handler;
        if (find_handler(vm, cur, exc, &handler)) {
            cur->sp = cur->stack;
            push_ref(cur, exc);
            cur->pc = handler;
            return;
        }
        frame_pop(vm);
    }

    char message[1024] = "";
    const Object *msg = deref(vm, exc->fields[THROWABLE_MESSAGE]);
    if (msg) string_to_utf8(vm, msg, message, sizeof message);
    vm_exception(exc->hdr.class->name, msg ? message : NULL);
}
