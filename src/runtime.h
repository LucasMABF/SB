/**
 * @file runtime.h
 * @brief Estruturas da JVM em execução (ver docs/PROJETO_JVM.md): o slot, o
 *        heap (objetos e arrays), a área de métodos (Class, Method, Field), a
 *        pilha de frames e o estado da máquina (VM).
 *
 * Divisão dos módulos:
 *   interpreter.c  laço principal e instruções básicas
 *   heap.c         alocação, objetos e arrays
 *   method_area.c  carga de classes, `<clinit>` e resolução do pool
 *   frames.c       frames, chamadas, retorno e exceções
 *   native.c       biblioteca Java simulada em C
 *   vm.c           criação, execução do main e encerramento da VM
 */
#ifndef RUNTIME_H
#define RUNTIME_H

#include "classfile.h"

#include <setjmp.h>
#include <stdio.h>

typedef struct Class  Class;
typedef struct Method Method;
typedef struct Field  Field;
typedef struct Frame  Frame;
typedef struct VM     VM;

/* ---------------------------------------------------------------------- */
/* Slot                                                                   */
/* ---------------------------------------------------------------------- */

/*
 * Cada posição das variáveis locais e da pilha de operandos. A instrução
 * define o campo usado (iadd lê .i, dadd lê .d). long e double ficam no
 * primeiro de DOIS slots e o segundo fica vazio, para que a numeração das
 * locais e instruções como dup2 sigam a JVMS. O long vem primeiro porque é o
 * maior membro: assim `Slot s = {0}` zera os 8 bytes, e não só os 4 do int.
 */
typedef union {
    int64_t l;
    int32_t i;
    float   f;
    double  d;
    void   *ref;
} Slot;

/* ---------------------------------------------------------------------- */
/* Heap                                                                   */
/* ---------------------------------------------------------------------- */

enum { KIND_OBJECT = 1, KIND_ARRAY = 2 };

/* Cabeçalho comum a objetos e arrays. A referência Java é o endereço dele. */
typedef struct ObjectHeader {
    struct ObjectHeader *next_alloc;   /* lista de todas as alocações (liberadas no fim) */
    Class *class;                      /* para arrays: java/lang/Object */
    u1     kind;                       /* KIND_OBJECT ou KIND_ARRAY */
} ObjectHeader;

typedef struct {
    ObjectHeader hdr;
    Slot fields[];                     /* um slot por campo, inclusive long/double */
} Object;

typedef struct {
    ObjectHeader hdr;
    int32_t     length;
    const char *type;                  /* descritor, ex.: "[I", "[LCarta;" */
    u1          elem_size;             /* tamanho real de cada elemento em bytes */
    int64_t     data[];                /* int64_t só para garantir o alinhamento */
} Array;

/* ---------------------------------------------------------------------- */
/* Área de métodos                                                        */
/* ---------------------------------------------------------------------- */

typedef enum {
    CLASS_LOADED,          /* ClassFile lido */
    CLASS_LINKED,          /* superclasse carregada, campos e métodos preparados */
    CLASS_INITIALIZING,    /* <clinit> em execução */
    CLASS_INITIALIZED
} ClassState;

/*
 * Método nativo (biblioteca simulada). `args` aponta para os argumentos na
 * pilha do chamador (args[0] = this nos métodos de instância); o resultado
 * vai em *ret. Retorna 0 se lançou uma exceção (deixada em vm->pending).
 */
typedef int (*NativeFn)(VM *vm, const Slot *args, Slot *ret);

struct Method {
    const char *name;
    const char *descriptor;
    u2          access;
    Class      *owner;
    u2          arg_slots;          /* slots dos argumentos, sem o this */
    char        ret;                /* tipo de retorno: 'V', 'I', 'J', 'L', ... */
    /* Atributo Code (aponta para dentro do ClassFile) */
    u2          max_stack;
    u2          max_locals;
    u4          code_length;
    const u1   *code;
    u2          exception_table_length;
    const u1   *exception_table;    /* 8 bytes por entrada, big-endian */
    u2          line_count;
    const u1   *line_numbers;       /* LineNumberTable, para o stack trace */
    NativeFn    native;             /* != NULL nos métodos da biblioteca simulada */
};

struct Field {
    const char *name;
    const char *descriptor;
    u2          access;
    Class      *owner;
    u2          offset;             /* posição no objeto ou em static_fields */
};

struct Class {
    const char  *name;              /* ex.: "java/lang/Object", "Belote" */
    ClassFile   *cf;                /* NULL nas classes da biblioteca simulada */
    const char  *source_file;       /* atributo SourceFile (ou NULL) */
    u2           access;
    Class       *super;
    Class      **interfaces;
    u2           interfaces_count;
    Method      *methods;
    u2           methods_count;
    Field       *fields;
    u2           fields_count;
    Slot        *static_fields;
    u2           static_count;
    u2           instance_slots;    /* campos da superclasse + os próprios */
    void       **resolved;          /* cache da resolução, por índice do pool */
    ClassState   state;
};

