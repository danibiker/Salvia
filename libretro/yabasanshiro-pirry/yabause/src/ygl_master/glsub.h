/*
 * glsub.h - [yabause] the OpenGL used by the GPU renderer of Yabause master
 * (ygl_master/: vidogl.c, ygles.c, yglshaderes.c, yglcache.c).
 *
 *   YGL_REAL_GL  real OpenGL 3.3 (tests on Linux with OSMesa/llvmpipe)
 *   otherwise    a small subset of OpenGL implemented on Direct3D 9
 *                (glsub_d3d9.cpp: Xbox 360 and PC), with the GLSL programs
 *                replaced by HLSL versions with the same uniform names
 *                (yglshaderes_hlsl.h).
 *
 * Only what the renderer uses is implemented, with these rules:
 *   - every gl* name is a macro for glsub_*, so nothing clashes with a real
 *     OpenGL library linked into the same program;
 *   - framebuffer objects are render targets that keep the OpenGL row order
 *     (row 0 at the bottom), so the texture coordinates of the renderer stay
 *     as they are; only the default framebuffer (the image for the frontend)
 *     is stored top-down;
 *   - vertex attribute k is TEXCOORDk in the HLSL vertex shaders; the arrays
 *     are client memory, as in the renderer;
 *   - textures written by the CPU keep the bytes of OpenGL (R, G, B, A); the
 *     HLSL reads them through glsub_cpu() (glsub_d3d9.cpp).
 */
#ifndef GLSUB_H
#define GLSUB_H

#if defined(YGL_REAL_GL)

#define GL_GLEXT_PROTOTYPES 1
#include <GL/gl.h>
#include <GL/glext.h>

#else

#include <stddef.h>

/* the background colour goes through YglSetClearColor (vidogl.c), as with
   OpenGL 3, and not through the fixed-function pipeline */
#ifndef _OGL3_
#define _OGL3_ 1
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef unsigned int   GLenum;
typedef unsigned int   GLuint;
typedef unsigned int   GLbitfield;
typedef int            GLint;
typedef int            GLsizei;
typedef float          GLfloat;
typedef float          GLclampf;
typedef unsigned char  GLboolean;
typedef unsigned char  GLubyte;
typedef char           GLchar;
typedef void           GLvoid;
typedef ptrdiff_t      GLintptr;
typedef ptrdiff_t      GLsizeiptr;

#define GL_FALSE                       0
#define GL_TRUE                        1
#define GL_NO_ERROR                    0
#define GL_INVALID_ENUM                0x0500
#define GL_INVALID_VALUE               0x0501
#define GL_INVALID_OPERATION           0x0502
#define GL_OUT_OF_MEMORY               0x0505

#define GL_LINES                       0x0001
#define GL_TRIANGLES                   0x0004
#define GL_TRIANGLE_STRIP              0x0005
#define GL_TRIANGLE_FAN                0x0006

#define GL_NEVER                       0x0200
#define GL_LESS                        0x0201
#define GL_EQUAL                       0x0202
#define GL_LEQUAL                      0x0203
#define GL_GREATER                     0x0204
#define GL_NOTEQUAL                    0x0205
#define GL_GEQUAL                      0x0206
#define GL_ALWAYS                      0x0207

#define GL_ZERO                        0
#define GL_ONE                         1
#define GL_SRC_ALPHA                   0x0302
#define GL_ONE_MINUS_SRC_ALPHA         0x0303

#define GL_KEEP                        0x1E00
#define GL_REPLACE                     0x1E01

#define GL_FRONT_AND_BACK              0x0408
#define GL_CULL_FACE                   0x0B44
#define GL_DEPTH_TEST                  0x0B71
#define GL_STENCIL_TEST                0x0B90
#define GL_DITHER                      0x0BD0
#define GL_BLEND                       0x0BE2
#define GL_SCISSOR_TEST                0x0C11
#define GL_TEXTURE_2D                  0x0DE1
#define GL_VERTEX_ARRAY                0x8074
#define GL_COLOR_ARRAY                 0x8076
#define GL_TEXTURE_COORD_ARRAY         0x8078

