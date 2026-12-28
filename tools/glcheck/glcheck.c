/* glcheck.c - GLCheck: Mac OS 9's OpenGL, scene by scene (ShapeShiftShaver r87, 2026; GPL 2 or later)
 *
 * Draws small scenes in a window of 256 x 256, reads each back (glReadPixels) and from the screen after
 * aglSwapBuffers, and writes them next to it as GL00.ppm..., with GLCheck.txt: names, limits, answers, times.
 * Run it with the setting glaccel off (Apple's software draws: the witness) and on, then compare.py.
 * Nothing of Apple's is linked: every routine is found by its name in the library "OpenGLLibrary". */
#include <Quickdraw.h>
#include <Windows.h>
#include <Fonts.h>
#include <Events.h>
#include <Dialogs.h>
#include <TextEdit.h>
#include <Menus.h>
#include <Multiverse.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#define N 256
typedef unsigned long E;
static Ptr sym(const char *name)
{
	static ConnectionID id;
	Str255 n, err;
	Ptr a = 0, m;
	SymClass c;
	n[0] = strlen(name);
	memcpy(n + 1, name, n[0]);
	if ((!id && GetSharedLibrary((ConstStr63Param)"\pOpenGLLibrary", 'pwpc', 1, &id, &m, err) != noErr) || FindSymbol(id, n, &a, &c) != noErr)
		return 0;
	return a;
}
#define CALLS(F) \
	F(E, aglChoosePixelFormat, (const void *, long, const long *)) F(E, aglCreateContext, (E, E)) F(char, aglSetDrawable, (E, GrafPtr)) \
	F(char, aglSetCurrentContext, (E)) F(void, aglSwapBuffers, (E)) F(char, aglDestroyContext, (E)) F(char, aglDescribePixelFormat, (E, long, long *)) \
	F(void, aglDestroyPixelFormat, (E)) F(E, aglGetError, (void)) F(char, aglUseFont, (E, long, long, long, long, long, long)) \
	F(char, aglUpdateContext, (E)) F(E, aglQueryRendererInfo, (const void *, long)) F(char, aglDescribeRenderer, (E, long, long *)) \
	F(const char *, glGetString, (E)) F(E, glGetError, (void)) F(void, glGetIntegerv, (E, long *)) F(void, glGetFloatv, (E, float *)) \
	F(void, glGetDoublev, (E, double *)) F(void, glGetBooleanv, (E, unsigned char *)) F(void, glGetLightfv, (E, E, float *)) \
	F(void, glClear, (E)) F(void, glClearColor, (float, float, float, float)) F(void, glEnable, (E)) F(void, glDisable, (E)) \
	F(void, glBegin, (E)) F(void, glEnd, (void)) F(void, glVertex2f, (float, float)) F(void, glVertex3f, (float, float, float)) \
	F(void, glVertex3d, (double, double, double)) F(void, glVertex2i, (long, long)) F(void, glVertex3fv, (const float *)) F(void, glVertex2s, (short, short)) \
	F(void, glColor3f, (float, float, float)) F(void, glColor4f, (float, float, float, float)) F(void, glColor3ub, (unsigned char, unsigned char, unsigned char)) \
	F(void, glColor4ubv, (const unsigned char *)) F(void, glColor3dv, (const double *)) F(void, glTexCoord2f, (float, float)) F(void, glNormal3f, (float, float, float)) \
	F(void, glMatrixMode, (E)) F(void, glLoadIdentity, (void)) F(void, glOrtho, (double, double, double, double, double, double)) \
	F(void, glFrustum, (double, double, double, double, double, double)) F(void, glTranslatef, (float, float, float)) F(void, glRotatef, (float, float, float, float)) \
	F(void, glScaled, (double, double, double)) F(void, glLoadMatrixf, (const float *)) F(void, glMultMatrixd, (const double *)) F(void, glPushMatrix, (void)) F(void, glPopMatrix, (void)) \
	F(void, glViewport, (long, long, long, long)) F(void, glScissor, (long, long, long, long)) F(void, glShadeModel, (E)) F(void, glDepthFunc, (E)) \
	F(void, glBlendFunc, (E, E)) F(void, glGenTextures, (long, E *)) F(void, glBindTexture, (E, E)) F(void, glDeleteTextures, (long, const E *)) \
	F(void, glTexImage2D, (E, long, long, long, long, long, E, E, const void *)) F(void, glTexSubImage2D, (E, long, long, long, long, long, E, E, const void *)) \
	F(void, glTexImage1D, (E, long, long, long, long, E, E, const void *)) F(void, glGetTexImage, (E, long, E, E, void *)) \
	F(void, glTexParameteri, (E, E, long)) F(void, glTexEnvi, (E, E, long)) F(void, glTexEnvfv, (E, E, const float *)) F(void, glPixelStorei, (E, long)) \
	F(E, glGenLists, (long)) F(void, glNewList, (E, E)) F(void, glEndList, (void)) F(void, glCallList, (E)) F(void, glCallLists, (long, E, const void *)) F(void, glListBase, (E)) \
	F(void, glLightfv, (E, E, const float *)) F(void, glLightf, (E, E, float)) F(void, glMaterialfv, (E, E, const float *)) F(void, glMaterialiv, (E, E, const long *)) F(void, glMaterialf, (E, E, float)) F(void, glLightModelfv, (E, const float *)) \
	F(void, glFogi, (E, long)) F(void, glFogf, (E, float)) F(void, glFogfv, (E, const float *)) \
	F(void, glEnableClientState, (E)) F(void, glDisableClientState, (E)) F(void, glVertexPointer, (long, E, long, const void *)) F(void, glColorPointer, (long, E, long, const void *)) \
	F(void, glTexCoordPointer, (long, E, long, const void *)) F(void, glNormalPointer, (E, long, const void *)) F(void, glDrawElements, (E, long, E, const void *)) \
	F(void, glDrawArrays, (E, long, long)) F(void, glArrayElement, (long)) F(void, glInterleavedArrays, (E, long, const void *)) \
	F(void, glPushClientAttrib, (E)) F(void, glPopClientAttrib, (void)) F(void, glPushAttrib, (E)) F(void, glPopAttrib, (void)) \
	F(void, glTexGeni, (E, E, long)) F(void, glTexGenfv, (E, E, const float *)) F(void, glPolygonStipple, (const unsigned char *)) \
	F(void, glStencilFunc, (E, long, E)) F(void, glStencilOp, (E, E, E)) F(void, glColorMask, (unsigned char, unsigned char, unsigned char, unsigned char)) \
	F(void, glRasterPos2i, (long, long)) F(void, glDrawPixels, (long, long, E, E, const void *)) F(void, glBitmap, (long, long, float, float, float, float, const unsigned char *)) \
	F(void, glPixelZoom, (float, float)) F(void, glCopyPixels, (long, long, long, long, E)) F(void, glReadPixels, (long, long, long, long, E, E, void *)) \
	F(void, glMap2f, (E, float, float, long, long, float, float, long, long, const float *)) F(void, glMapGrid2f, (long, float, float, long, float, float)) F(void, glEvalMesh2, (E, long, long, long, long)) \
	F(void, glMap1d, (E, double, double, long, long, const double *)) F(void, glEvalCoord1f, (float)) F(void, glLineWidth, (float)) F(void, glPointSize, (float)) \
	F(void, glLineStipple, (long, unsigned short)) F(void, glRectfv, (const float *, const float *)) F(void, glRecti, (long, long, long, long)) F(void, glSelectBuffer, (long, E *)) \
	F(void, glFeedbackBuffer, (long, E, float *)) F(long, glRenderMode, (E)) F(void, glInitNames, (void)) F(void, glPushName, (E)) F(void, glLoadName, (E)) \
	F(void, glFinish, (void)) F(void, glFlush, (void)) F(void, glDrawBuffer, (E)) F(void, glCullFace, (E)) F(void, glAlphaFunc, (E, float)) F(void, glCopyTexSubImage2D, (E, long, long, long, long, long, long, long)) \
	F(void, glClipPlane, (E, const double *)) F(void, glGetClipPlane, (E, double *)) F(void, glPixelMapfv, (E, long, const float *)) F(void, glPixelTransferi, (E, long)) F(void, glPixelTransferf, (E, float)) \
	F(void, glMultiTexCoord2fARB, (E, float, float)) F(void, glActiveTextureARB, (E)) F(void, glLockArraysEXT, (long, long)) F(void, glUnlockArraysEXT, (void)) \
	F(void, glClientActiveTextureARB, (E)) F(void, glEdgeFlag, (unsigned char)) F(void, glPolygonMode, (E, E)) F(void, glGetPointerv, (E, void **))
