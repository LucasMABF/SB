CC      := gcc
CFLAGS  := -std=c99 -Wall -Wextra -pedantic -O2 -g
LDLIBS  := -lm
TARGET  := jvm

# No Windows (MinGW) o gcc gera jvm.exe
ifeq ($(OS),Windows_NT)
TARGET  := $(TARGET).exe
endif

SRCS := $(wildcard src/*.c)
HDRS := $(wildcard src/*.h)

.PHONY: all clean test test-view test-jvm asan cppcheck fuzz docs entrega

all: $(TARGET)

# Um único comando do gcc, sem pastas intermediárias: funciona igual no
# Linux e no Windows (mingw32-make no Prompt de Comando, PowerShell ou Git Bash).
$(TARGET): $(SRCS) $(HDRS)
	$(CC) $(CFLAGS) $(SRCS) -o $@ $(LDLIBS)

# Os alvos abaixo são ferramentas de desenvolvimento e usam comandos do Linux
# (sh, rm, cp): no Windows, rode-os no Git Bash ou no WSL.

# Testa os dois modos: o exibidor e a execução (comparada com a JVM do Java).
test: test-view test-jvm

# Roda o exibidor em todos os exemplos e resume o resultado.
test-view: all
	sh scripts/run_examples.sh

# Executa as classes com main e compara a saída com tests/esperado/.
test-jvm: all
	sh scripts/run_jvm_tests.sh

# Compila com AddressSanitizer/UBSan para caçar acessos inválidos de memória.
asan: clean
	$(MAKE) CFLAGS="-std=c99 -Wall -Wextra -pedantic -O0 -g -fsanitize=address,undefined"

# ---------------------------------------------------------------------------
# Analisadores combinados com a turma
# ---------------------------------------------------------------------------

# Análise estática. Falha (exit 1) se o cppcheck encontrar qualquer problema.
# As duas supressões: os handlers (heap.c) e os métodos simulados (native.c)
# têm a assinatura fixada pelas tabelas OPCODES e NATIVES, então o VM* não
# pode virar const só em alguns deles.
cppcheck:
	cppcheck --std=c99 --enable=warning,style,performance,portability \
	         --inline-suppr --suppress=missingIncludeSystem \
	         --suppress=constParameterCallback --suppress=constParameterPointer:src/heap.c \
	         --error-exitcode=1 --quiet -I src src fuzz

# Fuzzing com libFuzzer (precisa do clang). Usa os .class de exemplo como
# sementes e roda por FUZZ_TIME segundos; crashes são salvos em build/fuzz/.
FUZZ_TIME ?= 60
FUZZ_BIN  := build/fuzz/fuzz_classfile
FUZZ_SRCS := fuzz/fuzz_classfile.c $(filter-out src/main.c,$(SRCS))

$(FUZZ_BIN): $(FUZZ_SRCS) $(wildcard src/*.h)
	mkdir -p build/fuzz
	clang -std=c99 -g -O1 -fsanitize=fuzzer,address,undefined \
	      -fno-sanitize-recover=undefined -I src $(FUZZ_SRCS) -o $@ -lm

fuzz: $(FUZZ_BIN)
	mkdir -p build/fuzz/corpus
	cp examples/*.class tests/classes/*.class build/fuzz/corpus/
	rm -f build/fuzz/corpus/cafebabe.class
	$(FUZZ_BIN) -max_total_time=$(FUZZ_TIME) -max_len=16384 \
	            -artifact_prefix=build/fuzz/ build/fuzz/corpus

# ---------------------------------------------------------------------------
# Entrega
# ---------------------------------------------------------------------------

# Wiki do projeto (Doxygen): build/docs/html/index.html.
docs:
	mkdir -p build/docs
	doxygen Doxyfile
	cp -r docs/wiki/img build/docs/html/

# Zips da entrega em entrega/. Ex.: make entrega GRUPO=3 VIDEO=video.mp4
ifeq ($(OS),Windows_NT)
PYTHON ?= python
else
PYTHON ?= python3
endif

entrega:
	$(PYTHON) scripts/empacotar.py --grupo "$(GRUPO)" $(if $(VIDEO),--video "$(VIDEO)")

# No Prompt de Comando ou no PowerShell do Windows, apague com: del jvm.exe
clean:
	rm -rf build $(TARGET) out