#define GL_UNPACK_ALIGNMENT            0x0CF5
#define GL_PACK_ALIGNMENT              0x0D05

#define GL_UNSIGNED_BYTE               0x1401
#define GL_INT                         0x1404
#define GL_FLOAT                       0x1406

#define GL_RGBA                        0x1908
#define GL_BGRA                        0x80E1
#define GL_EXTENSIONS                  0x1F03
#define GL_VERSION                     0x1F02

#define GL_NEAREST                     0x2600
#define GL_LINEAR                      0x2601
#define GL_TEXTURE_MAG_FILTER          0x2800
#define GL_TEXTURE_MIN_FILTER          0x2801
#define GL_TEXTURE_WRAP_S              0x2802
#define GL_TEXTURE_WRAP_T              0x2803
#define GL_REPEAT                      0x2901
#define GL_CLAMP_TO_EDGE               0x812F

#define GL_DEPTH_BUFFER_BIT            0x00000100
#define GL_STENCIL_BUFFER_BIT          0x00000400
#define GL_COLOR_BUFFER_BIT            0x00004000

#define GL_TEXTURE0                    0x84C0
#define GL_TEXTURE1                    0x84C1
#define GL_TEXTURE2                    0x84C2
#define GL_TEXTURE3                    0x84C3

#define GL_ARRAY_BUFFER                0x8892
#define GL_PIXEL_PACK_BUFFER           0x88EB
#define GL_PIXEL_UNPACK_BUFFER         0x88EC
#define GL_STREAM_DRAW                 0x88E0
#define GL_DYNAMIC_READ                0x88E9
#define GL_BUFFER_SIZE                 0x8764
#define GL_BUFFER_MAPPED               0x88BC
#define GL_MAP_READ_BIT                0x0001
#define GL_MAP_WRITE_BIT               0x0002
#define GL_MAP_INVALIDATE_BUFFER_BIT   0x0008

#define GL_FRAGMENT_SHADER             0x8B30
#define GL_VERTEX_SHADER               0x8B31
#define GL_COMPILE_STATUS              0x8B81
#define GL_LINK_STATUS                 0x8B82
#define GL_INFO_LOG_LENGTH             0x8B84

#define GL_READ_FRAMEBUFFER            0x8CA8
#define GL_DRAW_FRAMEBUFFER            0x8CA9
#define GL_FRAMEBUFFER_COMPLETE        0x8CD5
#define GL_FRAMEBUFFER_UNSUPPORTED     0x8CDD
#define GL_COLOR_ATTACHMENT0           0x8CE0
#define GL_DEPTH_ATTACHMENT            0x8D00
#define GL_STENCIL_ATTACHMENT          0x8D20
#define GL_FRAMEBUFFER                 0x8D40
#define GL_RENDERBUFFER                0x8D41
#define GL_STENCIL_INDEX8              0x8D48
#define GL_DEPTH_COMPONENT16           0x81A5
#define GL_DEPTH24_STENCIL8            0x88F0