/* ---------------------------------------------------------------------- */
/* Pilha de frames                                                        */
/* ---------------------------------------------------------------------- */

/* Por que o frame foi criado: define o que o return faz com o resultado. */
typedef enum {
    FRAME_MAIN,      /* método main: o return encerra a execução */
    FRAME_INVOKE,    /* invoke*: o resultado vai para a pilha do chamador */
    FRAME_CLINIT,    /* <clinit>: o chamador reexecuta a instrução que pediu a inicialização */
    FRAME_NESTED     /* chamado por um método nativo (ex.: toString de println(Object)) */
} FrameKind;

struct Frame {
    Frame    *caller;
    Method   *method;
    u4        pc;
    FrameKind kind;
    u1        return_advance;    /* tamanho do invoke a pular no chamador ao retornar */
    Slot     *locals;
    Slot     *stack;             /* base da pilha de operandos */
    Slot     *sp;                /* próximo slot livre */
    Slot     *limit;             /* fim da pilha de operandos */
    Slot      slots[];           /* max_locals + max_stack */
};

/* ---------------------------------------------------------------------- */
/* Máquina                                                                */
/* ---------------------------------------------------------------------- */

struct VM {
    char         *classpath;      /* diretório de onde as classes são carregadas */
    Class       **classes;        /* área de métodos: classes carregadas */
    size_t        class_count;
    size_t        class_cap;
    ObjectHeader *heap;           /* lista de alocações */
    const void  **objects;        /* tabela hash com o endereço de cada objeto/array */
    size_t        objects_count;
    size_t        objects_cap;
    Frame        *frame;          /* frame atual (topo da pilha) */
    int           depth;          /* nº de frames, para o StackOverflowError */
    Frame        *barrier;        /* frame de onde um nativo chamou Java (ou NULL) */
    Object       *pending;        /* exceção lançada por um nativo, ainda não tratada */
    Slot          nested_ret;     /* resultado de um método chamado por um nativo */
    char        **interned;       /* strings C que vivem até o fim (descritores de array) */
    size_t        interned_count;
    size_t        interned_cap;
    jmp_buf       exit_jmp;       /* fim da execução (erro fatal, exceção não tratada, System.exit) */
    int           exit_code;
};

/* Profundidade máxima da pilha de frames (StackOverflowError). */
#define MAX_FRAMES 4096

/* Campos internos de java/lang/Throwable (biblioteca simulada). */
#define THROWABLE_MESSAGE 0     /* String com a mensagem (ou null) */
#define THROWABLE_TRACE   1     /* String com as linhas "\tat ..." */

/* 1 se o descritor de campo é long ou double (dois slots na pilha). */
static inline int descriptor_is_wide(const char *d)
{
    return d[0] == 'J' || d[0] == 'D';
}

/* Flags de acesso usadas pela VM */
#define ACC_PUBLIC     0x0001
#define ACC_PRIVATE    0x0002
#define ACC_STATIC     0x0008
#define ACC_FINAL      0x0010
#define ACC_SUPER      0x0020
#define ACC_NATIVE     0x0100
#define ACC_INTERFACE  0x0200
#define ACC_ABSTRACT   0x0400

/* ---------------------------------------------------------------------- */
/* vm.c                                                                   */
/* ---------------------------------------------------------------------- */

/** Carrega a classe do arquivo `path`, executa o main e devolve o código de saída. */
int vm_run(const char *path, int argc, char **argv);

/**
 * Erro que impede a execução (classe inexistente, .class corrompido...):
 * imprime e encerra. Não retorna (volta direto para vm_run com longjmp); o
 * atributo avisa isso ao compilador e ao cppcheck e confere o formato.
 */
void vm_fatal(const char *fmt, ...) __attribute__((noreturn, format(printf, 1, 2)));

/** Encerra a execução com o código dado (System.exit). Não retorna. */
void vm_exit(VM *vm, int code) __attribute__((noreturn));

/** Cópia de `s` que vive até o fim da VM; strings iguais devolvem o mesmo ponteiro. */
const char *vm_intern(VM *vm, const char *s);

/* ---------------------------------------------------------------------- */
/* interpreter.c                                                          */
/* ---------------------------------------------------------------------- */

/** Executa instruções até o frame atual voltar a ser `stop` (NULL = fim do programa). */
void interp_run(VM *vm, const Frame *stop);

void    push(Frame *f, Slot v);
Slot    pop(Frame *f);
void    push_int(Frame *f, int32_t v);
int32_t pop_int(Frame *f);
void    push_long(Frame *f, int64_t v);
int64_t pop_long(Frame *f);
void    push_float(Frame *f, float v);
float   pop_float(Frame *f);
void    push_double(Frame *f, double v);
double  pop_double(Frame *f);
void    push_ref(Frame *f, void *ref);
void   *pop_ref(Frame *f);

