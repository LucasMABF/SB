# Alvos usados só no repositório, incluídos pelo Makefile. Este arquivo não
# vai no zip da entrega.

.PHONY: docs entrega

# Wiki do projeto (Doxygen): build/docs/html/index.html. É o que o GitHub
# Actions (.github/workflows/wiki.yml) roda para publicar a wiki.
docs:
	mkdir -p build/docs
	doxygen Doxyfile
	cp -r docs/wiki/img build/docs/html/

# Zip da entrega em entrega/. Ex.: make entrega GRUPO=3 VIDEO=video.mp4
ifeq ($(OS),Windows_NT)
PYTHON ?= python
else
PYTHON ?= python3
endif

entrega:
	$(PYTHON) scripts/empacotar.py --grupo "$(GRUPO)" $(if $(VIDEO),--video "$(VIDEO)")