#define glActiveTexture            glsub_ActiveTexture
#define glAttachShader             glsub_AttachShader
#define glBindBuffer               glsub_BindBuffer
#define glBindFramebuffer          glsub_BindFramebuffer
#define glBindRenderbuffer         glsub_BindRenderbuffer
#define glBindTexture              glsub_BindTexture
#define glBlendFunc                glsub_BlendFunc
#define glBlitFramebuffer          glsub_BlitFramebuffer
#define glBufferData               glsub_BufferData
#define glCheckFramebufferStatus   glsub_CheckFramebufferStatus
#define glClear                    glsub_Clear
#define glClearColor               glsub_ClearColor
#define glClearDepthf              glsub_ClearDepthf
#define glClearStencil             glsub_ClearStencil
#define glColorMask                glsub_ColorMask
#define glCompileShader            glsub_CompileShader
#define glCreateProgram            glsub_CreateProgram
#define glCreateShader             glsub_CreateShader
#define glCullFace                 glsub_CullFace
#define glDeleteBuffers            glsub_DeleteBuffers
#define glDeleteFramebuffers       glsub_DeleteFramebuffers
#define glDeleteProgram            glsub_DeleteProgram
#define glDeleteRenderbuffers      glsub_DeleteRenderbuffers
#define glDeleteShader             glsub_DeleteShader
#define glDeleteTextures           glsub_DeleteTextures
#define glDepthFunc                glsub_DepthFunc
#define glDepthMask                glsub_DepthMask
#define glDisable                  glsub_Disable
#define glDisableVertexAttribArray glsub_DisableVertexAttribArray
#define glDrawArrays               glsub_DrawArrays
#define glEnable                   glsub_Enable
#define glEnableVertexAttribArray  glsub_EnableVertexAttribArray
#define glFramebufferRenderbuffer  glsub_FramebufferRenderbuffer
#define glFramebufferTexture2D     glsub_FramebufferTexture2D
#define glGenBuffers               glsub_GenBuffers
#define glGenFramebuffers          glsub_GenFramebuffers
#define glGenRenderbuffers         glsub_GenRenderbuffers
#define glGenTextures              glsub_GenTextures
#define glGetAttribLocation        glsub_GetAttribLocation
#define glGetBufferParameteriv     glsub_GetBufferParameteriv
#define glGetError                 glsub_GetError
#define glGetProgramInfoLog        glsub_GetProgramInfoLog
#define glGetProgramiv             glsub_GetProgramiv
#define glGetShaderInfoLog         glsub_GetShaderInfoLog
#define glGetShaderiv              glsub_GetShaderiv
#define glGetString                glsub_GetString
#define glGetUniformLocation       glsub_GetUniformLocation
#define glLinkProgram              glsub_LinkProgram
#define glMapBufferRange           glsub_MapBufferRange
#define glPixelStorei              glsub_PixelStorei
#define glReadPixels               glsub_ReadPixels
#define glRenderbufferStorage      glsub_RenderbufferStorage
#define glShaderSource             glsub_ShaderSource
#define glStencilFunc              glsub_StencilFunc
#define glStencilMask              glsub_StencilMask
#define glStencilOp                glsub_StencilOp
#define glTexImage2D               glsub_TexImage2D
#define glTexParameteri            glsub_TexParameteri
#define glTexSubImage2D            glsub_TexSubImage2D
#define glTextureBarrierNV         glsub_TextureBarrierNV
#define glUniform1f                glsub_Uniform1f
#define glUniform1i                glsub_Uniform1i
#define glUniform4fv               glsub_Uniform4fv
#define glUniformMatrix4fv         glsub_UniformMatrix4fv
#define glUnmapBuffer              glsub_UnmapBuffer
#define glUseProgram               glsub_UseProgram
#define glVertexAttribPointer      glsub_VertexAttribPointer
#define glViewport                 glsub_Viewport

void glsub_ActiveTexture(GLenum texture);
void glsub_AttachShader(GLuint program, GLuint shader);
void glsub_BindBuffer(GLenum target, GLuint buffer);
void glsub_BindFramebuffer(GLenum target, GLuint framebuffer);
void glsub_BindRenderbuffer(GLenum target, GLuint renderbuffer);
void glsub_BindTexture(GLenum target, GLuint texture);
void glsub_BlendFunc(GLenum sfactor, GLenum dfactor);
void glsub_BlitFramebuffer(GLint srcX0, GLint srcY0, GLint srcX1, GLint srcY1, GLint dstX0, GLint dstY0,
                           GLint dstX1, GLint dstY1, GLbitfield mask, GLenum filter);
