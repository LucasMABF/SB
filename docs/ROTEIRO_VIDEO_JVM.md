# Roteiro do vídeo da JVM (até 5 minutos)

O professor pede três coisas: **como compilar**, **como rodar a JVM como
leitor e como interpretador** e **quais instruções não foram implementadas**.
O roteiro tem cerca de 3 minutos e meio, para sobrar folga. Cada membro
apresenta um bloco.

Antes de gravar: terminal com fonte grande, janela larga e os comandos prontos
para copiar.

| Tempo | Bloco | Quem |
|---|---|---|
| 0:00–0:20 | Abertura | Lucas Mendes |
| 0:20–1:00 | Como compilar | Lucas Mendes |
| 1:00–1:45 | Rodar como leitor-exibidor | Daniel Morais |
| 1:45–2:25 | Rodar como interpretador | Gabriel Pinto |
| 2:25–2:55 | Programa com várias classes | Antonio Coelho |
| 2:55–3:35 | Instruções não implementadas e encerramento | Leonardo Mileo |

---

## 0:00–0:20 · Abertura (Lucas)

> "Somos o grupo [número]: Antonio Coelho, Daniel Morais, Gabriel Pinto,
> Leonardo Mileo e Lucas Mendes. Fizemos em C uma JVM com duas funções: o
> leitor-exibidor, que mostra o conteúdo de um arquivo .class, e o
> interpretador, que executa o programa."

## 0:20–1:00 · Como compilar (Lucas)

```sh
make clean
make
```

> "Para compilar, basta o GCC e o Make. O make gera o executável jvm. As
> opções de compilação são -std=c99, -Wall, -Wextra e -pedantic, e o código
> compila sem nenhum warning. Sem o Make, é um único comando:"

```sh
gcc -std=c99 -Wall -Wextra -pedantic -O2 -g src/*.c -o jvm -lm
```

## 1:00–1:45 · Rodar como leitor-exibidor (Daniel)

```sh
./jvm view examples/fatorial.class | less
```

**Mostrar:** o início (GENERAL INFORMATION) e depois o bytecode do `main`
(no less, digitar `/main` e Enter).

> "Para usar o leitor-exibidor, rodamos jvm view com o arquivo .class. Ele
> mostra as informações gerais, como o magic number e a versão, o pool de
> constantes, os campos, os métodos e os atributos. No bytecode, cada
> instrução aparece com o mnemônico, e os operandos que apontam para o pool
> mostram a constante: o invokestatic #3 é a chamada de fatorial.fat."

## 1:45–2:25 · Rodar como interpretador (Gabriel)

```sh
./jvm run examples/fatorial.class
```

> "Para executar o programa, usamos jvm run. A JVM carrega a classe, executa
> o método main e imprime o resultado: o fatorial de 6, 720. O laço principal
> lê cada instrução do bytecode e chama a função que a executa."

## 2:25–2:55 · Programa com várias classes (Antonio)

```sh
./jvm run examples/Belote.class
```

> "O Belote usa três classes: Belote, Carta e Jogador. A JVM carrega as outras
> classes do mesmo diretório quando o programa as usa pela primeira vez, e o
> programa cria objetos e arrays normalmente."

## 2:55–3:35 · Instruções não implementadas e encerramento (Leonardo)

> "Implementamos 201 das 202 instruções da JVM. A única que não foi
> implementada é o invokedynamic, usado pelas lambdas e pela concatenação de
> strings do Java 9 em diante. Se ele aparecer, a JVM encerra com uma
> mensagem de erro. Por isso, os programas devem ser compilados com
> javac --release 8 e sem lambdas. Também ficaram de fora as threads e o
> coletor de lixo. A documentação e a divisão do trabalho estão na wiki do
> projeto. Obrigado!"

---

## Checklist

- [ ] Número do grupo e nomes na abertura
- [ ] Compilação (`make`) e o comando sem o Make
- [ ] `./jvm view` (leitor)
- [ ] `./jvm run` (interpretador)
- [ ] Falou que o `invokedynamic` não foi implementado
- [ ] No máximo 5 minutos
