CXX ?= g++
CPPFLAGS ?=
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic
LDFLAGS ?=
LDLIBS ?= -pthread

SOURCES = main.cpp server.cpp kvstore.cpp preprocess.cpp thread_pool.cpp
OBJECTS = $(SOURCES:.cpp=.o)

.PHONY: all test clean

all: kvcached

kvcached: $(OBJECTS)
	$(CXX) $(LDFLAGS) $^ $(LDLIBS) -o $@

%.o: %.cpp
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -pthread -MMD -MP -c $< -o $@

tests/unit: tests/unit.cpp kvstore.cpp preprocess.cpp thread_pool.cpp kvstore.h instruction.h thread_pool.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I. tests/unit.cpp kvstore.cpp preprocess.cpp thread_pool.cpp $(LDFLAGS) $(LDLIBS) -o $@

test: kvcached tests/unit
	./tests/unit
	python3 tests/server.py

clean:
	rm -f kvcached $(OBJECTS) $(OBJECTS:.o=.d) tests/unit

-include $(OBJECTS:.o=.d)
