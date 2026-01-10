# Compiler variables
CC = gcc
CFLAGS = -g -Wall -Wextra -Werror -std=c17 -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE -fsanitize=thread
LDFLAGS = -lncurses -lpthread -fsanitize=thread

# Directory variables
SRC_DIR = src
OBJ_DIR = obj
BIN_DIR = bin
INCLUDE_DIR = include
CLIENT_SRC_DIR = src/client

# executables
TARGET_SERVER = PacmanistServer
TARGET_CLIENT = PacmanistClient
TARGET_GAME = Pacmanist

# Server objects
SERVER_OBJS = server.o board.o parser.o

# Client objects  
CLIENT_OBJS = client_main.o api.o display_client.o debug.o

# Game objects (standalone)
GAME_OBJS = game.o display.o board.o parser.o

# Dependencies
display.o = display.h
board.o = board.h
parser.o = board.h
server.o = server.h board.h protocol.h
api.o = api.h protocol.h
client_main.o = api.h protocol.h display.h
display_client.o = display.h
debug.o = debug.h

# Object files path
vpath %.o $(OBJ_DIR)
vpath %.c $(SRC_DIR):$(CLIENT_SRC_DIR)

# Make targets
all: server client game

server: $(BIN_DIR)/$(TARGET_SERVER)

client: $(BIN_DIR)/$(TARGET_CLIENT)

game: $(BIN_DIR)/$(TARGET_GAME)

pacmanist: game

# Server build
$(BIN_DIR)/$(TARGET_SERVER): $(SERVER_OBJS) | folders
	$(CC) $(CFLAGS) $(addprefix $(OBJ_DIR)/,$(SERVER_OBJS)) -o $@ $(LDFLAGS)

# Client build
$(BIN_DIR)/$(TARGET_CLIENT): $(CLIENT_OBJS) | folders
	$(CC) $(CFLAGS) $(addprefix $(OBJ_DIR)/,$(CLIENT_OBJS)) -o $@ $(LDFLAGS)

# Game build (standalone)
$(BIN_DIR)/$(TARGET_GAME): $(GAME_OBJS) | folders
	$(CC) $(CFLAGS) $(addprefix $(OBJ_DIR)/,$(GAME_OBJS)) -o $@ $(LDFLAGS)

# Compile object files
%.o: %.c $($@) | folders
	$(CC) -I $(INCLUDE_DIR) $(CFLAGS) -o $(OBJ_DIR)/$@ -c $<

# Special compilation for debug from client directory
debug.o: src/client/debug.c | folders
	$(CC) -I $(INCLUDE_DIR) $(CFLAGS) -o $(OBJ_DIR)/$@ -c $<

# Special compilation for client display from client directory
display_client.o: src/client/display.c | folders
	$(CC) -I $(INCLUDE_DIR) $(CFLAGS) -o $(OBJ_DIR)/$@ -c $<

# run the program
run: game
	@./$(BIN_DIR)/$(TARGET_GAME)

run-server: server
	@./$(BIN_DIR)/$(TARGET_SERVER) data 2

run-client: client
	@./$(BIN_DIR)/$(TARGET_CLIENT) client1 /tmp/pacmanist_register

# Create folders
folders:
	mkdir -p $(OBJ_DIR)
	mkdir -p $(BIN_DIR)

# Clean object files and executable
clean:
	rm -f $(OBJ_DIR)/*.o
	rm -f $(BIN_DIR)/*
	rm -f *.log
	rm -f /tmp/pacmanist_*
	rm -f /tmp/*_request /tmp/*_notification

# indentify targets that do not create files
.PHONY: all clean run folders server client game run-server run-client pacmanist
