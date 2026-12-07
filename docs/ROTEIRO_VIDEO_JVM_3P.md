# Roteiro do vídeo da JVM: versão para 3 pessoas (5 minutos)

JVM (leitor-exibidor e interpretador de .class), Software Básico (UnB).
Gravação: **Antonio Coelho, Lucas Mendes e Leonardo Mileo**.

O vídeo precisa mostrar três coisas: **como compilar**, **como rodar a JVM
como leitor-exibidor e como interpretador** e **quais instruções não foram
implementadas**. A divisão abaixo só equilibra o tempo de fala; não segue quem
fez cada parte do código.

| Tempo | Bloco | Quem |
|---|---|---|
| 0:00–0:20 | 1. Abertura | Lucas |
| 0:20–1:00 | 2. Como compilar | Lucas |
| 1:00–1:45 | 3. Leitor-exibidor (`view`) | Antonio |
| 1:45–2:35 | 4. Interpretador (`run`), laço principal e frames | Antonio |
| 2:35–3:15 | 5. Carga das classes, objetos e arrays | Leonardo |
| 3:15–3:55 | 6. Chamadas de método e exceções | Leonardo |
| 3:55–4:25 | 7. Testes contra a JVM do Java | Leonardo |
| 4:25–5:00 | 8. O que não foi implementado e encerramento | Lucas |

Tempo de fala: Lucas 1:35, Antonio 1:35, Leonardo 1:50. As falas têm cerca de
2,3 palavras por segundo, um ritmo calmo. Ensaiem com cronômetro.

## Antes de gravar

- Terminal com fonte grande (16 pt ou mais) e janela larga (cerca de 120
  colunas).
- No Windows, usem o **Git Bash**, para os comandos ficarem iguais aos daqui,
  e troquem `make` por `mingw32-make` e `./jvm` por `./jvm.exe`.
- Gerem antes a saída do exibidor, para o bloco 3 abrir direto no editor:
  `./jvm view examples/fatorial.class > fatorial.txt`.
- **Bloco 7:** num clone do repositório feito no Windows, o `make test-jvm`
  mostra falhas falsas por causa da quebra de linha (CRLF) dos arquivos
  esperados. Gravem esse bloco no Linux/WSL ou corrijam o script antes.
- **Bloco 8 (opcional):** a demonstração do `invokedynamic` precisa do `javac`
  (JDK 8 ou mais novo). Quem não tiver o JDK só fala o texto, sem o comando.
- Troquem `[número]` pelo número do grupo na fala da abertura.

---

## 1. Abertura · 0:00–0:20 · Lucas

