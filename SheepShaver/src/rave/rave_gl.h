// rave_gl.h - the part of OpenGL the RAVE renderer uses
// ShapeShiftShaver r72 (2026). SPDX-License-Identifier: GPL-2.0-or-later
//
// No system OpenGL header is included and no OpenGL library is linked: the
// types, the constants and one table of function pointers are here, and
// rave_host.cpp fills the table at run time once it has made a context. So a
// host with no OpenGL (or a macOS that drops it one day) still builds and
// starts ShapeShiftShaver; only this engine is then not offered to Mac OS.
// The extension table (GfxGLExt) keeps the names of asvitkine's gl_ext.h,
// (C) 2026 RandoOnSteam, which this file replaces for the renderer.

#ifndef RAVE_GL_H
#define RAVE_GL_H

#include <stdint.h>

typedef unsigned int GLenum;
typedef unsigned char GLboolean;
typedef unsigned int GLbitfield;
typedef int GLint;
typedef int GLsizei;
typedef unsigned int GLuint;
typedef float GLfloat;
typedef float GLclampf;
typedef double GLdouble;
typedef double GLclampd;
typedef unsigned char GLubyte;
typedef void GLvoid;

// 32-bit Windows calls OpenGL as stdcall; everywhere else (64-bit Windows
// included, the only Windows we build) there is one convention
#if defined(_WIN32) && !defined(_WIN64)
#define RAVE_GLAPI __stdcall
#else
#define RAVE_GLAPI
#endif

// The constants, as OpenGL's own headers have them (plain numbers)
#define GL_FALSE 0
#define GL_TRUE 1
#define GL_NO_ERROR 0
#define GL_ZERO 0
#define GL_ONE 1
#define GL_POINTS 0x0000
#define GL_LINES 0x0001
#define GL_LINE_STRIP 0x0003
#define GL_TRIANGLES 0x0004
#define GL_QUADS 0x0007
#define GL_ADD 0x0104
#define GL_NEVER 0x0200
#define GL_LESS 0x0201
#define GL_EQUAL 0x0202
#define GL_LEQUAL 0x0203
#define GL_GREATER 0x0204
#define GL_NOTEQUAL 0x0205
#define GL_GEQUAL 0x0206
#define GL_ALWAYS 0x0207
#define GL_SRC_COLOR 0x0300
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_BACK 0x0405
#define GL_EXP 0x0800
#define GL_EXP2 0x0801
#define GL_CULL_FACE 0x0B44
#define GL_LIGHTING 0x0B50
#define GL_FOG 0x0B60
#define GL_FOG_DENSITY 0x0B62
#define GL_FOG_START 0x0B63
#define GL_FOG_END 0x0B64
#define GL_FOG_MODE 0x0B65
#define GL_FOG_COLOR 0x0B66
#define GL_DEPTH_TEST 0x0B71
#define GL_STENCIL_TEST 0x0B90
#define GL_ALPHA_TEST 0x0BC0
#define GL_BLEND 0x0BE2
#define GL_SCISSOR_TEST 0x0C11
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_PACK_ALIGNMENT 0x0D05
#define GL_TEXTURE_2D 0x0DE1
#define GL_UNSIGNED_BYTE 0x1401
#define GL_MODELVIEW 0x1700
#define GL_PROJECTION 0x1701
#define GL_TEXTURE 0x1702
#define GL_RGBA 0x1908
#define GL_REPLACE 0x1E01
#define GL_VENDOR 0x1F00
#define GL_RENDERER 0x1F01
#define GL_VERSION 0x1F02
#define GL_EXTENSIONS 0x1F03
#define GL_MODULATE 0x2100
#define GL_DECAL 0x2101
#define GL_TEXTURE_ENV_MODE 0x2200
#define GL_TEXTURE_ENV_COLOR 0x2201
#define GL_TEXTURE_ENV 0x2300
#define GL_NEAREST 0x2600
#define GL_LINEAR 0x2601
#define GL_LINEAR_MIPMAP_NEAREST 0x2701
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_REPEAT 0x2901
#define GL_DEPTH_BUFFER_BIT 0x00000100
#define GL_VIEWPORT_BIT 0x00000800
#define GL_ENABLE_BIT 0x00002000
#define GL_COLOR_BUFFER_BIT 0x00004000
#define GL_TEXTURE_BIT 0x00040000
#define GL_SCISSOR_BIT 0x00080000
#define GL_RGBA8 0x8058
#define GL_RGBA16 0x805B
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_LINK_STATUS 0x8B82
#define GL_BGRA 0x80E1
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_GENERATE_MIPMAP 0x8191
#define GL_DEPTH_COMPONENT24 0x81A6
#define GL_FOG_COORDINATE_SOURCE 0x8450
#define GL_FOG_COORDINATE 0x8451
#define GL_COLOR_SUM 0x8458
#define GL_TEXTURE0 0x84C0
#define GL_TEXTURE1 0x84C1
#define GL_TEXTURE_LOD_BIAS 0x8501
#define GL_COMBINE 0x8570
#define GL_COMBINE_RGB 0x8571
#define GL_COMBINE_ALPHA 0x8572
#define GL_RGB_SCALE 0x8573
#define GL_INTERPOLATE 0x8575
#define GL_CONSTANT 0x8576
#define GL_PRIMARY_COLOR 0x8577
#define GL_PREVIOUS 0x8578
#define GL_SOURCE0_RGB 0x8580
#define GL_SOURCE1_RGB 0x8581
#define GL_SOURCE2_RGB 0x8582
#define GL_SOURCE0_ALPHA 0x8588
#define GL_SOURCE1_ALPHA 0x8589
#define GL_OPERAND0_RGB 0x8590
#define GL_OPERAND1_RGB 0x8591
#define GL_OPERAND2_RGB 0x8592
#define GL_OPERAND0_ALPHA 0x8598
#define GL_OPERAND1_ALPHA 0x8599
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_FRAMEBUFFER 0x8D40
#define GL_RENDERBUFFER 0x8D41

