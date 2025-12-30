# Makefile
CC = gcc
CFLAGS = -Wall -Wextra -std=c99
#LIBS = -lcjson

TARGET = setip
SOURCES = network_config.c cJSON.c
HEADERS = cJSON.h

$(TARGET): $(SOURCES) $(HEADERS)
	$(CC) $(CFLAGS) -o $(TARGET) $(SOURCES) $(LIBS)

clean:
	rm -f $(TARGET)

install:
#	sudo cp $(TARGET) /usr/local/bin/

.PHONY: clean install