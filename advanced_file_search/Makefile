# Variable definitions
CC = gcc
CFLAGS = -Wall -Wextra -g # -Wall enables warnings, -g is for debugging (valgrind)

# Target executable name
TARGET = myFind

# Compilation rule
all: $(TARGET)

$(TARGET): hw1.c
	$(CC) $(CFLAGS) hw1.c -o $(TARGET)

# Clean rule (to remove compiled artifacts)
clean:
	rm -f $(TARGET)