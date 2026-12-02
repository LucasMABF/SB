/**
 * @file vm.c
 * @brief Ciclo de vida da JVM: carrega a classe principal, executa o main e
 *        libera tudo no fim.
 *
 * A execução termina de quatro formas, todas passando por vm_run:
 *   - o main retorna normalmente (código de saída 0);
 *   - uma exceção não é tratada (código 1, mensagem em stderr);
 *   - System.exit(n) (código n);
 *   - erro fatal da VM, como uma classe inexistente ou um .class corrompido
 *     (código 1). Esses casos usam longjmp para voltar direto a vm_run.
 */
#include "runtime.h"
#include "constant_pool.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* VM em execução: usada por vm_fatal, que pode ser chamada de qualquer lugar. */
static VM *current_vm;

void vm_fatal(const char *fmt, ...)
{
    va_list ap;
    fflush(stdout);
    fprintf(stderr, "Erro fatal da JVM: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
    if (!current_vm) exit(1);
    current_vm->exit_code = 1;
    longjmp(current_vm->exit_jmp, 1);
}

void vm_exit(VM *vm, int code)
{
    vm->exit_code = code;
    longjmp(vm->exit_jmp, 1);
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
 * this_class) e o diretório de onde as demais classes serão carregadas. Para
 * uma classe em pacote (ex.: a/b/C em dir/a/b/C.class) o classpath é "dir".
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

    /* Tira do diretório o caminho do pacote, se ele estiver lá. */
    const char *slash = strrchr(name, '/');
    size_t pkg_len = slash ? (size_t)(slash - name) : 0;
    if (pkg_len > 0 && dir_len >= pkg_len) {
        size_t start = dir_len - pkg_len;
        int match = (start == 0 || path[start - 1] == '/' || path[start - 1] == '\\');
        for (size_t i = 0; i < pkg_len && match; i++) {
            char c = path[start + i];
            match = ((c == '\\' ? '/' : c) == name[i]);
        }
        if (match) dir_len = (start > 0) ? start - 1 : 0;
    }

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
        ((Object **)array_elems(args))[i] = string_new(vm, argv[i]);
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
        Method *main_method = NULL;
        for (u2 i = 0; i < main_class->methods_count; i++) {
            Method *m = &main_class->methods[i];
            if (strcmp(m->name, "main") == 0 && strcmp(m->descriptor, "([Ljava/lang/String;)V") == 0 &&
                (m->access & ACC_STATIC))
                main_method = m;
        }
        if (!main_method)
            vm_fatal("a classe %s não tem o método public static void main(String[])", class_name);

        Frame *f = frame_push(vm, main_method, FRAME_MAIN, 0);
        if (!f) vm_fatal("StackOverflowError");
        f->locals[0].ref = make_args(vm, argc, argv);

        /* O <clinit> da classe principal (e das superclasses) roda antes do main:
         * os frames dele ficam acima do frame do main. */
        class_initialize(vm, main_class);
        interp_run(vm, NULL);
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
