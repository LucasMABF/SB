# JVM e Leitor-Exibidor de arquivos .class

Trabalho da disciplina de Software Básico (UnB), em C99. O programa `jvm` tem
dois modos, sobre o mesmo parser de `.class`:

- **`view`** (leitor-exibidor): exibe as estruturas do `.class` de forma similar
  ao jclasslib: informações gerais, pool de constantes (com índices e valores
  resolvidos), interfaces, fields, métodos, atributos e bytecode (mnemônicos,
  com os operandos que apontam para o pool mostrando a constante referenciada).
- **`run`** (JVM): executa o método `main` da classe, interpretando o bytecode.

O projeto lógico da JVM (estruturas de dados e divisão das partes) está em
`docs/PROJETO_JVM.md`.

## Compilação

Requisitos: GCC (C99) e GNU Make. Não há dependências externas além da
biblioteca matemática do C (`-lm`).

```sh
make
```

Opções de compilação utilizadas: `gcc -std=c99 -Wall -Wextra -pedantic -O2 -g`,
ligando com `-lm` (compila sem nenhum warning).

Sem o Make (qualquer sistema com GCC):

```sh
gcc -std=c99 -Wall -Wextra -pedantic -O2 -g src/*.c -o jvm -lm
```

No Windows, com o MinGW (GCC para Windows) instalado, o mesmo vale no Prompt
de Comando, no PowerShell ou no Git Bash, sem precisar do WSL. O Make do MinGW
se chama `mingw32-make` e o executável é `jvm.exe`:

```bat
mingw32-make
jvm.exe run examples\Belote.class
jvm.exe view examples\Belote.class
```

No PowerShell, use `.\jvm.exe`. Para apagar o executável: `del jvm.exe`. Os
demais alvos do Make (testes e analisadores) usam comandos do Linux e precisam
do Git Bash ou do WSL.

## Execução

```sh
./jvm run examples/Belote.class            # executa o main
./jvm view examples/Belote.class           # exibe o .class (leitor-exibidor)
./jvm view examples/Belote.class > out.txt # saída do exibidor em arquivo
./jvm examples/Belote.class                # o mesmo que view
```

As demais classes usadas pelo programa (ex.: `Carta` e `Jogador` no `Belote`)
são carregadas do diretório do arquivo passado. Os argumentos depois do arquivo
vão para o `String[] args` do `main`.

Código de saída do `run`: 0 se o `main` terminou; 1 se houve uma exceção (a
mensagem vai para stderr no formato da JVM do Java,
`Exception in thread "main" java.lang.ArithmeticException: / by zero`) ou um
erro fatal (por exemplo, uma classe inexistente).

## A JVM (modo run)

Estruturas (ver `docs/PROJETO_JVM.md` e `src/runtime.h`):

- **Slots de 32 bits**: as variáveis locais, a pilha de operandos e os campos
  guardam `u4`. `int`, `float` e referência ocupam um; `long` e `double`
  ocupam dois (parte alta e parte baixa), como na JVMS.
- **Referências**: uma referência é um índice de 32 bits na tabela de
  referências da VM, que guarda o ponteiro de cada objeto; 0 é `null`. Assim
  ela cabe num slot tanto em máquinas de 32 quanto de 64 bits.
- **Seleção da instrução**: o byte do opcode indexa a tabela `OPCODES`
  (`opcodes.c`), que guarda o mnemônico usado pelo exibidor e o *handler* usado
  pela JVM.
- **Heap**: objetos e arrays com um cabeçalho comum, alocados com `calloc` e
  liberados no fim pela tabela de referências (sem coletor de lixo). Arrays
  guardam cada elemento com o tamanho do tipo.
- **Área de métodos**: classes carregadas sob demanda (superclasse antes), com
  verificação, o layout dos campos calculado na carga, o `Code` decodificado
  uma vez, os estados carregada → ligada → inicializando → inicializada e a
  resolução do pool guardada em cache.
- **Pilha de frames**: um bloco por chamada com `max_locals + max_stack` slots.

Implementado:

- Os 202 opcodes da JVMS, exceto `invokedynamic`: constantes, load/store,
  pilha, aritmética e lógica com a semântica do Java (overflow de int/long,
  `INT_MIN / -1`, deslocamentos), conversões, comparações com NaN, desvios,
  `tableswitch`, `lookupswitch`, `wide`, `jsr`/`ret`.
- Objetos: `new`, `getfield`/`putfield` (com campos herdados),
  `getstatic`/`putstatic`, `instanceof`, `checkcast`.
- Arrays de todos os tipos: `newarray`, `anewarray`, `multianewarray`,
  `arraylength`, `xaload`/`xastore`.
