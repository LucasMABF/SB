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

No Windows (MinGW), o mesmo comando gera `jvm.exe`; com o Make do MinGW, use
`mingw32-make`.

## Execução

```sh
./jvm run examples/Belote.class            # executa o main
./jvm run tests/classes/TesteStrings.class # outras classes vêm do mesmo diretório
./jvm view examples/Belote.class           # exibe o .class (leitor-exibidor)
./jvm view examples/Belote.class > out.txt # saída do exibidor em arquivo
./jvm examples/Belote.class                # o mesmo que view
```

As demais classes usadas pelo programa (ex.: `Carta` e `Jogador` no `Belote`)
são carregadas do diretório do arquivo passado. Os argumentos depois do arquivo
vão para o `String[] args` do `main`.

Código de saída do `run`: 0 se o `main` terminou, 1 se uma exceção não foi
tratada (a mensagem e o stack trace vão para stderr, como na JVM do Java) ou se
houve um erro fatal (classe inexistente, `.class` corrompido), ou o valor de
`System.exit(n)`.

## A JVM (modo run)

Estruturas (ver `docs/PROJETO_JVM.md`):

- **Slot**: união de 8 bytes usada nas variáveis locais e na pilha de
  operandos; `long`/`double` ocupam dois slots, como na JVMS.
- **Seleção da instrução**: o byte do opcode indexa a tabela `OPCODES`
  (`opcodes.c`), que guarda o mnemônico usado pelo exibidor e o *handler* usado
  pela JVM.
- **Heap**: objetos e arrays com um cabeçalho comum, ligados numa lista e
  liberados no fim (sem coletor de lixo). Arrays guardam cada elemento com o
  tamanho real do tipo.
- **Área de métodos**: classes carregadas sob demanda (superclasse antes), com o
  layout dos campos calculado na carga, o `Code` decodificado uma vez, os
  estados carregada → ligada → inicializando → inicializada e a resolução do
  pool guardada em cache.
- **Pilha de frames**: um bloco por chamada com `max_locals + max_stack` slots.

Diferenças em relação ao projeto lógico (`docs/PROJETO_JVM.md`):

- O `Slot` tem o `int64_t l` como primeiro membro (e não o `int32_t i`), para
  que `Slot s = {0}` zere os 8 bytes.
- O `Frame` ganhou `kind` (main, invoke, `<clinit>` ou chamado por um nativo) e
  `return_advance`: o pc do chamador só avança quando o método retorna, para
  que a busca na tabela de exceções use o pc do `invoke`.
- As exceções geradas pela própria JVM também podem ser capturadas por
  `try/catch` (o projeto previa imprimir e encerrar).
- O `Array` guarda o descritor (`"[I"`, `"[LCarta;"`) em vez do `atype`, usado
  por `instanceof`, `checkcast` e `aastore`.

Implementado:

- Os 202 opcodes da JVMS, exceto `invokedynamic`: constantes, load/store,
  pilha, aritmética e lógica com a semântica do Java (overflow de int/long,
  divisão por zero, `INT_MIN / -1`, deslocamentos), conversões que saturam,
  comparações com NaN, desvios, `tableswitch`, `lookupswitch`, `wide`,
  `jsr`/`ret`.
- Objetos: `new`, `getfield`/`putfield` (com campos herdados e sombreados),
  `getstatic`/`putstatic`, `instanceof`, `checkcast`.
- Arrays de todos os tipos: `newarray`, `anewarray`, `multianewarray`,
  `arraylength`, `xaload`/`xastore` com checagem de null, limites e tipo
  (`ArrayStoreException`).
- Chamadas: `invokestatic`, `invokespecial` (construtores, privados e
  `super.metodo()`), `invokevirtual` e `invokeinterface` polimórficos (incluindo
  métodos `default` de interfaces), recursão (até 4096 frames;
  `StackOverflowError` acima disso).
- Inicialização de classes: `<clinit>` no primeiro uso ativo, superclasse antes,
  e o atributo `ConstantValue`.
