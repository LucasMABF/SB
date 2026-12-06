# Roteiro do vídeo da JVM (5 minutos)

JVM (leitor-exibidor e interpretador de .class), Software Básico (UnB).

O vídeo tem que mostrar: **como compilar**, **como rodar a JVM com as funções
de leitor e de interpretador** e **quais instruções não foram implementadas**.
Cada membro apresenta um bloco, de preferência ligado à parte que fez. Os
tempos somam 5:00; ensaiem com cronômetro.

Antes de gravar:

- Terminal com fonte grande (16 pt ou mais) e janela larga (cerca de 120
  colunas).
- Começar com `make clean`, para a compilação aparecer do zero.
- No Windows, use o Git Bash, para os comandos ficarem iguais aos daqui; troque
  `make` por `mingw32-make`.
- Deixe pronto o `Lambda.class` do último bloco (código no fim deste roteiro).
- Os slides da apresentação da JVM podem aparecer nas transições, mas o vídeo
  é principalmente o terminal.

| Tempo | Bloco | Quem |
|---|---|---|
| 0:00–0:20 | Abertura | Lucas Mendes |
| 0:20–0:55 | Como compilar | Lucas Mendes |
| 0:55–1:30 | Rodar como leitor-exibidor (`view`) | Daniel Morais |
| 1:30–2:10 | Rodar como interpretador (`run`) e o laço principal | Gabriel Pinto |
| 2:10–2:50 | Objetos e arrays | Antonio Coelho |
| 2:50–3:15 | Carga das classes e `<clinit>` | Lucas Mendes |
| 3:15–3:55 | Chamadas e exceções | Leonardo Mileo |
| 3:55–4:25 | Testes contra a JVM do Java | Daniel Morais |
| 4:25–5:00 | Instruções não implementadas e encerramento | Gabriel Pinto |

---

## 0:00–0:20 · Abertura (Lucas Mendes)

> "Somos o grupo [número]: Antonio Coelho, Daniel Morais, Gabriel Pinto,
> Leonardo Mileo e Lucas Mendes. Implementamos em C99 uma JVM que lê arquivos
> .class do Java 8. Ela tem dois modos: o leitor-exibidor, que mostra as
> estruturas do arquivo, e o interpretador, que executa o main."

## 0:20–0:55 · Como compilar (Lucas Mendes)

```sh
make clean
make
```

> "A única dependência é o GCC; usamos só a biblioteca matemática do C. O
> Makefile compila com -std=c99, -Wall, -Wextra e -pedantic, sem nenhum
> warning, e gera o executável jvm. Sem o Make, é um único comando:"

```sh
gcc -std=c99 -Wall -Wextra -pedantic -O2 -g src/*.c -o jvm -lm
```

## 0:55–1:30 · Leitor-exibidor (Daniel Morais)

```sh
./jvm view examples/fatorial.class > fatorial.txt
```

**Tela:** `fatorial.txt` no editor: o começo (GENERAL INFORMATION), depois
buscar `[1] main`.

> "Com view, a JVM funciona como o leitor-exibidor da primeira entrega: mostra
> o magic number, a versão (52 é o Java 8), o pool de constantes com os
> valores resolvidos, os fields, os métodos e os atributos. No main, o
> bytecode aparece com os operandos resolvidos no pool: o invokestatic #3
> mostra fatorial.fat, que recebe e devolve int."

## 1:30–2:10 · Interpretador (Gabriel Pinto)

```sh
./jvm run examples/fatorial.class
./jvm run examples/Belote.class | head -20
```

> "Com run, a JVM executa o main. O fatorial imprime 720. O Belote usa três
> classes, Belote, Carta e Jogador, que são carregadas do mesmo diretório. O
> laço principal lê o opcode no pc do frame atual e chama a função dele em
> uma tabela, a mesma tabela de opcodes do exibidor, que ganhou uma coluna com
> o handler. Assim não há um switch gigante."

## 2:10–2:50 · Objetos e arrays (Antonio Coelho)

```sh
./jvm run tests/classes/TesteArrays.class
```

> "Objetos e arrays ficam no heap, com um cabeçalho comum que diz a classe e o
> tipo. Aqui temos arrays de todos os tipos primitivos, uma matriz criada com
> multianewarray e uma matriz triangular, com linhas de tamanhos diferentes.
> Acessar fora dos limites lança ArrayIndexOutOfBoundsException, como no
> Java."

## 2:50–3:15 · Carga das classes e `<clinit>` (Lucas Mendes)

```sh
./jvm run tests/classes/TesteObjetos.class | head -12
```

> "As classes são carregadas sob demanda, na primeira vez que são usadas. O
> bloco static roda antes: 'inicializando TesteObjetos.contador' aparece antes
> do main, e 'clinit de Base' só aparece quando a classe é usada. Herança,
> interfaces e métodos sobrescritos funcionam: cada animal responde com o
> próprio som."

## 3:15–3:55 · Chamadas e exceções (Leonardo Mileo)

```sh
./jvm run tests/classes/TesteExcecoes.class | head -8
./jvm run tests/classes/TesteNaoTratada.class
echo $?
```

> "Cada chamada de método cria um frame, com as variáveis locais e a pilha de
> operandos. As exceções procuram um handler na tabela de exceções do método e
> desempilham frames até achar um; o finally também funciona. Quando nenhum
> método trata a exceção, a JVM imprime o mesmo stack trace da JVM do Java, com
> o arquivo e a linha de cada chamada, e sai com código 1."

## 3:55–4:25 · Testes contra a JVM do Java (Daniel Morais)

```sh
make test-jvm
```

> "O make test-jvm executa 22 programas, os exemplos da disciplina e as nossas
> classes de teste, e compara a saída com a da JVM do Java: todos iguais.
> Também testamos milhares de .class corrompidos: a JVM encerra com uma
> mensagem de erro, sem acessar memória inválida."

## 4:25–5:00 · Instruções não implementadas e encerramento (Gabriel Pinto)

```sh
javac --release 8 Lambda.java
./jvm run Lambda.class
```

> "Das 202 instruções da JVM, implementamos 201. A que falta é o
> invokedynamic, usado pelas lambdas e pela concatenação de strings do Java 9
> em diante. Quando ela aparece, a JVM encerra com esta mensagem. Por isso os
> programas devem ser compilados com --release 8 e sem lambdas. Também
> ficaram de fora threads, coletor de lixo e o verificador de tipos completo.
> A arquitetura e as atividades de cada um estão na wiki do projeto. Obrigado!"

`Lambda.java`, para o último bloco (não faz parte do repositório):

```java
public class Lambda {
    public static void main(String[] args) {
        Runnable r = () -> System.out.println("oi");
        r.run();
    }
}
```

Saída esperada:

```
Erro fatal da JVM: invokedynamic não é suportado (em Lambda.main): lambdas e a
concatenação de strings do Java 9+ usam essa instrução. Compile com javac
--release 8 e sem lambdas.
```

---

## Checklist de gravação

- [ ] Número do grupo e nome dos cinco membros na abertura
- [ ] Compilação do zero (`make clean`, `make`) e o comando sem o Make
- [ ] `./jvm view` (leitor-exibidor) com o bytecode resolvido no pool
- [ ] `./jvm run` (interpretador) com pelo menos um programa
- [ ] Falou explicitamente que o `invokedynamic` não foi implementado
- [ ] Duração total de no máximo 5:00