// OpenGL 1.1 functions, all needed: name, result, arguments
#define RAVE_GL_CORE(F) \
	F(AlphaFunc, void, (GLenum, GLclampf)) \
	F(Begin, void, (GLenum)) \
	F(BindTexture, void, (GLenum, GLuint)) \
	F(BlendFunc, void, (GLenum, GLenum)) \
	F(Clear, void, (GLbitfield)) \
	F(ClearColor, void, (GLclampf, GLclampf, GLclampf, GLclampf)) \
	F(ClearDepth, void, (GLclampd)) \
	F(Color4f, void, (GLfloat, GLfloat, GLfloat, GLfloat)) \
	F(ColorMask, void, (GLboolean, GLboolean, GLboolean, GLboolean)) \
	F(DeleteTextures, void, (GLsizei, const GLuint *)) \
	F(DepthFunc, void, (GLenum)) \
	F(DepthMask, void, (GLboolean)) \
	F(Disable, void, (GLenum)) \
	F(DrawBuffer, void, (GLenum)) \
	F(Enable, void, (GLenum)) \
	F(End, void, (void)) \
	F(Finish, void, (void)) \
	F(Flush, void, (void)) \
	F(Fogf, void, (GLenum, GLfloat)) \
	F(Fogfv, void, (GLenum, const GLfloat *)) \
	F(Fogi, void, (GLenum, GLint)) \
	F(GenTextures, void, (GLsizei, GLuint *)) \
	F(GetError, GLenum, (void)) \
	F(GetIntegerv, void, (GLenum, GLint *)) \
	F(GetString, const GLubyte *, (GLenum)) \
	F(LineWidth, void, (GLfloat)) \
	F(LoadIdentity, void, (void)) \
	F(MatrixMode, void, (GLenum)) \
	F(Ortho, void, (GLdouble, GLdouble, GLdouble, GLdouble, GLdouble, GLdouble)) \
	F(PixelStorei, void, (GLenum, GLint)) \
	F(PointSize, void, (GLfloat)) \
	F(PopAttrib, void, (void)) \
	F(PushAttrib, void, (GLbitfield)) \
	F(ReadBuffer, void, (GLenum)) \
	F(ReadPixels, void, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, GLvoid *)) \
	F(Scissor, void, (GLint, GLint, GLsizei, GLsizei)) \
	F(TexCoord2f, void, (GLfloat, GLfloat)) \
	F(TexCoord4f, void, (GLfloat, GLfloat, GLfloat, GLfloat)) \
	F(TexEnvfv, void, (GLenum, GLenum, const GLfloat *)) \
	F(TexEnvi, void, (GLenum, GLenum, GLint)) \
	F(TexImage2D, void, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const GLvoid *)) \
	F(TexParameterf, void, (GLenum, GLenum, GLfloat)) \
	F(TexParameteri, void, (GLenum, GLenum, GLint)) \
	F(TexSubImage2D, void, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const GLvoid *)) \
	F(Vertex3f, void, (GLfloat, GLfloat, GLfloat)) \
	F(Viewport, void, (GLint, GLint, GLsizei, GLsizei))

