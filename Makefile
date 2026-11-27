CXX = g++
CXXFLAGS = -pthread

all: producer consumer

producer: producer.cpp
	$(CXX) producer.cpp -o producer $(CXXFLAGS)

consumer: consumer.cpp
	$(CXX) consumer.cpp -o consumer $(CXXFLAGS)

clean:
	rm -f producer consumer
