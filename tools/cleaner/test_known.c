/*
 *  test_known.c - known.h on a PC: test_known WHERE < LIST : what would be shown there
 *  WHERE: 1 ShapeShiftShaver, 2 Basilisk II, 4 Classic. LIST: lines "folder TAB name
 *  TAB type/creator", names in MacRoman (tools/lab/hfsplus_ls.py's lines with the
 *  folder in front, through iconv -f UTF-8 -t MACINTOSH).
 *  ShapeShiftShaver (C) 2026 Alexandre Lollini (alollini), GPL 2 or later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "known.h"

int main(int argc, char **argv)
{
	char l[2000];
	int n = 0;
	while (argc > 1 && fgets(l, sizeof(l), stdin)) {
		const char *folder = strtok(l, "\t"), *name = strtok(0, "\t"), *kind = strtok(0, "\t\n");
		unsigned char p[256];
		char t[8];
		int k;
		if (!kind || strlen(kind) < 9 || kind[4] != '/' || strlen(name) > 31) continue;
		p[0] = strlen(name); memcpy(p + 1, name, p[0]);
		memcpy(t, kind, 4); memcpy(t + 4, kind + 5, 4);
		if ((k = useless(p, t, atoi(argv[1]))) >= 0)
			printf("%-22s %-32s %.9s  %s %s\n", folder, name, kind, known[k].where & CHOICE ? "o" : "x", reasons[known[k].why][0]), n++;
	}
	printf("%d\n", n);
	return 0;
}