struct RaveGLCore {
#define RAVE_GL_FIELD(name, ret, args) ret (RAVE_GLAPI *name) args;
	RAVE_GL_CORE(RAVE_GL_FIELD)
#undef RAVE_GL_FIELD
};
extern RaveGLCore rave_gl;

// The renderer's source keeps OpenGL's own names
#define glAlphaFunc rave_gl.AlphaFunc
#define glBegin rave_gl.Begin
#define glBindTexture rave_gl.BindTexture
#define glBlendFunc rave_gl.BlendFunc
#define glClear rave_gl.Clear
#define glClearColor rave_gl.ClearColor
#define glClearDepth rave_gl.ClearDepth
#define glColor4f rave_gl.Color4f
#define glColorMask rave_gl.ColorMask
#define glDeleteTextures rave_gl.DeleteTextures
#define glDepthFunc rave_gl.DepthFunc
#define glDepthMask rave_gl.DepthMask
#define glDisable rave_gl.Disable
#define glDrawBuffer rave_gl.DrawBuffer
#define glEnable rave_gl.Enable
#define glEnd rave_gl.End
#define glFinish rave_gl.Finish
#define glFlush rave_gl.Flush
#define glFogf rave_gl.Fogf
#define glFogfv rave_gl.Fogfv
#define glFogi rave_gl.Fogi
#define glGenTextures rave_gl.GenTextures
#define glGetError rave_gl.GetError
#define glGetIntegerv rave_gl.GetIntegerv
#define glGetString rave_gl.GetString
#define glLineWidth rave_gl.LineWidth
#define glLoadIdentity rave_gl.LoadIdentity
#define glMatrixMode rave_gl.MatrixMode
#define glOrtho rave_gl.Ortho
#define glPixelStorei rave_gl.PixelStorei
#define glPointSize rave_gl.PointSize
#define glPopAttrib rave_gl.PopAttrib
#define glPushAttrib rave_gl.PushAttrib
#define glReadBuffer rave_gl.ReadBuffer
#define glReadPixels rave_gl.ReadPixels
#define glScissor rave_gl.Scissor
#define glTexCoord2f rave_gl.TexCoord2f
#define glTexCoord4f rave_gl.TexCoord4f
#define glTexEnvfv rave_gl.TexEnvfv
#define glTexEnvi rave_gl.TexEnvi
#define glTexImage2D rave_gl.TexImage2D
#define glTexParameterf rave_gl.TexParameterf
#define glTexParameteri rave_gl.TexParameteri
#define glTexSubImage2D rave_gl.TexSubImage2D
#define glVertex3f rave_gl.Vertex3f
#define glViewport rave_gl.Viewport

