# Atividades de cada membro na JVM

JVM (leitor-exibidor e interpretador de arquivos .class), Software Básico (UnB).
Repositório: https://github.com/LucasMABF/SB

A divisão seguiu o projeto lógico (`docs/PROJETO_JVM.md`): cada membro ficou
com uma das partes a) a f), em um arquivo próprio. O leitor-exibidor, da
entrega anterior, está em `docs/ATIVIDADES.md`.

| Membro | Matrícula | Parte da JVM | Arquivos |
|---|---|---|---|
| Gabriel Pinto | 241002331 | a) Laço principal e instruções básicas | `interpreter.c`, `opcodes.c` |
| Antonio Coelho | 241038100 | b, d, e) Heap, arrays e objetos | `heap.c` |
| Lucas Mendes | 241020750 | c) Área de métodos e coordenação | `method_area.c` |
| Leonardo Mileo | 241032690 | f) Frames, chamadas e exceções | `frames.c` |
| Daniel Morais | 242042396 | Biblioteca simulada, integração e testes | `native.c`, `vm.c`, `main.c` |

## Gabriel Pinto: laço principal e instruções básicas (`src/interpreter.c`, `src/opcodes.c`)

- Laço principal (`interp_run`): lê o opcode no pc do frame atual e chama o
  handler da tabela `OPCODES`, que ganhou uma coluna com a função de cada
  instrução.
- Pilha de operandos e variáveis locais de 32 bits (`u4`); `long` e `double`
  ocupam dois slots (parte alta e parte baixa).
- Constantes (`iconst`, `bipush`, `sipush`, `ldc`, `ldc_w`, `ldc2_w`, incluindo
  as strings do pool), load/store, `iinc` e `wide`.
- Pilha (`pop`, `dup*`, `swap`) e aritmética de `int`, `long`, `float` e
  `double` com o resultado do Java: estouro com volta, divisão por zero com
  `ArithmeticException`, `%` de ponto flutuante e NaN.
- Conversões (`i2l`, `d2i`, ...), com saturação de `float`/`double` para
  inteiro; comparações (`lcmp`, `fcmpl`, `dcmpg`, ...); desvios (`if*`,
  `goto`, `goto_w`, `jsr`, `ret`), `tableswitch` e `lookupswitch`.

## Antonio Coelho: heap, arrays e objetos (`src/heap.c`)

- Cabeçalho comum (`ObjectHeader`) para objetos e arrays; o array guarda o
  descritor (`[I`, `[LCarta;`), usado por `instanceof` e `checkcast`.
- Tabela de referências: a referência guardada nos slots é um índice de 32
  bits na tabela, que guarda o ponteiro de cada objeto (0 é `null`); a tabela
  cresce sob demanda e é liberada inteira no fim da execução.
- `new` (inicializando a classe antes), `newarray`, `anewarray`,
  `multianewarray` e `arraylength`.
- `getfield` e `putfield`, com o campo resolvido pela área de métodos.
- `xaload` e `xastore`, com `NullPointerException`,
  `ArrayIndexOutOfBoundsException` e `NegativeArraySizeException`.

## Lucas Mendes: área de métodos e coordenação (`src/method_area.c`)

- Carga das classes sob demanda, do diretório da classe principal, usando o
  parser do leitor-exibidor; as classes `java/*` vêm da biblioteca simulada.
- Ligação: superclasse e interfaces, verificação dos metadados e do bytecode
  (`VerifyError`), layout dos campos (os herdados primeiro) e o atributo Code
  decodificado uma vez por método.
- Estados da classe e `<clinit>`: o frame do `<clinit>` é empilhado e a
  instrução que pediu a classe é executada de novo depois dele.
- Resolução das referências do pool (Class, Fieldref, Methodref,
  InterfaceMethodref e String), guardada em cache.
- `getstatic` e `putstatic`.
- Coordenação: projeto lógico, divisão das partes, integração e revisão.

## Leonardo Mileo: frames, chamadas e exceções (`src/frames.c`)

- Frame com variáveis locais, pilha de operandos e pc; `frame_push` e
  `frame_pop`, com `StackOverflowError` na recursão muito profunda.
- `invokestatic`, `invokespecial`, `invokevirtual` e `invokeinterface`: passagem
  dos argumentos, escolha do método virtual pela classe do objeto e chamada
  dos métodos da biblioteca simulada.
- `ireturn`, `lreturn`, `freturn`, `dreturn`, `areturn` e `return`, levando o
  valor para a pilha do chamador.
- `athrow`: busca na tabela de exceções (com o tipo do catch e as
  subclasses) e desempilhamento dos frames.
- Exceção não tratada: mensagem em stderr no formato da JVM do Java e código
  de saída 1.

## Daniel Morais: biblioteca simulada, integração e testes (`src/native.c`, `src/vm.c`, `src/main.c`)

- Modos `view` e `run` no `main`; `vm_run` executa o `main` com os argumentos,
  roda o `<clinit>` da classe principal e libera a memória no fim.
- Códigos de saída (0 ou 1), `vm_exception` (exceções, no formato da JVM do
  Java) e `vm_fatal` (erros fatais), que voltam para `vm_run` por `longjmp`.
- Biblioteca simulada em C: `Object`, `String`, `StringBuffer`,
  `StringBuilder`, `System.out` (com `float` e `double` impressos como no
  Java) e `Throwable`, `Exception` e `RuntimeException`.
- `instanceof` e `checkcast`.
- Testes: gabarito gerado com a JVM do Java em `tests/esperado/`,
  `scripts/run_jvm_tests.sh` e `make test-jvm`; `make cppcheck` sem achados.
