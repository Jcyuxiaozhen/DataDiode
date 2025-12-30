CC = gcc
CFLAGS = -Wall -Wextra -O2
LIBS = -lpcap -lpthread
CJSON_DIR = ./

TARGET = packet_forwarder
SOURCES = main.c $(CJSON_DIR)/cJSON.c

$(TARGET): $(SOURCES)
	$(CC) $(CFLAGS) -o $(TARGET) $(SOURCES) $(LIBS) -I$(CJSON_DIR)

clean:
	rm -f $(TARGET)

install_deps:
	# Ubuntu/Debian
	sudo apt-get install libpcap-dev
	# Or download cJSON from https://github.com/DaveGamble/cJSON

.PHONY: clean install_deps