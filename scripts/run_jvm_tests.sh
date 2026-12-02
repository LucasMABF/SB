#!/bin/sh
# Executa na JVM cada classe que tem saída esperada em tests/esperado/ e compara
# com a saída da JVM real do Java. O gabarito foi gerado com
#     java -cp <diretório> <Classe> > tests/esperado/<Classe>.out 2> tests/esperado/<Classe>.err
# A classe é procurada em examples/ e depois em tests/classes/. Quando existe
# um <Classe>.err (exceção não tratada), o esperado é código de saída 1 e o
# mesmo texto em stderr; senão, código 0.

BIN=./jvm
OUT=out/jvm
mkdir -p "$OUT"

ok=0
falhas=0
for esperado in tests/esperado/*.out; do
    nome=$(basename "$esperado" .out)
    classe="examples/$nome.class"
    [ -e "$classe" ] || classe="tests/classes/$nome.class"

    "$BIN" run "$classe" > "$OUT/$nome.out" 2> "$OUT/$nome.err"
    rc=$?

    esperado_rc=0
    [ -s "tests/esperado/$nome.err" ] && esperado_rc=1
    passou=1
    tr -d '\r' < "$OUT/$nome.out" | cmp -s - "$esperado" || passou=0
    [ "$rc" -eq "$esperado_rc" ] || passou=0
    if [ "$esperado_rc" -eq 1 ]; then
        tr -d '\r' < "$OUT/$nome.err" | cmp -s - "tests/esperado/$nome.err" || passou=0
    fi

    if [ "$passou" -eq 1 ]; then
        printf "%-22s OK\n" "$nome"
        ok=$((ok + 1))
    else
        printf "%-22s FALHOU (código de saída %d; compare out/jvm/%s.out com %s)\n" "$nome" "$rc" "$nome" "$esperado"
        falhas=$((falhas + 1))
    fi
done

echo
echo "$ok OK, $falhas com diferença"
[ "$falhas" -eq 0 ]
