/**
 * Teste da JVM: aritmética e conversões com a semântica do Java. Overflow de
 * int/long, divisão e resto com negativos, deslocamentos, float/double
 * (incluindo NaN, infinito e -0.0) impressos no formato do Java, conversões
 * que saturam e comparações. As contas usam variáveis para que o javac não
 * as calcule em tempo de compilação.
 */
public class TesteNumeros {

    static int maxInt = 2147483647, minInt = -2147483648, menosUm = -1;
    static long maxLong = 9223372036854775807L, minLong = -9223372036854775808L;

    public static void main(String[] args) {
        // int
        System.out.println(maxInt + 1);
        System.out.println(minInt / menosUm);
        System.out.println(minInt % menosUm);
        int a = -7, b = 2;
        System.out.println(a / b);
        System.out.println(a % b);
        System.out.println(7 % -b);
        System.out.println(maxInt * 3);
        int s = 33, m = -8;
        System.out.println(1 << s);
        System.out.println(m >> 1);
        System.out.println(m >>> 28);
        System.out.println(-m);
        System.out.println(a & 0xF0 | b ^ 3);

        // long
        System.out.println(maxLong + 1);
        System.out.println(minLong);
        System.out.println(123456789L * 1000);
        System.out.println(minLong / menosUm);
        long um = 1;
        System.out.println(um << 65);
        System.out.println(-1L >>> 60);
        System.out.println(-1L >> 60);

        // float e double
        double x = 0.1, y = 0.2, tres = 3;
        System.out.println(x + y);
        System.out.println(1.0 / tres);
        System.out.println((float) (1.0 / tres));
        System.out.println(1e10 * x * 10);
        System.out.println(x / 10000);
        System.out.println(123456789.0 * (y * 5));
        System.out.println(100.0 * (y * 5));
        System.out.println(1e7 * (y * 5));
        System.out.println(9999999.0 * (y * 5));
        System.out.println(0.001 * (y * 5));
        System.out.println(0.0001 * (y * 5));
        float f = 1.1f, g = 3;
        System.out.println(f);
        System.out.println(f * g);
        System.out.println((double) f);
        double zero = 0;
        System.out.println(-zero);
        System.out.println(zero / zero);
        System.out.println(1 / zero);
        System.out.println(-1 / zero);
        System.out.println(5.5 % 2);
        System.out.println(-5.5 % 2);
        System.out.println(f % 0.5f);
        System.out.println(4.9e-324 * (y * 5));

        // conversões
        double grande = 1e20, nan = zero / zero, quebrado = 3.99;
        System.out.println((int) quebrado);
        System.out.println((int) -quebrado);
        System.out.println((int) grande);
        System.out.println((int) -grande);
        System.out.println((int) nan);
        System.out.println((long) (grande * grande));
        System.out.println((long) nan);
        int duzentos = 200, setentaMil = 70000, sessentaCinco = 65;
        System.out.println((byte) duzentos);
        System.out.println((short) setentaMil);
        System.out.println((char) sessentaCinco);
        char c = 'a';
        c += 2;
        System.out.println(c);
        System.out.println((int) 'z' + 1);
        System.out.println((float) maxLong);
        System.out.println((double) maxLong);
        System.out.println((long) f);

        // comparações (NaN nunca é igual, menor nem maior)
        System.out.println(nan < 1);
        System.out.println(nan > 1);
        System.out.println(nan == nan);
        System.out.println(nan != nan);
        System.out.println(x < y);
        System.out.println(maxLong > minLong);

        // Math
        System.out.println(Math.abs(a));
        System.out.println(Math.abs(minInt));
        System.out.println(Math.max(3, 9));
        System.out.println(Math.min(2.5, -1.5));
        System.out.println(Math.sqrt(2.0));
        System.out.println(Math.pow(2, 10));
        System.out.println(Math.max(-0.0, 0.0));
    }
}
