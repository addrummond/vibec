CFLAGS ?= -std=c11 -O2 -Wall -Wextra
SOURCES = main.c lex.c parse.c data.c arm.c asm.c macho.c link.c
INCLUDE = -DKR_INCLUDE='"$(CURDIR)/include"'

krc: $(SOURCES) cc.h macho.h
	$(CC) $(CFLAGS) $(INCLUDE) $(SOURCES) -o $@

.PHONY: test clean bootstrap demo

demo: krc
	./krc demo/trace.c -o kr-trace
	./kr-trace
test: krc
	sh tests/run.sh ./krc

bootstrap: krc
	./krc $(INCLUDE) $(SOURCES) -o krc2
	./krc2 $(INCLUDE) $(SOURCES) -o krc3
	cmp krc2 krc3
	@set -e; dir=$$(mktemp -d); trap 'rm -rf "$$dir"' EXIT; \
	for src in $(SOURCES); do \
	    ./krc $(INCLUDE) -S "$$src" -o "$$dir/first.s"; \
	    ./krc3 $(INCLUDE) -S "$$src" -o "$$dir/third.s"; \
	    cmp "$$dir/first.s" "$$dir/third.s"; \
	done
	@echo "Bootstrap assembly matches for every translation unit"
	sh tests/run.sh ./krc3

clean:
	rm -f krc krc2 krc3 kr-trace
