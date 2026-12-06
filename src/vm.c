/**
 * @file vm.c
 * @brief Ciclo de vida da JVM: carrega a classe principal, executa o main e
 *        libera tudo no fim.
 *
 * A execução termina de três formas, todas passando por vm_run:
 *   - o main retorna normalmente (código de saída 0);
 *   - uma exceção: gerada pela JVM (divisão por zero, null, índice inválido)
 *     ou lançada pelo programa e não tratada (código 1, mensagem em stderr);
 *   - um erro fatal, como uma classe inexistente (código 1).
 * As duas últimas usam longjmp para voltar direto a vm_run.
 */
#include "runtime.h"
#include "constant_pool.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* VM em execução: usada por vm_fatal e vm_exception, chamadas de qualquer lugar. */
static VM *current_vm;

/* Volta para vm_run com código de saída 1. */
static void stop(void) __attribute__((noreturn));
static void stop(void)
{
    if (!current_vm) exit(1);
    current_vm->exit_code = 1;
    longjmp(current_vm->exit_jmp, 1);
}

void vm_fatal(const char *fmt, ...)
{
    va_list ap;
    fflush(stdout);
    fprintf(stderr, "Erro fatal da JVM: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
    stop();
}

/* "java/lang/ArithmeticException" -> "java.lang.ArithmeticException" */
void vm_exception(const char *class_name, const char *message)
{
    fflush(stdout);
    fprintf(stderr, "Exception in thread \"main\" ");
    for (const char *c = class_name; *c; c++) fputc(*c == '/' ? '.' : *c, stderr);
    if (message) fprintf(stderr, ": %s", message);
    fprintf(stderr, "\n");
    stop();
}

const char *vm_intern(VM *vm, const char *s)
{
    for (size_t i = 0; i < vm->interned_count; i++)
        if (strcmp(vm->interned[i], s) == 0) return vm->interned[i];

    if (vm->interned_count == vm->interned_cap) {
        size_t cap = vm->interned_cap ? vm->interned_cap * 2 : 16;
        char **p = realloc(vm->interned, cap * sizeof *p);
        if (!p) vm_fatal("OutOfMemoryError");
        vm->interned = p;
        vm->interned_cap = cap;
    }
    char *copy = malloc(strlen(s) + 1);
    if (!copy) vm_fatal("OutOfMemoryError");
    strcpy(copy, s);
    vm->interned[vm->interned_count++] = copy;
    return copy;
}

/*
 * A partir do caminho do .class principal, descobre o nome da classe (lendo
 * this_class) e o diretório de onde as demais classes serão carregadas.
 * Devolve 0 se o arquivo não puder ser lido.
 */
static int locate_main_class(const char *path, char **classpath, char **class_name)
{
    char err[512];
    ClassFile *cf = classfile_load(path, err, sizeof err);
    if (!cf) {
        fprintf(stderr, "Erro ao ler '%s': %s\n", path, err);
        return 0;
    }
    const char *name = cp_class_name(cf, cf->this_class);

    /* Tamanho do diretório do arquivo, sem a barra final (0 = diretório atual). */
    size_t dir_len = 0;
    for (size_t i = 0; path[i]; i++)
        if (path[i] == '/' || path[i] == '\\') dir_len = i;

    *classpath = malloc(dir_len + 2);
    *class_name = malloc(strlen(name) + 1);
    if (!*classpath || !*class_name) {
        classfile_free(cf);
        return 0;
    }
    if (dir_len > 0) {
        memcpy(*classpath, path, dir_len);
        (*classpath)[dir_len] = '\0';
    } else {
        strcpy(*classpath, ".");
    }
    strcpy(*class_name, name);
    classfile_free(cf);
    return 1;
}

/* Cria o String[] do main com os argumentos da linha de comando. */
static Array *make_args(VM *vm, int argc, char **argv)
{
    Array *args = heap_new_array(vm, "[Ljava/lang/String;", argc);
    for (int i = 0; i < argc; i++)
        ((u4 *)array_elems(args))[i] = ref_of(string_new(vm, argv[i]));
    return args;
}

int vm_run(const char *path, int argc, char **argv)
{
    char *classpath = NULL, *class_name = NULL;
    if (!locate_main_class(path, &classpath, &class_name)) {
        free(classpath);
        free(class_name);
        return 1;
    }

    /* Alocada no heap (e não na pilha do C) porque é modificada depois do
     * setjmp: assim seus campos continuam válidos após um longjmp. */
    VM *vm = calloc(1, sizeof *vm);
    if (!vm) {
        free(classpath);
        free(class_name);
        return 1;
    }
    vm->classpath = classpath;
    current_vm = vm;

    if (setjmp(vm->exit_jmp) == 0) {
        Class *main_class = class_load(vm, class_name);
        Method *main_method = class_find_method(main_class, "main", "([Ljava/lang/String;)V");
        if (!main_method || !(main_method->access & ACC_STATIC))
            vm_fatal("a classe %s não tem o método public static void main(String[])", class_name);

        Frame *f = frame_push(vm, main_method, FRAME_MAIN, 0);
        f->locals[0] = ref_of(make_args(vm, argc, argv));

        /* O <clinit> da classe principal (e das superclasses) roda antes do main:
         * os frames dele ficam acima do frame do main. */
        class_initialize(vm, main_class);
        interp_run(vm);
    }

    fflush(stdout);
    int code = vm->exit_code;

    while (vm->frame) frame_pop(vm);
    heap_free_all(vm);
    classes_free_all(vm);
    for (size_t i = 0; i < vm->interned_count; i++)
        free(vm->interned[i]);
    free(vm->interned);
    free(vm->classpath);
    free(vm);
    free(class_name);
    current_vm = NULL;
    return code;
}
