/* faces.c - see irqcheck.c, 2. Compiled twice: plain, and FAST. */
#include <math.h>
#include <string.h>
#ifdef FAST
#define faces faces_fast
#endif
typedef struct { float x, y, z, w; } P;
typedef struct { P p; float sx, sy, rz, u, v, light; } V;
typedef struct { int us, vs; const unsigned char *bits; float scale; } Tex;
typedef struct { unsigned flags; unsigned char color[4]; void *level; Tex *texture, *light, *macro, *detail, *fog; } Surface;
typedef struct { int n; V v[24]; } Poly;
typedef float (*Dist)(const P *);

static float d0(const P *p) { return p->w + p->x; }
static float d1(const P *p) { return p->w - p->x; }
static float d2(const P *p) { return p->w + p->y; }
static float d3(const P *p) { return p->w - p->y; }
static float d4(const P *p) { return p->z - 0.25f; }
static Dist planes[5] = { d0, d1, d2, d3, d4 };

static void mix(V *o, const V *a, const V *b, float t)
{
	const float *x = &a->p.x, *y = &b->p.x;
	float *z = &o->p.x;
	int i;
	for (i = 0; i < 10; i++) z[i] = x[i] + (y[i] - x[i]) * t;
}

static __attribute__((noinline)) int clip(Poly *q)
{
	Poly o;
	int k, i;
	for (k = 0; k < 5; k++) {
		o.n = 0;
		for (i = 0; i < q->n; i++) {
			const V *a = &q->v[i], *b = &q->v[(i + 1) % q->n];
			const float da = planes[k](&a->p), db = planes[k](&b->p);
			if (da >= 0) o.v[o.n++] = *a;
			if ((da >= 0) != (db >= 0)) mix(&o.v[o.n++], a, b, da / (da - db));
		}
		*q = o;
		if (q->n < 3) return 0;
	}
	return q->n;
}

static __attribute__((noinline)) unsigned long draw(const Surface *s, const Poly *q, unsigned long h)
{
	V *order[24], *t;
	Poly l = *q;
	int i, j;
	for (i = 0; i < l.n; i++) {
		V *v = &l.v[i];
		v->rz = 1.0f / v->p.w;
		v->sx = 480 + 480 * v->p.x * v->rz;
		v->sy = 270 - 270 * v->p.y * v->rz;
		if (s->light) v->light = v->light * s->light->scale + 0.5f;
		if (s->fog) v->light -= s->fog->scale;				/* never set: 0 */
		if (s->detail) v->u += s->detail->us;				/* never set: 0 */
		order[i] = v;
	}
	for (i = 1; i < l.n; i++)
		for (j = i; j > 0 && order[j]->sy < order[j - 1]->sy; j--) { t = order[j]; order[j] = order[j - 1]; order[j - 1] = t; }
	for (i = 0; i < l.n; i++) {
		const V *v = order[i];
		const int x = (int)v->sx, y = (int)(v->sy * 16), u = (int)(v->u * s->texture->us), c = (int)(v->light * 255);
		h = (h << 5 | h >> 27) ^ (unsigned long)(x * 31 + y * 7 + u * 3 + c) ^ s->texture->bits[(u ^ y) & 63];
	}
	return h;
}

unsigned long faces(unsigned long seed, int n)
{
	static unsigned char bits[64];
	Tex tex = { 128, 64, bits, 1 }, light = { 16, 16, bits, 0.75f };
	unsigned long h = seed, r = seed * 2654435761UL;
	int k, i;
	for (i = 0; i < 64; i++) bits[i] = i * 37;
	for (k = 0; k < n; k++) {
		Surface s;
		Poly q;
		const float a = (float)(r >> 20) / 651.0f, ca = (float)cos(a), sa = (float)sin(a);
		memset(&s, 0, sizeof s);
		s.flags = k; s.level = &q; s.texture = &tex; s.light = k & 1 ? &light : 0;
		q.n = 3 + (r >> 9) % 5;
		for (i = 0; i < q.n; i++) {
			V *v = &q.v[i];
			float x, y, z;
			r = r * 1664525UL + 1013904223UL;
			x = (float)(int)(r >> 16 & 1023) / 128.0f - 4; y = (float)(int)(r >> 6 & 1023) / 128.0f - 4; z = 3.5f + (float)(int)(r >> 26) / 16.0f;
			v->p.x = x * ca - z * sa * 0.25f; v->p.y = y; v->p.z = z * ca * ca + 0.5f; v->p.w = v->p.z * 1.25f;
			v->u = x * 0.125f; v->v = y * 0.125f; v->light = (float)(int)(r & 255) / 256.0f; v->sx = v->sy = v->rz = 0;
		}
		if (clip(&q)) h = draw(&s, &q, h);
	}
	return h;
}