void glsub_BufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage);
GLenum glsub_CheckFramebufferStatus(GLenum target);
void glsub_Clear(GLbitfield mask);
void glsub_ClearColor(GLclampf r, GLclampf g, GLclampf b, GLclampf a);
void glsub_ClearDepthf(GLclampf d);
void glsub_ClearStencil(GLint s);
void glsub_ColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a);
void glsub_CompileShader(GLuint shader);
GLuint glsub_CreateProgram(void);
GLuint glsub_CreateShader(GLenum type);
void glsub_CullFace(GLenum mode);
void glsub_DeleteBuffers(GLsizei n, const GLuint *buffers);
void glsub_DeleteFramebuffers(GLsizei n, const GLuint *framebuffers);
void glsub_DeleteProgram(GLuint program);
void glsub_DeleteRenderbuffers(GLsizei n, const GLuint *renderbuffers);
void glsub_DeleteShader(GLuint shader);
void glsub_DeleteTextures(GLsizei n, const GLuint *textures);
void glsub_DepthFunc(GLenum func);
void glsub_DepthMask(GLboolean flag);
void glsub_Disable(GLenum cap);
void glsub_DisableVertexAttribArray(GLuint index);
void glsub_DrawArrays(GLenum mode, GLint first, GLsizei count);
void glsub_Enable(GLenum cap);
void glsub_EnableVertexAttribArray(GLuint index);
void glsub_FramebufferRenderbuffer(GLenum target, GLenum attachment, GLenum rbtarget, GLuint renderbuffer);
void glsub_FramebufferTexture2D(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level);
void glsub_GenBuffers(GLsizei n, GLuint *buffers);
void glsub_GenFramebuffers(GLsizei n, GLuint *framebuffers);
void glsub_GenRenderbuffers(GLsizei n, GLuint *renderbuffers);
void glsub_GenTextures(GLsizei n, GLuint *textures);
GLint glsub_GetAttribLocation(GLuint program, const GLchar *name);
void glsub_GetBufferParameteriv(GLenum target, GLenum pname, GLint *params);
GLenum glsub_GetError(void);
void glsub_GetProgramInfoLog(GLuint program, GLsizei bufsize, GLsizei *length, GLchar *infolog);
void glsub_GetProgramiv(GLuint program, GLenum pname, GLint *params);
void glsub_GetShaderInfoLog(GLuint shader, GLsizei bufsize, GLsizei *length, GLchar *infolog);
void glsub_GetShaderiv(GLuint shader, GLenum pname, GLint *params);
const GLubyte *glsub_GetString(GLenum name);
GLint glsub_GetUniformLocation(GLuint program, const GLchar *name);
void glsub_LinkProgram(GLuint program);
void *glsub_MapBufferRange(GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access);
void glsub_PixelStorei(GLenum pname, GLint param);
void glsub_ReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void *pixels);
void glsub_RenderbufferStorage(GLenum target, GLenum internalformat, GLsizei width, GLsizei height);
void glsub_ShaderSource(GLuint shader, GLsizei count, const GLchar * const *string, const GLint *length);
void glsub_StencilFunc(GLenum func, GLint ref, GLuint mask);
void glsub_StencilMask(GLuint mask);
void glsub_StencilOp(GLenum sfail, GLenum dpfail, GLenum dppass);
void glsub_TexImage2D(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height,
                      GLint border, GLenum format, GLenum type, const void *pixels);
void glsub_TexParameteri(GLenum target, GLenum pname, GLint param);
void glsub_TexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height,
                         GLenum format, GLenum type, const void *pixels);
void glsub_TexSubImageRows(GLsizei width, GLsizei height, const unsigned char *rowmask, const void *pixels);   /* [yabause] */
void glsub_TextureBarrierNV(void);
void glsub_Uniform1f(GLint location, GLfloat v0);
void glsub_Uniform1i(GLint location, GLint v0);
void glsub_Uniform4fv(GLint location, GLsizei count, const GLfloat *value);
void glsub_UniformMatrix4fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value);
GLboolean glsub_UnmapBuffer(GLenum target);
void glsub_UseProgram(GLuint program);
void glsub_VertexAttribPointer(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride,
                               const void *pointer);
void glsub_Viewport(GLint x, GLint y, GLsizei width, GLsizei height);

#ifdef __cplusplus
}
#endif

#endif /* YGL_REAL_GL */

#endif /* GLSUB_H */
