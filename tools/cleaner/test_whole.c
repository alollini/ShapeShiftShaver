/*
 *  test_whole.c - whole.h on a PC: test_whole LIST [ROUNDS]
 *  LIST: lines "type<TAB>name<TAB>data fork's file<TAB>resource fork's file", the
 *  files of healthy System Folders (extract.py): none may be called damaged.
 *  Then ROUNDS times each: a fork cut short, some bytes changed: no crash (built
 *  with -fsanitize=address,undefined), and how many of the cuts are seen.
 *  ShapeShiftShaver (C) 2026 Alexandre Lollini (alollini), GPL 2 or later
 */
#include <stdio.h>
#include "whole.h"

typedef struct { u8 *b[2]; u32 n[2]; } File;

static int rd(void *f, int fork, u32 at, void *to, u32 n)
{
	File *x = (File *)f;
	if (at > x->n[fork] || n > x->n[fork] - at)
		return -39;
	memcpy(to, x->b[fork] + at, n);
	return 0;
}

static u8 *load(const char *path, u32 *n)
{
	FILE *f = fopen(path, "rb");
	u8 *b;
	fseek(f, 0, SEEK_END); *n = (u32)ftell(f); rewind(f);
	b = (u8 *)malloc(*n + 1);
	if (fread(b, 1, *n, f) != *n) exit(2);
	fclose(f);
	return b;
}

int main(int argc, char **argv)
{
	char line[4096], *t, *name, *d, *r;
	int files = 0, accused = 0, cuts = 0, seen = 0, rounds = argc > 2 ? atoi(argv[2]) : 20, i, k;
	FILE *l = fopen(argv[1], "r");
	srand(1);
	while (fgets(line, sizeof(line), l)) {
		File f, g;
		Whole w;
		t = strtok(line, "\t"); name = strtok(0, "\t"); d = strtok(0, "\t"); r = strtok(0, "\t\n");
		f.b[0] = load(d, &f.n[0]); f.b[1] = load(r, &f.n[1]);
		whole(rd, &f, t, f.n[0], f.n[1], &w);
		files++;
		if (w.wrong) accused++;
		if (w.wrong || w.libs)
			printf("%s %-32s %x.%02x  %s ", t, name, w.version >> 8, w.version & 255, w.wrong ? "WRONG" : "");
		for (k = 0; k < NLIBS; k++) if (w.libs >> k & 1) printf("[%d]", k);
		if (w.wrong || w.libs) printf("\n");
		for (i = 0; i < rounds && f.n[1]; i++) {
			g = f;
			k = f.n[0] ? rand() & 1 : 1;		/* which fork suffers */
			g.n[k] = rand() % f.n[k];
			g.b[k] = (u8 *)malloc(g.n[k] + 1);
			memcpy(g.b[k], f.b[k], g.n[k]);
			whole(rd, &g, t, g.n[0], g.n[1], &w);
			if (k == 1 || w.libs || w.wrong) cuts++, seen += w.wrong != 0;
			if (g.n[k] > 300) for (int j = 0; j < 40; j++) g.b[k][j < 20 ? rand() % 64 : g.n[k] - 1 - rand() % 200] = (u8)rand();
			whole(rd, &g, t, g.n[0], g.n[1], &w);
			free(g.b[k]);
			g.b[k] = (u8 *)malloc(f.n[k] + 1); g.n[k] = f.n[k];
			memcpy(g.b[k], f.b[k], f.n[k]);
			for (int j = 0; j < 8; j++) g.b[k][j < 4 ? rand() % (f.n[k] < 64 ? f.n[k] : 64) : f.n[k] - 1 - rand() % (f.n[k] < 200 ? f.n[k] : 200)] = (u8)rand();
			whole(rd, &g, t, g.n[0], g.n[1], &w);
			free(g.b[k]);
		}
		free(f.b[0]); free(f.b[1]);
	}
	printf("%d healthy files, %d called damaged; %d copies cut short, %d seen\n", files, accused, cuts, seen);
	return accused != 0;
}
