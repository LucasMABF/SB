/**
 * Teste da JVM: arrays. Todos os tipos primitivos (valores padrão, leitura e
 * escrita com o tamanho real de cada elemento), arrays de objetos, matrizes
 * (multianewarray), arrays irregulares, arraylength, System.arraycopy e
 * ArrayStoreException.
 */
public class TesteArrays {

    public static void main(String[] args) {
        boolean[] bo = new boolean[2];
        byte[] by = new byte[3];
        char[] ch = new char[3];
        short[] sh = new short[2];
        int[] in = new int[4];
        long[] lo = new long[2];
        float[] fl = new float[2];
        double[] db = new double[2];
        System.out.println(bo[1] + " " + by[0] + " " + (int) ch[2] + " " + sh[1] + " " + in[3] + " " + lo[0]
                + " " + fl[1] + " " + db[0]);

        bo[0] = true;
        int duzentos = 200;
        by[1] = (byte) duzentos;
        ch[0] = 'J';
        ch[1] = 'V';
        ch[2] = 'M';
        sh[0] = -32768;
        in[2] = 2147483647;
        lo[1] = -9000000000L;
        fl[0] = 2.5f;
        db[1] = -0.125;
        System.out.println(bo[0] + " " + by[1] + " " + ch[0] + ch[1] + ch[2] + " " + sh[0] + " " + in[2] + " "
                + lo[1] + " " + fl[0] + " " + db[1]);

        int soma = 0;
        for (int i = 0; i < in.length; i++) {
            in[i] = i * i;
            soma += in[i];
        }
        System.out.println("soma dos quadrados: " + soma);

        int[][][] cubo = new int[2][3][4];
        int total = 0;
        for (int i = 0; i < cubo.length; i++) {
            for (int j = 0; j < cubo[i].length; j++) {
                for (int k = 0; k < cubo[i][j].length; k++) {
                    cubo[i][j][k] = i * 100 + j * 10 + k;
                    total += cubo[i][j][k];
                }
            }
        }
        System.out.println("cubo[1][2][3] = " + cubo[1][2][3] + ", total = " + total);

        int[][] irregular = new int[3][];
        for (int i = 0; i < irregular.length; i++) {
            irregular[i] = new int[i + 1];
            irregular[i][i] = i + 1;
        }
        for (int[] linha : irregular) {
            StringBuilder sb = new StringBuilder();
            for (int valor : linha) {
                sb.append(valor).append(' ');
            }
            System.out.println(sb.toString());
        }

        double[][] matriz = { { 1.5, 2.5 }, { 3.5, 4.5 } };
        System.out.println(matriz[1][0] + matriz[0][1]);

        String[] nomes = { "ana", "bia", "caio" };
        String juntos = "";
        for (String n : nomes) {
            juntos = juntos + n + ";";
        }
        System.out.println(juntos + " (" + nomes.length + " nomes)");

        int[] origem = { 1, 2, 3, 4, 5 };
        int[] destino = new int[7];
        System.arraycopy(origem, 1, destino, 2, 3);
        for (int valor : destino) {
            System.out.print(valor);
        }
        System.out.println();
        System.arraycopy(origem, 0, origem, 1, 4);
        for (int valor : origem) {
            System.out.print(valor + ",");
        }
        System.out.println();

        int[] copia = origem.clone();
        copia[0] = 99;
        System.out.println("clone: " + copia[0] + " " + origem[0] + " " + copia.length);
        char[] palavra = { 'J', 'V', 'M' };
        System.out.println(palavra);

        Object[] objetos = new String[2];
        try {
            objetos[0] = "ok";
            objetos[1] = new int[1];
        } catch (ArrayStoreException e) {
            System.out.println("ArrayStoreException capturada, objetos[0] = " + objetos[0]);
        }

        char[][] tabuleiro = new char[3][3];
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 3; j++) {
                tabuleiro[i][j] = (i + j) % 2 == 0 ? 'X' : 'O';
            }
        }
        for (char[] linha : tabuleiro) {
            for (char casa : linha) {
                System.out.print(casa);
            }
            System.out.println();
        }
    }
}
