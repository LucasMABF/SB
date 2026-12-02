/**
 * @file frames.c
 * @brief Pilha de frames: criação e liberação dos frames, as instruções de
 *        chamada (invoke*) e de retorno, a escolha do método virtual e as
 *        exceções (athrow, busca na tabela de exceções e stack trace).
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
#include "constant_pool.h"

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
    if (!m->code)
        vm_fatal("%s: %s.%s%s", (m->access & ACC_ABSTRACT) ? "AbstractMethodError" : "UnsatisfiedLinkError",
                 m->owner->name, m->name, m->descriptor);
    if (vm->depth >= MAX_FRAMES) return NULL;

    size_t n = (size_t)m->max_locals + m->max_stack;
    Frame *fr = calloc(1, sizeof(Frame) + n * sizeof(Slot));
    if (!fr) vm_fatal("OutOfMemoryError: sem memória para um frame");
    fr->caller = vm->frame;
    fr->method = m;
    fr->kind = kind;
    fr->return_advance = return_advance;
    fr->locals = fr->slots;
    fr->stack = fr->sp = fr->slots + m->max_locals;
    fr->limit = fr->slots + n;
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

/* Nº de slots de this + argumentos de `m`. */
static u2 call_slots(const Method *m)
{
    return (u2)(m->arg_slots + ((m->access & ACC_STATIC) ? 0 : 1));
}

/* Empilha o resultado de um nativo: nenhum slot (V), dois (J, D) ou um. */
static void push_result(Frame *f, char ret, Slot v)
{
    if (ret == 'V') return;
    push(f, v);
    if (ret == 'J' || ret == 'D') push(f, (Slot){0});
}

/*
 * O código C dos nativos confia nos tipos: String.length() lê o char[] do
 * objeto, por exemplo. Sem o verificador da JVMS, um .class corrompido poderia
 * chamá-lo em outro tipo de objeto, então o receptor e cada referência dos
 * argumentos são conferidos pelo descritor antes da chamada.
 */
static void check_native_args(VM *vm, const Method *m, const Slot *args)
{
    int k = 0;
    if (!(m->access & ACC_STATIC)) {
        const ObjectHeader *self = args[k++].ref;
        heap_check_ref(vm, self);
        if (!self || !instance_of(vm, self, m->owner->name))
            vm_fatal("VerifyError: %s.%s chamado em um objeto de outro tipo", m->owner->name, m->name);
    }
    for (const char *p = m->descriptor + 1; *p != ')';) {
        const char *start = p;
        while (*p == '[') p++;
        p = (*p == 'L') ? strchr(p, ';') + 1 : p + 1;
        if (*start != 'L' && *start != '[') {
            k += (*start == 'J' || *start == 'D') ? 2 : 1;
            continue;
        }
        const ObjectHeader *ref = args[k++].ref;
        heap_check_ref(vm, ref);
        char type[512];
        /* "Ljava/lang/String;" -> "java/lang/String"; arrays ficam com o descritor */
        if (*start == 'L')
            snprintf(type, sizeof type, "%.*s", (int)(p - start - 2), start + 1);
        else
            snprintf(type, sizeof type, "%.*s", (int)(p - start), start);
        if (ref && !instance_of(vm, ref, type))
            vm_fatal("VerifyError: argumento de tipo errado para %s.%s%s", m->owner->name, m->name, m->descriptor);
    }
}

/*
 * Chama `m` com os argumentos que estão no topo da pilha de `f`.
 * `length` é o tamanho da instrução invoke (3 ou 5 bytes).
 */
static void invoke(VM *vm, Frame *f, Method *m, u1 length)
{
    u2 nargs = call_slots(m);
    if (f->sp - f->stack < nargs)
        vm_fatal("VerifyError: faltam argumentos na pilha para %s.%s%s", m->owner->name, m->name, m->descriptor);
    Slot *args = f->sp - nargs;

    /* Biblioteca simulada: roda na hora, sem frame. */
    if (m->native) {
        check_native_args(vm, m, args);
        Slot ret = {0};
        if (!m->native(vm, args, &ret)) {
            Object *exc = vm->pending;
            vm->pending = NULL;
            vm_throw(vm, exc);
            return;
        }
        f->sp = args;
        push_result(f, m->ret, ret);
        f->pc += length;
        return;
    }

    Frame *callee = frame_push(vm, m, FRAME_INVOKE, length);
    if (!callee) {
        vm_throw_new(vm, "java/lang/StackOverflowError", NULL);
        return;
    }
    /* this em locals[0]; long/double já ocupam dois slots na pilha, como nas locais. */
    memcpy(callee->locals, args, nargs * sizeof(Slot));
    f->sp = args;
}

