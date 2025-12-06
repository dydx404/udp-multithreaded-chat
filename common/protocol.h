#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <netinet/in.h>

#define SERVER_PORT 12000
#define BUFFER_SIZE 1024
#define MAX_NAME_LEN 32

// Optional: string constants for commands if you want to use them
#define CMD_CONN    "conn"
#define CMD_SAY     "say"
#define CMD_SAYTO   "sayto"
#define CMD_MUTE    "mute"
#define CMD_UNMUTE  "unmute"
#define CMD_RENAME  "rename"
#define CMD_DISCONN "disconn"
#define CMD_KICK    "kick"
#define CMD_PING    "ping"
#define CMD_RETPING "ret-ping"

#endif
