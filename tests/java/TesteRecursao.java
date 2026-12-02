/**
 * Teste da JVM: chamadas e pilha de frames. Recursão simples e dupla,
 * recursão mútua, recursão profunda (milhares de frames), métodos com long e
 * double nos argumentos (dois slots cada) e retorno de cada tipo.
 */
public class TesteRecursao {

    static long fatorial(int n) {
        return n <= 1 ? 1 : n * fatorial(n - 1);
    }

    static int fibonacci(int n) {
        return n < 2 ? n : fibonacci(n - 1) + fibonacci(n - 2);
    }

    static int ackermann(int m, int n) {
        if (m == 0) return n + 1;
        if (n == 0) return ackermann(m - 1, 1);
        return ackermann(m - 1, ackermann(m, n - 1));
    }

    static boolean par(int n) {
        return n == 0 || impar(n - 1);
    }

    static boolean impar(int n) {
        return n != 0 && par(n - 1);
    }

    static int profundo(int n) {
        return n == 0 ? 0 : 1 + profundo(n - 1);
    }

    static void hanoi(int discos, char de, char para, char via, StringBuilder passos) {
        if (discos == 0) return;
        hanoi(discos - 1, de, via, para, passos);
        passos.append(de).append(para).append(' ');
        hanoi(discos - 1, via, para, de, passos);
    }

    static double misto(long a, int b, double c, float d, long e) {
        return a + b + c + d + e;
    }

    public static void main(String[] args) {
        System.out.println("20! = " + fatorial(20));
        System.out.println("fib(20) = " + fibonacci(20));
        System.out.println("ackermann(2, 3) = " + ackermann(2, 3));
        System.out.println("par(101) = " + par(101) + ", impar(101) = " + impar(101));
        System.out.println("profundo(3000) = " + profundo(3000));
        StringBuilder passos = new StringBuilder();
        hanoi(3, 'A', 'C', 'B', passos);
        System.out.println("hanoi: " + passos);
        System.out.println("misto = " + misto(10000000000L, 2, 0.5, 0.25f, -10000000000L));
    }
}
