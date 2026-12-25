/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Ptolemy-Ports: the room on a disk, for nfs.c (pp_win.c). */
#pragma once
struct statvfs { unsigned long f_frsize; unsigned long long f_blocks, f_bfree, f_bavail, f_files, f_ffree; };
int pp_statvfs(const char *path, struct statvfs *v);
#define statvfs(path, v) pp_statvfs(path, v)
