CXX ?= g++
CXXFLAGS ?= -O2 -std=c++23 -Wall -Wextra -Werror -pedantic

edb_hidden_resources: edb_hidden_resources.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<

test: edb_hidden_resources
	./tests/run_tests.sh

clean:
	rm -f edb_hidden_resources

.PHONY: test clean
