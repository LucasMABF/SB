/**
 * Teste da JVM: exceções. athrow, busca na tabela de exceções subindo pelos
 * frames, catch pela superclasse, finally, exceção relançada, exceção própria
 * do programa e as lançadas pela própria JVM (divisão por zero, índice
 * inválido, null, tamanho negativo, cast inválido e estouro da pilha).
 */
public class TesteExcecoes {

    static class MinhaExcecao extends Exception {
        private final int codigo;

        MinhaExcecao(String mensagem, int codigo) {
            super(mensagem);
            this.codigo = codigo;
        }

        int getCodigo() {
            return codigo;
        }
    }

    static int profundidade(int n) throws MinhaExcecao {
        if (n == 0) {
            throw new MinhaExcecao("chegou ao fundo", 42);
        }
        return profundidade(n - 1) + 1;
    }

    static int comFinally(int x) {
        try {
            if (x < 0) {
                throw new IllegalArgumentException("negativo: " + x);
            }
            return x * 2;
        } catch (IllegalArgumentException e) {
            System.out.println("catch: " + e.getMessage());
            return -1;
        } finally {
            System.out.println("finally com x = " + x);
        }
    }

    static int recursaoInfinita(int n) {
        return recursaoInfinita(n + 1) + 1;
    }

    public static void main(String[] args) {
        try {
            profundidade(10);
        } catch (MinhaExcecao e) {
            System.out.println("capturou: " + e.getMessage() + ", codigo " + e.getCodigo());
        }

        System.out.println(comFinally(5));
        System.out.println(comFinally(-3));

        int a = 10, b = 0;
        try {
            System.out.println(a / b);
        } catch (ArithmeticException e) {
            System.out.println("ArithmeticException: " + e.getMessage());
        }
        long la = 10L, lb = 0L;
        try {
            System.out.println(la % lb);
        } catch (ArithmeticException e) {
            System.out.println("ArithmeticException (long): " + e.getMessage());
        }

        int[] v = new int[3];
        try {
            v[3] = 1;
        } catch (ArrayIndexOutOfBoundsException e) {
            System.out.println("AIOOBE: " + e.getMessage());
        }

        String s = null;
        try {
            System.out.println(s.length());
        } catch (NullPointerException e) {
            System.out.println("NullPointerException capturada");
        }

        int tamanho = -2;
        try {
            int[] negativo = new int[tamanho];
            System.out.println(negativo.length);
        } catch (NegativeArraySizeException e) {
            System.out.println("NegativeArraySizeException: " + e.getMessage());
        }

        Object o = new int[1];
        try {
            String t = (String) o;
            System.out.println(t);
        } catch (ClassCastException e) {
            System.out.println("ClassCastException capturada");
        }

        try {
            try {
                throw new RuntimeException("relançada");
            } catch (RuntimeException e) {
                throw e;
            }
        } catch (Exception e) {
            System.out.println("de novo: " + e.getMessage());
        }

        try {
            throw new IllegalStateException("estado");
        } catch (RuntimeException e) {
            System.out.println("a superclasse pegou: " + e);
        }

        try {
            try {
                throw new UnsupportedOperationException("dentro");
            } finally {
                System.out.println("finally interno");
            }
        } catch (UnsupportedOperationException e) {
            System.out.println("externo: " + e.getMessage());
        }

        try {
            recursaoInfinita(0);
        } catch (StackOverflowError e) {
            System.out.println("StackOverflowError capturado");
        }

        System.out.println("fim");
    }
}