**Tela:** o terminal na pasta do projeto, ou a página inicial da wiki
(https://lucasmabf.github.io/SB/).

> "Olá, somos o grupo [número], e estamos eu, Lucas Mendes, o Antonio Coelho e
> o Leonardo Mileo. O grupo também tem o Daniel Morais e o Gabriel Pinto.
> Implementamos em C99 uma máquina virtual Java que lê arquivos .class. Ela tem
> dois modos: o leitor-exibidor, que mostra o que tem dentro do arquivo, e o
> interpretador, que executa o programa."

## 2. Como compilar · 0:20–1:00 · Lucas

**Tela:** terminal.

```sh
make clean
make
```

**O que aparece:** as linhas do `gcc` compilando cada arquivo de `src/`, sem
nenhum warning, e o executável `jvm` (`jvm.exe` no Windows).

> "Para compilar, basta o GCC e o Make. O Makefile compila cada módulo com
> -std=c99, -Wall, -Wextra e -pedantic, e não aparece nenhum warning. O
> resultado é o executável jvm. Quem não tiver o Make consegue compilar com um
> único comando do gcc, que liga todos os arquivos de src e a biblioteca
> matemática do C:"

```sh
gcc -std=c99 -Wall -Wextra -pedantic -O2 -g src/*.c -o jvm -lm
```

> "No Windows, o comando é o mesmo, com o MinGW, e o Make se chama
> mingw32-make."

---

## 3. Leitor-exibidor (`view`) · 1:00–1:45 · Antonio

**Tela:** mostrar o comando no terminal e abrir `fatorial.txt` no editor.

```sh
./jvm view examples/fatorial.class > fatorial.txt
```

**Mostrar primeiro o começo do arquivo** (seção GENERAL INFORMATION):

```
Magic number:          0xCAFEBABE
Major version:         46 [1.2]
Constant pool count:   31
Access flags:          0x0021 [public super]
This class:            cp #5 <fatorial>
```

> "No modo view, a JVM funciona como o leitor-exibidor da primeira entrega. Ela
> lê o arquivo byte a byte e mostra as estruturas no estilo do jclasslib.
> Primeiro vêm as informações gerais: o magic number CAFEBABE, que identifica
> um .class, a versão, aqui 46, que é o Java 1.2, e as access flags
> decodificadas. Depois vem o pool de constantes, em que cada referência
> mostra o índice e o valor resolvido entre os sinais de menor e maior."

**Buscar `[1] main` no editor (Ctrl+F)** e mostrar o bytecode:

```
 0  getstatic #2 <java/lang/System.out : Ljava/io/PrintStream;>
 3  bipush 6
 5  invokestatic #3 <fatorial.fat : (I)I>
 8  invokevirtual #4 <java/io/PrintStream.println : (I)V>
11  return
```

> "Nos métodos aparece o bytecode desmontado. Os operandos que apontam para o
> pool mostram a constante: o invokestatic número 3 é uma chamada ao método
> fat da classe fatorial, que recebe um int e devolve um int. Então o main
> empilha o 6, chama fat de 6 e imprime o resultado."

## 4. Interpretador (`run`), laço principal e frames · 1:45–2:35 · Antonio

**Tela:** terminal.

```sh
./jvm run examples/fatorial.class
```

**O que aparece:** `720`

> "No modo run, a JVM executa o main. O fatorial de 6 é 720, o mesmo resultado
> da JVM do Java."

**Tela:** voltar ao `fatorial.txt` e buscar `[2] fat`:

```
 0  iload_0
 1  ifne 6 (+5)
 4  iconst_1
 5  ireturn
 6  iload_0
 7  iload_0
 8  iconst_1
 9  isub
10  invokestatic #3 <fatorial.fat : (I)I>
13  imul
14  ireturn
```

> "O interpretador funciona assim: ele tem um laço principal que lê o opcode no
> pc do método atual e usa esse byte como índice de uma tabela. É a mesma
> tabela de opcodes do exibidor, que ganhou uma coluna com a função que
> executa cada instrução. A JVM é uma máquina de pilha: o iload_0 empilha o n,
> o isub subtrai, e o imul multiplica os dois valores do topo. Cada chamada,
> como esse invokestatic recursivo, cria um frame novo, com as variáveis
> locais e a pilha de operandos daquele método. A pilha e as variáveis guardam
> valores de 32 bits; long e double ocupam dois. O ireturn tira o frame e
> entrega o resultado ao método que chamou."

---

## 5. Carga das classes, objetos e arrays · 2:35–3:15 · Leonardo

**Tela:** terminal.

```sh
./jvm run examples/Belote.class | head -12
./jvm run examples/multi.class
```

**O que aparece:** no Belote, os nomes `Adam`, `Bob`, `Charlie`, `Daniel` e
depois as cartas; no multi, `teste`, `teste2` e `teste4`.

> "O Belote usa três classes: Belote, Carta e Jogador. A JVM carrega cada
> classe sob demanda, na primeira vez que ela é usada, procurando o .class no
> mesmo diretório, e inicializa a superclasse antes. Os objetos e os arrays
> ficam no heap, com um cabeçalho comum que diz a classe e o tipo. A
> referência que vai para a pilha não é um ponteiro de C: é um índice de 32
> bits numa tabela que guarda o endereço de cada objeto, então ela cabe num
> slot em qualquer máquina. O multi cria uma matriz de String com a instrução
> multianewarray."

## 6. Chamadas de método e exceções · 3:15–3:55 · Leonardo

**Tela:** terminal.

```sh
./jvm run examples/method_test.class
./jvm run examples/interface_test.class
```

**O que aparece:** `5`, `abcd`, `65.7`, `-400000000`; depois `4`, `0` e
`3.1415`.

> "Aqui temos chamadas com parâmetros e retorno de vários tipos: int, String,
> double e long. No invokevirtual e no invokeinterface, a JVM escolhe o método
> pela classe real do objeto, subindo a hierarquia de classes, e é isso que faz
> a interface funcionar. Para as exceções, o athrow procura um tratador na
> tabela de exceções do método e vai desempilhando os frames até achar um. Se
> nenhum método trata a exceção, ou se ela foi gerada pela própria JVM, como
> uma divisão por zero, a JVM imprime a mensagem no mesmo formato da JVM do
> Java e encerra com código 1."

## 7. Testes contra a JVM do Java · 3:55–4:25 · Leonardo

**Tela:** terminal (no Linux/WSL; veja "Antes de gravar").

```sh
make test-jvm
```

**O que aparece:** uma linha `OK` para cada programa e, no fim,
`15 OK, 0 com diferença`.

> "Para conferir, guardamos a saída da JVM oficial do Java para cada programa.
> O make test-jvm roda os 14 exemplos da disciplina que têm main e o nosso
> teste do wide na nossa JVM e compara as saídas: todas iguais."

---

## 8. O que não foi implementado e encerramento · 4:25–5:00 · Lucas

**Opcional, só se tiverem o JDK:**

```sh
javac --release 8 Lambda.java
./jvm run Lambda.class
```

(o código de `Lambda.java` está no fim deste roteiro)

**O que aparece:**

```
Erro fatal da JVM: invokedynamic não é suportado (em Lambda.main): ...
```

> "Das 202 instruções da JVM, implementamos 201. A que ficou de fora é o
> invokedynamic, usado pelas lambdas e pela concatenação de strings a partir
> do Java 9. Quando ele aparece, a JVM para com essa mensagem, então os
> programas devem ser compilados com --release 8 e sem lambdas. Também ficaram
> de fora threads, o coletor de lixo, o try/catch das exceções geradas pela
> própria JVM e o verificador de tipos completo da especificação. A
> arquitetura, com o diagrama de comunicação entre os módulos, e as atividades
> de cada membro estão na wiki do projeto. Obrigado!"

`Lambda.java` (não faz parte do repositório):

```java
public class Lambda {
    public static void main(String[] args) {
        Runnable r = () -> System.out.println("oi");
        r.run();
    }
}
```

---

## Checklist de gravação

- [ ] Número do grupo na abertura
- [ ] Compilação do zero (`make clean`, `make`) e o comando sem o Make
- [ ] `./jvm view` (leitor-exibidor) com o bytecode resolvido no pool
- [ ] `./jvm run` (interpretador) com pelo menos um programa
- [ ] Falou explicitamente que o `invokedynamic` não foi implementado
- [ ] Duração total de no máximo 5:00
