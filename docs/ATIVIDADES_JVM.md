# Atividades de cada membro na JVM

JVM (leitor-exibidor e interpretador de arquivos .class), Software Básico (UnB).
Repositório: https://github.com/LucasMABF/SB

A divisão seguiu as partes a) a f) do projeto lógico (`docs/PROJETO_JVM.md`),
agrupadas por funcionalidade: cada membro ficou com um conjunto de
instruções e estruturas relacionadas, que podiam ser desenvolvidas em
paralelo. O leitor-exibidor, da entrega anterior, está em `docs/ATIVIDADES.md`.

| Membro | Matrícula | Parte da JVM | Arquivos |
|---|---|---|---|
| Gabriel Pinto | 241002331 | a) Execução e operações sobre a pilha | `interpreter.c`, `opcodes.c` |
| Leonardo Mileo | 241032690 | f) Fluxo de controle: desvios, frames, chamadas e exceções | `frames.c`, `interpreter.c`, `vm.c` |
| Antonio Coelho | 241038100 | b, d, e) Memória, objetos e arrays | `heap.c`, `native.c` |
| Lucas Mendes | 241020750 | c) Carga e ligação das classes e coordenação | `method_area.c` |
| Daniel Morais | 242042396 | Biblioteca Java simulada, integração e testes | `native.c`, `vm.c`, `main.c` |

## Gabriel Pinto: execução e operações sobre a pilha

- Laço principal (`interp_run`): lê o opcode no pc do frame atual e chama o
  handler da tabela `OPCODES`, que ganhou uma coluna com a função de cada
  instrução; instruções da mesma família (`iload_0` a `iload_3`, por exemplo)
  compartilham o handler.
- Slots de 32 bits: pilha de operandos e variáveis locais em `u4`, com as
  conversões entre `u4` e `int`, `float`, `long` e `double` (os dois últimos
  em dois slots, parte alta e parte baixa).
- Constantes (`iconst`, `bipush`, `sipush`, `ldc` e `ldc_w` de int e float,
  `ldc2_w`), load/store, `iinc` e `wide`.
- Pilha (`pop`, `dup*`, `swap`).
- Aritmética e lógica de `int`, `long`, `float` e `double` com o resultado do
  Java: estouro com volta, `INT_MIN / -1`, deslocamentos e `%` de ponto
  flutuante; conversões (`i2l`, `d2i`, ...) com saturação; comparações
  (`lcmp`, `fcmpl`, `dcmpg`, ...) com NaN.

## Leonardo Mileo: fluxo de controle (desvios, frames, chamadas e exceções)

- Desvios (`if*`, `goto`, `goto_w`), `tableswitch` e `lookupswitch` (com o
  padding de alinhamento) e `jsr`/`ret`.
- Frames: `frame_push` e `frame_pop`, um bloco por chamada com
  `max_locals + max_stack` slots, e `StackOverflowError` na recursão muito
  profunda.
- `invokestatic`, `invokespecial`, `invokevirtual` e `invokeinterface`:
  passagem dos argumentos, escolha do método virtual pela classe do objeto,
  `super.metodo()`, chamada dos métodos da biblioteca simulada,
  `IncompatibleClassChangeError` e `AbstractMethodError`.
- `ireturn`, `lreturn`, `freturn`, `dreturn`, `areturn` e `return`, levando o
  valor para a pilha do chamador; o pc do chamador só avança no retorno.
- `athrow`: busca na tabela de exceções (com o tipo do catch e as
  subclasses) e desempilhamento dos frames.
- Exceções sem tratamento e exceções geradas pela JVM (`vm_exception`):
  mensagem em stderr no formato da JVM do Java e código de saída 1.

## Antonio Coelho: memória, objetos e arrays

- Tabela de referências: a referência guardada nos slots é um índice de 32
  bits na tabela, que guarda o ponteiro de cada objeto (0 é `null`); a tabela
  cresce sob demanda e é liberada inteira no fim da execução.
- Cabeçalho comum (`ObjectHeader`) para objetos e arrays; objetos com um
  `u4` por campo (`long` e `double` em dois) e `new`, inicializando a classe
  antes.
- `getfield` e `putfield`, com `NoSuchFieldError` e
  `IncompatibleClassChangeError`.
- Arrays de todos os tipos, com cada elemento no tamanho do tipo: `newarray`,
  `anewarray`, `multianewarray`, `arraylength`, `xaload` e `xastore`, com
  `NullPointerException`, `ArrayIndexOutOfBoundsException` e
  `NegativeArraySizeException`.
- `instanceof` e `checkcast` (com `ClassCastException`), usando o descritor
  guardado no array (`[I`, `[LCarta;`) e a hierarquia das classes.

## Lucas Mendes: carga e ligação das classes e coordenação

- Carga das classes sob demanda, do diretório da classe principal, usando o
  parser do leitor-exibidor; as classes `java/*` vêm da biblioteca simulada.
- Verificação na ligação: metadados da classe e bytecode (cada instrução
  dentro do código e a tabela de exceções), com `VerifyError`.
- Preparação: layout dos campos (os herdados primeiro, `long` e `double` em
  dois slots), campos estáticos zerados e o atributo `ConstantValue`.
- Estados da classe e `<clinit>`: a superclasse é inicializada antes, e a
  instrução que pediu a classe é executada de novo depois do `<clinit>`.
- Resolução das referências do pool (Class, Fieldref, Methodref e
  InterfaceMethodref), guardada em cache, com `NoSuchFieldError` e
  `NoSuchMethodError`; `getstatic` e `putstatic`.
- Coordenação: projeto lógico, divisão das partes, integração e revisão.

## Daniel Morais: biblioteca Java simulada, integração e testes

- Modos `view` e `run` no `main`; `vm_run` carrega a classe principal, cria o
  `String[] args`, roda o `<clinit>` e o `main` e libera a memória no fim;
  `vm_fatal` para os erros fatais, que volta para `vm_run` por `longjmp`.
- Biblioteca simulada em C, pela tabela `{classe, método, descritor, função}`:
  `Object`, `String` (incluindo as strings do pool, criadas pelo `ldc`),
  `StringBuffer` e `StringBuilder` (`append` e `toString`), `System.out`
  (`print` e `println`, com `float` e `double` impressos como no Java) e
  `Throwable`, `Exception` e `RuntimeException`.
- Testes: gabarito gerado com a JVM do Java em `tests/esperado/`,
  `scripts/run_jvm_tests.sh` e `make test-jvm`; `make cppcheck`, ASan e o
  fuzzer sem achados.
