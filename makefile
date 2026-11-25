CXX          := clang++
CXXFLAGS     := -std=c++23 -Wall -Wextra -g -Isrc -MMD -MP
TARGET       := compiler
TESTER       := compiler_tester

SRCS         := $(wildcard src/*.cpp)
LIB_SRCS     := $(filter-out src/main.cpp, $(SRCS))
TEST_SRCS    := $(wildcard test/src/*.cpp)

OBJS         := $(SRCS:%.cpp=build/obj/%.o)
LIB_OBJS     := $(LIB_SRCS:%.cpp=build/obj/%.o)
TEST_OBJS    := $(TEST_SRCS:%.cpp=build/obj/%.o)

all : build/$(TARGET) build/$(TESTER)
compiler : build/$(TARGET)
tester : build/$(TESTER)

clean :
	rm -rf build

build/$(TARGET) : $(OBJS)
	$(CXX) $(CXXFLAGS) $^ -o $@

build/$(TESTER) : $(LIB_OBJS) $(TEST_OBJS)
	$(CXX) $(CXXFLAGS) $^ -o $@

build/obj/%.o : %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

-include $(OBJS:.o=.d) $(TEST_OBJS:.o=.d)

.PHONY : all clean compiler tester