- Chamadas: `invokestatic`, `invokespecial` (construtores, privados e
  `super.metodo()`), `invokevirtual` e `invokeinterface` polimórficos, recursão.
- Ligação: verificação dos metadados (só `java/lang/Object` não tem
  superclasse, interfaces herdam de `java/lang/Object`, nenhuma classe herda de
  uma classe `final`) e do bytecode (tamanho do código, cada instrução inteira
  dentro do código, inclusive os switches, e a tabela de exceções apontando para
  dentro do código), com `VerifyError`; e preparação dos campos estáticos.
- Erros de ligação nas instruções: `IncompatibleClassChangeError` (por
  exemplo, `invokestatic` num método de instância ou `getfield` num campo
  estático), `NoSuchFieldError`, `NoSuchMethodError` e `AbstractMethodError`.
- Inicialização de classes: `<clinit>` no primeiro uso ativo, superclasse antes,
  e o atributo `ConstantValue`.
- Exceções lançadas pelo programa: `athrow`, busca na tabela de exceções
  subindo pelos frames e `catch` pela superclasse. Sem tratamento, a JVM imprime
  `Exception in thread "main" <classe>: <mensagem>` e encerra.
- Exceções geradas pela própria JVM (divisão por zero, `null`, índice fora do
  array, tamanho negativo, cast inválido, estouro da pilha): a JVM imprime a
  exceção no mesmo formato e encerra.
- Biblioteca Java simulada em C (`native.c`): `Object`, `String` (as strings do
  programa e `new String()`), `StringBuffer` e `StringBuilder` (`append` e
  `toString`), `System.out` com `print`/`println` de `int`, `long`, `float`,
  `double`, `char` e `String` (float e double no formato do Java), e
  `Throwable`, `Exception` e `RuntimeException` para as exceções do programa.

Não implementado:

- `invokedynamic`: lambdas e a concatenação de strings do Java 9+. Os programas
  devem ser compilados com `javac --release 8` e sem lambdas.
- Threads: `monitorenter`/`monitorexit` não têm efeito.
- Coletor de lixo: a memória é liberada no fim da execução.
- `try/catch` de exceções geradas pela própria JVM: elas encerram a execução.
- O verificador de tipos da JVMS (que confere o tipo de cada valor na pilha
  com o StackMapTable): só as verificações da ligação descritas acima.
- Classes da biblioteca Java que não estão em `native.c` (ex.: `Math`,
  `Integer`, `ArrayList`): a JVM avisa qual classe ou método faltou e encerra.

## O que o exibidor mostra (modo view)

- **Informações gerais**: magic, versões (com o nome da versão do Java, ex.: `52 [1.8]`),
  access flags decodificadas, this/super class e contadores.
- **Pool de constantes**: todas as entradas com índice e tipo; cada referência
  mostra o índice e o valor resolvido (`cp #12 <java/lang/Object>`). Integer,
  Float, Long e Double mostram os bytes e o valor; Long/Double ocupam dois slots.
  Strings com `\n`, `\t`, `\r` e o caractere nulo são exibidas com escape.
- **Interfaces, fields e métodos**: nome, descritor e access flags.
- **Bytecode**: os 202 opcodes da JVMS, com mnemônico e operandos. Operandos que
  apontam para o pool exibem a constante
  (`invokevirtual #4 <java/io/PrintStream.println : (I)V>`); desvios mostram o
  destino absoluto e o deslocamento (`ifeq 12 (+8)`). Inclui `tableswitch`,
  `lookupswitch` e `wide`.
- **Atributos decodificados**: Code (com a tabela de exceções), SourceFile,
  ConstantValue, Signature, Exceptions, LineNumberTable e LocalVariableTable.

Não implementado no exibidor:

- Os demais atributos (ex.: StackMapTable, InnerClasses, BootstrapMethods,
  anotações) não são decodificados: aparecem como dump hexadecimal, com nome e
  tamanho. Dos exemplos da disciplina, só a StackMapTable aparece (em 2 métodos).
- Caracteres fora do BMP (ex.: emoji) em strings não são convertidos do
  formato Modified UTF-8 na exibição.
- Interface gráfica em árvore como a do jclasslib: a exibição é em texto.

## Testes e analisadores

```sh
make test                # exibidor em todos os .class + JVM comparada com o Java
make test-view           # só o exibidor (saída em out/)
make test-jvm            # só a JVM (saída em out/jvm/)
make asan                # recompila com AddressSanitizer/UBSan
make cppcheck            # análise estática (falha se houver qualquer aviso)
make fuzz                # fuzzing com libFuzzer por 60 s (precisa do clang)
make fuzz FUZZ_TIME=600  # fuzzing por 10 min
make clean
```