#define F(ret, name, args) static ret (*name) args;
CALLS(F)
#undef F

static FILE *out;
static WindowPtr win;
static E ctx;
static unsigned char shot[N * N * 4], tex[64 * 64 * 4];
static int scene;

static void plain(void)					/* every scene begins so: points, from the bottom left */
{
	static const E off[] = { 0x0B71, 0x0DE1, 0x0DE0, 0x0BE2, 0x0B50, 0x0B60, 0x0C11, 0x0B90, 0x0B42, 0x0BC0, 0x0B44, 0x0C60, 0x0C61, 0x0B24, 0x3000 };
	int i;
	for (i = 0; i < 15; i++)
		glDisable(off[i]);
	glViewport(0, 0, N, N);
	glMatrixMode(0x1702), glLoadIdentity();
	glMatrixMode(0x1701), glLoadIdentity(), glOrtho(0, N, 0, N, -100, 100);
	glMatrixMode(0x1700), glLoadIdentity();
	glShadeModel(0x1D01), glColorMask(1, 1, 1, 1), glClearColor(0.2f, 0.3f, 0.4f, 1), glClear(0x4500);
	glColor4f(1, 1, 1, 1);
	glTexEnvi(0x2300, 0x2200, 0x2100);
	glPixelStorei(0x0CF5, 4), glPixelStorei(0x0D05, 4), glLineWidth(1), glPointSize(1);
}
static void quad(float x, float y, float s, float z)
{
	glBegin(7);
	glTexCoord2f(0, 0), glVertex3f(x, y, z);
	glTexCoord2f(1, 0), glVertex3f(x + s, y, z);
	glTexCoord2f(1, 1), glVertex3f(x + s, y + s, z);
	glTexCoord2f(0, 1), glVertex3f(x, y + s, z);
	glEnd();
}
static void nearest(void) { glTexParameteri(0x0DE1, 0x2801, 0x2600), glTexParameteri(0x0DE1, 0x2800, 0x2600); }
static void ball(int n)					/* a mesh with normals, for the light */
{
	int i, j, k;
	for (i = 0; i < n; i++) {
		glBegin(8);						/* GL_QUAD_STRIP */
		for (j = 0; j <= 2 * n; j++)
			for (k = 0; k < 2; k++) {
				const float a = 3.14159265f * (i + 1 - k) / n, b = 3.14159265f * j / n;
				const float x = sinf(a) * cosf(b), y = sinf(a) * sinf(b), z = cosf(a);
				glNormal3f(x, y, z), glVertex3f(x, y, z);
			}
		glEnd();
	}
}