/* Referência do objeto que recebe a chamada (abaixo dos argumentos). */
static ObjectHeader *receiver(const VM *vm, Frame *f, const Method *m)
{
    if (f->sp - f->stack < m->arg_slots + 1)
        vm_fatal("VerifyError: faltam argumentos na pilha para %s.%s%s", m->owner->name, m->name, m->descriptor);
    ObjectHeader *obj = f->sp[-(int)m->arg_slots - 1].ref;
    heap_check_ref(vm, obj);
    return obj;
}

static void throw_null_receiver(VM *vm, const Method *m)
{
    char msg[300];
    snprintf(msg, sizeof msg, "chamada de %s() em uma referência null", m->name);
    vm_throw_new(vm, "java/lang/NullPointerException", msg);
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
    ObjectHeader *obj = receiver(vm, f, m);
    if (!obj) {
        throw_null_receiver(vm, m);
        return;
    }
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
    if (!receiver(vm, f, m)) {
        throw_null_receiver(vm, m);
        return;
    }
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
    Slot v[2] = {{0}, {0}};
    int n = 0;
    if (op == 0xad || op == 0xaf) {          /* lreturn, dreturn: dois slots */
        v[1] = pop(f);
        v[0] = pop(f);
        n = 2;
    } else if (op != 0xb1) {                  /* ireturn, freturn, areturn */
        v[0] = pop(f);
        n = 1;
    }

    FrameKind kind = f->kind;
    u1 advance = f->return_advance;
    Class *owner = f->method->owner;
    frame_pop(vm);
    Frame *caller = vm->frame;

    switch (kind) {
    case FRAME_INVOKE:
        for (int i = 0; i < n; i++) push(caller, v[i]);
        caller->pc += advance;      /* agora sim o chamador passa do invoke */
        break;
    case FRAME_CLINIT:
        /* O chamador reexecuta a instrução que pediu a inicialização. */
        owner->state = CLASS_INITIALIZED;
        break;
    case FRAME_NESTED:
        vm->nested_ret = v[0];      /* o resultado volta para o nativo (vm_call_java) */
        break;
    case FRAME_MAIN:
        break;
    }
}

/* ---------------------------------------------------------------------- */
/* Chamada de Java a partir de um nativo                                  */
/* ---------------------------------------------------------------------- */

/*
 * Usada, por exemplo, por println(Object), que precisa chamar o toString()
 * escrito pelo programa. Roda o interpretador até o frame criado retornar.
 * `barrier` impede que uma exceção não tratada desempilhe o frame do nativo:
 * ela fica em vm->pending e o nativo a repassa ao retornar 0.
 */
int vm_call_java(VM *vm, Method *m, const Slot *args, Slot *ret)
{
    if (m->native) return m->native(vm, args, ret);

    Frame *stop = vm->frame;
    Frame *callee = frame_push(vm, m, FRAME_NESTED, 0);
    if (!callee) {
        vm->pending = exception_new(vm, "java/lang/StackOverflowError", NULL);
        return 0;
    }
    memcpy(callee->locals, args, call_slots(m) * sizeof(Slot));

    Frame *old_barrier = vm->barrier;
    vm->barrier = stop;
    interp_run(vm, stop);
    vm->barrier = old_barrier;

    if (vm->pending) return 0;
    *ret = vm->nested_ret;
    return 1;
}

/* ---------------------------------------------------------------------- */
/* Exceções                                                               */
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
static int find_handler(VM *vm, Frame *f, const Object *exc, u4 *handler_pc)
{
    const u1 *e = f->method->exception_table;
    for (u2 i = 0; i < f->method->exception_table_length; i++, e += 8) {
        u2 start = be16(e), end = be16(e + 2), handler = be16(e + 4), catch_type = be16(e + 6);
        if (f->pc < start || f->pc >= end) continue;
        if (catch_type != 0) {
            const Class *catch_class = resolve_class(vm, f->method->owner, catch_type);
            if (!class_is_subclass(exc->hdr.class, catch_class)) continue;
        }
        if (handler >= f->method->code_length)
            vm_fatal("VerifyError: handler fora do código em %s.%s", f->method->owner->name, f->method->name);
        *handler_pc = handler;
        return 1;
    }
    return 0;
}

/* "java/lang/ArithmeticException" -> "java.lang.ArithmeticException" */
static void dotted(const char *name, char *buf, size_t n)
{
    size_t i = 0;
    for (; name[i] && i + 1 < n; i++) buf[i] = (name[i] == '/') ? '.' : name[i];
    if (n > 0) buf[i] = '\0';
}