- `examples/`: classes fornecidas na disciplina. O `cafebabe.class` não é um
  .class (é um executável do Windows) e deve ser rejeitado com erro.
- `tests/java/` e `tests/classes/`: classes extras. `TesteWide` é executado pela
  JVM; `Recursos` e `Largo` são usados pelo exibidor. Para recompilar (JDK 9+):

  ```sh
  javac -encoding UTF-8 -g --release 8 -d tests/classes tests/java/*.java
  ```

- `tests/esperado/`: a saída da JVM do Java (`java -cp <dir> <Classe>`) para
  cada classe com `main` (os 14 exemplos da disciplina que têm `main` e o
  `TesteWide`). O `make test-jvm` executa cada uma na nossa JVM e compara a
  saída.
- O harness do libFuzzer (`fuzz/fuzz_classfile.c`) passa cada entrada gerada
  pelo parser e, se ela for aceita, por toda a exibição. As sementes são os
  `.class` de `examples/` e `tests/classes/`. Entradas que causam crash são
  salvas em `build/fuzz/`.

## Entrega

Wiki do projeto (Doxygen), com o diagrama de comunicação entre os módulos:
https://lucasmabf.github.io/SB/. As páginas ficam em `docs/wiki/` e são
publicadas pelo GitHub Actions (`.github/workflows/wiki.yml`) a cada push na
`main`. Para gerar localmente:

```sh
make docs       # build/docs/html/index.html (precisa do Doxygen)
```

JVM:

- `docs/wiki/arquitetura.md`: módulos e diagrama de comunicação.
- `docs/ATIVIDADES_JVM.md`: atividades de cada membro.
- `docs/AVALIACOES.md`: tabela das notas que cada membro dá aos demais.
- `docs/ROTEIRO_VIDEO_JVM.md`: roteiro do vídeo de 5 minutos.
- `make entrega GRUPO=N VIDEO=video.mp4`: monta `entrega/GrupoN_JVM.zip` com
  o código (os fontes, o `Makefile` e o necessário para `make test`,
  `make cppcheck` e `make fuzz`: `fuzz/`, os scripts de teste, `examples/` e
  `tests/`), o vídeo e três arquivos de texto: o link da wiki, as atividades e
  as notas (com as médias), conferindo se a tabela de notas está completa.
  `make docs` e `make entrega` ficam em `entrega.mk`, que não vai no zip.

Entregas anteriores:

- `Leitor-Exibidor_SB_logo.pdf`: slides com exemplos das seções exibidas pelo leitor-exibidor.
- `docs/PROJETO_JVM.md` e `docs/slides_projeto.pdf`: projeto lógico da JVM.
- `docs/ATIVIDADES.md`: resumo das atividades de cada membro (leitor-exibidor).
- `docs/ROTEIRO_VIDEO.md`: roteiro do vídeo de 5 minutos (leitor-exibidor).

## Estrutura

| Arquivo | Responsabilidade |
|---|---|
| `src/main.c` | Ponto de entrada: modos `view` e `run` |
| `src/reader.[ch]` | Leitura big-endian com checagem de limites |
| `src/classfile.[ch]` | Estruturas do .class e parser |
| `src/constant_pool.[ch]` | Resolução e exibição do pool de constantes |
| `src/access_flags.[ch]` | Decodificação das access flags |
| `src/opcodes.[ch]` | Tabela de opcodes (mnemônico, tipo de operando e handler) |
| `src/bytecode.[ch]` | Disassembler do atributo Code |
| `src/attributes.[ch]` | Decodificação dos atributos |
| `src/printer.[ch]` | Exibição das seções |
| `src/util.[ch]` | Indentação, títulos e dump hexadecimal |
| `src/runtime.h` | Estruturas da JVM: heap, tabela de referências, Class, Method, Field, Frame, VM |
| `src/handlers.h` | Declaração das funções que executam cada instrução |
| `src/interpreter.c` | Laço principal e instruções básicas (constantes, load/store, pilha, aritmética, conversões, comparações, desvios, switches) |
| `src/heap.c` | Tabela de referências e objetos e arrays: `new`, `newarray`, `anewarray`, `multianewarray`, `arraylength`, `getfield`, `putfield`, `xaload`, `xastore` |
| `src/method_area.c` | Carga, ligação (com a verificação) e inicialização das classes, resolução do pool, `getstatic`, `putstatic` |
| `src/frames.c` | Frames, `invoke*`, `return`, método virtual, `athrow` e tabela de exceções |
| `src/native.c` | Biblioteca Java simulada, `instanceof` e `checkcast` |
| `src/vm.c` | Criação da VM, execução do `main`, exceções e encerramento |

Referência: JVMS SE 8, capítulos 4 a 6 (https://docs.oracle.com/javase/specs/jvms/se8/html/).
