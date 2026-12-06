# Arquitetura e diagrama de comunicação

O código é dividido em módulos, um arquivo `.c` para cada parte. A JVM foi
construída sobre o leitor-exibidor: a área de métodos usa o mesmo parser
(`classfile_load`) para ler cada classe, e o modo `view` continua sendo o
exibidor.

## Diagrama de comunicação entre os módulos

<a href="img/comunicacao_modulos.svg"><img src="img/comunicacao_modulos.svg" alt="Diagrama de comunicação entre os módulos" width="100%"></a>

Clique no diagrama para abri-lo em tamanho maior.

Cada seta vai do módulo que chama para o módulo chamado. O número da mensagem
segue a ordem de uma execução: `1` é a primeira chamada do `./jvm run`, e
`5.3.1` acontece dentro de `5.3`. As mensagens `V1` e `V2` são do
`./jvm view`. A mensagem `4.1` vai no sentido da seta desenhada ao lado dela.

## Mensagens

| Nº | De → para | Função | O que faz |
|---|---|---|---|
| V1 | Ponto de entrada → Leitor do .class | `classfile_load(path)` | Lê o arquivo e monta o `ClassFile` |
| V2 | Ponto de entrada → Exibidor | `print_class(cf)` | Imprime as seções; o exibidor usa o pool, os atributos e o disassembler |
| 1 | Ponto de entrada → VM | `vm_run(path, args)` | Cria a VM e executa o `main` |
| 2 | VM → Área de métodos | `class_load(nome)` | Carrega a classe principal |
| 2.1 | Área de métodos → Leitor do .class | `classfile_load(arquivo)` | Lê o `.class` de cada classe usada, sob demanda, do diretório da classe principal |
| 2.2 | Área de métodos → Biblioteca simulada | `native_define_class(nome)` | As classes `java/*` não são lidas de arquivo: são criadas em C |
| 3 | VM → Frames | `frame_push(main)` | Empilha o frame do `main`, com o `String[] args` no local 0 |
| 4 | VM → Área de métodos | `class_initialize(classe)` | Inicializa a classe principal e as superclasses |
| 4.1 | Área de métodos → Frames | `frame_push(<clinit>)` | Empilha o `<clinit>`, que roda antes do `main` |
| 5 | VM → Interpretador | `interp_run()` | Laço principal: lê o opcode e chama o handler da tabela `OPCODES` |
| 5.1 | Interpretador → Heap | `new`, `newarray`, `anewarray`, `multianewarray`, `arraylength`, `getfield`, `putfield`, `xaload`, `xastore` | Cria objetos e arrays e acessa os seus campos e elementos |
| 5.2 | Interpretador → Área de métodos | `getstatic`, `putstatic` | Resolve o campo estático e inicializa a classe se for preciso |
| 5.3 | Interpretador → Frames | `invoke*`, `xreturn`, `athrow` | Chamadas, retornos e exceções |
| 5.3.1 | Frames → Área de métodos | `resolve_method`, `class_find_method` | Resolve o método e escolhe a versão virtual pela classe do objeto |
| 5.3.2 | Frames → Biblioteca simulada | métodos de `java/*` | `System.out.println`, `StringBuffer.append` e os outros métodos simulados |
| 5.3.3 | Biblioteca simulada → Heap | `string_new`, `heap_new_array`, `heap_new_object` | Strings e objetos criados pela biblioteca ficam no mesmo heap |
| 6 | VM → Área de métodos e Heap | `classes_free_all`, `heap_free_all` | Libera toda a memória no fim da execução |

## Exceções e erros

- **Exceção lançada pelo programa** (`throw`): o `athrow`, em `frames.c`,
  procura um handler na tabela de exceções do método e desempilha frames até
  achar um. Se nenhum método trata a exceção, chama `vm_exception`.
- **Exceção gerada pela JVM** (`ArithmeticException`, `NullPointerException`,
  `ArrayIndexOutOfBoundsException`...): quem detecta o erro (interpretador,
  heap, frames ou biblioteca) chama `vm_exception`, em `vm.c`.
- `vm_exception` imprime `Exception in thread "main" <classe>: <mensagem>` em
  stderr, como a JVM do Java, e `vm_fatal` imprime os erros fatais (classe
  inexistente, `invokedynamic`). Os dois voltam direto para `vm_run` por
  `longjmp`; a VM libera a memória e sai com código 1.

## Módulos

| Módulo | Arquivos | Papel |
|---|---|---|
| Ponto de entrada | `main.c` | Lê os argumentos e escolhe o modo `view` ou `run` |
| Leitor do .class | `reader.c`, `classfile.c`, `constant_pool.c` | Leitura big-endian com checagem de limites, parser do `.class` e acesso ao pool de constantes |
| Exibidor | `printer.c`, `attributes.c`, `bytecode.c`, `access_flags.c`, `util.c` | Exibição das seções, dos atributos, do bytecode e das access flags |
| VM | `vm.c`, `runtime.h` | Estado da máquina, execução do `main`, exceções, erros fatais e encerramento |
| Interpretador | `interpreter.c`, `opcodes.c`, `handlers.h` | Laço principal, tabela de opcodes e instruções básicas: constantes, load/store, pilha, aritmética, conversões, comparações, desvios e switches |
| Área de métodos | `method_area.c` | Carga sob demanda, verificação, layout dos campos, `<clinit>`, resolução do pool em cache, `getstatic` e `putstatic` |
| Heap | `heap.c` | Tabela de referências, objetos e arrays e as instruções que os manipulam |
| Frames e exceções | `frames.c` | Pilha de frames, `invoke*`, `return`, método virtual, `athrow` e tabela de exceções |
| Biblioteca simulada | `native.c` | `System.out`, `String`, `StringBuffer`, `StringBuilder`, `Throwable`, `instanceof` e `checkcast` |

As estruturas de dados (`Object`, `Array`, `Class`, `Method`, `Field`, `Frame`
e `VM`) estão em `runtime.h`. Variáveis locais, pilha de operandos e campos
guardam valores de 32 bits (`u4`): `long` e `double` ocupam dois, e uma
referência é um índice na tabela de referências (`vm->refs`), com 0 para
`null`.
