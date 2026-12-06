/**
 * @file runtime.h
 * @brief Estruturas da JVM em execução: o heap (objetos e arrays) e a tabela
 *        de referências, a área de métodos (Class, Method, Field), a pilha de
 *        frames e o estado da máquina (VM).
 *
 * Modelo de 32 bits (JVMS §2.6): cada posição das variáveis locais, da pilha
 * de operandos e dos campos é um u4. int, float, char, short, byte, boolean e
 * referência ocupam um u4; long e double ocupam dois (a parte alta primeiro).
 * Uma referência não é um ponteiro: é um índice na tabela de referências da VM
 * (vm->refs), e 0 é null. Assim ela cabe em 32 bits em qualquer máquina.
 *
 * Divisão dos módulos:
 *   interpreter.c  laço principal e instruções básicas
 *   heap.c         tabela de referências, objetos e arrays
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
/* Heap                                                                   */
/* ---------------------------------------------------------------------- */

enum { KIND_OBJECT = 1, KIND_ARRAY = 2 };

/* Cabeçalho comum a objetos e arrays. */
typedef struct {
    Class *class;     /* classe do objeto; para arrays, java/lang/Object */
    u4     ref;       /* índice deste objeto na tabela de referências */
    u1     kind;      /* KIND_OBJECT ou KIND_ARRAY */
} ObjectHeader;

typedef struct {
    ObjectHeader hdr;
    u4 fields[];      /* um u4 por campo; long e double usam dois */
} Object;

typedef struct {
    ObjectHeader hdr;
    int32_t     length;
    const char *type;      /* descritor, ex.: "[I", "[LCarta;" */
    u1          elem_size; /* tamanho de cada elemento em bytes (referência = 4) */
    int64_t     data[];    /* int64_t só para garantir o alinhamento */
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
 * Método da biblioteca simulada. `args` aponta para os argumentos na pilha do
 * chamador (args[0] = this nos métodos de instância); o resultado vai em ret
 * (ret[0], ou ret[0] e ret[1] para long e double).
 */
typedef void (*NativeFn)(VM *vm, const u4 *args, u4 *ret);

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
    u2           access;
    Class       *super;
    Class      **interfaces;
    u2           interfaces_count;
    Method      *methods;
    u2           methods_count;
    Field       *fields;
    u2           fields_count;
    u4          *static_fields;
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
    FRAME_CLINIT     /* <clinit>: o chamador reexecuta a instrução que pediu a inicialização */
} FrameKind;

struct Frame {
    Frame    *caller;
    Method   *method;
    u4        pc;
    FrameKind kind;
    u1        return_advance;    /* tamanho do invoke a pular no chamador ao retornar */
    u4       *locals;
    u4       *stack;             /* base da pilha de operandos */
    u4       *sp;                /* próximo slot livre */
    u4        slots[];           /* max_locals + max_stack */
};

/* ---------------------------------------------------------------------- */
/* Máquina                                                                */
/* ---------------------------------------------------------------------- */

struct VM {
    char     *classpath;      /* diretório de onde as classes são carregadas */
    Class   **classes;        /* área de métodos: classes carregadas */
    size_t    class_count;
    size_t    class_cap;
    void    **refs;           /* tabela de referências: refs[r] é o objeto r (0 = null) */
    u4        ref_count;
    u4        ref_cap;
    Frame    *frame;          /* frame atual (topo da pilha) */
    int       depth;          /* nº de frames, para o StackOverflowError */
    char    **interned;       /* strings C que vivem até o fim (descritores de array) */
    size_t    interned_count;
    size_t    interned_cap;
    jmp_buf   exit_jmp;       /* fim da execução (erro, exceção não tratada) */
    int       exit_code;
};

/* Profundidade máxima da pilha de frames (StackOverflowError). */
#define MAX_FRAMES 4096

/* Campo interno de java/lang/Throwable (biblioteca simulada): a mensagem. */
#define THROWABLE_MESSAGE 0

