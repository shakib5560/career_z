CXX = g++
CXXFLAGS = -std=c++17 -O2
LIBS = -lcurl -lpq

all: career_z

career_z: main.cpp
	$(CXX) $(CXXFLAGS) main.cpp -o career_z $(LIBS)

clean:
	rm -f career_z