static void s_triangle(void)
{
	static const double green[3] = { 0, 1, 0 };
	glBegin(4);
	glColor3f(1, 0, 0), glVertex2f(20, 20);
	glColor3dv(green), glVertex3d(236, 20, 0);
	glColor3ub(0, 0, 255), glVertex2i(128, 236);
	glEnd();
}
static void s_scissor(void)
{
	static const unsigned char c[4] = { 255, 128, 0, 255 };
	const float a[2] = { 10, 10 }, b[2] = { 200, 100 };
	glEnable(0x0C11), glScissor(40, 40, 120, 170), glClearColor(0, 0, 0, 1), glClear(0x4000);
	glColor4ubv(c), glRectfv(a, b);
	glColor3f(0, 1, 1), glRecti(100, 90, 250, 250);
	glShadeModel(0x1D00), glBegin(5), glColor3f(1, 1, 1), glVertex2s(50, 120), glColor3f(1, 0, 1), glVertex2s(90, 120), glColor3f(1, 1, 0), glVertex2s(50, 200), glColor3f(0, 0, 1), glVertex2s(90, 200), glEnd();
}
static void s_depth(void)
{
	glEnable(0x0B71), glDepthFunc(0x0201);
	glColor3f(1, 0, 0), glBegin(4), glVertex3f(20, 20, -50), glVertex3f(236, 20, 50), glVertex3f(128, 236, 0), glEnd();
	glColor3f(0, 1, 0), glBegin(4), glVertex3f(20, 200, 20), glVertex3f(236, 200, 20), glVertex3f(128, 10, -20), glEnd();
	glDepthFunc(0x0204), glColor3f(0, 0, 1), quad(100, 100, 60, -40);
}
static void s_texture(void)
{
	E t[3];
	int i;
	for (i = 0; i < 64 * 64; i++)
		tex[4 * i] = (i & 63) * 4, tex[4 * i + 1] = i / 64 * 4, tex[4 * i + 2] = ((i ^ i / 64) & 8) ? 255 : 0, tex[4 * i + 3] = 255;
	glGenTextures(3, t);
	glEnable(0x0DE1);
	glBindTexture(0x0DE1, t[0]), nearest(), glTexImage2D(0x0DE1, 0, 0x1908, 64, 64, 0, 0x1908, 0x1401, tex), quad(0, 0, 128, 0);
	glPixelStorei(0x0CF5, 1);
	glBindTexture(0x0DE1, t[1]), nearest(), glTexImage2D(0x0DE1, 0, 0x1907, 16, 16, 0, 0x1907, 0x1401, tex + 1), quad(128, 0, 128, 0);
	glBindTexture(0x0DE1, t[2]), nearest(), glPixelStorei(0x0CF2, 64), glPixelStorei(0x0CF3, 3), glPixelStorei(0x0CF4, 5);
	glTexImage2D(0x0DE1, 0, 0x1908, 32, 32, 0, 0x1908, 0x1401, tex), glPixelStorei(0x0CF2, 0), glPixelStorei(0x0CF3, 0), glPixelStorei(0x0CF4, 0);
	glTexSubImage2D(0x0DE1, 0, 8, 8, 8, 8, 0x1909, 0x1401, tex), glColor3f(1, 0.5f, 1), quad(0, 128, 128, 0);
	glBindTexture(0x0DE1, t[0]), glTexParameteri(0x0DE1, 0x2800, 0x2601), glTexEnvi(0x2300, 0x2200, 0x1E01), quad(140, 140, 100, 0);
	glDeleteTextures(3, t);
}
static void s_words(void)				/* textures whose points are numbers of 16 and 32 bits, in the Mac's order */
{
	static unsigned short h[32 * 32];
	static float f[16 * 16 * 3];
	E t;
	int i;
	glGenTextures(1, &t), glBindTexture(0x0DE1, t), glEnable(0x0DE1), nearest();
	for (i = 0; i < 1024; i++)
		h[i] = 0x8000 | (i & 31) << 10 | (i >> 5) << 5 | ((i & 4) ? 31 : 0);
	glTexImage2D(0x0DE1, 0, 0x1908, 32, 32, 0, 0x80E1, 0x8366, h), quad(0, 0, 128, 0);		/* BGRA, 1555 REV: a Mac's own */
	for (i = 0; i < 1024; i++)
		h[i] = (i & 31) << 11 | (i >> 5) << 6 | 1;
	glTexImage2D(0x0DE1, 0, 0x1908, 32, 32, 0, 0x1908, 0x8034, h), quad(128, 0, 128, 0);	/* RGBA, 5551 */
	for (i = 0; i < 1024; i++)
		((unsigned long *)tex)[i] = 0xff000000 | (i & 31) << 19 | (i >> 5) << 11 | 0x40;
	glTexImage2D(0x0DE1, 0, 0x1908, 32, 32, 0, 0x80E1, 0x8367, tex), quad(0, 128, 128, 0);	/* BGRA, 8888 REV */
	for (i = 0; i < 768; i++)
		f[i] = (i % 48) / 48.f;
	glTexImage2D(0x0DE1, 0, 0x1907, 16, 16, 0, 0x1907, 0x1406, f), quad(128, 128, 128, 0);
	glDeleteTextures(1, &t);
}
static void s_blend(void)
{
	glColor3f(1, 1, 0), quad(30, 30, 120, 0);
	glEnable(0x0BE2), glBlendFunc(0x0302, 0x0303), glColor4f(0, 0, 1, 0.5f), quad(90, 90, 120, 0);
	glBlendFunc(1, 1), glColor4f(0.3f, 0, 0, 1), quad(60, 0, 100, 0);
	glDisable(0x0BE2), glEnable(0x0BC0), glAlphaFunc(0x0204, 0.5f), glColor4f(1, 1, 1, 0.4f), quad(200, 200, 40, 0), glColor4f(1, 1, 1, 0.6f), quad(10, 200, 40, 0);
}
static void s_lists(void)
{
	static const unsigned char s[4] = { 0, 1, 2, 1 };
	static const unsigned short h[2] = { 2, 0 };
	static const float m[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 20, 150, 0, 1 };
	static const double d[16] = { 0.5, 0, 0, 0, 0, 0.5, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
	const E l = glGenLists(3);
	int i;
	for (i = 0; i < 3; i++)
		glNewList(l + i, 0x1300), glColor3f(i == 0, i == 1, i == 2), quad(0, 0, 40, 0), glTranslatef(50, 10, 0), glEndList();
	glListBase(l), glPushMatrix(), glCallLists(4, 0x1401, s), glPopMatrix();
	glLoadMatrixf(m), glCallLists(2, 0x1403, h), glMultMatrixd(d), glCallList(l + 1);
}
static void s_light(void)
{
	static const float where[4] = { 1, 2, 3, 0 }, white[4] = { 1, 1, 1, 1 }, half[4] = { 0.5f, 0.5f, 0.5f, 1 }, dim[4] = { 0.1f, 0.1f, 0.2f, 1 }, red[4] = { 0.9f, 0.3f, 0.2f, 1 };
	static const long blue[4] = { 0, 0x08000000, 0x28000000, 0x7fffffff };
	glEnable(0x0B71), glDepthFunc(0x0201), glEnable(0x0B50), glEnable(0x4000);
	glLightfv(0x4000, 0x1203, where), glLightfv(0x4000, 0x1201, white), glLightfv(0x4000, 0x1202, white), glLightModelfv(0x0B53, dim);
	glMaterialfv(0x0408, 0x1602, red), glMaterialfv(0x0408, 0x1202, half), glMaterialiv(0x0408, 0x1600, blue), glMaterialf(0x0408, 0x1601, 20);
	glMatrixMode(0x1701), glLoadIdentity(), glFrustum(-1, 1, -1, 1, 2, 10), glMatrixMode(0x1700);
	glTranslatef(0, 0, -4), glRotatef(30, 1, 1, 0), glScaled(1.4, 1.2, 1.2), glEnable(0x0BA1), ball(16), glDisable(0x0BA1);
}
static void s_fog(void)
{
	static const float c[4] = { 0.8f, 0.8f, 0.9f, 1 };
	glEnable(0x0B60), glFogi(0x0B65, 0x2601), glFogf(0x0B63, 0), glFogf(0x0B64, 100), glFogfv(0x0B66, c);
	glColor3f(1, 0, 0), glBegin(7), glVertex3f(20, 20, 0), glVertex3f(236, 20, 0), glVertex3f(236, 236, -100), glVertex3f(20, 236, -100), glEnd();
}
typedef struct { float t[2]; unsigned char c[4]; float v[3]; } V;	/* GL_T2F_C4UB_V3F */
static V v[17 * 17];
static unsigned short h[16 * 16 * 6];
static int mesh(void)
{
	int x, y, n = 0;
	for (y = 0; y < 17; y++)
		for (x = 0; x < 17; x++) {
			V *p = &v[y * 17 + x];
			p->t[0] = x / 16.f, p->t[1] = y / 16.f, p->c[0] = x * 15, p->c[1] = y * 15, p->c[2] = 128, p->c[3] = 255;
			p->v[0] = 10 + x * 14.5f, p->v[1] = 10 + y * 14.5f, p->v[2] = 0;
		}
	for (y = 0; y < 16; y++)
		for (x = 0; x < 16; x++) {
			const int a = y * 17 + x;
			if ((x + y) % 5 == 0) continue;
			h[n++] = a, h[n++] = a + 1, h[n++] = a + 18, h[n++] = a, h[n++] = a + 18, h[n++] = a + 17;
		}
	return n;
}
static void s_arrays(void)
{
	const int n = mesh();
	void *p = 0;
	glEnableClientState(0x8074), glEnableClientState(0x8076);
	glVertexPointer(3, 0x1406, sizeof(V), v[0].v), glColorPointer(4, 0x1401, sizeof(V), v[0].c);
	glDrawElements(4, n, 0x1403, h);
	glGetPointerv(0x808E, &p);
	if (p != (void *)v[0].v)
		fprintf(out, "  WRONG: glGetPointerv\n");
	glDisableClientState(0x8074), glDisableClientState(0x8076);
}
static void s_locked(void)				/* as Quake III draws */
{
	static unsigned long w[16 * 16 * 6];
	const int n = mesh();
	int i;
	for (i = 0; i < n; i++)
		w[i] = h[i];
	glEnableClientState(0x8074), glVertexPointer(3, 0x1406, sizeof(V), v[0].v), glLockArraysEXT(0, 289);
	glEnableClientState(0x8076), glColorPointer(4, 0x1401, sizeof(V), v[0].c), glDrawElements(4, n, 0x1405, w);
	for (i = 0; i < 289; i++)
		v[i].c[0] = 255 - v[i].c[0], v[i].c[3] = 128;
	glEnable(0x0BE2), glBlendFunc(0x0302, 0x0303), glDrawElements(4, n / 2, 0x1405, w), glUnlockArraysEXT();
	glDisable(0x0BE2);
	glColorPointer(4, 0x1401, sizeof(V), v[0].c);
	glBegin(5);
	for (i = 0; i < 17; i++)
		glArrayElement(i), glArrayElement(17 * 16 + i);
	glEnd();
	glDisableClientState(0x8074), glDisableClientState(0x8076);
}
static void s_interleaved(void)
{
	E t;
	mesh();
	glGenTextures(1, &t), glBindTexture(0x0DE1, t), nearest(), glEnable(0x0DE1);
	glTexImage2D(0x0DE1, 0, 0x1908, 64, 64, 0, 0x1908, 0x1401, tex);
	glPushClientAttrib(-1), glInterleavedArrays(0x2A29, 0, v), glDrawArrays(0, 0, 289), glPointSize(5), glDrawArrays(0, 100, 100), glDrawArrays(5, 0, 34), glPopClientAttrib();
	glDeleteTextures(1, &t);
}
static void s_texgen(void)
{
	static const float plane[4] = { 1 / 64.f, 0, 0, 0 }, env[4] = { 1, 0, 0, 1 };
	E t;
	int i;
	for (i = 0; i < 64 * 64; i++)
		tex[4 * i] = tex[4 * i + 1] = tex[4 * i + 2] = ((i / 8 ^ i / 512) & 1) ? 255 : 60, tex[4 * i + 3] = i & 255;
	glGenTextures(1, &t), glBindTexture(0x0DE1, t), nearest(), glEnable(0x0DE1), glTexImage2D(0x0DE1, 0, 0x1908, 64, 64, 0, 0x1908, 0x1401, tex);
	glTexGeni(0x2000, 0x2500, 0x2401), glTexGenfv(0x2000, 0x2501, plane), glEnable(0x0C60), glColor3f(0, 1, 0), glTexEnvi(0x2300, 0x2200, 0x2101), quad(10, 10, 150, 0);
	glDisable(0x0C60), glTexEnvi(0x2300, 0x2200, 0x0BE2), glTexEnvfv(0x2300, 0x2201, env), quad(170, 170, 64, 0);
	glDeleteTextures(1, &t);
}
static void s_stencil(void)
{
	static unsigned char p[128];
	int i;
	for (i = 0; i < 128; i++)
		p[i] = (i & 4) ? 0xf0 : 0x33;
	glEnable(0x0B90), glStencilFunc(0x0207, 1, 1), glStencilOp(0x1E00, 0x1E00, 0x1E01), glColor3f(0.5f, 0.5f, 0.5f), quad(60, 60, 100, 0);
	glStencilFunc(0x0202, 1, 1), glStencilOp(0x1E00, 0x1E00, 0x1E00), glColor3f(1, 0, 0), quad(100, 100, 150, 0);
	glDisable(0x0B90), glEnable(0x0B42), glPolygonStipple(p), glColor3f(1, 1, 0), quad(0, 0, 90, 0);
}
static void s_pixels(void)
{
	static const unsigned char bits[8] = { 0x18, 0x3c, 0x7e, 0xff, 0xff, 0x7e, 0x3c, 0x18 };
	static const float half[2] = { 1, 0 };
	int i;
	for (i = 0; i < 64 * 64; i++)
		tex[4 * i] = i, tex[4 * i + 1] = i / 64 * 4, tex[4 * i + 2] = 90, tex[4 * i + 3] = 255;
	glRasterPos2i(10, 10), glDrawPixels(64, 64, 0x1908, 0x1401, tex);
	glRasterPos2i(100, 10), glPixelZoom(2, 2), glDrawPixels(64, 32, 0x1908, 0x1401, tex), glPixelZoom(1, 1);
	glRasterPos2i(10, 150), glCopyPixels(10, 10, 64, 64, 0x1800);
	glPixelStorei(0x0CF5, 1), glColor3f(1, 1, 1), glRasterPos2i(100, 150);
	for (i = 0; i < 5; i++)
		glBitmap(8, 8, 0, 0, 12, 4, bits);
	glPixelMapfv(0x0C76, 2, half), glPixelTransferi(0x0D10, 1), glRasterPos2i(180, 180), glDrawPixels(32, 32, 0x1908, 0x1401, tex), glPixelTransferi(0x0D10, 0);
}
static void s_curves(void)
{
	static float p[4][4][3];
	static const double c[4][3] = { { 10, 10, 0 }, { 60, 250, 0 }, { 200, 250, 0 }, { 250, 10, 0 } };
	static const float col[2][2][4] = { { { 1, 0, 0, 1 }, { 0, 1, 0, 1 } }, { { 0, 0, 1, 1 }, { 1, 1, 1, 1 } } };
	int i, j;
	for (i = 0; i < 4; i++)
		for (j = 0; j < 4; j++)
			p[i][j][0] = 40 + j * 55 + i * 4, p[i][j][1] = 30 + i * 55 - j * 5, p[i][j][2] = i * j;
	glMap2f(0x0DB7, 0, 1, 3, 4, 0, 1, 12, 4, &p[0][0][0]), glMap2f(0x0DB0, 0, 1, 4, 2, 0, 1, 8, 2, &col[0][0][0]), glEnable(0x0DB7), glEnable(0x0DB0);
	glMapGrid2f(8, 0, 1, 8, 0, 1), glEvalMesh2(0x1B02, 0, 8, 0, 8), glDisable(0x0DB7), glDisable(0x0DB0);
	glMap1d(0x0D97, 0, 1, 3, 4, &c[0][0]), glEnable(0x0D97), glColor3f(1, 1, 0), glLineWidth(3), glBegin(3);
	for (i = 0; i <= 20; i++)
		glEvalCoord1f(i / 20.f);
	glEnd(), glDisable(0x0D97);
}
static void s_table(void)				/* the calls by the context's own table, as agl_macro.h makes them */
{
	typedef void (*B)(E, E);
	typedef void (*C)(E, float, float, float);
	typedef void (*Z)(E);
	const E *t = (const E *)ctx;
	((B)t[1 + 4])(t[0], 4);				/* glBegin, glColor3f, glVertex3f, glEnd */
	((C)t[1 + 21])(t[0], 1, 0.5f, 0), ((C)t[1 + 320])(t[0], 30, 30, 0), ((C)t[1 + 320])(t[0], 220, 60, 0), ((C)t[1 + 320])(t[0], 100, 230, 0);
	((Z)t[1 + 74])(t[0]);
}
static void s_lines(void)
{
	int i;
	for (i = 0; i < 12; i++)
		glLineWidth(1 + i % 3), glColor3f(i / 12.f, 1, 0), glBegin(1), glVertex2f(128, 128), glVertex2f(128 + 110 * cosf(i * 0.5236f), 128 + 110 * sinf(i * 0.5236f)), glEnd();
	glEnable(0x0B24), glLineStipple(2, 0x0f0f), glLineWidth(1), glColor3f(1, 1, 1), glBegin(2), glVertex2i(10, 10), glVertex2i(246, 10), glVertex2i(246, 246), glVertex2i(10, 246), glEnd(), glDisable(0x0B24);
	glPolygonMode(0x0408, 0x1B01), glColor3f(1, 0, 1), glBegin(4), glEdgeFlag(0), glVertex2i(60, 60), glEdgeFlag(1), glVertex2i(200, 60), glVertex2i(128, 200), glEnd(), glPolygonMode(0x0408, 0x1B02);
}
static void s_answers(void)
{
	static const double plane[4] = { 1, 0, 0, -100 };
	static float fb[64];
	E sel[32];
	long a[16], n;
	float f[16];
	double d[4];
	unsigned char b[16];
	glSelectBuffer(32, sel), glRenderMode(0x1C02), glInitNames(), glPushName(7), quad(10, 10, 20, 0), glLoadName(9), quad(300, 300, 20, 0), glLoadName(11), quad(50, 50, 9, 0);
	n = glRenderMode(0x1C00);
	fprintf(out, "  selected %ld: names %lu %lu\n", n, sel[3], sel[7]);
	glFeedbackBuffer(64, 0x0600, fb), glRenderMode(0x1C01), glRecti(20, 30, 60, 90);
	n = glRenderMode(0x1C00);
	fprintf(out, "  feedback %ld: %g %g, %g %g, %g %g\n", n, fb[0], fb[1], fb[2], fb[3], fb[4], fb[5]);
	glClipPlane(0x3000, plane), glEnable(0x3000), glColor3f(1, 0, 0), quad(20, 20, 200, 0), glGetClipPlane(0x3000, d), glDisable(0x3000);
	fprintf(out, "  clip plane %g %g %g %g\n", d[0], d[1], d[2], d[3]);
	glTranslatef(3, 4, 5), glGetFloatv(0x0BA6, f), glGetDoublev(0x0B00, d), glGetIntegerv(0x0BA2, a), glGetBooleanv(0x0C23, b);
	fprintf(out, "  matrix %g %g %g, colour %g %g, viewport %ld %ld %ld %ld, mask %d%d%d%d\n", f[12], f[13], f[14], d[0], d[3], a[0], a[1], a[2], a[3], b[0], b[1], b[2], b[3]);
	glGetIntegerv(0x0C01, a), glGetIntegerv(0x0C32, a + 1), glGetIntegerv(0x0CF0, a + 2), glGetIntegerv(0x0D56, a + 3), glGetIntegerv(0x0D33, a + 4), glGetIntegerv(0x0D57, a + 5);
	fprintf(out, "  draw buffer %lx, double %ld, swap bytes %ld, depth bits %ld, largest texture %ld, stencil bits %ld\n", a[0], a[1], a[2], a[3], a[4], a[5]);
	glEnable(0xdead), fprintf(out, "  error for a wrong name: %lx, then %lx\n", glGetError(), glGetError());
}
static void s_readtex(void)
{
	static unsigned char back[32 * 32 * 4];
	E t;
	int i, bad = 0;
	glGenTextures(1, &t), glBindTexture(0x0DE1, t), nearest(), glEnable(0x0DE1);
	glTexImage2D(0x0DE1, 0, 0x1908, 32, 32, 0, 0x1908, 0x1401, tex), glGetTexImage(0x0DE1, 0, 0x1908, 0x1401, back);
	for (i = 0; i < 4096; i++)
		bad += back[i] != tex[i];
	fprintf(out, "  texture read back: %d wrong of 4096\n", bad);
	s_triangle(), glCopyTexSubImage2D(0x0DE1, 0, 0, 0, 100, 60, 32, 32), glColor3f(1, 1, 1), quad(180, 150, 70, 0);
	glDeleteTextures(1, &t);
}
static void s_two(void)					/* two textures at once */
{
	E t[2];
	int i;
	static unsigned char l[16];
	for (i = 0; i < 16; i++)
		l[i] = 40 + i * 14;
	glGenTextures(2, t), glPixelStorei(0x0CF5, 1);
	glBindTexture(0x0DE1, t[0]), nearest(), glTexImage2D(0x0DE1, 0, 0x1908, 64, 64, 0, 0x1908, 0x1401, tex), glEnable(0x0DE1);
	glActiveTextureARB(0x84C1), glBindTexture(0x0DE1, t[1]), nearest(), glTexImage2D(0x0DE1, 0, 0x1909, 4, 4, 0, 0x1909, 0x1401, l), glEnable(0x0DE1), glTexEnvi(0x2300, 0x2200, 0x2100);
	glBegin(7);
	for (i = 0; i < 4; i++) {
		const float x = i == 1 || i == 2, y = i > 1;
		glMultiTexCoord2fARB(0x84C0, x, y), glMultiTexCoord2fARB(0x84C1, y, x), glVertex2f(20 + 200 * x, 20 + 200 * y);
	}
	glEnd();
	glDisable(0x0DE1), glActiveTextureARB(0x84C0), glDeleteTextures(2, t);
}
static void s_font(void)
{
	const E l = glGenLists(128);
	const int ok = aglUseFont(ctx, 0, 0, 12, 32, 96, l);
	fprintf(out, "  aglUseFont: %d\n", ok);
	glListBase(l - 32), glColor3f(1, 1, 1), glRasterPos2i(20, 120), glCallLists(20, 0x1401, "Mac OS 9, OpenGL 1.1");
}

static const struct { const char *name; void (*draw)(void); } scenes[] = {
	{ "triangle", s_triangle }, { "scissor", s_scissor }, { "depth", s_depth }, { "texture", s_texture }, { "words", s_words }, { "blend", s_blend },
	{ "lists", s_lists }, { "light", s_light }, { "fog", s_fog }, { "arrays", s_arrays }, { "locked", s_locked }, { "interleaved", s_interleaved },
	{ "texgen", s_texgen }, { "stencil", s_stencil }, { "pixels", s_pixels }, { "curves", s_curves }, { "table", s_table }, { "lines", s_lines },
	{ "answers", s_answers }, { "readtex", s_readtex }, { "two", s_two }, { "font", s_font } };

static void keep(const char *kind, const unsigned char *rgba, int upside)
{
	char name[32];
	int x, y;
	FILE *f;
	sprintf(name, "GL%02d%s.ppm", scene, kind);
	if ((f = fopen(name, "wb")) == NULL)
		return;
	fprintf(f, "P6\n%d %d\n255\n", N, N);
	for (y = 0; y < N; y++)
		for (x = 0; x < N; x++)
			fwrite(rgba + ((upside ? N - 1 - y : y) * N + x) * 4, 1, 3, f);
	fclose(f);
}

static void from_screen(void)			/* what the window shows, in its own memory */
{
	const PixMapPtr m = *((CGrafPtr)win)->portPixMap;
	const int row = m->rowBytes & 0x3fff, dy = -m->bounds.top, dx = -m->bounds.left;
	int x, y;
	for (y = 0; y < N; y++)
		for (x = 0; x < N; x++) {
			const unsigned char *p = (const unsigned char *)m->baseAddr + (y + dy) * row + (x + dx) * (m->pixelSize / 8);
			unsigned char *q = shot + (y * N + x) * 4;
			if (m->pixelSize == 32)
				q[0] = p[1], q[1] = p[2], q[2] = p[3];
			else {
				const int w = p[0] << 8 | p[1];
				q[0] = (w >> 10 & 31) * 255 / 31, q[1] = (w >> 5 & 31) * 255 / 31, q[2] = (w & 31) * 255 / 31;
			}
		}
}

static const unsigned char *at(int x, int y) { return shot + (y * N + x) * 4; }
static int is(const unsigned char *p, int r, int g, int b) { return abs(p[0] - r) < 10 && abs(p[1] - g) < 10 && abs(p[2] - b) < 10; }
static void say(const char *what, int good) { fprintf(out, "%s %s\n", good ? "ok   " : "WRONG", what), fflush(out); }

static void windows(E pix)				/* what surrounds the drawing: another window over it, a new size, two contexts, a GWorld */
{
	static RGBColor green = { 0, 0xffff, 0 };
	const unsigned char red[4] = { 255, 0, 0, 255 }, blue[4] = { 0, 0, 255, 255 };
	Rect r = { 100, 80, 200, 180 }, all = { 0, 0, N, N };
	WindowPtr over = NewCWindow(0, &r, (ConstStr255Param)"\p", true, plainDBox, (WindowPtr)-1, false, 0);
	GWorldPtr g = 0;
	E c2, t1, t2;
	float f[16];
	SetPort(over), RGBForeColor(&green), PaintRect(&over->portRect), SetPort(win);
	plain(), glClearColor(1, 0, 0, 1), glClear(0x4000), aglSwapBuffers(ctx), from_screen();
	say("a window over the drawing stays whole", is(at(50, 50), 0, 255, 0) && is(at(130, 130), 0, 255, 0) && is(at(20, 20), 255, 0, 0) && is(at(200, 200), 255, 0, 0));
	DisposeWindow(over);
	MoveWindow(win, 200, 90, false), SizeWindow(win, 128, 100, false), aglUpdateContext(ctx);
	glViewport(0, 0, 128, 100), glClearColor(0, 0, 1, 1), glClear(0x4000), glEnable(0x0C11), glScissor(0, 0, 10, 10), glClearColor(1, 1, 1, 1), glClear(0x4000), glDisable(0x0C11);
	aglSwapBuffers(ctx), from_screen();
	say("moved and made smaller", is(at(5, 5), 0, 0, 255) && is(at(120, 90), 0, 0, 255) && is(at(4, 95), 255, 255, 255) && !is(at(140, 50), 0, 0, 255));
	SizeWindow(win, N, N, false), MoveWindow(win, 40, 60, false), aglUpdateContext(ctx);

	glGenTextures(1, &t1), glBindTexture(0x0DE1, t1), nearest(), glTexImage2D(0x0DE1, 0, 0x1908, 1, 1, 0, 0x1908, 0x1401, red);
	c2 = aglCreateContext(pix, 0), aglSetDrawable(c2, win), aglSetCurrentContext(c2);
	glGenTextures(1, &t2), glBindTexture(0x0DE1, t2), nearest(), glTexImage2D(0x0DE1, 0, 0x1908, 1, 1, 0, 0x1908, 0x1401, blue);
	plain(), glEnable(0x0DE1), glTranslatef(7, 0, 0), quad(0, 0, 100, 0), glReadPixels(0, 0, N, N, 0x1908, 0x1401, shot);
	say("a second context has its own textures", t1 == t2 && is(at(50, 50), 0, 0, 255));
	aglSetCurrentContext(ctx), plain(), glEnable(0x0DE1), quad(0, 0, 100, 0), glGetFloatv(0x0BA6, f), glReadPixels(0, 0, N, N, 0x1908, 0x1401, shot);
	say("and the first one still its own", is(at(50, 50), 255, 0, 0) && f[12] == 0);
	aglSetCurrentContext(0), aglDestroyContext(c2);

	c2 = aglCreateContext(pix, 0);
	if (NewGWorld(&g, 0, &all, 0, 0, 0) == noErr && LockPixels(g->portPixMap) && aglSetDrawable(c2, (GrafPtr)g) && aglSetCurrentContext(c2)) {
		const PixMapPtr m = *g->portPixMap;
		const unsigned char *p = (const unsigned char *)m->baseAddr + 100 * (m->rowBytes & 0x3fff) + 100 * (m->pixelSize / 8);
		plain(), glClearColor(1, 0, 0, 1), glClear(0x4000), aglSwapBuffers(c2), glFinish();
		fprintf(out, "      a drawing in memory (GWorld, %d bits): %02x %02x %02x %02x, error %lx\n", m->pixelSize, p[0], p[1], p[2], p[3], glGetError());
	} else
		fprintf(out, "      a drawing in memory: refused, error %lu\n", aglGetError());
	aglSetCurrentContext(ctx), aglSetDrawable(c2, 0), aglDestroyContext(c2);
	if (g)
		DisposeGWorld(g);
}

int main(void)
{
	static const long want[] = { 4, 5, 73, 12, 16, 13, 8, 0 }, less[] = { 4, 5, 12, 16, 0 };
	Rect r = { 60, 40, 60 + N, 40 + N };
	long start;
	EventRecord e;
	long value;
	int i, k;
	E pix;
	InitGraf(&qd.thePort), InitFonts(), InitWindows(), InitMenus(), TEInit(), InitDialogs(0), InitCursor(), FlushEvents(everyEvent, 0);
	out = fopen("GLCheck.txt", "w");
#define F(ret, name, args) if (!(name = (ret (*) args)sym(#name))) fprintf(out, "not in this library: " #name "\n");
	CALLS(F)
#undef F
	if (!glVertex3f || !aglSwapBuffers)
		return fclose(out), 1;
	win = NewCWindow(0, &r, (ConstStr255Param)"\pGLCheck", true, plainDBox, (WindowPtr)-1, false, 0);
	SetPort(win);
	for (i = 0; i < 10; i++)
		WaitNextEvent(everyEvent, &e, 2, 0);
	pix = aglChoosePixelFormat(0, 0, want);
	fprintf(out, "accelerated, with 8 bits of stencil: %s\n", pix ? "yes" : "no");
	if (!pix)
		pix = aglChoosePixelFormat(0, 0, less);
	value = -1, aglDescribePixelFormat(pix, 73, &value), fprintf(out, "the format says accelerated: %ld\n", value);
	if (aglQueryRendererInfo && (pix || 1)) {
		const E info = aglQueryRendererInfo(0, 0);
		value = -1, info && aglDescribeRenderer(info, 73, &value), fprintf(out, "the renderer says accelerated: %ld\n", value);
	}
	ctx = aglCreateContext(pix, 0);
	k = aglSetDrawable(ctx, win);
	fprintf(out, "context %s, drawable %d, current %d, error %lu\n", ctx ? "made" : "NOT made", k, aglSetCurrentContext(ctx), aglGetError());
	for (i = 0; i < 4; i++)
		fprintf(out, "%s\n", glGetString(0x1F00 + i));
	for (scene = 0; scene < (int)(sizeof(scenes) / sizeof(scenes[0])); scene++) {
		fprintf(out, "%2d %s\n", scene, scenes[scene].name), fflush(out);
		plain(), scenes[scene].draw();
		glPixelStorei(0x0D05, 1), glReadPixels(0, 0, N, N, 0x1908, 0x1401, shot);
		if ((value = glGetError()) != 0)
			fprintf(out, "  error %lx\n", value);
		keep("", shot, 1);
		aglSwapBuffers(ctx);
		from_screen(), keep("s", shot, 0);
	}
	windows(pix);
	plain(), glEnable(0x0B71), mesh();
	start = TickCount();
	for (i = 0; i < 100; i++) {
		glClear(0x4100), s_light(), s_arrays(), aglSwapBuffers(ctx);
		plain();
	}
	fprintf(out, "100 pictures (a lit ball, 2,480 triangles in arrays): %.1f ms each\n", (TickCount() - start) / 6.015);
	WaitNextEvent(everyEvent, &e, 1, 0);
	if (e.modifiers & 0x0800)				/* the Option key: what a program that quits badly leaves */
		fprintf(out, "left without a word: the context is not destroyed\n");
	else
		aglSetCurrentContext(0), aglSetDrawable(ctx, 0), aglDestroyContext(ctx), aglDestroyPixelFormat(pix);
	fprintf(out, "end\n");
	fclose(out);
	return 0;
}
