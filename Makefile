CC = gcc
CFLAGS = -Wall -Wextra -g -pthread

# ===== Objects =====
COMMON_OBJS = common/udp.o

CLIENT_OBJS = \
	client/chat_client.o \
	client/client_threads.o \
	client/ui_ncurses.o

SERVER_OBJS = \
	server/chat_server.o \
	server/server_threads.o

# ===== Targets =====
all: chat_client chat_server

# ===== Client =====
chat_client: $(CLIENT_OBJS) $(COMMON_OBJS)
	$(CC) $(CFLAGS) -o $@ $^ -lncurses

client/chat_client.o: client/chat_client.c client/client.h common/protocol.h common/udp.h
	$(CC) $(CFLAGS) -c $< -o $@

client/client_threads.o: client/client_threads.c client/client.h common/protocol.h common/udp.h client/ui_ncurses.h
	$(CC) $(CFLAGS) -c $< -o $@

client/ui_ncurses.o: client/ui_ncurses.c client/ui_ncurses.h
	$(CC) $(CFLAGS) -c $< -o $@

# ===== Server =====
chat_server: $(SERVER_OBJS) $(COMMON_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

server/chat_server.o: server/chat_server.c server/server.h common/protocol.h common/udp.h
	$(CC) $(CFLAGS) -c $< -o $@

server/server_threads.o: server/server_threads.c server/server.h common/protocol.h common/udp.h
	$(CC) $(CFLAGS) -c $< -o $@

# ===== Common =====
common/udp.o: common/udp.c common/udp.h
	$(CC) $(CFLAGS) -c $< -o $@

# ===== Clean =====
clean:
	@echo "[CLEAN] Killing running chat processes..."
	@pkill -x chat_client 2>/dev/null || true
	@pkill -x chat_server 2>/dev/null || true

	@echo "[CLEAN] Removing build artifacts..."
	rm -f chat_client chat_server client/*.o server/*.o common/*.o

