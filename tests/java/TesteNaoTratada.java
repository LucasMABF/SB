/**
 * Teste da JVM: exceção que nenhum catch trata. A JVM imprime
 * "Exception in thread "main" ..." com o stack trace em stderr e termina com
 * código de saída 1.
 */
public class TesteNaoTratada {

    static void falha(int nivel) {
        if (nivel == 0) {
            throw new IllegalStateException("erro sem tratamento");
        }
        falha(nivel - 1);
    }

    public static void main(String[] args) {
        System.out.println("antes do erro");
        falha(2);
        System.out.println("nunca chega aqui");
    }
}
