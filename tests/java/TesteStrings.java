/**
 * Teste da JVM: strings e a biblioteca simulada. Concatenação (que o javac
 * do Java 8 traduz para StringBuilder.append) com todos os tipos, switch de
 * String (hashCode + equals), métodos de String, StringBuffer, caracteres
 * acentuados e fora do BMP, e System.out.print com cada tipo.
 */
public class TesteStrings {

    static String diaDaSemana(String abreviado) {
        switch (abreviado) {
            case "seg": return "segunda";
            case "ter": return "terça";
            case "qua": return "quarta";
            default: return "desconhecido";
        }
    }

    public static void main(String[] args) {
        int i = 42;
        long l = 12345678901L;
        float f = 1.5f;
        double d = 2.25;
        char c = 'ç';
        boolean z = true;
        Object nada = null;
        String texto = "i=" + i + " l=" + l + " f=" + f + " d=" + d + " c=" + c + " z=" + z + " nada=" + nada;
        System.out.println(texto);

        System.out.println(diaDaSemana("ter"));
        System.out.println(diaDaSemana("qua"));
        System.out.println(diaDaSemana("dom"));

        String a = "Software", b = "Básico";
        String nome = a + " " + b;
        System.out.println(nome + " tem " + nome.length() + " caracteres");
        System.out.println("charAt(9) = " + nome.charAt(9));
        System.out.println("substring = " + nome.substring(9) + "|" + nome.substring(0, 4));
        System.out.println("indexOf('w') = " + nome.indexOf('w'));
        System.out.println("equals: " + nome.equals("Software Básico") + " " + nome.equals(a));
        System.out.println("hashCode: " + "Java".hashCode() + " " + nome.hashCode());
        System.out.println("compareTo: " + a.compareTo(b) + " " + b.compareTo(a) + " " + a.compareTo(a));
        System.out.println("concat: " + a.concat("!"));
        System.out.println("vazia: " + "".isEmpty() + " " + a.isEmpty());
        System.out.println(String.valueOf(3.0f) + String.valueOf(true) + String.valueOf('x') + String.valueOf(7L));

        StringBuffer sb = new StringBuffer("JVM");
        sb.append(' ').append(2026).append(" em ").append(8.5).append('%');
        System.out.println(sb + " (" + sb.length() + ")");

        StringBuilder longo = new StringBuilder();
        for (int k = 0; k < 30; k++) {
            longo.append(k % 10);
        }
        System.out.println(longo);

        System.out.println("acentos: ação, coração, pão; emoji: 😀");
        System.out.print('A');
        System.out.print(1);
        System.out.print(2L);
        System.out.print(3.5f);
        System.out.print(4.5);
        System.out.print(false);
        System.out.print("fim");
        System.out.println();
        char[] letras = { 'o', 'l', 'a' };
        System.out.println(new String(letras) + new String() + new String("!"));
    }
}