- Exceções: `athrow`, busca na tabela de exceções subindo pelos frames, `catch`
  pela superclasse, `finally`. As exceções da própria JVM (divisão por zero,
  índice inválido, `null`, tamanho negativo, cast inválido, estouro da pilha) são
  objetos de verdade e podem ser capturadas por `try/catch`. Sem tratamento, a
  JVM imprime `Exception in thread "main" ...` com o stack trace (classe, método,
  arquivo e linha).
- Biblioteca Java simulada em C (`native.c`): `Object` (incluindo `clone()` de
  arrays), `String` (com `length`, `charAt`, `equals`, `hashCode`,
  `compareTo`, `substring`, `indexOf`, `concat`, `valueOf`), `StringBuilder` e
  `StringBuffer`, `System.out`/`System.err` com `print`/`println` de todos os
  tipos e de `char[]` (float e double no formato do Java),
  `System.arraycopy`/`exit`/`currentTimeMillis`, `Math` (`abs`, `max`, `min`,
  `sqrt`, `pow`), `Throwable` e as exceções comuns. `println(obj)` e
  `"" + obj` chamam o `toString()` escrito no programa.
- Robustez: um `.class` corrompido não derruba a JVM. Pilha, variáveis
  locais, desvios e operandos têm checagem de limites; toda referência é
  conferida contra o registro de objetos do heap antes de ser usada; e os
  argumentos dos métodos nativos são conferidos pelo descritor. O resultado é
  um `VerifyError` com mensagem, e não um acesso inválido à memória.

Não implementado:

- `invokedynamic`: lambdas e a concatenação de strings do Java 9+. Os programas
  devem ser compilados com `javac --release 8` e sem lambdas.
- Threads: `monitorenter`/`monitorexit` só testam a referência.
- Coletor de lixo: a memória é liberada no fim da execução.
- Verificação completa do bytecode (o verificador de tipos da JVMS, com o
  StackMapTable): só as checagens de robustez descritas acima.
- Classes da biblioteca Java que não estão em `native.c` (ex.: `ArrayList`,
  `Integer`, `Scanner`): a JVM avisa qual classe faltou e encerra.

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
  formato Modified UTF-8 na exibição (a JVM os imprime corretamente).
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
- `tests/java/` e `tests/classes/`: classes extras. Para a JVM: `TesteExcecoes`,
  `TesteNaoTratada`, `TesteObjetos`, `TesteNumeros`, `TesteArrays`,
  `TesteStrings`, `TesteRecursao` e `TesteWide`. Para recompilar (JDK 9+):

  ```sh
  javac -encoding UTF-8 -g --release 8 -d tests/classes tests/java/*.java
  ```

- `tests/esperado/`: a saída da JVM do Java (`java -cp <dir> <Classe>`) para
  cada classe com `main`, incluindo os 14 exemplos da disciplina que têm `main`.
  O `make test-jvm` executa cada uma na nossa JVM e compara a saída (e, para a
  exceção não tratada, o código de saída e o stderr).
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
- `make entrega GRUPO=N VIDEO=video.mp4`: monta em `entrega/` os dois zips,
  `GrupoN_JVM_codigo.zip` e `GrupoN_JVM_video_avaliacoes.zip`, conferindo se
  a tabela de notas está completa.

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
| `src/runtime.h` | Estruturas da JVM: Slot, heap, Class, Method, Field, Frame, VM |
| `src/handlers.h` | Declaração das funções que executam cada instrução |
| `src/interpreter.c` | Laço principal e instruções básicas (constantes, load/store, pilha, aritmética, conversões, comparações, desvios, switches) |
| `src/heap.c` | Objetos e arrays: `new`, `newarray`, `anewarray`, `multianewarray`, `arraylength`, `getfield`, `putfield`, `xaload`, `xastore` |
| `src/method_area.c` | Carga, ligação e inicialização das classes, resolução do pool, `getstatic`, `putstatic` |
| `src/frames.c` | Frames, `invoke*`, `return`, método virtual, `athrow`, tabela de exceções e stack trace |
| `src/native.c` | Biblioteca Java simulada, `instanceof` e `checkcast` |
| `src/vm.c` | Criação da VM, execução do `main` e encerramento |

Referência: JVMS SE 8, capítulos 4 a 6 (https://docs.oracle.com/javase/specs/jvms/se8/html/).
