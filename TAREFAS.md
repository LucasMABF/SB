# Divisão de tarefas

O leitor-exibidor está **completo**: `make test` roda sem pendências em todos os
exemplos de `examples/` e nas classes extras de `tests/classes/`, e a saída foi
conferida com `javap -v -p`. Falta apenas o vídeo.

Referência: JVMS SE 8, capítulos 4 (formato .class) e 6/7 (instruções):
https://docs.oracle.com/javase/specs/jvms/se8/html/
Para comparar a saída: jclasslib (https://github.com/ingokegel/jclasslib) ou
`javap -v -p Arquivo.class` (vem com o JDK).

## Antonio Coelho: pool de constantes (`src/constant_pool.c`)
- [x] `print_cp_entry`: exibição detalhada de String, Integer, Float, Long,
      Double, NameAndType, MethodHandle, MethodType, InvokeDynamic, Module, Package
- [x] NaN / Infinity em float e double (formato do `Float/Double.toString`)
- [x] Modified UTF-8 (`C0 80`, surrogates) e escape de `\n`, `\t`
- [x] InvokeDynamic mostra o bootstrap method resolvido via BootstrapMethods

## Gabriel Pinto: bytecode (`src/opcodes.c`, `src/bytecode.c`)
- [x] Tabela `OPCODES` completa (202 opcodes + 3 reservados)
- [x] `op_tableswitch` (padding relativo ao início do código)
- [x] `op_lookupswitch`
- [x] `op_wide` (testado com `tests/classes/Largo.class`)

## Leonardo Mileo: atributos (`src/attr_decoders.c`)
- [x] LineNumberTable
- [x] LocalVariableTable / LocalVariableTypeTable
- [x] ConstantValue
- [x] Exceptions, InnerClasses, Signature, EnclosingMethod
- [x] StackMapTable, BootstrapMethods
- [x] Extras: MethodParameters, NestHost, NestMembers, PermittedSubclasses,
      Record, SourceDebugExtension, anotações e AnnotationDefault

## Lucas Mendes: seções gerais + entrega (`src/printer.c`, `src/main.c`, slides)
- [x] `java_version_name` (ex.: 52 → "1.8")
- [x] Opções `-s` (seção), `-o` (arquivo de saída) e `-i` (menu interativo)
- [x] Slides com prints das seções (General, Constant Pool, Fields,
      Methods/Bytecode, Attributes) e do erro do `cafebabe.class`

## Coordenação (Lucas Mendes)
- [x] Esqueleto, parser, Makefile, script de testes
- [x] Integrar as contribuições; `make test` sem pendências; saída conferida com `javap`
- [x] `make asan` em Linux: limpo em todas as classes de teste
- [ ] Analisadores da turma: `make cppcheck` e `make fuzz` sem achados
- [ ] Todos estudarem o código para a apresentação ao professor
- [ ] Resumo das atividades de cada membro (o que cada um fez de fato)
- [ ] Roteiro e gravação do vídeo (5 min): o que foi feito, o que não foi, como compilar/rodar
- [ ] Empacotar a entrega (fontes + Makefile + README, vídeo, slides, resumo)

## JVM (projeto em `docs/PROJETO_JVM.md`)

Implementada sobre o parser do exibidor: `./jvm run X.class`. Os 14 exemplos
com `main` e as 8 classes de teste de `tests/java/` produzem a mesma saída da
JVM do Java (`make test-jvm`, gabarito em `tests/esperado/`).

- [x] a) Laço principal e instruções básicas (`src/interpreter.c`): tabela de
      handlers em `opcodes.c`, constantes, load/store, pilha, aritmética,
      conversões, comparações, desvios, switches e `wide`
- [x] b, d, e) Heap, arrays e objetos (`src/heap.c`): `new`, `newarray`,
      `anewarray`, `multianewarray`, `arraylength`, `getfield`, `putfield`,
      `xaload`, `xastore`
- [x] c) Carga e área de métodos (`src/method_area.c`): carga sob demanda,
      Code decodificado, layout dos campos, estados, `<clinit>`, resolução do
      pool em cache, `getstatic`, `putstatic`
- [x] f) Frames e chamadas (`src/frames.c`): frames, `invoke*`, `return`,
      método virtual, `athrow`, tabela de exceções e stack trace
- [x] Biblioteca simulada e integração (`src/native.c`, `src/vm.c`,
      `src/main.c`): modos `run` e `view`, `System.out`, `String`,
      `StringBuilder`/`StringBuffer`, `Math`, exceções, `instanceof`, `checkcast`
- [x] Classes de teste (`tests/java/Teste*.java`) e `make test-jvm`
- [x] `make cppcheck` sem achados com o código da JVM
- [ ] `make asan` e `make fuzz` em Linux com a JVM
- [ ] Resumo das atividades da JVM (quem fez cada parte)

## Regras rápidas
- Cada pessoa mexe principalmente no(s) seu(s) arquivo(s), para evitar conflitos de merge.
- Antes de subir: `make` sem warnings e `make test` sem regressões.
- Commits pequenos e frequentes; um branch por pessoa e merge na `main`.
