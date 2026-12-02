/**
 * Teste da JVM: objetos e área de métodos. Herança, classe abstrata,
 * interface com método default, invokevirtual polimórfico, super.metodo(),
 * campo sombreado, campos estáticos, ordem dos <clinit> (superclasse antes),
 * instanceof, checkcast e toString sobrescrito usado por println e por "+".
 */
public class TesteObjetos {

    static int contador = inicializa("TesteObjetos.contador");

    static int inicializa(String nome) {
        System.out.println("inicializando " + nome);
        return 100;
    }

    interface Forma {
        double area();

        String nome();

        default String descricao() {
            return nome() + " com area " + area();
        }
    }

    static class Retangulo implements Forma {
        final double largura, altura;

        Retangulo(double largura, double altura) {
            this.largura = largura;
            this.altura = altura;
        }

        public double area() {
            return largura * altura;
        }

        public String nome() {
            return "retangulo";
        }
    }

    static class Quadrado extends Retangulo {
        Quadrado(double lado) {
            super(lado, lado);
        }

        @Override
        public String nome() {
            return "quadrado";
        }
    }

    abstract static class Animal {
        static int criados = 0;
        protected String nome;

        Animal(String nome) {
            this.nome = nome;
            criados++;
        }

        abstract String som();

        String apresentar() {
            return nome + " faz " + som();
        }

        @Override
        public String toString() {
            return "Animal(" + nome + ")";
        }
    }

    static class Cachorro extends Animal {
        Cachorro(String nome) {
            super(nome);
        }

        String som() {
            return "au";
        }
    }

    static class Gato extends Animal {
        int vidas = 7;

        Gato(String nome) {
            super(nome);
        }

        String som() {
            return "miau";
        }

        @Override
        String apresentar() {
            return super.apresentar() + " e tem " + vidas + " vidas";
        }
    }

    static class Base {
        static {
            System.out.println("clinit de Base");
        }

        static int valorBase = inicializa("Base.valorBase");
        int v = 1;

        int valor() {
            return v;
        }
    }

    static class Derivada extends Base {
        static {
            System.out.println("clinit de Derivada");
        }

        static int x = 5;
        int v = 2;   // sombreia Base.v

        @Override
        int valor() {
            return v * 10 + super.valor();
        }
    }

    public static void main(String[] args) {
        System.out.println("main começou, contador = " + contador);

        Animal[] animais = { new Cachorro("Rex"), new Gato("Mimi"), new Cachorro("Bidu") };
        for (Animal a : animais) {
            System.out.println(a.apresentar());
        }
        System.out.println("animais criados: " + Animal.criados);
        System.out.println(animais[1]);
        System.out.println("concatenado: " + animais[0]);

        Forma[] formas = { new Retangulo(2, 3.5), new Quadrado(4) };
        for (Forma f : formas) {
            System.out.println(f.descricao());
        }

        System.out.println("antes de usar Derivada");
        System.out.println("Derivada.x = " + Derivada.x);
        Derivada d = new Derivada();
        Base b = d;
        System.out.println("d.v = " + d.v + ", ((Base) d).v = " + b.v);
        System.out.println("valor() = " + b.valor());

        Object o = formas[1];
        System.out.println(o instanceof Forma);
        System.out.println(o instanceof Quadrado);
        System.out.println(o instanceof Animal);
        Retangulo r = (Retangulo) o;
        System.out.println("largura do cast: " + r.largura);

        Object nulo = null;
        System.out.println(nulo instanceof Object);
        System.out.println("o mesmo objeto: " + (b == d) + ", objetos diferentes: " + (animais[0] == animais[2]));
    }
}