/** Operandos da instrução atual: byte `off` depois do opcode (com checagem de limites). */
u1      code_u1(Frame *f, u4 off);
u2      code_u2(Frame *f, u4 off);
int32_t code_s4(Frame *f, u4 off);

/* ---------------------------------------------------------------------- */
/* heap.c                                                                 */
/* ---------------------------------------------------------------------- */

Object *heap_new_object(VM *vm, Class *cls);
/** Cria um array com o descritor `type` (ex.: "[I"); length >= 0. */
Array  *heap_new_array(VM *vm, const char *type, int32_t length);
/** Elementos do array; o tipo real (int32_t, float, void*...) é escolhido pela instrução. */
static inline void *array_elems(const Array *a)
{
    return (void *)a->data;
}
void    heap_free_all(VM *vm);
/**
 * Confere se `ref` é null ou um objeto/array criado pelo heap. Sem o
 * verificador de bytecode da JVMS, um .class corrompido poderia usar um int
 * como referência; isso vira erro fatal em vez de um acesso inválido à memória.
 */
void    heap_check_ref(const VM *vm, const void *ref);

/* ---------------------------------------------------------------------- */
/* method_area.c                                                          */
/* ---------------------------------------------------------------------- */

/** Devolve a classe, carregando-a (e a superclasse) se ainda não foi carregada. */
Class  *class_load(VM *vm, const char *name);
/** Registra uma classe na área de métodos (usado também pela biblioteca simulada). */
void    class_register(VM *vm, Class *cls);
/**
 * Garante que a classe foi inicializada. Se for preciso rodar algum `<clinit>`,
 * empilha os frames e devolve 0: a instrução atual deve retornar sem avançar
 * o pc, para ser reexecutada depois do `<clinit>`. Devolve 1 se já pode seguir.
 */
int     class_initialize(VM *vm, Class *cls);
Class  *resolve_class(VM *vm, Class *from, u2 idx);
/** Nome do CONSTANT_Class `idx` (pode ser um descritor de array, ex.: "[I"), sem carregar. */
const char *resolve_class_name(Class *from, u2 idx);
Field  *resolve_field(VM *vm, Class *from, u2 idx);
Method *resolve_method(VM *vm, Class *from, u2 idx);
/** Procura o método na classe, nas superclasses e nas interfaces. */
Method *class_find_method(const Class *cls, const char *name, const char *descriptor);
/** 1 se `cls` é `target`, uma subclasse dele ou o implementa. */
int     class_is_subclass(const Class *cls, const Class *target);
/** Preenche arg_slots e ret a partir do descritor. Devolve 0 se for inválido. */
int     method_parse_descriptor(Method *m);
void    classes_free_all(VM *vm);

/* ---------------------------------------------------------------------- */
/* frames.c                                                               */
/* ---------------------------------------------------------------------- */

/** Cria o frame de `m` no topo da pilha. Devolve NULL se a pilha estourou. */
Frame *frame_push(VM *vm, Method *m, FrameKind kind, u1 return_advance);
void   frame_pop(VM *vm);
/** Lança `exc`: procura um handler, desempilhando frames até achar. */
void   vm_throw(VM *vm, Object *exc);
/** Cria uma exceção da biblioteca (ex.: "java/lang/ArithmeticException") e a lança. */
void   vm_throw_new(VM *vm, const char *class_name, const char *message);
/** Cria o objeto de uma exceção da biblioteca, com mensagem e stack trace. */
Object *exception_new(VM *vm, const char *class_name, const char *message);
/** Chamada de um método Java a partir de código C (nativo). Devolve 0 se lançou exceção. */
int    vm_call_java(VM *vm, Method *m, const Slot *args, Slot *ret);
/** Escreve em `buf` as linhas "\tat Classe.metodo(Arquivo.java:linha)" da pilha atual. */
void   stack_trace(VM *vm, char *buf, size_t n);

/* ---------------------------------------------------------------------- */
/* native.c                                                               */
/* ---------------------------------------------------------------------- */

/** Cria uma classe da biblioteca simulada (java/...), ou NULL se não for simulada. */
Class  *native_define_class(VM *vm, const char *name);
/** Cria um java/lang/String a partir de UTF-8 (C) ou de Modified UTF-8 (pool). */
Object *string_new(VM *vm, const char *utf8);
Object *string_new_mutf8(VM *vm, const u1 *bytes, u2 length);
/** Escreve o texto de um String em UTF-8 em `buf` (truncado em n-1 bytes). */
void    string_to_utf8(const Object *s, char *buf, size_t n);
/** instanceof: 1 se o objeto pode ser atribuído ao tipo `name` (classe ou descritor de array). */
int     instance_of(VM *vm, const ObjectHeader *obj, const char *name);

#endif