/* Exceção que nenhum frame tratou: imprime como a JVM e encerra com código 1. */
static void uncaught(VM *vm, const Object *exc)
{
    char name[256];
    fflush(stdout);
    dotted(exc->hdr.class->name, name, sizeof name);
    fprintf(stderr, "Exception in thread \"main\" %s", name);
    if (exc->fields[THROWABLE_MESSAGE].ref) {
        char text[1024];
        string_to_utf8(exc->fields[THROWABLE_MESSAGE].ref, text, sizeof text);
        fprintf(stderr, ": %s", text);
    }
    fprintf(stderr, "\n");
    if (exc->fields[THROWABLE_TRACE].ref) {
        static char trace[8192];
        string_to_utf8(exc->fields[THROWABLE_TRACE].ref, trace, sizeof trace);
        fputs(trace, stderr);
    }
    vm_exit(vm, 1);
}

/*
 * Lança `exc`: a partir do frame atual, procura um handler. Se achar, limpa a
 * pilha de operandos, empilha a exceção e desvia para o handler. Se não, o
 * frame é desempilhado e a busca continua no chamador (cujo pc ainda aponta
 * para o invoke). Quem chama vm_throw deve retornar logo em seguida, sem usar
 * o frame antigo, que pode ter sido liberado.
 */
void vm_throw(VM *vm, Object *exc)
{
    while (vm->frame && vm->frame != vm->barrier) {
        Frame *f = vm->frame;
        u4 handler;
        if (find_handler(vm, f, exc, &handler)) {
            f->sp = f->stack;
            push_ref(f, exc);
            f->pc = handler;
            return;
        }
        frame_pop(vm);
    }
    if (vm->frame) {
        /* Chegou ao nativo que chamou Java (vm_call_java): ele repassa a exceção. */
        vm->pending = exc;
        return;
    }
    uncaught(vm, exc);
}

/* Linha do código-fonte do pc, pela LineNumberTable (0 se não houver). */
static unsigned source_line(const Method *m, u4 pc)
{
    unsigned line = 0;
    u4 best = 0;
    for (u2 i = 0; i < m->line_count; i++) {
        const u1 *e = m->line_numbers + 4 * i;
        u2 start = be16(e);
        if (start <= pc && start >= best) {
            best = start;
            line = be16(e + 2);
        }
    }
    return line;
}

/*
 * "\tat Classe.metodo(Arquivo.java:linha)" para cada frame, do atual para
 * baixo. Os frames dos construtores da própria exceção ficam de fora, como
 * na JVM (o trace começa onde o `new` foi feito).
 */
void stack_trace(VM *vm, char *buf, size_t n)
{
    size_t used = 0;
    const Class *throwable = class_load(vm, "java/lang/Throwable");
    const Frame *f = vm->frame;
    while (f && strcmp(f->method->name, "<init>") == 0 && class_is_subclass(f->method->owner, throwable))
        f = f->caller;

    if (n > 0) buf[0] = '\0';
    for (; f && used + 1 < n; f = f->caller) {
        char name[256], where[300];
        dotted(f->method->owner->name, name, sizeof name);
        const char *src = f->method->owner->source_file;
        unsigned line = source_line(f->method, f->pc);
        if (src && line)
            snprintf(where, sizeof where, "%s:%u", src, line);
        else
            snprintf(where, sizeof where, "%s", src ? src : "Unknown Source");
        int w = snprintf(buf + used, n - used, "\tat %s.%s(%s)\n", name, f->method->name, where);
        if (w < 0) break;
        used += (size_t)w;
    }
}

Object *exception_new(VM *vm, const char *class_name, const char *message)
{
    Object *exc = heap_new_object(vm, class_load(vm, class_name));
    char trace[4096];
    if (message) exc->fields[THROWABLE_MESSAGE].ref = string_new(vm, message);
    stack_trace(vm, trace, sizeof trace);
    exc->fields[THROWABLE_TRACE].ref = string_new(vm, trace);
    return exc;
}

void vm_throw_new(VM *vm, const char *class_name, const char *message)
{
    vm_throw(vm, exception_new(vm, class_name, message));
}

HANDLER(op_athrow)
{
    (void)op;
    ObjectHeader *ref = pop_ref(f);
    heap_check_ref(vm, ref);
    if (!ref) {
        vm_throw_new(vm, "java/lang/NullPointerException", "throw de uma referência null");
        return;
    }
    if (ref->kind != KIND_OBJECT || !class_is_subclass(ref->class, class_load(vm, "java/lang/Throwable")))
        vm_fatal("VerifyError: athrow de um objeto que não é Throwable");
    vm_throw(vm, (Object *)ref);
}
