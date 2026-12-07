# Leitor-exibidor e interpretador de .class

Trabalho da disciplina de Software Básico (UnB), em C99. O programa `jvm` lê
arquivos `.class` do Java 8 e tem dois modos, sobre o mesmo parser:

- **leitor-exibidor** (`./jvm view`): mostra as estruturas do `.class`, como o
  jclasslib: informações gerais, pool de constantes com os valores resolvidos,
  interfaces, fields, métodos, atributos e o bytecode;
- **interpretador** (`./jvm run`): executa o método `main` da classe.

| Integrante | Matrícula |
|---|---|
| Antonio Coelho | 241038100 |
| Daniel Morais | 242042396 |
| Gabriel Pinto | 241002331 |
| Leonardo Mileo | 241032690 |
| Lucas Mendes | 241020750 |

## Páginas desta wiki

- [Arquitetura e diagrama de comunicação entre os módulos](arquitetura.md)
- [Atividades de cada membro](../ATIVIDADES_JVM.md)
- Documentação de cada arquivo, estrutura e função: menu **Arquivos** e
  **Estruturas de dados**.

## Como compilar

Requisitos: GCC (C99) e GNU Make. A única biblioteca usada é a matemática do C
(`-lm`).

```sh
make                # no Windows (MinGW): mingw32-make
```

Sem o Make, um único comando:

```sh
gcc -std=c99 -Wall -Wextra -pedantic -O2 -g src/*.c -o jvm -lm
```

O código compila sem nenhum warning com essas opções. No Windows, com o MinGW
instalado, o `mingw32-make` funciona no Prompt de Comando, no PowerShell ou no
Git Bash, sem precisar do WSL, e gera `jvm.exe`:

```bat
mingw32-make
jvm.exe run examples\Belote.class
```

## Como rodar

```sh
./jvm view examples/Belote.class            # leitor-exibidor
./jvm view examples/Belote.class > out.txt  # saída do exibidor em arquivo
./jvm run  examples/Belote.class            # interpretador: executa o main
./jvm run  examples/fibonacci.class
```

As outras classes usadas pelo programa (no `Belote`, as classes `Carta` e
`Jogador`) são carregadas do diretório do arquivo passado. Os argumentos
depois do arquivo vão para o `String[] args` do `main`.

Código de saída do `run`: 0 se o `main` terminou; 1 se houve uma exceção
(mensagem em stderr no formato da JVM do Java, por exemplo
`Exception in thread "main" java.lang.ArithmeticException: / by zero`) ou um
erro fatal.

Os programas devem ser compilados com `javac --release 8`.

## Testes e analisadores

```sh
make test       # test-view (exibidor) e test-jvm (interpretador)
make test-jvm   # roda 15 programas e compara com a saída da JVM do Java
make asan       # recompila com AddressSanitizer/UBSan
make cppcheck   # análise estática (falha se houver qualquer aviso)
make fuzz       # fuzzing com libFuzzer por 60 s (precisa do clang)
```

O gabarito do `test-jvm` está em `tests/esperado/`, gerado com a JVM do Java.
Esses alvos usam comandos do Linux: no Windows, rode-os no Git Bash ou no WSL.

## Instruções não implementadas

Das 202 instruções da JVMS SE 8, a JVM implementa 201. A que falta é:

| Opcode | Instrução | O que acontece |
|---|---|---|
| `0xba` | `invokedynamic` | A JVM encerra com a mensagem `invokedynamic não é suportado` e código 1 |

O `invokedynamic` aparece nas lambdas e na concatenação de strings do Java 9
em diante. Com `javac --release 8` e sem lambdas, ele não é gerado.

Os opcodes reservados `breakpoint` (`0xca`), `impdep1` (`0xfe`) e `impdep2`
(`0xff`) não aparecem em arquivos `.class` válidos: se aparecerem, a JVM
encerra com a mensagem `opcode reservado`.

Também ficaram de fora:

- threads: `monitorenter` e `monitorexit` não têm efeito;
- coletor de lixo: a memória é liberada no fim da execução;
- `try/catch` de exceções geradas pela própria JVM (divisão por zero, `null`,
  índice fora do array): a JVM imprime a exceção e encerra. As exceções
  lançadas pelo programa com `throw` podem ser capturadas;
- o verificador de tipos da JVMS (com o StackMapTable): na ligação, a JVM
  verifica os metadados da classe e o bytecode (cada instrução inteira dentro
  do código e a tabela de exceções apontando para dentro do código), e encerra
  com `VerifyError` se algo estiver errado;
- classes da biblioteca Java que não estão em `native.c` (por exemplo,
  `Math`, `ArrayList` e `Scanner`): a JVM diz qual classe faltou e encerra.

## Gerar esta wiki

```sh
make docs       # gera build/docs/html/index.html (precisa do Doxygen)
```
