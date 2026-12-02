/**
 * @file main.c
 * @brief Ponto de entrada: exibe (view) ou executa (run) um arquivo .class.
 *
 * Uso: ./jvm view <arquivo.class>          exibe as estruturas do .class
 *      ./jvm run  <arquivo.class> [args]   executa o método main
 *      ./jvm <arquivo.class>               o mesmo que view
 *
 * As outras classes usadas pelo programa são carregadas do mesmo diretório
 * do arquivo. A saída do exibidor pode ser salva com ./jvm view X.class > X.txt
 */
#include "classfile.h"
#include "printer.h"
#include "runtime.h"

#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

static int usage(void)
{
    fprintf(stderr,
            "Uso: ./jvm view <arquivo.class>          exibe o .class\n"
            "     ./jvm run  <arquivo.class> [args]   executa o main\n");
    return 1;
}

static int view(const char *path)
{
    char err[512];
    ClassFile *cf = classfile_load(path, err, sizeof err);
    if (!cf) {
        fprintf(stderr, "Erro ao ler '%s': %s\n", path, err);
        return 1;
    }
    print_class(cf);
    classfile_free(cf);
    return 0;
}

int main(int argc, char **argv)
{
#ifdef _WIN32
    /* A saída é UTF-8 (acentos das strings); o console do Windows usa outra página de código. */
    SetConsoleOutputCP(CP_UTF8);
#endif

    if (argc >= 3 && strcmp(argv[1], "run") == 0) return vm_run(argv[2], argc - 3, argv + 3);
    if (argc == 3 && strcmp(argv[1], "view") == 0) return view(argv[2]);
    if (argc == 2 && strcmp(argv[1], "run") != 0 && strcmp(argv[1], "view") != 0) return view(argv[1]);
    return usage();
}