// Later functions (frame buffer objects, two texture units, OpenGL 1.4's
// fog coordinate and second colour): found under their core name or their
// extension's, and only trusted when the context says it has them
struct GfxGLExt {
	void (RAVE_GLAPI *GenFramebuffers)(GLsizei, GLuint *);
	void (RAVE_GLAPI *DeleteFramebuffers)(GLsizei, const GLuint *);
	void (RAVE_GLAPI *BindFramebuffer)(GLenum, GLuint);
	void (RAVE_GLAPI *FramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint);
	void (RAVE_GLAPI *GenRenderbuffers)(GLsizei, GLuint *);
	void (RAVE_GLAPI *DeleteRenderbuffers)(GLsizei, const GLuint *);
	void (RAVE_GLAPI *BindRenderbuffer)(GLenum, GLuint);
	void (RAVE_GLAPI *RenderbufferStorage)(GLenum, GLenum, GLsizei, GLsizei);
	void (RAVE_GLAPI *FramebufferRenderbuffer)(GLenum, GLenum, GLenum, GLuint);
	GLenum (RAVE_GLAPI *CheckFramebufferStatus)(GLenum);
	void (RAVE_GLAPI *GenerateMipmap)(GLenum);
	void (RAVE_GLAPI *ActiveTexture)(GLenum);
	void (RAVE_GLAPI *MultiTexCoord2f)(GLenum, GLfloat, GLfloat);
	void (RAVE_GLAPI *MultiTexCoord4f)(GLenum, GLfloat, GLfloat, GLfloat, GLfloat);
	void (RAVE_GLAPI *SecondaryColor3f)(GLfloat, GLfloat, GLfloat);
	void (RAVE_GLAPI *BlendFuncSeparate)(GLenum, GLenum, GLenum, GLenum);
	void (RAVE_GLAPI *FogCoordf)(GLfloat);
	// r82: a program for the card (OpenGL 2.0): the picture made brighter
	GLuint (RAVE_GLAPI *CreateShader)(GLenum);
	void (RAVE_GLAPI *ShaderSource)(GLuint, GLsizei, const char **, const GLint *);
	void (RAVE_GLAPI *CompileShader)(GLuint);
	GLuint (RAVE_GLAPI *CreateProgram)(void);
	void (RAVE_GLAPI *AttachShader)(GLuint, GLuint);
	void (RAVE_GLAPI *LinkProgram)(GLuint);
	void (RAVE_GLAPI *GetProgramiv)(GLuint, GLenum, GLint *);
	void (RAVE_GLAPI *UseProgram)(GLuint);
	GLint (RAVE_GLAPI *GetUniformLocation)(GLuint, const char *);
	void (RAVE_GLAPI *Uniform1f)(GLint, GLfloat);
	GLuint bright;				// that program; 0 = this card cannot: the processor does it
	GLint bright_power;
	bool fbo;
	bool multitex;
};

GfxGLExt &gfx_gl_ext(void);
void gfx_gl_bright_pass(GLuint tex, int w, int h, float power);	// r82: to the frame buffer object bound now

static inline void gfx_gl_drain_errors(void)
{
	for (int i = 0; i < 64 && glGetError() != GL_NO_ERROR; i++) {	// (a lost context repeats its error for ever)
	}
}

static inline void gfx_gl_reset_2d_blit_state(void)
{
	GfxGLExt &ext = gfx_gl_ext();
	if (ext.multitex) {
		ext.ActiveTexture(GL_TEXTURE1);
		glDisable(GL_TEXTURE_2D);
		ext.ActiveTexture(GL_TEXTURE0);
	}
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_STENCIL_TEST);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_FOG);
	glDisable(GL_CULL_FACE);
	glDisable(GL_LIGHTING);
	glDisable(GL_COLOR_SUM);
	glDisable(GL_BLEND);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

#endif // RAVE_GL_H
