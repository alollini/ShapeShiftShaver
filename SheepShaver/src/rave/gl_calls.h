// gl_calls.h - OpenGL's calls by their place in the table of a Mac OS OpenGL context
// ShapeShiftShaver r87 (2026). SPDX-License-Identifier: GPL-2.0-or-later
//
// Every call a Mac program makes goes through that table (gl_guest.cpp): the
// 336 calls of OpenGL 1.1 by name, a place no call uses, then the extensions'.
// That order was first written down by SheepRazor (tools/gl/mkgllib.py, (C)
// 2026 Isaac Braud); it is what Mac OS 9.0.4's own library uses.
//   P  numbers only: handed on as they come
//   V  the last argument is a list to read; how many (0: the name before it says)
//   Q  the last argument is a list to fill
//   H  by hand (H_ in gl_guest.cpp)

#define GL_CALLS(P, V, Q, H) \
	P(0, Accum, void, (GLenum, GLfloat)) \
	P(1, AlphaFunc, void, (GLenum, GLclampf)) \
	H(2, AreTexturesResident) \
	H(3, ArrayElement) \
	P(4, Begin, void, (GLenum)) \
	P(5, BindTexture, void, (GLenum, GLuint)) \
	H(6, Bitmap) \
	P(7, BlendFunc, void, (GLenum, GLenum)) \
	P(8, CallList, void, (GLuint)) \
	H(9, CallLists) \
	P(10, Clear, void, (GLbitfield)) \
	P(11, ClearAccum, void, (GLfloat, GLfloat, GLfloat, GLfloat)) \
	P(12, ClearColor, void, (GLclampf, GLclampf, GLclampf, GLclampf)) \
	P(13, ClearDepth, void, (GLclampd)) \
	P(14, ClearIndex, void, (GLfloat)) \
	P(15, ClearStencil, void, (GLint)) \
	V(16, ClipPlane, (GLenum, const GLdouble*), 4) \
	P(17, Color3b, void, (GLbyte, GLbyte, GLbyte)) \
	V(18, Color3bv, (const GLbyte*), 3) \
	P(19, Color3d, void, (GLdouble, GLdouble, GLdouble)) \
	V(20, Color3dv, (const GLdouble*), 3) \
	P(21, Color3f, void, (GLfloat, GLfloat, GLfloat)) \
	V(22, Color3fv, (const GLfloat*), 3) \
	P(23, Color3i, void, (GLint, GLint, GLint)) \
	V(24, Color3iv, (const GLint*), 3) \
	P(25, Color3s, void, (GLshort, GLshort, GLshort)) \
	V(26, Color3sv, (const GLshort*), 3) \
	P(27, Color3ub, void, (GLubyte, GLubyte, GLubyte)) \
	V(28, Color3ubv, (const GLubyte*), 3) \
	P(29, Color3ui, void, (GLuint, GLuint, GLuint)) \
	V(30, Color3uiv, (const GLuint*), 3) \
	P(31, Color3us, void, (GLushort, GLushort, GLushort)) \
	V(32, Color3usv, (const GLushort*), 3) \
	P(33, Color4b, void, (GLbyte, GLbyte, GLbyte, GLbyte)) \
	V(34, Color4bv, (const GLbyte*), 4) \
	P(35, Color4d, void, (GLdouble, GLdouble, GLdouble, GLdouble)) \
	V(36, Color4dv, (const GLdouble*), 4) \
	P(37, Color4f, void, (GLfloat, GLfloat, GLfloat, GLfloat)) \
	V(38, Color4fv, (const GLfloat*), 4) \
	P(39, Color4i, void, (GLint, GLint, GLint, GLint)) \
	V(40, Color4iv, (const GLint*), 4) \
	P(41, Color4s, void, (GLshort, GLshort, GLshort, GLshort)) \
	V(42, Color4sv, (const GLshort*), 4) \
	P(43, Color4ub, void, (GLubyte, GLubyte, GLubyte, GLubyte)) \
	V(44, Color4ubv, (const GLubyte*), 4) \
	P(45, Color4ui, void, (GLuint, GLuint, GLuint, GLuint)) \
	V(46, Color4uiv, (const GLuint*), 4) \
	P(47, Color4us, void, (GLushort, GLushort, GLushort, GLushort)) \
	V(48, Color4usv, (const GLushort*), 4) \
	P(49, ColorMask, void, (GLboolean, GLboolean, GLboolean, GLboolean)) \
	P(50, ColorMaterial, void, (GLenum, GLenum)) \
	H(51, ColorPointer) \
	P(52, CopyPixels, void, (GLint, GLint, GLsizei, GLsizei, GLenum)) \
	P(53, CopyTexImage1D, void, (GLenum, GLint, GLenum, GLint, GLint, GLsizei, GLint)) \
	P(54, CopyTexImage2D, void, (GLenum, GLint, GLenum, GLint, GLint, GLsizei, GLsizei, GLint)) \
	P(55, CopyTexSubImage1D, void, (GLenum, GLint, GLint, GLint, GLint, GLsizei)) \
	P(56, CopyTexSubImage2D, void, (GLenum, GLint, GLint, GLint, GLint, GLint, GLsizei, GLsizei)) \
	P(57, CullFace, void, (GLenum)) \
	P(58, DeleteLists, void, (GLuint, GLsizei)) \
	H(59, DeleteTextures) \
	P(60, DepthFunc, void, (GLenum)) \
	P(61, DepthMask, void, (GLboolean)) \
	P(62, DepthRange, void, (GLclampd, GLclampd)) \
	P(63, Disable, void, (GLenum)) \
	H(64, DisableClientState) \
	H(65, DrawArrays) \
	H(66, DrawBuffer) \
	H(67, DrawElements) \
	H(68, DrawPixels) \
	P(69, EdgeFlag, void, (GLboolean)) \
	H(70, EdgeFlagPointer) \
	V(71, EdgeFlagv, (const GLboolean*), 1) \
	P(72, Enable, void, (GLenum)) \
	H(73, EnableClientState) \
	P(74, End, void, (void)) \
	P(75, EndList, void, (void)) \
	P(76, EvalCoord1d, void, (GLdouble)) \
	V(77, EvalCoord1dv, (const GLdouble*), 1) \
	P(78, EvalCoord1f, void, (GLfloat)) \
	V(79, EvalCoord1fv, (const GLfloat*), 1) \
	P(80, EvalCoord2d, void, (GLdouble, GLdouble)) \
	V(81, EvalCoord2dv, (const GLdouble*), 2) \
	P(82, EvalCoord2f, void, (GLfloat, GLfloat)) \
	V(83, EvalCoord2fv, (const GLfloat*), 2) \
	P(84, EvalMesh1, void, (GLenum, GLint, GLint)) \
	P(85, EvalMesh2, void, (GLenum, GLint, GLint, GLint, GLint)) \
	P(86, EvalPoint1, void, (GLint)) \
	P(87, EvalPoint2, void, (GLint, GLint)) \
	H(88, FeedbackBuffer) \
	H(89, Finish) \
	H(90, Flush) \
	P(91, Fogf, void, (GLenum, GLfloat)) \
	V(92, Fogfv, (GLenum, const GLfloat*), 0) \
	P(93, Fogi, void, (GLenum, GLint)) \
	V(94, Fogiv, (GLenum, const GLint*), 0) \
	P(95, FrontFace, void, (GLenum)) \
	P(96, Frustum, void, (GLdouble, GLdouble, GLdouble, GLdouble, GLdouble, GLdouble)) \
	P(97, GenLists, GLuint, (GLsizei)) \
	H(98, GenTextures) \
	Q(99, GetBooleanv, (GLenum, GLboolean*)) \
	Q(100, GetClipPlane, (GLenum, GLdouble*)) \
	Q(101, GetDoublev, (GLenum, GLdouble*)) \
	P(102, GetError, GLenum, (void)) \
	Q(103, GetFloatv, (GLenum, GLfloat*)) \
	Q(104, GetIntegerv, (GLenum, GLint*)) \
	Q(105, GetLightfv, (GLenum, GLenum, GLfloat*)) \
	Q(106, GetLightiv, (GLenum, GLenum, GLint*)) \
	Q(107, GetMapdv, (GLenum, GLenum, GLdouble*)) \
	Q(108, GetMapfv, (GLenum, GLenum, GLfloat*)) \
	Q(109, GetMapiv, (GLenum, GLenum, GLint*)) \
	Q(110, GetMaterialfv, (GLenum, GLenum, GLfloat*)) \
	Q(111, GetMaterialiv, (GLenum, GLenum, GLint*)) \
	Q(112, GetPixelMapfv, (GLenum, GLfloat*)) \
	Q(113, GetPixelMapuiv, (GLenum, GLuint*)) \
	Q(114, GetPixelMapusv, (GLenum, GLushort*)) \
	H(115, GetPointerv) \
	H(116, GetPolygonStipple) \
	H(117, GetString) \
	Q(118, GetTexEnvfv, (GLenum, GLenum, GLfloat*)) \
	Q(119, GetTexEnviv, (GLenum, GLenum, GLint*)) \
	Q(120, GetTexGendv, (GLenum, GLenum, GLdouble*)) \
	Q(121, GetTexGenfv, (GLenum, GLenum, GLfloat*)) \
	Q(122, GetTexGeniv, (GLenum, GLenum, GLint*)) \
	H(123, GetTexImage) \
	Q(124, GetTexLevelParameterfv, (GLenum, GLint, GLenum, GLfloat*)) \
	Q(125, GetTexLevelParameteriv, (GLenum, GLint, GLenum, GLint*)) \
	Q(126, GetTexParameterfv, (GLenum, GLenum, GLfloat*)) \
	Q(127, GetTexParameteriv, (GLenum, GLenum, GLint*)) \
	P(128, Hint, void, (GLenum, GLenum)) \
	P(129, IndexMask, void, (GLuint)) \
	H(130, IndexPointer) \
	P(131, Indexd, void, (GLdouble)) \
	V(132, Indexdv, (const GLdouble*), 1) \
	P(133, Indexf, void, (GLfloat)) \
	V(134, Indexfv, (const GLfloat*), 1) \
	P(135, Indexi, void, (GLint)) \
	V(136, Indexiv, (const GLint*), 1) \
	P(137, Indexs, void, (GLshort)) \
	V(138, Indexsv, (const GLshort*), 1) \
	P(139, Indexub, void, (GLubyte)) \
	V(140, Indexubv, (const GLubyte*), 1) \
	P(141, InitNames, void, (void)) \
	H(142, InterleavedArrays) \
	P(143, IsEnabled, GLboolean, (GLenum)) \
	P(144, IsList, GLboolean, (GLuint)) \
	P(145, IsTexture, GLboolean, (GLuint)) \
	P(146, LightModelf, void, (GLenum, GLfloat)) \
	V(147, LightModelfv, (GLenum, const GLfloat*), 0) \
	P(148, LightModeli, void, (GLenum, GLint)) \
	V(149, LightModeliv, (GLenum, const GLint*), 0) \
	P(150, Lightf, void, (GLenum, GLenum, GLfloat)) \
	V(151, Lightfv, (GLenum, GLenum, const GLfloat*), 0) \
	P(152, Lighti, void, (GLenum, GLenum, GLint)) \
	V(153, Lightiv, (GLenum, GLenum, const GLint*), 0) \
	P(154, LineStipple, void, (GLint, GLushort)) \
	P(155, LineWidth, void, (GLfloat)) \
	P(156, ListBase, void, (GLuint)) \
	P(157, LoadIdentity, void, (void)) \
	V(158, LoadMatrixd, (const GLdouble*), 16) \
	V(159, LoadMatrixf, (const GLfloat*), 16) \
	P(160, LoadName, void, (GLuint)) \
	P(161, LogicOp, void, (GLenum)) \
	H(162, Map1d) \
	H(163, Map1f) \
	H(164, Map2d) \
	H(165, Map2f) \
	P(166, MapGrid1d, void, (GLint, GLdouble, GLdouble)) \
	P(167, MapGrid1f, void, (GLint, GLfloat, GLfloat)) \
	P(168, MapGrid2d, void, (GLint, GLdouble, GLdouble, GLint, GLdouble, GLdouble)) \
	P(169, MapGrid2f, void, (GLint, GLfloat, GLfloat, GLint, GLfloat, GLfloat)) \
	P(170, Materialf, void, (GLenum, GLenum, GLfloat)) \
	V(171, Materialfv, (GLenum, GLenum, const GLfloat*), 0) \
	P(172, Materiali, void, (GLenum, GLenum, GLint)) \
	V(173, Materialiv, (GLenum, GLenum, const GLint*), 0) \
	P(174, MatrixMode, void, (GLenum)) \
	V(175, MultMatrixd, (const GLdouble*), 16) \
	V(176, MultMatrixf, (const GLfloat*), 16) \
	P(177, NewList, void, (GLuint, GLenum)) \
	P(178, Normal3b, void, (GLbyte, GLbyte, GLbyte)) \
	V(179, Normal3bv, (const GLbyte*), 3) \
	P(180, Normal3d, void, (GLdouble, GLdouble, GLdouble)) \
	V(181, Normal3dv, (const GLdouble*), 3) \
	P(182, Normal3f, void, (GLfloat, GLfloat, GLfloat)) \
	V(183, Normal3fv, (const GLfloat*), 3) \
	P(184, Normal3i, void, (GLint, GLint, GLint)) \
	V(185, Normal3iv, (const GLint*), 3) \
	P(186, Normal3s, void, (GLshort, GLshort, GLshort)) \
	V(187, Normal3sv, (const GLshort*), 3) \
	H(188, NormalPointer) \
	P(189, Ortho, void, (GLdouble, GLdouble, GLdouble, GLdouble, GLdouble, GLdouble)) \
	P(190, PassThrough, void, (GLfloat)) \
	H(191, PixelMapfv) \
	H(192, PixelMapuiv) \
	H(193, PixelMapusv) \
	H(194, PixelStoref) \
	H(195, PixelStorei) \
	P(196, PixelTransferf, void, (GLenum, GLfloat)) \
	P(197, PixelTransferi, void, (GLenum, GLint)) \
	P(198, PixelZoom, void, (GLfloat, GLfloat)) \
	P(199, PointSize, void, (GLfloat)) \
	P(200, PolygonMode, void, (GLenum, GLenum)) \
	P(201, PolygonOffset, void, (GLfloat, GLfloat)) \
	H(202, PolygonStipple) \
	P(203, PopAttrib, void, (void)) \
	H(204, PopClientAttrib) \
	P(205, PopMatrix, void, (void)) \
	P(206, PopName, void, (void)) \
	H(207, PrioritizeTextures) \
	P(208, PushAttrib, void, (GLbitfield)) \
	H(209, PushClientAttrib) \
	P(210, PushMatrix, void, (void)) \
	P(211, PushName, void, (GLuint)) \
	P(212, RasterPos2d, void, (GLdouble, GLdouble)) \
	V(213, RasterPos2dv, (const GLdouble*), 2) \
	P(214, RasterPos2f, void, (GLfloat, GLfloat)) \
	V(215, RasterPos2fv, (const GLfloat*), 2) \
	P(216, RasterPos2i, void, (GLint, GLint)) \
	V(217, RasterPos2iv, (const GLint*), 2) \
	P(218, RasterPos2s, void, (GLshort, GLshort)) \
	V(219, RasterPos2sv, (const GLshort*), 2) \
	P(220, RasterPos3d, void, (GLdouble, GLdouble, GLdouble)) \
	V(221, RasterPos3dv, (const GLdouble*), 3) \
	P(222, RasterPos3f, void, (GLfloat, GLfloat, GLfloat)) \
	V(223, RasterPos3fv, (const GLfloat*), 3) \
	P(224, RasterPos3i, void, (GLint, GLint, GLint)) \
	V(225, RasterPos3iv, (const GLint*), 3) \
	P(226, RasterPos3s, void, (GLshort, GLshort, GLshort)) \
	V(227, RasterPos3sv, (const GLshort*), 3) \
	P(228, RasterPos4d, void, (GLdouble, GLdouble, GLdouble, GLdouble)) \
	V(229, RasterPos4dv, (const GLdouble*), 4) \
	P(230, RasterPos4f, void, (GLfloat, GLfloat, GLfloat, GLfloat)) \
	V(231, RasterPos4fv, (const GLfloat*), 4) \
	P(232, RasterPos4i, void, (GLint, GLint, GLint, GLint)) \
	V(233, RasterPos4iv, (const GLint*), 4) \
	P(234, RasterPos4s, void, (GLshort, GLshort, GLshort, GLshort)) \
	V(235, RasterPos4sv, (const GLshort*), 4) \
	H(236, ReadBuffer) \
	H(237, ReadPixels) \
	P(238, Rectd, void, (GLdouble, GLdouble, GLdouble, GLdouble)) \
	H(239, Rectdv) \
	P(240, Rectf, void, (GLfloat, GLfloat, GLfloat, GLfloat)) \
	H(241, Rectfv) \
	P(242, Recti, void, (GLint, GLint, GLint, GLint)) \
	H(243, Rectiv) \
	P(244, Rects, void, (GLshort, GLshort, GLshort, GLshort)) \
	H(245, Rectsv) \
	H(246, RenderMode) \
	P(247, Rotated, void, (GLdouble, GLdouble, GLdouble, GLdouble)) \
	P(248, Rotatef, void, (GLfloat, GLfloat, GLfloat, GLfloat)) \
	P(249, Scaled, void, (GLdouble, GLdouble, GLdouble)) \
	P(250, Scalef, void, (GLfloat, GLfloat, GLfloat)) \
	P(251, Scissor, void, (GLint, GLint, GLsizei, GLsizei)) \
	H(252, SelectBuffer) \
	P(253, ShadeModel, void, (GLenum)) \
	P(254, StencilFunc, void, (GLenum, GLint, GLuint)) \
	P(255, StencilMask, void, (GLuint)) \
	P(256, StencilOp, void, (GLenum, GLenum, GLenum)) \
	P(257, TexCoord1d, void, (GLdouble)) \
	V(258, TexCoord1dv, (const GLdouble*), 1) \
	P(259, TexCoord1f, void, (GLfloat)) \
	V(260, TexCoord1fv, (const GLfloat*), 1) \
	P(261, TexCoord1i, void, (GLint)) \
	V(262, TexCoord1iv, (const GLint*), 1) \
	P(263, TexCoord1s, void, (GLshort)) \
	V(264, TexCoord1sv, (const GLshort*), 1) \
	P(265, TexCoord2d, void, (GLdouble, GLdouble)) \
	V(266, TexCoord2dv, (const GLdouble*), 2) \
	P(267, TexCoord2f, void, (GLfloat, GLfloat)) \
	V(268, TexCoord2fv, (const GLfloat*), 2) \
	P(269, TexCoord2i, void, (GLint, GLint)) \
	V(270, TexCoord2iv, (const GLint*), 2) \
	P(271, TexCoord2s, void, (GLshort, GLshort)) \
	V(272, TexCoord2sv, (const GLshort*), 2) \
	P(273, TexCoord3d, void, (GLdouble, GLdouble, GLdouble)) \
	V(274, TexCoord3dv, (const GLdouble*), 3) \
	P(275, TexCoord3f, void, (GLfloat, GLfloat, GLfloat)) \
	V(276, TexCoord3fv, (const GLfloat*), 3) \
	P(277, TexCoord3i, void, (GLint, GLint, GLint)) \
	V(278, TexCoord3iv, (const GLint*), 3) \
	P(279, TexCoord3s, void, (GLshort, GLshort, GLshort)) \
	V(280, TexCoord3sv, (const GLshort*), 3) \
	P(281, TexCoord4d, void, (GLdouble, GLdouble, GLdouble, GLdouble)) \
	V(282, TexCoord4dv, (const GLdouble*), 4) \
	P(283, TexCoord4f, void, (GLfloat, GLfloat, GLfloat, GLfloat)) \
	V(284, TexCoord4fv, (const GLfloat*), 4) \
	P(285, TexCoord4i, void, (GLint, GLint, GLint, GLint)) \
	V(286, TexCoord4iv, (const GLint*), 4) \
	P(287, TexCoord4s, void, (GLshort, GLshort, GLshort, GLshort)) \
	V(288, TexCoord4sv, (const GLshort*), 4) \
	H(289, TexCoordPointer) \
	P(290, TexEnvf, void, (GLenum, GLenum, GLfloat)) \
	V(291, TexEnvfv, (GLenum, GLenum, const GLfloat*), 0) \
	P(292, TexEnvi, void, (GLenum, GLenum, GLint)) \
	V(293, TexEnviv, (GLenum, GLenum, const GLint*), 0) \
	P(294, TexGend, void, (GLenum, GLenum, GLdouble)) \
	V(295, TexGendv, (GLenum, GLenum, const GLdouble*), 0) \
	P(296, TexGenf, void, (GLenum, GLenum, GLfloat)) \
	V(297, TexGenfv, (GLenum, GLenum, const GLfloat*), 0) \
	P(298, TexGeni, void, (GLenum, GLenum, GLint)) \
	V(299, TexGeniv, (GLenum, GLenum, const GLint*), 0) \
	H(300, TexImage1D) \
	H(301, TexImage2D) \
	P(302, TexParameterf, void, (GLenum, GLenum, GLfloat)) \
	V(303, TexParameterfv, (GLenum, GLenum, const GLfloat*), 0) \
	P(304, TexParameteri, void, (GLenum, GLenum, GLint)) \
	V(305, TexParameteriv, (GLenum, GLenum, const GLint*), 0) \
	H(306, TexSubImage1D) \
	H(307, TexSubImage2D) \
	P(308, Translated, void, (GLdouble, GLdouble, GLdouble)) \
	P(309, Translatef, void, (GLfloat, GLfloat, GLfloat)) \
	P(310, Vertex2d, void, (GLdouble, GLdouble)) \
	V(311, Vertex2dv, (const GLdouble*), 2) \
	P(312, Vertex2f, void, (GLfloat, GLfloat)) \
	V(313, Vertex2fv, (const GLfloat*), 2) \
	P(314, Vertex2i, void, (GLint, GLint)) \
	V(315, Vertex2iv, (const GLint*), 2) \
	P(316, Vertex2s, void, (GLshort, GLshort)) \
	V(317, Vertex2sv, (const GLshort*), 2) \
	P(318, Vertex3d, void, (GLdouble, GLdouble, GLdouble)) \
	V(319, Vertex3dv, (const GLdouble*), 3) \
	P(320, Vertex3f, void, (GLfloat, GLfloat, GLfloat)) \
	V(321, Vertex3fv, (const GLfloat*), 3) \
	P(322, Vertex3i, void, (GLint, GLint, GLint)) \
	V(323, Vertex3iv, (const GLint*), 3) \
	P(324, Vertex3s, void, (GLshort, GLshort, GLshort)) \
	V(325, Vertex3sv, (const GLshort*), 3) \
	P(326, Vertex4d, void, (GLdouble, GLdouble, GLdouble, GLdouble)) \
	V(327, Vertex4dv, (const GLdouble*), 4) \
	P(328, Vertex4f, void, (GLfloat, GLfloat, GLfloat, GLfloat)) \
	V(329, Vertex4fv, (const GLfloat*), 4) \
	P(330, Vertex4i, void, (GLint, GLint, GLint, GLint)) \
	V(331, Vertex4iv, (const GLint*), 4) \
	P(332, Vertex4s, void, (GLshort, GLshort, GLshort, GLshort)) \
	V(333, Vertex4sv, (const GLshort*), 4) \
	H(334, VertexPointer) \
	P(335, Viewport, void, (GLint, GLint, GLsizei, GLsizei)) \
	P(337, BlendColorEXT, void, (GLfloat, GLfloat, GLfloat, GLfloat)) \
	P(338, BlendEquationEXT, void, (GLenum)) \
	H(339, LockArraysEXT) \
	H(340, UnlockArraysEXT) \
	H(341, ClientActiveTextureARB) \
	P(342, ActiveTextureARB, void, (GLenum)) \
	P(343, MultiTexCoord1dARB, void, (GLenum, GLdouble)) \
	V(344, MultiTexCoord1dvARB, (GLenum, const GLdouble*), 1) \
	P(345, MultiTexCoord1fARB, void, (GLenum, GLfloat)) \
	V(346, MultiTexCoord1fvARB, (GLenum, const GLfloat*), 1) \
	P(347, MultiTexCoord1iARB, void, (GLenum, GLint)) \
	V(348, MultiTexCoord1ivARB, (GLenum, const GLint*), 1) \
	P(349, MultiTexCoord1sARB, void, (GLenum, GLshort)) \
	V(350, MultiTexCoord1svARB, (GLenum, const GLshort*), 1) \
	P(351, MultiTexCoord2dARB, void, (GLenum, GLdouble, GLdouble)) \
	V(352, MultiTexCoord2dvARB, (GLenum, const GLdouble*), 2) \
	P(353, MultiTexCoord2fARB, void, (GLenum, GLfloat, GLfloat)) \
	V(354, MultiTexCoord2fvARB, (GLenum, const GLfloat*), 2) \
	P(355, MultiTexCoord2iARB, void, (GLenum, GLint, GLint)) \
	V(356, MultiTexCoord2ivARB, (GLenum, const GLint*), 2) \
	P(357, MultiTexCoord2sARB, void, (GLenum, GLshort, GLshort)) \
	V(358, MultiTexCoord2svARB, (GLenum, const GLshort*), 2) \
	P(359, MultiTexCoord3dARB, void, (GLenum, GLdouble, GLdouble, GLdouble)) \
	V(360, MultiTexCoord3dvARB, (GLenum, const GLdouble*), 3) \
	P(361, MultiTexCoord3fARB, void, (GLenum, GLfloat, GLfloat, GLfloat)) \
	V(362, MultiTexCoord3fvARB, (GLenum, const GLfloat*), 3) \
	P(363, MultiTexCoord3iARB, void, (GLenum, GLint, GLint, GLint)) \
	V(364, MultiTexCoord3ivARB, (GLenum, const GLint*), 3) \
	P(365, MultiTexCoord3sARB, void, (GLenum, GLshort, GLshort, GLshort)) \
	V(366, MultiTexCoord3svARB, (GLenum, const GLshort*), 3) \
	P(367, MultiTexCoord4dARB, void, (GLenum, GLdouble, GLdouble, GLdouble, GLdouble)) \
	V(368, MultiTexCoord4dvARB, (GLenum, const GLdouble*), 4) \
	P(369, MultiTexCoord4fARB, void, (GLenum, GLfloat, GLfloat, GLfloat, GLfloat)) \
	V(370, MultiTexCoord4fvARB, (GLenum, const GLfloat*), 4) \
	P(371, MultiTexCoord4iARB, void, (GLenum, GLint, GLint, GLint, GLint)) \
	V(372, MultiTexCoord4ivARB, (GLenum, const GLint*), 4) \
	P(373, MultiTexCoord4sARB, void, (GLenum, GLshort, GLshort, GLshort, GLshort)) \
	V(374, MultiTexCoord4svARB, (GLenum, const GLshort*), 4)
