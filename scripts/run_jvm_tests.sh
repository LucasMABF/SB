#!/bin/sh
# Executa na JVM cada classe que tem saída esperada em tests/esperado/ e compara
# com a saída da JVM real do Java. O gabarito foi gerado com
#     java -cp <diretório> <Classe> > tests/esperado/<Classe>.out
# A classe é procurada em examples/ e depois em tests/classes/. O esperado é a
# mesma saída e o código de saída 0.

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

    if [ "$rc" -eq 0 ] && tr -d '\r' < "$OUT/$nome.out" | cmp -s - "$esperado"; then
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
