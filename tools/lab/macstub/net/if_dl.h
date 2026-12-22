#pragma once
#include <sys/types.h>
#include <sys/socket.h>
struct sockaddr_dl { unsigned char sdl_len, sdl_family; unsigned short sdl_index; unsigned char sdl_type, sdl_nlen, sdl_alen, sdl_slen; char sdl_data[12]; };
#define LLADDR(s) ((char *)((s)->sdl_data + (s)->sdl_nlen))
#define AF_LINK 18