/* 1 se o descritor de campo é long ou double (dois slots). */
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
 * Erro que impede a execução (classe inexistente, instrução não suportada...):
 * imprime e encerra com código 1. Não retorna (volta direto para vm_run com
 * longjmp).
 */
void vm_fatal(const char *fmt, ...) __attribute__((noreturn, format(printf, 1, 2)));

/**
 * Exceção gerada pela própria JVM (divisão por zero, null, índice inválido...)
 * ou lançada pelo programa e não tratada: imprime como a JVM do Java
 * ("Exception in thread "main" java.lang.X: mensagem") e encerra com código 1.
 * `message` pode ser NULL. Não retorna.
 */
void vm_exception(const char *class_name, const char *message) __attribute__((noreturn));

/** Cópia de `s` que vive até o fim da VM; strings iguais devolvem o mesmo ponteiro. */
const char *vm_intern(VM *vm, const char *s);

/* ---------------------------------------------------------------------- */
/* interpreter.c                                                          */
/* ---------------------------------------------------------------------- */

/** Executa instruções até não restar nenhum frame. */
void interp_run(VM *vm);

void    push(Frame *f, u4 v);
u4      pop(Frame *f);
void    push_int(Frame *f, int32_t v);
int32_t pop_int(Frame *f);
void    push_long(Frame *f, int64_t v);
int64_t pop_long(Frame *f);
void    push_float(Frame *f, float v);
float   pop_float(Frame *f);
void    push_double(Frame *f, double v);
double  pop_double(Frame *f);

/* Conversões entre u4 e os tipos do Java. */
float   u4_to_float(u4 v);
u4      float_to_u4(float v);
int64_t u4_to_long(u4 high, u4 low);
double  u4_to_double(u4 high, u4 low);
void    long_to_u4(int64_t v, u4 *high, u4 *low);
void    double_to_u4(double v, u4 *high, u4 *low);

/** Operandos da instrução atual: byte `off` depois do opcode. */
u1      code_u1(const Frame *f, u4 off);
u2      code_u2(const Frame *f, u4 off);
int32_t code_s4(const Frame *f, u4 off);

/* ---------------------------------------------------------------------- */
/* heap.c                                                                 */
/* ---------------------------------------------------------------------- */

Object *heap_new_object(VM *vm, Class *cls);
/** Cria um array com o descritor `type` (ex.: "[I"); length >= 0. */
Array  *heap_new_array(VM *vm, const char *type, int32_t length);
/** Elementos do array; o tipo real (int32_t, float, u4...) é escolhido pela instrução. */
static inline void *array_elems(const Array *a)
{
    return (void *)a->data;
}
/** Objeto da referência `r` (NULL se r é 0). */
void   *deref(const VM *vm, u4 r);
/** Referência (índice na tabela) de um objeto ou array (0 se for NULL). */
u4      ref_of(const void *obj);
void    push_ref(Frame *f, const void *obj);
void   *pop_ref(const VM *vm, Frame *f);
void    heap_free_all(VM *vm);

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
const char *resolve_class_name(const Class *from, u2 idx);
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

/** Cria o frame de `m` no topo da pilha. */
Frame *frame_push(VM *vm, Method *m, FrameKind kind, u1 return_advance);
void   frame_pop(VM *vm);

/* ---------------------------------------------------------------------- */
/* native.c                                                               */
/* ---------------------------------------------------------------------- */

/** Cria uma classe da biblioteca simulada (java/...), ou NULL se não for simulada. */
Class  *native_define_class(VM *vm, const char *name);
/** Cria um java/lang/String a partir de UTF-8 (C) ou de Modified UTF-8 (pool). */
Object *string_new(VM *vm, const char *utf8);
Object *string_new_mutf8(VM *vm, const u1 *bytes, u2 length);
/** Escreve o texto de um String em UTF-8 em `buf` (truncado em n-1 bytes). */
void    string_to_utf8(const VM *vm, const Object *s, char *buf, size_t n);

#endif
