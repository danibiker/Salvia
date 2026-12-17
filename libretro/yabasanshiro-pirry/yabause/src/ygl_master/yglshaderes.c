/*  Copyright 2005-2006 Guillaume Duhamel
    Copyright 2005-2006 Theo Berkau
    Copyright 2011-2015 Shinya Miyamoto(devmiyax)

    This file is part of Yabause.

    Yabause is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    Yabause is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Yabause; if not, write to the Free Software
    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
*/

#if defined(YAB_YGL_RENDER)   /* [yabause] GPU renderer of Yabause master, see glsub.h */

//#ifdef __ANDROID__
#include <stdlib.h>
#include <math.h>
#include "ygl.h"
#include "yglshaderes_hlsl.h"   /* [yabause] HLSL versions for glsub on Direct3D 9 */
   /* [yabause] (also the shared NBG cell shader) */
#include "yui.h"
#include "vidshared.h"

extern float vdp1wratio;
extern float vdp1hratio;
extern int GlHeight;
extern int GlWidth;

static void Ygl_printShaderError( GLuint shader )
{
  GLsizei bufSize;

  glGetShaderiv(shader, GL_INFO_LOG_LENGTH , &bufSize);

  if (bufSize > 1) {
    GLchar *infoLog;

    infoLog = (GLchar *)malloc(bufSize);
    if (infoLog != NULL) {
      GLsizei length;
      glGetShaderInfoLog(shader, bufSize, &length, infoLog);
      YGLLOG("Shaderlog:\n%s\n", infoLog);
      free(infoLog);
    }
  }
}

static GLuint _prgid[PG_MAX] ={0};

/*------------------------------------------------------------------------------------
 *  Normal Draw
 * ----------------------------------------------------------------------------------*/
#if defined(YGL_REAL_GL)
const GLchar Yglprg_normal_v[] =
#if defined(_OGLES3_)
      "#version 300 es \n"
#else
      "#version 330 \n"
#endif
      "uniform mat4 u_mvpMatrix;    \n"
      "uniform mat4 u_texMatrix;    \n"
      "layout (location = 0) in vec4 a_position;   \n"
      "layout (location = 1) in vec4 a_texcoord;   \n"
      "out  highp vec4 v_texcoord;     \n"
      "void main()                  \n"
      "{                            \n"
      "   gl_Position = a_position*u_mvpMatrix; \n"
      "   v_texcoord  = a_texcoord/*u_texMatrix*/; \n"
      "   v_texcoord.s  = v_texcoord.s; ///2048.0; \n"
      "   v_texcoord.t  = v_texcoord.t; ///1024.0; \n"
      "} ";
#else
const GLchar Yglprg_normal_v[] = YGLM_HLSL_NORMAL_V;
#endif
const GLchar * pYglprg_normal_v[] = {Yglprg_normal_v, NULL};

#if defined(YGL_REAL_GL)
const GLchar Yglprg_normal_f[] =
#if defined(_OGLES3_)
      "#version 300 es \n"
#else
      "#version 330 \n"
#endif
      "precision highp float;                            \n"
      "in highp vec4 v_texcoord;                            \n"
      "uniform vec4 u_color_offset;    \n"
      "uniform sampler2D s_texture;                        \n"
      "out vec4 fragColor;            \n"
      "void main()                                         \n"
      "{                                                   \n"
      "  ivec2 addr; \n"
      "  addr.x = int(v_texcoord.x);                        \n"
      "  addr.y = int(v_texcoord.y);                        \n"
      "  vec4 txcol = texelFetch( s_texture, addr,0 );         \n"
      "  if(txcol.a > 0.0)\n                                 "
      "     fragColor = clamp(txcol+u_color_offset,vec4(0.0),vec4(1.0));\n                         "
      "  else \n                                            "
      "     discard;\n                                      "
      "}                                                   \n";
#else
const GLchar Yglprg_normal_f[] = YGLM_HLSL_NORMAL_F;
#endif
const GLchar * pYglprg_normal_f[] = {Yglprg_normal_f, NULL};
static int id_normal_s_texture = -1;

int Ygl_uniformNormal(void * p )
{

   YglProgram * prg;
   prg = p;
   glEnableVertexAttribArray(prg->vertexp);
   glEnableVertexAttribArray(prg->texcoordp);
   glUniform1i(id_normal_s_texture, 0);
   glUniform4fv(prg->color_offset,1,prg->color_offset_val);
   return 0;
}

int Ygl_cleanupNormal(void * p )
{
   YglProgram * prg;
   prg = p;
   return 0;
}

int ShaderDrawTest()
{

   GLuint vertexp         = glGetAttribLocation(_prgid[PG_NORMAL],(const GLchar *)"a_position");
   GLuint texcoordp       = glGetAttribLocation(_prgid[PG_NORMAL],(const GLchar *)"a_texcoord");
   GLuint mtxModelView    = glGetUniformLocation(_prgid[PG_NORMAL],(const GLchar *)"u_mvpMatrix");
   GLuint mtxTexture      = glGetUniformLocation(_prgid[PG_NORMAL],(const GLchar *)"u_texMatrix");

   GLfloat vec[]={ 0.0f,0.0f,-0.5f, 100.0f,  0.0f,-0.5f,100.0f,100.0f,-0.5f,
                   0.0f,0.0f,-0.5f, 100.0f,100.0f,-0.5f,  0.0f,100.0f,-0.5f };

/*
   GLfloat vec[]={ 0.0f,0.0f,-0.5f,
                   -1.0f,1.0f,-0.5f,
                   1.0f,1.0f,-0.5f,
                   0.0f,0.0f,-0.5f,
                   -1.0f,-1.0f,-0.5f,
                   1.0f,-1.0f,-0.5f,
   };
*/
   GLfloat tex[]={ 0.0f,0.0f, 2048.0f,0.0f,2048.0f,1024.0f,0.0f,0.0f,2048.0f,1024.0f,0.0f,1024.0f };

//   GLfloat tex[]={ 0.0f,0.0f,1.0f,0.0f,1.0f,1.0f,
//                   0.0f,0.0f,1.0f,1.0f,0.0f,1.0f };

   YglMatrix mtx;
   YglMatrix mtxt;
   GLuint id = glGetUniformLocation(_prgid[PG_NORMAL], (const GLchar *)"s_texture");

   YglLoadIdentity(&mtx);
   YglLoadIdentity(&mtxt);

   YglOrtho(&mtx,0.0f,100.0f,100.0f,0.0f,1.0f,0.0f);

   glUseProgram(_prgid[PG_NORMAL]);
   glUniform1i(id, 0);

   glEnableVertexAttribArray(vertexp);
   glEnableVertexAttribArray(texcoordp);

   glUniformMatrix4fv( mtxModelView, 1, GL_FALSE, (GLfloat*) &_Ygl->mtxModelView/*mtx*/.m[0][0] );

   glVertexAttribPointer(vertexp,3, GL_FLOAT,GL_FALSE, 0, (const GLvoid*) vec );
   glVertexAttribPointer(texcoordp,2, GL_FLOAT,GL_FALSE, 0, (const GLvoid*)tex );

   glDrawArrays(GL_TRIANGLES, 0, 6);

   return 0;

}

/*------------------------------------------------------------------------------------
 *  Window Operation
 * ----------------------------------------------------------------------------------*/
#if defined(YGL_REAL_GL)
const GLchar Yglprg_window_v[] =
#if defined(_OGLES3_)
      "#version 300 es \n"
#else
      "#version 330 \n"
#endif
      "uniform mat4 u_mvpMatrix;    \n"
      "layout (location = 0) in vec4 a_position;               \n"
      "void main()                  \n"
      "{                            \n"
      "   gl_Position = a_position*u_mvpMatrix; \n"
      "} ";
#else
const GLchar Yglprg_window_v[] = YGLM_HLSL_WINDOW_V;
#endif
const GLchar * pYglprg_window_v[] = {Yglprg_window_v, NULL};

#if defined(YGL_REAL_GL)
const GLchar Yglprg_window_f[] =
#if defined(_OGLES3_)
      "#version 300 es \n"
#else
      "#version 330 \n"
#endif
      "precision highp float;                            \n"
      "out vec4 fragColor;            \n"
      "void main()                                         \n"
      "{                                                   \n"
      "  fragColor = vec4( 1.0,1.0,1.0,1.0 );\n"
      "}                                                   \n";
#else
const GLchar Yglprg_window_f[] = YGLM_HLSL_WINDOW_F;
#endif
const GLchar * pYglprg_window_f[] = {Yglprg_window_f, NULL};

int Ygl_uniformWindow(void * p )
{
   YglProgram * prg;
   prg = p;
   glUseProgram(prg->prgid );
   glUniform1i(prg->tex0, 0);
   glEnableVertexAttribArray(0);
   glDisableVertexAttribArray(1);
   glDisableVertexAttribArray(2);
   return 0;
}

int Ygl_cleanupWindow(void * p )
{
   YglProgram * prg;
   prg = p;
   return 0;
}

/*------------------------------------------------------------------------------------
 *  VDP1 Normal Draw
 * ----------------------------------------------------------------------------------*/
#if defined(YGL_REAL_GL)
const GLchar Yglprg_vdp1_normal_v[] =
#if defined(_OGLES3_)
      "#version 300 es \n"
#else
      "#version 330 \n"
#endif
      "uniform mat4 u_mvpMatrix;    \n"
      "layout (location = 0) in vec4 a_position;   \n"
      "layout (location = 1) in vec4 a_texcoord;   \n"
      "out   vec4 v_texcoord;     \n"
      "void main()                  \n"
      "{                            \n"
      "   gl_Position = a_position*u_mvpMatrix; \n"
      "   v_texcoord  = a_texcoord; \n"
      "   v_texcoord.s  = v_texcoord.s/2048.0; \n"
      "   v_texcoord.t  = v_texcoord.t/1024.0; \n"
      "} ";
#else
const GLchar Yglprg_vdp1_normal_v[] = YGLM_HLSL_VDP1_NORMAL_V;
#endif
const GLchar * pYglprg_vdp1_normal_v[] = {Yglprg_vdp1_normal_v, NULL};

#if defined(YGL_REAL_GL)
const GLchar Yglprg_vpd1_normal_f[] =
#if defined(_OGLES3_)
      "#version 300 es \n"
#else
      "#version 330 \n"
#endif
      "precision highp float;                            \n"
      "in vec4 v_texcoord;                            \n"
      "uniform sampler2D s_texture;                        \n"
      "out vec4 fragColor;            \n"
      "void main()                                         \n"
      "{                                                   \n"
      "  vec2 addr = v_texcoord.st;                        \n"
      "  addr.s = addr.s / (v_texcoord.q);                 \n"
      "  addr.t = addr.t / (v_texcoord.q);                 \n"
      "  vec4 FragColor = texture( s_texture, addr );      \n"
      "  /*if( FragColor.a == 0.0 ) discard;*/                \n"
      "  fragColor = FragColor;\n "
      "}                                                   \n";
#else
const GLchar Yglprg_vpd1_normal_f[] = YGLM_HLSL_VDP1_NORMAL_F;
#endif
const GLchar * pYglprg_vdp1_normal_f[] = {Yglprg_vpd1_normal_f, NULL};
static int id_vdp1_normal_s_texture = -1;

int Ygl_uniformVdp1Normal(void * p )
{
   YglProgram * prg;
   prg = p;
   glEnableVertexAttribArray(prg->vertexp);
   glEnableVertexAttribArray(prg->texcoordp);
   glUniform1i(id_vdp1_normal_s_texture, 0);
   return 0;
}

int Ygl_cleanupVdp1Normal(void * p )
{
   YglProgram * prg;
   prg = p;
   return 0;
}



/*------------------------------------------------------------------------------------
 *  VDP1 GlowShading Operation
 * ----------------------------------------------------------------------------------*/
#if defined(YGL_REAL_GL)
const GLchar Yglprg_vdp1_gouraudshading_v[] = YGLM_GLSL_VDP1_GOURAUD_V;   /* [yabause] yglshaderes_hlsl.h */
#else
const GLchar Yglprg_vdp1_gouraudshading_v[] = YGLM_HLSL_VDP1_GOURAUD_V;
#endif
const GLchar * pYglprg_vdp1_gouraudshading_v[] = {Yglprg_vdp1_gouraudshading_v, NULL};

#if defined(YGL_REAL_GL)
const GLchar Yglprg_vdp1_gouraudshading_f[] = YGLM_GLSL_VDP1_GOURAUD_F;   /* [yabause] yglshaderes_hlsl.h */
#else
const GLchar Yglprg_vdp1_gouraudshading_f[] = YGLM_HLSL_VDP1_GOURAUD_F;
#endif
const GLchar * pYglprg_vdp1_gouraudshading_f[] = {Yglprg_vdp1_gouraudshading_f, NULL};
static int id_vdp1_normal_s_sprite = -1;

/* [yabause] VDP1 textures decoded on the GPU: VDP1 RAM on unit 2, colour RAM on unit 3, the
   parameters of the sprite in attribute 3 (yglshaderes_hlsl.h, YGLM_V1DEC_FUNCS) */
static int id_v1ram_g = -1, id_v1pal_g = -1, id_v1ram_h = -1, id_v1pal_h = -1;
static void Ygl_v1texBind(YglProgram * prg, int idram, int idpal)
{
   glUniform1i(idram, 2);
   glUniform1i(idpal, 3);
   glActiveTexture(GL_TEXTURE2);
   glBindTexture(GL_TEXTURE_2D, _Ygl->vdp1ram_tex);
   glActiveTexture(GL_TEXTURE3);
   glBindTexture(GL_TEXTURE_2D, _Ygl->v1pal_tex);
   glActiveTexture(GL_TEXTURE0);
   if (prg->vertexAttribute2 != NULL)
      glEnableVertexAttribArray(3);
}
static void Ygl_v1texUnbind(void)
{
   glDisableVertexAttribArray(3);
}

int Ygl_uniformGlowShading(void * p )
{
   YglProgram * prg;
   prg = p;
   glEnableVertexAttribArray(prg->vertexp);
   glEnableVertexAttribArray(prg->texcoordp);
   glUniform1i(id_vdp1_normal_s_sprite, 0);
   Ygl_v1texBind(prg, id_v1ram_g, id_v1pal_g);   /* [yabause] */
   if( prg->vertexAttribute != NULL )
   {
      glEnableVertexAttribArray(prg->vaid);
   }
   return 0;
}

int Ygl_cleanupGlowShading(void * p )
{
   YglProgram * prg;
   prg = p;
   glDisableVertexAttribArray(prg->vaid);
   Ygl_v1texUnbind();   /* [yabause] */
   return 0;
}

/*------------------------------------------------------------------------------------
 *  VDP1 GlowShading and Half Trans Operation
 * ----------------------------------------------------------------------------------*/
static int id_sprite;
static int id_fbo;
static int id_fbowidth;
static int id_fboheight;

#if defined(YGL_REAL_GL)
const GLchar Yglprg_vdp1_gouraudshading_hf_v[] = YGLM_GLSL_VDP1_GOURAUD_V;   /* [yabause] yglshaderes_hlsl.h */
#else
const GLchar Yglprg_vdp1_gouraudshading_hf_v[] = YGLM_HLSL_VDP1_GOURAUD_V;
#endif
const GLchar * pYglprg_vdp1_gouraudshading_hf_v[] = {Yglprg_vdp1_gouraudshading_hf_v, NULL};

#if defined(YGL_REAL_GL)
const GLchar Yglprg_vdp1_gouraudshading_hf_f[] = YGLM_GLSL_VDP1_GOURAUD_HF_F;   /* [yabause] yglshaderes_hlsl.h */
#else
const GLchar Yglprg_vdp1_gouraudshading_hf_f[] = YGLM_HLSL_VDP1_GOURAUD_HF_F;
#endif
const GLchar * pYglprg_vdp1_gouraudshading_hf_f[] = {Yglprg_vdp1_gouraudshading_hf_f, NULL};

/* [yabause] atlas-only versions, if the GPU decode programs do not compile (yglm_v1gpu_ok) */
#if defined(YGL_REAL_GL)
const GLchar * pYglprg_vdp1_gouraudshading_f_atlas[] = {Yglprg_vdp1_gouraudshading_f, NULL};
const GLchar * pYglprg_vdp1_gouraudshading_hf_f_atlas[] = {Yglprg_vdp1_gouraudshading_hf_f, NULL};
#else
const GLchar Yglprg_vdp1_gouraudshading_f_atlas[] = YGLM_HLSL_VDP1_GOURAUD_F_ATLAS;
const GLchar Yglprg_vdp1_gouraudshading_hf_f_atlas[] = YGLM_HLSL_VDP1_GOURAUD_HF_F_ATLAS;
const GLchar * pYglprg_vdp1_gouraudshading_f_atlas[] = {Yglprg_vdp1_gouraudshading_f_atlas, NULL};
const GLchar * pYglprg_vdp1_gouraudshading_hf_f_atlas[] = {Yglprg_vdp1_gouraudshading_hf_f_atlas, NULL};
#endif

/*------------------------------------------------------------------------------------
 *  [yabause] VDP1 shadow (colour calculation 1): the shape of the sprite halves the drawn frame
 *  buffer pixels under it (yglshaderes_hlsl.h, YGLM_*_VDP1_SHADOW_F). Same inputs as the gouraud and
 *  half transparency program; the frame buffer is read the same way (glTextureBarrierNV)
 * ----------------------------------------------------------------------------------*/
#if defined(YGL_REAL_GL)
const GLchar Yglprg_vdp1_shadow_f[] = YGLM_GLSL_VDP1_SHADOW_F;
const GLchar * pYglprg_vdp1_shadow_f_atlas[] = {Yglprg_vdp1_shadow_f, NULL};
#else
const GLchar Yglprg_vdp1_shadow_f[] = YGLM_HLSL_VDP1_SHADOW_F;
const GLchar Yglprg_vdp1_shadow_f_atlas[] = YGLM_HLSL_VDP1_SHADOW_F_ATLAS;
const GLchar * pYglprg_vdp1_shadow_f_atlas[] = {Yglprg_vdp1_shadow_f_atlas, NULL};
#endif
const GLchar * pYglprg_vdp1_shadow_f[] = {Yglprg_vdp1_shadow_f, NULL};
int yglm_v1shadow_ok = 0;   /* the program compiled; otherwise ygles.c draws shadows as normal sprites */
static int id_sh_sprite = -1, id_sh_fbo = -1, id_sh_fbowidth = -1, id_sh_fboheight = -1;
static int id_v1ram_s = -1, id_v1pal_s = -1;

int Ygl_uniformGlowShadingShadow(void * p )
{
   YglProgram * prg;
   prg = p;
   glEnableVertexAttribArray(prg->vertexp);
   glEnableVertexAttribArray(prg->texcoordp);
   if( prg->vertexAttribute != NULL )
   {
      glEnableVertexAttribArray(prg->vaid);
   }
   glUniform1i(id_sh_sprite, 0);
   Ygl_v1texBind(prg, id_v1ram_s, id_v1pal_s);
   glUniform1i(id_sh_fbo, 1);
   glActiveTexture(GL_TEXTURE1);
   glBindTexture(GL_TEXTURE_2D,_Ygl->vdp1FrameBuff[_Ygl->drawframe]);
   glUniform1i(id_sh_fbowidth, GlWidth);
   glUniform1i(id_sh_fboheight, GlHeight);
   glActiveTexture(GL_TEXTURE0);
#if !defined(_OGLES3_)
   glTextureBarrierNV();
#endif
   return 0;
}

int Ygl_cleanupGlowShadingShadow(void * p )
{
   YglProgram * prg;
   prg = p;
   glDisableVertexAttribArray(prg->vaid);
   Ygl_v1texUnbind();
   return 0;
}
int yglm_v1gpu_ok = 0;   /* the VDP1 programs decode textures on the GPU */
void YuiMsg(const char *format, ...);   /* libretro.c */

int Ygl_uniformGlowShadingHalfTrans(void * p )
{
   YglProgram * prg;
   prg = p;
   glEnableVertexAttribArray(prg->vertexp);
   glEnableVertexAttribArray(prg->texcoordp);
   if( prg->vertexAttribute != NULL )
   {
      glEnableVertexAttribArray(prg->vaid);
   }

   glUniform1i(id_sprite, 0);
   Ygl_v1texBind(prg, id_v1ram_h, id_v1pal_h);   /* [yabause] */
   glUniform1i(id_fbo, 1);
   glActiveTexture(GL_TEXTURE1);
   glBindTexture(GL_TEXTURE_2D,_Ygl->vdp1FrameBuff[_Ygl->drawframe]);
   glUniform1i(id_fbowidth, GlWidth);
   glUniform1i(id_fboheight, GlHeight);
   glActiveTexture(GL_TEXTURE0);
#if !defined(_OGLES3_)
   glTextureBarrierNV();
#endif
   return 0;
}

int Ygl_cleanupGlowShadingHalfTrans(void * p )
{
   YglProgram * prg;
   prg = p;
   glDisableVertexAttribArray(prg->vaid);
   Ygl_v1texUnbind();   /* [yabause] */
   return 0;
}


/*------------------------------------------------------------------------------------
 *  VDP1 Half Trans Operation
 * ----------------------------------------------------------------------------------*/
static int id_hf_sprite;
static int id_hf_fbo;
static int id_hf_fbowidth;
static int id_hf_fboheight;

#if defined(YGL_REAL_GL)
const GLchar Yglprg_vdp1_halftrans_v[] =
#if defined(_OGLES3_)
      "#version 300 es \n"
#else
      "#version 330 \n"
#endif
        "uniform mat4 u_mvpMatrix;                \n"
        "layout (location = 0) in vec4 a_position;               \n"
        "layout (location = 1) in vec4 a_texcoord;               \n"
        "layout (location = 2) in vec4 a_grcolor;                \n"
        "out  vec4 v_texcoord;               \n"
        "out  vec4 v_vtxcolor;               \n"
        "void main() {                            \n"
        "   v_vtxcolor  = a_grcolor;              \n"
        "   v_texcoord  = a_texcoord/*u_texMatrix*/; \n"
        "   v_texcoord.s  = v_texcoord.s/2048.0; \n"
        "   v_texcoord.t  = v_texcoord.t/1024.0; \n"
        "   gl_Position = a_position*u_mvpMatrix; \n"
        "}\n";
#else
const GLchar Yglprg_vdp1_halftrans_v[] = YGLM_HLSL_VDP1_GOURAUD_V;
#endif

const GLchar * pYglprg_vdp1_halftrans_v[] = {Yglprg_vdp1_halftrans_v, NULL};

#if defined(YGL_REAL_GL)
const GLchar Yglprg_vdp1_halftrans_f[] =
#if defined(_OGLES3_)
      "#version 300 es \n"
#else
      "#version 330 \n"
#endif
      "precision highp float;                                                                     \n"
      "uniform sampler2D u_sprite;                                                                  \n"
      "uniform sampler2D u_fbo;                                                                     \n"
      "uniform int u_fbowidth;                                                                      \n"
      "uniform int u_fbohegiht;                                                                     \n"
      "in vec4 v_texcoord;                                                                     \n"
      "out vec4 fragColor; \n "
      "void main() {                                                                                \n"
      "  vec2 addr = v_texcoord.st;                                                                 \n"
      "  vec2 faddr = vec2( gl_FragCoord.x/float(u_fbowidth), gl_FragCoord.y/float(u_fbohegiht));   \n"
      "  addr.s = addr.s / (v_texcoord.q);                                                          \n"
      "  addr.t = addr.t / (v_texcoord.q);                                                          \n"
      "  vec4 spriteColor = texture(u_sprite,addr);                                               \n"
      "  if( spriteColor.a == 0.0 ) discard;                                                          \n"
      "  vec4 fboColor    = texture(u_fbo,faddr);                                                 \n"
      "  if( fboColor.a > 0.0 && spriteColor.a > 0.0 )                                              \n"
      "  {                                                                                          \n"
      "    fragColor = spriteColor*0.5 + fboColor*0.5;                                           \n"
      "    fragColor.a = fboColor.a;                                                             \n"
      "  }else{                                                                                     \n"
      "    fragColor = spriteColor;                                                              \n"
      "  }                                                                                          \n"
      "}\n";
#else
const GLchar Yglprg_vdp1_halftrans_f[] = YGLM_HLSL_VDP1_HALFTRANS_F;
#endif
const GLchar * pYglprg_vdp1_halftrans_f[] = {Yglprg_vdp1_halftrans_f, NULL};

int Ygl_uniformHalfTrans(void * p )
{
   YglProgram * prg;
   prg = p;

   glEnableVertexAttribArray(prg->vertexp);
   glEnableVertexAttribArray(prg->texcoordp);

   glUniform1i(id_hf_sprite, 0);
   glUniform1i(id_hf_fbo, 1);
   glActiveTexture(GL_TEXTURE1);
   glBindTexture(GL_TEXTURE_2D,_Ygl->vdp1FrameBuff[_Ygl->drawframe]);
   glUniform1i(id_hf_fbowidth, GlWidth);
   glUniform1i(id_hf_fboheight, GlHeight);
   glActiveTexture(GL_TEXTURE0);
#if !defined(_OGLES3_)
   glTextureBarrierNV();
#endif
   return 0;
}

int Ygl_cleanupHalfTrans(void * p )
{
   YglProgram * prg;
   prg = p;
   return 0;
}

/*------------------------------------------------------------------------------------
 *  VDP1 UserClip Operation
 * ----------------------------------------------------------------------------------*/
int Ygl_uniformStartUserClip(void * p )
{
   YglProgram * prg;
   prg = p;

   glEnableVertexAttribArray(0);
   glDisableVertexAttribArray(1);

   if( prg->ux1 != -1 )
   {

      GLint vertices[12];
      glColorMask( GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE );
      glStencilMask(0xffffffff);
      glClearStencil(0);
      glClear(GL_STENCIL_BUFFER_BIT);
      glEnable(GL_STENCIL_TEST);
      glStencilFunc(GL_ALWAYS,0x1,0x01);
      glStencilOp(GL_REPLACE,GL_REPLACE,GL_REPLACE);
      //glDisable(GL_TEXTURE_2D);

      // render
      vertices[0] = (int)((float)prg->ux1 * vdp1wratio);
      vertices[1] = (int)((float)prg->uy1 * vdp1hratio);
      vertices[2] = (int)((float)(prg->ux2+1) * vdp1wratio);
      vertices[3] = (int)((float)prg->uy1 * vdp1hratio);
      vertices[4] = (int)((float)(prg->ux2+1) * vdp1wratio);
      vertices[5] = (int)((float)(prg->uy2+1) * vdp1hratio);

      vertices[6] = (int)((float)prg->ux1 * vdp1wratio);
      vertices[7] = (int)((float)prg->uy1 * vdp1hratio);
      vertices[8] = (int)((float)(prg->ux2+1) * vdp1wratio);
      vertices[9] = (int)((float)(prg->uy2+1) * vdp1hratio);
      vertices[10] = (int)((float)prg->ux1 * vdp1wratio);
      vertices[11] = (int)((float)(prg->uy2+1) * vdp1hratio);

      glUniformMatrix4fv( prg->mtxModelView, 1, GL_FALSE, (GLfloat*) &_Ygl->mtxModelView.m[0][0]  );
      glVertexAttribPointer(prg->vertexp,2, GL_INT,GL_FALSE, 0, (GLvoid*)vertices );

      glDrawArrays(GL_TRIANGLES, 0, 6);

      glColorMask( GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE );
      glStencilFunc(GL_ALWAYS,0,0x0);
      glStencilOp(GL_KEEP,GL_KEEP,GL_KEEP);
      glDisable(GL_STENCIL_TEST);
   }

   glEnable(GL_STENCIL_TEST);
   glStencilOp(GL_KEEP,GL_KEEP,GL_KEEP);
   if( prg->uClipMode == 0x02 )
   {
      glStencilFunc(GL_EQUAL,0x1,0xFF);
   }else if( prg->uClipMode == 0x03 )
   {
      glStencilFunc(GL_EQUAL,0x0,0xFF);
   }else{
      glStencilFunc(GL_ALWAYS,0,0xFF);
   }

   glEnableVertexAttribArray(0);
   glEnableVertexAttribArray(1);

   //glDisable(GL_STENCIL_TEST);

   return 0;
}

int Ygl_cleanupStartUserClip(void * p ){return 0;}

int Ygl_uniformEndUserClip(void * p )
{

   YglProgram * prg;
   prg = p;
   glDisable(GL_STENCIL_TEST);
   glStencilFunc(GL_ALWAYS,0,0xFF);

   return 0;
}

int Ygl_cleanupEndUserClip(void * p ){return 0;}


int Ygl_uniformStartVDP2Window(void * p )
{
   YglProgram * prg;
   prg = p;

   glEnable(GL_STENCIL_TEST);
   glStencilOp(GL_KEEP,GL_KEEP,GL_KEEP);

   //glEnableVertexAttribArray(0);
   //glDisableVertexAttribArray(1);


   if( prg->bwin0 && !prg->bwin1 )
   {
      if( prg->logwin0 )
      {
         glStencilFunc(GL_EQUAL,0x01,0x01);
      }else{
         glStencilFunc(GL_NOTEQUAL,0x01,0x01);
      }
   }else if( !prg->bwin0 && prg->bwin1 ) {

      if( prg->logwin1 )
      {
         glStencilFunc(GL_EQUAL,0x02,0x02);
      }else{
         glStencilFunc(GL_NOTEQUAL,0x02,0x02);
      }
   }else if( prg->bwin0 && prg->bwin1 ) {
       // and
      if( prg->winmode == 0x0 )
      {
		  if (prg->logwin0 == 1 && prg->logwin0 == 1){
			  glStencilFunc(GL_EQUAL, 0x03, 0x03);
		  }
		  else if (prg->logwin0 == 0 && prg->logwin0 == 0){ 
			  glStencilFunc(GL_NOTEQUAL, 0x03, 0x03);
		  }else{
			  glStencilFunc(GL_ALWAYS, 0, 0xFF);
		  }
      // OR
      }else if( prg->winmode == 0x01 )
      {
		  if (prg->logwin0 == 1 && prg->logwin0 == 1){
			  glStencilFunc(GL_LEQUAL, 0x01, 0x03);
		  }
		  else if (prg->logwin0 == 0 && prg->logwin0 == 0){
			  glStencilFunc(GL_GREATER, 0x01, 0x03);
		  }
		  else{
			  glStencilFunc(GL_ALWAYS, 0, 0xFF);
		  }
      }
   }

   return 0;
}

int Ygl_cleanupStartVDP2Window(void * p ){return 0;}

int Ygl_uniformEndVDP2Window(void * p )
{

   YglProgram * prg;
   prg = p;
   glDisable(GL_STENCIL_TEST);
   glStencilFunc(GL_ALWAYS,0,0xFF);

   return 0;
}

int Ygl_cleanupEndVDP2Window(void * p ){return 0;}


/*------------------------------------------------------------------------------------
 *  VDP2 Draw Frame buffer Operation
 * ----------------------------------------------------------------------------------*/
static int idvdp1FrameBuffer;
static int idfrom;
static int idto;
static int idcoloroffset;
static int idccrt0 = -1, idccrt1 = -1, idcchi0 = -1, idcchi1 = -1;   /* [yabause] CCRTMD */

#if defined(YGL_REAL_GL)
const GLchar Yglprg_vdp1_drawfb_v[] =
#if defined(_OGLES3_)
      "#version 300 es \n"
#else
      "#version 330 \n"
#endif
      "uniform mat4 u_mvpMatrix;                \n"
      "layout (location = 0) in vec4 a_position;               \n"
      "layout (location = 1) in vec2 a_texcoord;               \n"
      "out vec2 v_texcoord;                 \n"
      "void main() {                            \n"
      "   v_texcoord  = a_texcoord;             \n"
      "   gl_Position = a_position*u_mvpMatrix; \n"
      "}\n";
#else
const GLchar Yglprg_vdp1_drawfb_v[] = YGLM_HLSL_DRAWFB_V;
#endif
const GLchar * pYglprg_vdp2_drawfb_v[] = {Yglprg_vdp1_drawfb_v, NULL};

/* [yabause] Colour calculation with the ratio of the second image (CCRTMD, YglSpriteCcUniforms in vidogl.c): a sprite dot
   with colour calculation (its alpha is one of u_cchi) takes the alpha of the image under it, per sprite priority
   (u_ccrt, -1: own ratio). True Pinball: the texts of the title and the menus have ratio 19 and take the ratio 8 of NBG0. */
#define YGLM_GLSL_FB_CCRTMD \
"     float pr = float(additional & 0x07);\n" \
"     float hi = float(additional / 8);\n" \
"     float second = dot(vec4(equal(vec4(pr), vec4(0.0, 1.0, 2.0, 3.0))), u_ccrt0) + dot(vec4(equal(vec4(pr), vec4(4.0, 5.0, 6.0, 7.0))), u_ccrt1);\n" \
"     if (second >= 0.0 && (any(equal(vec4(hi), u_cchi0)) || any(equal(vec4(hi), u_cchi1)))) fragColor.a = second;\n"

#if defined(YGL_REAL_GL)
const GLchar Yglprg_vdp2_drawfb_f[] =
#if defined(_OGLES3_)
"#version 300 es \n"
#else
"#version 330 \n"
#endif
"precision highp float;\n"
"in vec2 v_texcoord;\n"
"uniform sampler2D s_vdp1FrameBuffer;\n"
"uniform float u_from;\n"
"uniform float u_to;\n"
"uniform vec4 u_coloroffset;\n"
"uniform vec4 u_ccrt0;\n"
"uniform vec4 u_ccrt1;\n"
"uniform vec4 u_cchi0;\n"
"uniform vec4 u_cchi1;\n"
"out vec4 fragColor;\n"
"void main()\n"
"{\n"
"  vec2 addr = v_texcoord;\n"
"  highp vec4 fbColor = texture(s_vdp1FrameBuffer,addr);\n"
"  int additional = int(fbColor.a * 255.0);\n"
"  highp float alpha = float((additional/8)*8)/255.0;\n"
"  highp float depth = (float(additional&0x07)/10.0) + 0.05;\n"
"  if( depth < u_from || depth > u_to ){ discard;return;}\n"
"  if( alpha > 0.0){\n"
"     fragColor = fbColor;\n"
"     fragColor += u_coloroffset;  \n"
"     fragColor.a = alpha + 7.0/255.0;\n"
YGLM_GLSL_FB_CCRTMD
"     gl_FragDepth =  (depth+1.0)/2.0;\n"
"  } else { \n"
"     discard;\n"
"  }\n"
"}\n";
#else
const GLchar Yglprg_vdp2_drawfb_f[] = YGLM_HLSL_DRAWFB_F;
#endif

const GLchar * pYglprg_vdp2_drawfb_f[] = {Yglprg_vdp2_drawfb_f, NULL};

void Ygl_uniformVDP2DrawFramebuffer( void * p, float from, float to , float * offsetcol )
{
   YglProgram * prg;
   prg = p;

   glUseProgram(_prgid[PG_VDP2_DRAWFRAMEBUFF]);
   glUniform1i(idvdp1FrameBuffer, 0);
   glActiveTexture(GL_TEXTURE0);
   glUniform1f(idfrom,from);
   glUniform1f(idto,to);
   glUniform4fv(idcoloroffset,1,offsetcol);
   {
      /* [yabause] CCRTMD: alpha of the image under the sprites per sprite priority, and which alphas are colour calculation */
      float ccrt[8], cchi[8], lca;
      YglSpriteCcUniforms(ccrt, cchi, &lca);
      glUniform4fv(idccrt0, 1, ccrt);
      glUniform4fv(idccrt1, 1, ccrt + 4);
      glUniform4fv(idcchi0, 1, cchi);
      glUniform4fv(idcchi1, 1, cchi + 4);
   }
   glEnableVertexAttribArray(prg->vertexp);
   glEnableVertexAttribArray(prg->texcoordp);
   _Ygl->renderfb.mtxModelView = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF], (const GLchar *)"u_mvpMatrix");
}

/*------------------------------------------------------------------------------------
*  VDP2 Draw Frame buffer Operation( with Line color insert )
* ----------------------------------------------------------------------------------*/
static int idvdp1FrameBuffer_linecolor;
static int idfrom_linecolor;
static int idto_linecolor;
static int idcoloroffset_linecolor;
static int id_fblinecol_s_line;
static int id_fblinecol_emu_height;
static int id_fblinecol_vheight;
static int id_fblinecol_cchi0 = -1;   /* [yabause] */
static int id_fblinecol_cchi1 = -1;
static int id_fblinecol_lcalpha = -1;

const GLchar * pYglprg_vdp2_drawfb_linecolor_v[] = { Yglprg_vdp1_drawfb_v, NULL };

#if defined(YGL_REAL_GL)
const GLchar Yglprg_vdp2_drawfb_linecolor_f[] =
#if defined(_OGLES3_)
"#version 300 es \n"
#else
"#version 330 \n"
#endif
"precision highp float;                             \n"
"in vec2 v_texcoord;                             \n"
"uniform sampler2D s_vdp1FrameBuffer;                 \n"
"uniform float u_from;                                  \n"
"uniform float u_to;                                    \n"
"uniform vec4 u_coloroffset;                            \n"
"uniform float u_emu_height;    \n"
"uniform sampler2D s_line;                        \n"
"uniform float u_vheight; \n"
"uniform vec4 u_cchi0; \n"
"uniform vec4 u_cchi1; \n"
"uniform float u_lcalpha; \n"
"out vec4 fragColor;            \n"
"void main()                                          \n"
"{                                                    \n"
"  vec2 addr = v_texcoord;                         \n"
"  highp vec4 fbColor = texture(s_vdp1FrameBuffer,addr);  \n"
"  int additional = int(fbColor.a * 255.0);           \n"
"  highp float alpha = float((additional/8)*8)/255.0;  \n"
"  highp float depth = (float(additional&0x07)/10.0) + 0.05; \n"
"  if( depth < u_from || depth > u_to ){ discard;return;} \n"
"  ivec2 linepos; \n "
"  linepos.y = 0; \n "
"  linepos.x = int((u_vheight - gl_FragCoord.y) * u_emu_height);\n"
"  vec4 lncol = texelFetch( s_line, linepos,0 );      \n"
"  if( alpha > 0.0){ \n"
"     fragColor = fbColor;                            \n"
/* [yabause] only dots with colour calculation (alpha of one of the sprite ratios) are mixed with the line colour
   screen, at their ratio or with CCRTMD at the one of the line colour screen. The line colour was added always. */
"     float hi = float(additional / 8);\n"
"     if (any(equal(vec4(hi), u_cchi0)) || any(equal(vec4(hi), u_cchi1))) {\n"
"        float a = (u_lcalpha >= 0.0) ? u_lcalpha : alpha + 7.0/255.0;\n"
"        fragColor.rgb = fbColor.rgb * a + lncol.rgb * (1.0 - a);\n"
"     }\n"
"     fragColor += u_coloroffset;  \n"
"     fragColor.a = 1.0; \n"
"     gl_FragDepth =  (depth+1.0)/2.0;\n"
"  } else { \n"
"     discard;\n"
"  }\n"
"}                                                    \n";
#else
const GLchar Yglprg_vdp2_drawfb_linecolor_f[] = YGLM_HLSL_DRAWFB_LINECOLOR_F;
#endif

const GLchar * pYglprg_vdp2_drawfb_linecolor_f[] = { Yglprg_vdp2_drawfb_linecolor_f, NULL };

void Ygl_uniformVDP2DrawFramebuffer_linecolor(void * p, float from, float to, float * offsetcol)
{
  YglProgram * prg;
  prg = p;

  glUseProgram(_prgid[PG_VDP2_DRAWFRAMEBUFF_LINECOLOR]);
  glUniform1i(idvdp1FrameBuffer_linecolor, 0);
  glActiveTexture(GL_TEXTURE0);
  glUniform1f(idfrom_linecolor, from);
  glUniform1f(idto_linecolor, to);
  glUniform4fv(idcoloroffset_linecolor, 1, offsetcol);
  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);

  glUniform1i(id_fblinecol_s_line, 1);
  glUniform1f(id_fblinecol_emu_height, (float)_Ygl->rheight/(float)_Ygl->height);
  glUniform1f(id_fblinecol_vheight, (float)_Ygl->height);
  {
    /* [yabause] sprites with colour calculation are mixed with the line colour screen (YglSpriteCcUniforms) */
    float ccrt[8], cchi[8], lca;
    YglSpriteCcUniforms(ccrt, cchi, &lca);
    glUniform4fv(id_fblinecol_cchi0, 1, cchi);
    glUniform4fv(id_fblinecol_cchi1, 1, cchi + 4);
    glUniform1f(id_fblinecol_lcalpha, lca);
  }
  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, _Ygl->lincolor_tex);
  glActiveTexture(GL_TEXTURE0);
  glDisable(GL_BLEND);
  _Ygl->renderfb.mtxModelView = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF_LINECOLOR], (const GLchar *)"u_mvpMatrix");

}

#if defined(YGL_REAL_GL)
const GLchar Yglprg_vdp2_drawfb_addcolor_f[] =
#if defined(_OGLES3_)
"#version 300 es \n"
#else
"#version 330 \n"
#endif
"precision highp float;\n"
"in vec2 v_texcoord;\n"
"uniform sampler2D s_vdp1FrameBuffer;\n"
"uniform float u_from;\n"
"uniform float u_to;\n"
"uniform vec4 u_coloroffset;\n"
"out vec4 fragColor;\n"
"void main()\n"
"{\n"
"  vec2 addr = v_texcoord;\n"
"  highp vec4 fbColor = texture(s_vdp1FrameBuffer,addr);\n"
"  int additional = int(fbColor.a * 255.0);\n"
"  highp float alpha = float((additional/8)*8)/255.0;\n"
"  highp float depth = (float(additional&0x07)/10.0) + 0.05;\n"
"  if( depth < u_from || depth > u_to ){ discard;return;}\n"
"  if( alpha <= 0.0){\n"
"     discard;\n"
"  }else if( alpha >= 0.75){\n"
"     fragColor = fbColor;\n"
"     fragColor += u_coloroffset;  \n"
"     fragColor.a = 0.0;\n"
"     gl_FragDepth =  (depth+1.0)/2.0;\n"
"  }else{\n"
"     fragColor = fbColor;\n"
"     fragColor += u_coloroffset;\n"
"     fragColor.a = 1.0;\n"
"     gl_FragDepth =  (depth+1.0)/2.0;\n"
"  }\n " 
"}\n";
#else
const GLchar Yglprg_vdp2_drawfb_addcolor_f[] = YGLM_HLSL_DRAWFB_ADDCOLOR_F;
#endif

const GLchar * pYglprg_vdp2_drawfb_addcolor_f[] = { Yglprg_vdp2_drawfb_addcolor_f, NULL };

/*------------------------------------------------------------------------------------
*  VDP2 Draw Frame buffer Operation( with add color operation )
* ----------------------------------------------------------------------------------*/
static int idvdp1FrameBuffer_addcolor;
static int idfrom_addcolor;
static int idto_addcolor;
static int idcoloroffset_addcolor;

int Ygl_uniformVDP2DrawFramebuffer_addcolor(void * p, float from, float to, float * offsetcol)
{
	YglProgram * prg;
	prg = p;

	glUseProgram(_prgid[PG_VDP2_DRAWFRAMEBUFF_ADDCOLOR]);
	glUniform1i(idvdp1FrameBuffer_addcolor, 0);
	glActiveTexture(GL_TEXTURE0);
	glUniform1f(idfrom_addcolor, from);
	glUniform1f(idto_addcolor, to);
	glUniform4fv(idcoloroffset_addcolor, 1, offsetcol);
	glEnableVertexAttribArray(0);
	glEnableVertexAttribArray(1);
	_Ygl->renderfb.mtxModelView = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF_ADDCOLOR], (const GLchar *)"u_mvpMatrix");

	glBlendFunc(GL_ONE, GL_SRC_ALPHA);

   return 0;
}

int Ygl_cleanupVDP2DrawFramebuffer_addcolor(void * p){
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

   return 0;
}

/*------------------------------------------------------------------------------------
 *  VDP2 Add Blend operaiotn
 * ----------------------------------------------------------------------------------*/
int Ygl_uniformAddBlend(void * p )
{
   /* [yabause] PG_VDP2_ADDBLEND runs the program of PG_NORMAL (_prgid alias) but only set the blend: the
      colour offset uniform kept the value of the last PG_NORMAL draw, which is no emulated state. Burning
      Rangers fades its Sonic Team logo (NBG1, a PG_NORMAL bitmap) with colour offset -256 and draws no
      other PG_NORMAL layer afterwards, so the fire of its rooms and the lights of the wings (NBG1, colour
      calculation add, offset 0) were added as black for the rest of the session, loaded states included.
      Each add layer now uploads its own colour offset, as Ygl_uniformNormal does. */
   Ygl_uniformNormal(p);
   glBlendFunc(GL_ONE,GL_ONE);
   return 0;
}

int Ygl_cleanupAddBlend(void * p )
{
   glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
   return 0;
}


/*------------------------------------------------------------------------------------
*  11.3 Line Color Insertion
* ----------------------------------------------------------------------------------*/
const GLchar * pYglprg_linecol_v[] = { Yglprg_normal_v, NULL };

#if defined(YGL_REAL_GL)
const GLchar Yglprg_linecol_f[] =
#if defined(_OGLES3_)
"#version 300 es \n"
#else
"#version 330 \n"
#endif
"precision highp float;                            \n"
"in highp vec4 v_texcoord;                            \n"
"uniform vec4 u_color_offset;    \n"
"uniform float u_emu_height;    \n"
"uniform float u_vheight; \n"
"uniform float u_lcadd; \n"
"uniform sampler2D s_texture;                        \n"
"uniform sampler2D s_line;                        \n"
"out vec4 fragColor;            \n"
"void main()                                         \n"
"{                                                   \n"
"  ivec2 addr; \n"
"  addr.x = int(v_texcoord.x);                        \n"
"  addr.y = int(v_texcoord.y);                        \n"
"  ivec2 linepos; \n "
"  linepos.y = 0; \n "
"  linepos.x = int( (u_vheight-gl_FragCoord.y) * u_emu_height);\n"
"  vec4 txcol = texelFetch( s_texture, addr,0 );      \n"
"  vec4 lncol = texelFetch( s_line, linepos,0 );      \n"
"  if(txcol.a > 0.0){\n                                 "
/* [yabause] the line colour screen is the second image of the colour calculation (only layers with colour
   calculation use this program, vidogl.c): mixed at the alpha of the layer, or added (CCMD). It was added always. */
"     if (u_lcadd > 0.5) fragColor = txcol + lncol;\n"
"     else fragColor = vec4(txcol.rgb * txcol.a + lncol.rgb * (1.0 - txcol.a), 1.0);\n"
"     fragColor += u_color_offset;\n"
"     fragColor.a = 1.0;\n                             "
"  }else{ \n                                            "
"     discard;\n                                      "
"  }                                                   \n"
"}                                                   \n";
#else
const GLchar Yglprg_linecol_f[] = YGLM_HLSL_LINECOL_F;
#endif
const GLchar * pYglprg_linecol_f[] = { Yglprg_linecol_f, NULL };
static int id_linecol_s_texture = -1;
static int id_linecol_s_line = -1;
static int id_linecol_color_offset = -1;
static int id_linecol_emu_height = -1;
static int id_linecol_vheight = -1;
static int id_linecol_lcadd = -1;

int Ygl_uniformLinecolorInsert(void * p)
{

  YglProgram * prg;
  prg = p;
  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);
  glUniform1i(id_linecol_s_texture, 0);
  glUniform1i(id_linecol_s_line, 1);
  glUniform4fv(id_linecol_color_offset, 1, prg->color_offset_val);
  glUniform1f(id_linecol_emu_height, (float)_Ygl->rheight / (float)_Ygl->height);
  glUniform1f(id_linecol_vheight, (float)_Ygl->height);
  glUniform1f(id_linecol_lcadd, (Vdp2Regs->CCCTL & 0x100) ? 1.0f : 0.0f);   /* [yabause] colour calculation "add" (CCMD) */

  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, _Ygl->lincolor_tex);

  glActiveTexture(GL_TEXTURE0);

  glDisable(GL_BLEND);

  return 0;
}

int Ygl_cleanupLinecolorInsert(void * p)
{
  YglProgram * prg;
  prg = p;
  
  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, 0);
  glActiveTexture(GL_TEXTURE0);
  glEnable(GL_BLEND);

  return 0;
}


/*------------------------------------------------------------------------------------
 *  [yabause] NBG layer in cell mode decoded on the GPU (yglshaderes_hlsl.h)
 * ----------------------------------------------------------------------------------*/
#if defined(YGL_REAL_GL)
const GLchar Yglprg_nbgcell_f[] = YGLM_GLSL_NBGCELL_F;
#else
const GLchar Yglprg_nbgcell_f[] = YGLM_HLSL_NBGCELL_F;
#endif
const GLchar * pYglprg_nbgcell_f[] = { Yglprg_nbgcell_f, NULL };
static int id_nbg_s_vram = -1;
static int id_nbg_s_pal = -1;
static int id_nbg_color_offset = -1;
static int id_nbg_p[7] = { -1, -1, -1, -1, -1, -1, -1 };

int Ygl_uniformNbgCell(void * p)
{
   YglProgram * prg = p;
   int i;
   glEnableVertexAttribArray(prg->vertexp);
   glEnableVertexAttribArray(prg->texcoordp);
   glUniform1i(id_nbg_s_vram, 0);
   glUniform1i(id_nbg_s_pal, 1);
   glUniform4fv(id_nbg_color_offset, 1, prg->color_offset_val);
   for (i = 0; i < 7; i++)
      glUniform4fv(id_nbg_p[i], 1, &prg->nbg[i * 4]);
   if (prg->nbg[30] > 0.5f)
      glBlendFunc(GL_ONE, GL_ONE);   /* [yabause] colour calculation "add" (vidogl.c YglNbgGpu, as PG_VDP2_ADDBLEND) */
   glActiveTexture(GL_TEXTURE0);
   glBindTexture(GL_TEXTURE_2D, _Ygl->vdp2ram_tex);
   glActiveTexture(GL_TEXTURE1);
   glBindTexture(GL_TEXTURE_2D, _Ygl->vdp2pal_tex);
   glActiveTexture(GL_TEXTURE0);
   return 0;
}

/* [yabause] rotation screen in cell mode on the GPU (u_p0..u_p5 + u_r0..u_r9) */
#if defined(YGL_REAL_GL)
const GLchar Yglprg_rbgcell_f[] = YGLM_GLSL_RBGCELL_F;
#else
const GLchar Yglprg_rbgcell_f[] = YGLM_HLSL_RBGCELL_F;
#endif
const GLchar * pYglprg_rbgcell_f[] = { Yglprg_rbgcell_f, NULL };
static int id_rbg_s_vram = -1;
static int id_rbg_s_pal = -1;
static int id_rbg_color_offset = -1;
#define YGLM_RBG_NUNI 27   /* [yabause] u_p0..u_p5, u_r0..u_r9, u_b0..u_b7, u_l0..u_l2 (nbg[0..107]) */
static int id_rbg_p[YGLM_RBG_NUNI];
int yglm_rbg_gpu_ok = 0;   /* PG_VDP2_RBGCELL compiled */

int Ygl_uniformRbgCell(void * p)
{
   YglProgram * prg = p;
   int i;
   glEnableVertexAttribArray(prg->vertexp);
   glEnableVertexAttribArray(prg->texcoordp);
   glUniform1i(id_rbg_s_vram, 0);
   glUniform1i(id_rbg_s_pal, 1);
   glUniform4fv(id_rbg_color_offset, 1, prg->color_offset_val);
   for (i = 0; i < YGLM_RBG_NUNI; i++)
      glUniform4fv(id_rbg_p[i], 1, &prg->nbg[i * 4]);
   if (prg->nbg[101] > 0.5f)
      glBlendFunc(GL_ONE, GL_ONE);   /* [yabause] colour calculation "add" (as PG_VDP2_ADDBLEND) */
   glActiveTexture(GL_TEXTURE0);
   glBindTexture(GL_TEXTURE_2D, _Ygl->vdp2ram_tex);
   glActiveTexture(GL_TEXTURE1);
   glBindTexture(GL_TEXTURE_2D, _Ygl->vdp2pal_tex);
   glActiveTexture(GL_TEXTURE0);
   return 0;
}

int Ygl_cleanupNbgCell(void * p);
int Ygl_cleanupRbgCell(void * p)
{
   YglProgram * prg = p;
   if (prg->nbg[101] > 0.5f)
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);   /* as Ygl_cleanupAddBlend */
   return Ygl_cleanupNbgCell(p);
}

int Ygl_cleanupNbgCell(void * p)
{
   YglProgram * prg = p;
   if (prg->prgid == PG_VDP2_NBGCELL && prg->nbg[30] > 0.5f)
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);   /* [yabause] as Ygl_cleanupAddBlend */
   /* the other programs sample the texture atlas on unit 0 */
   glActiveTexture(GL_TEXTURE1);
   glBindTexture(GL_TEXTURE_2D, 0);
   glActiveTexture(GL_TEXTURE0);
   glBindTexture(GL_TEXTURE_2D, _Ygl->texture);
   return 0;
}

int YglGetProgramId( int prg )
{
   return _prgid[prg];
}

int YglInitShader( int id, const GLchar * vertex[], const GLchar * frag[] )
{
    GLint compiled,linked;
    GLuint vshader;
    GLuint fshader;

   _prgid[id] = glCreateProgram();
    if (_prgid[id] == 0 ) return -1;

    vshader = glCreateShader(GL_VERTEX_SHADER);
    fshader = glCreateShader(GL_FRAGMENT_SHADER);

    glShaderSource(vshader, 1, vertex, NULL);
    glCompileShader(vshader);
    glGetShaderiv(vshader, GL_COMPILE_STATUS, &compiled);
    if (compiled == GL_FALSE) {
       YGLLOG( "Compile error in vertex shader.\n");
       Ygl_printShaderError(vshader);
       _prgid[id] = 0;
       return -1;
    }

    glShaderSource(fshader, 1,frag, NULL);
    glCompileShader(fshader);
    glGetShaderiv(fshader, GL_COMPILE_STATUS, &compiled);
    if (compiled == GL_FALSE) {
       YGLLOG( "Compile error in fragment shader.\n");
       Ygl_printShaderError(fshader);
       _prgid[id] = 0;
       return -1;
     }

    glAttachShader(_prgid[id], vshader);
    glAttachShader(_prgid[id], fshader);
    glLinkProgram(_prgid[id]);
    glGetProgramiv(_prgid[id], GL_LINK_STATUS, &linked);
    if (linked == GL_FALSE) {
       YGLLOG("Link error..\n");
       Ygl_printShaderError(_prgid[id]);
       _prgid[id] = 0;
       return -1;
    }
    return 0;
}

int YglProgramInit()
{
   YGLLOG("PG_NORMAL\n");
   //
   if( YglInitShader( PG_NORMAL, pYglprg_normal_v, pYglprg_normal_f ) != 0 )
      return -1;

    id_normal_s_texture = glGetUniformLocation(_prgid[PG_NORMAL], (const GLchar *)"s_texture");
   //

   _prgid[PG_VFP1_ENDUSERCLIP] = _prgid[PG_NORMAL];
   _prgid[PG_VDP2_ADDBLEND] = _prgid[PG_NORMAL];

   YGLLOG("PG_VDP1_NORMAL\n");
   //
   if( YglInitShader( PG_VDP1_NORMAL, pYglprg_vdp1_normal_v, pYglprg_vdp1_normal_f ) != 0 )
      return -1;

   id_vdp1_normal_s_texture = glGetUniformLocation(_prgid[PG_VDP1_NORMAL], (const GLchar *)"s_texture");


   YGLLOG("PG_VFP1_GOURAUDSAHDING\n");

   //
   yglm_v1gpu_ok = 1;
   if( YglInitShader( PG_VFP1_GOURAUDSAHDING, pYglprg_vdp1_gouraudshading_v, pYglprg_vdp1_gouraudshading_f ) != 0 )
   {
      yglm_v1gpu_ok = 0;   /* [yabause] GPU decode rejected: textures from the atlas only */
      YuiMsg("[ygl] VDP1 GPU texture shader rejected (gouraud): VDP1 textures decoded on the CPU\n");
      if (YglInitShader(PG_VFP1_GOURAUDSAHDING, pYglprg_vdp1_gouraudshading_v, pYglprg_vdp1_gouraudshading_f_atlas) != 0)
         return -1;
   }

   id_vdp1_normal_s_sprite = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING], (const GLchar *)"u_sprite");
   id_v1ram_g = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING], (const GLchar *)"s_v1ram");
   id_v1pal_g = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING], (const GLchar *)"s_v1pal");

   YGLLOG("PG_VDP2_DRAWFRAMEBUFF --START--\n");

   //
   if( YglInitShader( PG_VDP2_DRAWFRAMEBUFF, pYglprg_vdp2_drawfb_v, pYglprg_vdp2_drawfb_f ) != 0 )
      return -1;

   YGLLOG("PG_VDP2_DRAWFRAMEBUFF --END--\n");

   idvdp1FrameBuffer = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF], (const GLchar *)"s_vdp1FrameBuffer");
   idfrom = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF], (const GLchar *)"u_from");
   idto   = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF], (const GLchar *)"u_to");
   idcoloroffset = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF], (const GLchar *)"u_coloroffset");
   idccrt0 = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF], (const GLchar *)"u_ccrt0");   /* [yabause] */
   idccrt1 = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF], (const GLchar *)"u_ccrt1");
   idcchi0 = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF], (const GLchar *)"u_cchi0");
   idcchi1 = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF], (const GLchar *)"u_cchi1");



   _Ygl->renderfb.prgid=_prgid[PG_VDP2_DRAWFRAMEBUFF];
   _Ygl->renderfb.setupUniform    = Ygl_uniformNormal;
   _Ygl->renderfb.cleanupUniform  = Ygl_cleanupNormal;
   _Ygl->renderfb.vertexp         = glGetAttribLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF],(const GLchar *)"a_position");
   _Ygl->renderfb.texcoordp       = glGetAttribLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF],(const GLchar *)"a_texcoord");
   _Ygl->renderfb.mtxModelView    = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF],(const GLchar *)"u_mvpMatrix");

   YGLLOG("PG_VFP1_HALFTRANS\n");

   //
   if( YglInitShader( PG_VFP1_HALFTRANS, pYglprg_vdp1_halftrans_v, pYglprg_vdp1_halftrans_f ) != 0 )
      return -1;

   id_hf_sprite = glGetUniformLocation(_prgid[PG_VFP1_HALFTRANS], (const GLchar *)"u_sprite");
   id_hf_fbo = glGetUniformLocation(_prgid[PG_VFP1_HALFTRANS], (const GLchar *)"u_fbo");
   id_hf_fbowidth = glGetUniformLocation(_prgid[PG_VFP1_HALFTRANS], (const GLchar *)"u_fbowidth");
   id_hf_fboheight = glGetUniformLocation(_prgid[PG_VFP1_HALFTRANS], (const GLchar *)"u_fbohegiht");

   YGLLOG("PG_VFP1_GOURAUDSAHDING_HALFTRANS\n");

   if( YglInitShader( PG_VFP1_GOURAUDSAHDING_HALFTRANS, pYglprg_vdp1_gouraudshading_hf_v, pYglprg_vdp1_gouraudshading_hf_f ) != 0 )
   {
      yglm_v1gpu_ok = 0;   /* [yabause] */
      YuiMsg("[ygl] VDP1 GPU texture shader rejected (half transparency): VDP1 textures decoded on the CPU\n");
      if (YglInitShader(PG_VFP1_GOURAUDSAHDING_HALFTRANS, pYglprg_vdp1_gouraudshading_hf_v, pYglprg_vdp1_gouraudshading_hf_f_atlas) != 0)
         return -1;
   }

   id_sprite = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING_HALFTRANS], (const GLchar *)"u_sprite");
   id_fbo = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING_HALFTRANS], (const GLchar *)"u_fbo");
   id_v1ram_h = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING_HALFTRANS], (const GLchar *)"s_v1ram");
   id_v1pal_h = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING_HALFTRANS], (const GLchar *)"s_v1pal");
   id_fbowidth = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING_HALFTRANS], (const GLchar *)"u_fbowidth");
   id_fboheight = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING_HALFTRANS], (const GLchar *)"u_fbohegiht");

   /* [yabause] shadow of the VDP1. Sprites decoded on the GPU read no atlas, so the decoding version
      is needed when they are on; if the program does not compile, shadows are drawn as before */
   YGLLOG("PG_VFP1_GOURAUDSAHDING_SHADOW\n");
   yglm_v1shadow_ok = (YglInitShader(PG_VFP1_GOURAUDSAHDING_SHADOW, pYglprg_vdp1_gouraudshading_hf_v,
                                     yglm_v1gpu_ok ? pYglprg_vdp1_shadow_f : pYglprg_vdp1_shadow_f_atlas) == 0);
   if (!yglm_v1shadow_ok)
      YuiMsg("[ygl] VDP1 shadow shader rejected: shadow sprites drawn as normal sprites\n");
   else
   {
      id_sh_sprite = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING_SHADOW], (const GLchar *)"u_sprite");
      id_sh_fbo = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING_SHADOW], (const GLchar *)"u_fbo");
      id_v1ram_s = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING_SHADOW], (const GLchar *)"s_v1ram");
      id_v1pal_s = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING_SHADOW], (const GLchar *)"s_v1pal");
      id_sh_fbowidth = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING_SHADOW], (const GLchar *)"u_fbowidth");
      id_sh_fboheight = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING_SHADOW], (const GLchar *)"u_fbohegiht");
   }

   YGLLOG("PG_WINDOW\n");
   //
   if( YglInitShader( PG_WINDOW, pYglprg_window_v, pYglprg_window_f ) != 0 )
      return -1;

   _Ygl->windowpg.prgid=_prgid[PG_WINDOW];
   _Ygl->windowpg.setupUniform    = Ygl_uniformNormal;
   _Ygl->windowpg.cleanupUniform  = Ygl_cleanupNormal;
   _Ygl->windowpg.vertexp         = glGetAttribLocation(_prgid[PG_WINDOW],(const GLchar *)"a_position");
   _Ygl->windowpg.mtxModelView    = glGetUniformLocation(_prgid[PG_WINDOW],(const GLchar *)"u_mvpMatrix");

   _prgid[PG_VFP1_STARTUSERCLIP] = _prgid[PG_WINDOW];

   YGLLOG("PG_LINECOLOR_INSERT\n");
   //
   if (YglInitShader(PG_LINECOLOR_INSERT, pYglprg_linecol_v, pYglprg_linecol_f) != 0)
     return -1;

   id_linecol_s_texture = glGetUniformLocation(_prgid[PG_LINECOLOR_INSERT], (const GLchar *)"s_texture");
   id_linecol_s_line = glGetUniformLocation(_prgid[PG_LINECOLOR_INSERT], (const GLchar *)"s_line");
   id_linecol_color_offset = glGetUniformLocation(_prgid[PG_LINECOLOR_INSERT], (const GLchar *)"u_color_offset");
   id_linecol_emu_height =   glGetUniformLocation(_prgid[PG_LINECOLOR_INSERT], (const GLchar *)"u_emu_height");
   id_linecol_vheight = glGetUniformLocation(_prgid[PG_LINECOLOR_INSERT], (const GLchar *)"u_vheight");
   id_linecol_lcadd = glGetUniformLocation(_prgid[PG_LINECOLOR_INSERT], (const GLchar *)"u_lcadd");   /* [yabause] */

   //
   if (YglInitShader(PG_VDP2_DRAWFRAMEBUFF_LINECOLOR, pYglprg_vdp2_drawfb_linecolor_v, pYglprg_vdp2_drawfb_linecolor_f) != 0)
     return -1;

   idvdp1FrameBuffer_linecolor = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF_LINECOLOR], (const GLchar *)"s_vdp1FrameBuffer");;
   idfrom_linecolor = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF_LINECOLOR], (const GLchar *)"u_from");
   idto_linecolor = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF_LINECOLOR], (const GLchar *)"u_to");
   idcoloroffset_linecolor = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF_LINECOLOR], (const GLchar *)"u_coloroffset");
   id_fblinecol_s_line = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF_LINECOLOR], (const GLchar *)"s_line");
   id_fblinecol_emu_height = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF_LINECOLOR], (const GLchar *)"u_emu_height");
   id_fblinecol_vheight = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF_LINECOLOR], (const GLchar *)"u_vheight");   /* [yabause] was read from PG_LINECOLOR_INSERT */
   id_fblinecol_cchi0 = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF_LINECOLOR], (const GLchar *)"u_cchi0");   /* [yabause] */
   id_fblinecol_cchi1 = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF_LINECOLOR], (const GLchar *)"u_cchi1");
   id_fblinecol_lcalpha = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF_LINECOLOR], (const GLchar *)"u_lcalpha");

   //
   if (YglInitShader(PG_VDP2_DRAWFRAMEBUFF_ADDCOLOR, pYglprg_vdp2_drawfb_v, pYglprg_vdp2_drawfb_addcolor_f) != 0)
	   return -1;

   idvdp1FrameBuffer_addcolor = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF_ADDCOLOR], (const GLchar *)"s_vdp1FrameBuffer");;
   idfrom_addcolor = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF_ADDCOLOR], (const GLchar *)"u_from");
   idto_addcolor = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF_ADDCOLOR], (const GLchar *)"u_to");
   idcoloroffset_addcolor = glGetUniformLocation(_prgid[PG_VDP2_DRAWFRAMEBUFF_ADDCOLOR], (const GLchar *)"u_coloroffset");

   /* [yabause] NBG in cell mode on the GPU */
   if (YglInitShader(PG_VDP2_NBGCELL, pYglprg_normal_v, pYglprg_nbgcell_f) != 0)
      return -1;
   id_nbg_s_vram = glGetUniformLocation(_prgid[PG_VDP2_NBGCELL], (const GLchar *)"s_vram");
   id_nbg_s_pal = glGetUniformLocation(_prgid[PG_VDP2_NBGCELL], (const GLchar *)"s_pal");
   id_nbg_color_offset = glGetUniformLocation(_prgid[PG_VDP2_NBGCELL], (const GLchar *)"u_color_offset");
   id_nbg_p[0] = glGetUniformLocation(_prgid[PG_VDP2_NBGCELL], (const GLchar *)"u_p0");
   id_nbg_p[1] = glGetUniformLocation(_prgid[PG_VDP2_NBGCELL], (const GLchar *)"u_p1");
   id_nbg_p[2] = glGetUniformLocation(_prgid[PG_VDP2_NBGCELL], (const GLchar *)"u_p2");
   id_nbg_p[3] = glGetUniformLocation(_prgid[PG_VDP2_NBGCELL], (const GLchar *)"u_p3");
   id_nbg_p[4] = glGetUniformLocation(_prgid[PG_VDP2_NBGCELL], (const GLchar *)"u_p4");
   id_nbg_p[5] = glGetUniformLocation(_prgid[PG_VDP2_NBGCELL], (const GLchar *)"u_p5");
   id_nbg_p[6] = glGetUniformLocation(_prgid[PG_VDP2_NBGCELL], (const GLchar *)"u_p6");
   yglm_rbg_gpu_ok = 0;
   if (YglInitShader(PG_VDP2_RBGCELL, pYglprg_normal_v, pYglprg_rbgcell_f) != 0)
      yglm_rbg_gpu_ok = 0;   /* not fatal: the rotation screens stay on the CPU */
   else
   {
      yglm_rbg_gpu_ok = 1;
   id_rbg_s_vram = glGetUniformLocation(_prgid[PG_VDP2_RBGCELL], (const GLchar *)"s_vram");
   id_rbg_s_pal = glGetUniformLocation(_prgid[PG_VDP2_RBGCELL], (const GLchar *)"s_pal");
   id_rbg_color_offset = glGetUniformLocation(_prgid[PG_VDP2_RBGCELL], (const GLchar *)"u_color_offset");
   {
      static const char * const rn[YGLM_RBG_NUNI] = { "u_p0", "u_p1", "u_p2", "u_p3", "u_p4", "u_p5",
         "u_r0", "u_r1", "u_r2", "u_r3", "u_r4", "u_r5", "u_r6", "u_r7", "u_r8", "u_r9",
         "u_b0", "u_b1", "u_b2", "u_b3", "u_b4", "u_b5", "u_b6", "u_b7", "u_l0", "u_l1", "u_l2" };
      int k;
      for (k = 0; k < YGLM_RBG_NUNI; k++)
         id_rbg_p[k] = glGetUniformLocation(_prgid[PG_VDP2_RBGCELL], (const GLchar *)rn[k]);
   }
   }

   return 0;
}



int YglProgramChange( YglLevel * level, int prgid )
{
   YglProgram* tmp;
   YglProgram* current;
#if  USEVBO
   int maxsize;
#endif

   level->prgcurrent++;

   if( level->prgcurrent >= level->prgcount)
   {
      /* [yabause] the array grew one entry at a time with malloc + memcpy and the old one was never
         freed: with many program changes per frame (VDP1 in Sega Rally) that is O(n^2) memory, the
         32-bit process ran out of it, malloc returned NULL and prgcurrent was left past the end
         (0xBAADF00D programs, crash in YglGetProgram/YglCachedQuadOffset).  Now: realloc with a
         doubling capacity, the new entries zeroed. */
      if( level->prgcount >= level->prgcapacity )
      {
         int cap = (level->prgcapacity < 16) ? 16 : level->prgcapacity * 2;
         tmp = (YglProgram*)realloc(level->prg, sizeof(YglProgram)*cap);
         if( tmp == NULL ) { level->prgcurrent--; return -1; }
         memset(tmp + level->prgcount, 0, sizeof(YglProgram)*(cap - level->prgcount));
         level->prg = tmp;
         level->prgcapacity = cap;
      }
      level->prgcount++;

      level->prg[level->prgcurrent].currentQuad = 0;
#if  USEVBO
       level->prg[level->prgcurrent].maxQuad = 14692;
      maxsize = level->prg[level->prgcurrent].maxQuad;
      if( YglGetVertexBuffer(maxsize,
                             (void**)&level->prg[level->prgcurrent].quads,
                             (void**)&level->prg[level->prgcurrent].textcoords,
                             (void**)&level->prg[level->prgcurrent].vertexAttribute  ) != 0 ) {
          return -1;
      }
      if( level->prg[level->prgcurrent].quads == 0 )
      {
          int a=0;
      }
#else
      level->prg[level->prgcurrent].maxQuad = 12*64;
      if ((level->prg[level->prgcurrent].quads = (float *) malloc(level->prg[level->prgcurrent].maxQuad * sizeof(float))) == NULL)
         { level->prgcount--; level->prgcurrent--; return -1; }

      if ((level->prg[level->prgcurrent].textcoords = (float *) malloc(level->prg[level->prgcurrent].maxQuad * sizeof(float) * 2)) == NULL)
         { level->prgcount--; level->prgcurrent--; return -1; }

       if ((level->prg[level->prgcurrent].vertexAttribute2 = (float *) calloc(level->prg[level->prgcurrent].maxQuad * 2, sizeof(float))) == NULL)
         { level->prgcount--; level->prgcurrent--; return -1; }
       if ((level->prg[level->prgcurrent].vertexAttribute = (float *) malloc(level->prg[level->prgcurrent].maxQuad * sizeof(float)*2)) == NULL)
         { level->prgcount--; level->prgcurrent--; return -1; }
#endif
   }

   current = &level->prg[level->prgcurrent];
   level->prg[level->prgcurrent].prgid=prgid;
   level->prg[level->prgcurrent].prg=_prgid[prgid];
   level->prg[level->prgcurrent].vaid = 0;

   if( prgid == PG_NORMAL )
   {
      current->setupUniform    = Ygl_uniformNormal;
      current->cleanupUniform  = Ygl_cleanupNormal;
      current->vertexp = 0;
      current->texcoordp = 1;
      current->mtxModelView    = glGetUniformLocation(_prgid[PG_NORMAL],(const GLchar *)"u_mvpMatrix");
      current->mtxTexture      = glGetUniformLocation(_prgid[PG_NORMAL],(const GLchar *)"u_texMatrix");
      current->color_offset    = glGetUniformLocation(_prgid[PG_NORMAL], (const GLchar *)"u_color_offset");
      current->tex0 = glGetUniformLocation(_prgid[PG_NORMAL], (const GLchar *)"s_texture");

   }else if( prgid == PG_VDP1_NORMAL )
   {
      current->setupUniform    = Ygl_uniformVdp1Normal;
      current->cleanupUniform  = Ygl_cleanupVdp1Normal;
      current->vertexp = 0;
      current->texcoordp = 1;
      current->mtxModelView    = glGetUniformLocation(_prgid[PG_VDP1_NORMAL],(const GLchar *)"u_mvpMatrix");
      current->mtxTexture      = glGetUniformLocation(_prgid[PG_VDP1_NORMAL],(const GLchar *)"u_texMatrix");
      current->tex0 = glGetUniformLocation(_prgid[PG_VDP1_NORMAL], (const GLchar *)"s_texture");

   }else if( prgid == PG_VFP1_GOURAUDSAHDING )
   {
      level->prg[level->prgcurrent].setupUniform = Ygl_uniformGlowShading;
      level->prg[level->prgcurrent].cleanupUniform = Ygl_cleanupGlowShading;
      current->vertexp = 0; 
      current->texcoordp = 1; 
      level->prg[level->prgcurrent].vaid = 2;
      current->mtxModelView    = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING],(const GLchar *)"u_mvpMatrix");
      current->mtxTexture      = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING],(const GLchar *)"u_texMatrix");
      current->tex0 = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING], (const GLchar *)"s_texture");
   }
   else if( prgid == PG_VFP1_STARTUSERCLIP )
   {
      level->prg[level->prgcurrent].setupUniform = Ygl_uniformStartUserClip;
      level->prg[level->prgcurrent].cleanupUniform = Ygl_cleanupStartUserClip;
      current->vertexp         = 0;
      current->texcoordp       = -1;
      current->mtxModelView    = glGetUniformLocation(_prgid[PG_WINDOW],(const GLchar *)"u_mvpMatrix");
      current->mtxTexture      = -1; //glGetUniformLocation(_prgid[PG_NORMAL],(const GLchar *)"u_texMatrix");
      
   }
   else if( prgid == PG_VFP1_ENDUSERCLIP )
   {
      level->prg[level->prgcurrent].setupUniform = Ygl_uniformEndUserClip;
      level->prg[level->prgcurrent].cleanupUniform = Ygl_cleanupEndUserClip;
      current->vertexp = 0;
      current->texcoordp = 1;
      current->mtxModelView    = glGetUniformLocation(_prgid[PG_NORMAL],(const GLchar *)"u_mvpMatrix");
      current->mtxTexture      = glGetUniformLocation(_prgid[PG_NORMAL],(const GLchar *)"u_texMatrix");
      current->tex0 = glGetUniformLocation(_prgid[PG_NORMAL], (const GLchar *)"s_texture");
   }
   else if( prgid == PG_VFP1_HALFTRANS )
   {
      level->prg[level->prgcurrent].setupUniform = Ygl_uniformHalfTrans;
      level->prg[level->prgcurrent].cleanupUniform = Ygl_cleanupHalfTrans;
      current->vertexp = 0;
      current->texcoordp = 1;
      current->mtxModelView    = glGetUniformLocation(_prgid[PG_VFP1_HALFTRANS],(const GLchar *)"u_mvpMatrix");
      current->mtxTexture      = glGetUniformLocation(_prgid[PG_VFP1_HALFTRANS],(const GLchar *)"u_texMatrix");

   }
   else if( prgid == PG_VFP1_GOURAUDSAHDING_HALFTRANS )
   {
      level->prg[level->prgcurrent].setupUniform = Ygl_uniformGlowShadingHalfTrans;
      level->prg[level->prgcurrent].cleanupUniform = Ygl_cleanupGlowShadingHalfTrans;
      current->vertexp = 0;
      current->texcoordp = 1;
      level->prg[level->prgcurrent].vaid = 2;
      current->mtxModelView    = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING_HALFTRANS],(const GLchar *)"u_mvpMatrix");
      current->mtxTexture      = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING_HALFTRANS],(const GLchar *)"u_texMatrix");


   }else if( prgid == PG_VFP1_GOURAUDSAHDING_SHADOW )   /* [yabause] VDP1 shadow */
   {
      level->prg[level->prgcurrent].setupUniform = Ygl_uniformGlowShadingShadow;
      level->prg[level->prgcurrent].cleanupUniform = Ygl_cleanupGlowShadingShadow;
      current->vertexp = 0;
      current->texcoordp = 1;
      level->prg[level->prgcurrent].vaid = 2;
      current->mtxModelView    = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING_SHADOW],(const GLchar *)"u_mvpMatrix");
      current->mtxTexture      = glGetUniformLocation(_prgid[PG_VFP1_GOURAUDSAHDING_SHADOW],(const GLchar *)"u_texMatrix");
   }else if( prgid == PG_VDP2_ADDBLEND )
   {
      level->prg[level->prgcurrent].setupUniform = Ygl_uniformAddBlend;
      level->prg[level->prgcurrent].cleanupUniform = Ygl_cleanupAddBlend;
      current->vertexp = 0;
      current->texcoordp = 1;
      current->mtxModelView    = glGetUniformLocation(_prgid[PG_NORMAL],(const GLchar *)"u_mvpMatrix");
      current->mtxTexture      = glGetUniformLocation(_prgid[PG_NORMAL],(const GLchar *)"u_texMatrix");
      /* [yabause] PG_VDP2_ADDBLEND runs the program of PG_NORMAL: its colour offset and texture unit too
         (Ygl_uniformAddBlend) */
      current->color_offset    = glGetUniformLocation(_prgid[PG_NORMAL], (const GLchar *)"u_color_offset");
      current->tex0 = glGetUniformLocation(_prgid[PG_NORMAL], (const GLchar *)"s_texture");
   }else if( prgid == PG_VDP2_STARTWINDOW )
   {
      level->prg[level->prgcurrent].setupUniform = Ygl_uniformStartVDP2Window;
      level->prg[level->prgcurrent].cleanupUniform = Ygl_cleanupStartVDP2Window;
      current->vertexp         = 0;
      current->texcoordp       = -1;
      current->mtxModelView    = glGetUniformLocation(_prgid[PG_NORMAL],(const GLchar *)"u_mvpMatrix");
      current->mtxTexture      = glGetUniformLocation(_prgid[PG_NORMAL],(const GLchar *)"u_texMatrix");
   }
   else if (prgid == PG_VDP2_ENDWINDOW)
   {
     level->prg[level->prgcurrent].setupUniform = Ygl_uniformEndVDP2Window;
     level->prg[level->prgcurrent].cleanupUniform = Ygl_cleanupEndVDP2Window;
     current->vertexp = 0;
     current->texcoordp = 1;
     current->mtxModelView = glGetUniformLocation(_prgid[PG_NORMAL], (const GLchar *)"u_mvpMatrix");
     current->mtxTexture = glGetUniformLocation(_prgid[PG_NORMAL], (const GLchar *)"u_texMatrix");
   }
   else if (prgid == PG_VDP2_NBGCELL)   /* [yabause] */
   {
      current->setupUniform = Ygl_uniformNbgCell;
      current->cleanupUniform = Ygl_cleanupNbgCell;
      current->vertexp = 0;
      current->texcoordp = 1;
      current->mtxModelView = glGetUniformLocation(_prgid[PG_VDP2_NBGCELL], (const GLchar *)"u_mvpMatrix");
      current->mtxTexture = -1;
      current->color_offset = id_nbg_color_offset;
      current->tex0 = id_nbg_s_vram;
   }
   else if (prgid == PG_VDP2_RBGCELL)   /* [yabause] */
   {
      current->setupUniform = Ygl_uniformRbgCell;
      current->cleanupUniform = Ygl_cleanupRbgCell;
      current->vertexp = 0;
      current->texcoordp = 1;
      current->mtxModelView = glGetUniformLocation(_prgid[PG_VDP2_RBGCELL], (const GLchar *)"u_mvpMatrix");
      current->mtxTexture = -1;
      current->color_offset = id_rbg_color_offset;
      current->tex0 = id_rbg_s_vram;
   }
   else if (prgid == PG_LINECOLOR_INSERT)
   {
	   current->setupUniform = Ygl_uniformLinecolorInsert;
	   current->cleanupUniform = Ygl_cleanupLinecolorInsert;
	   current->vertexp = 0;
	   current->texcoordp = 1;
	   current->mtxModelView = glGetUniformLocation(_prgid[PG_LINECOLOR_INSERT], (const GLchar *)"u_mvpMatrix");
	   current->mtxTexture = glGetUniformLocation(_prgid[PG_LINECOLOR_INSERT], (const GLchar *)"u_texMatrix");
	   current->color_offset = glGetUniformLocation(_prgid[PG_LINECOLOR_INSERT], (const GLchar *)"u_color_offset");
	   current->tex0 = glGetUniformLocation(_prgid[PG_LINECOLOR_INSERT], (const GLchar *)"s_texture");
      
   }else{
      level->prg[level->prgcurrent].setupUniform = NULL;
      level->prg[level->prgcurrent].cleanupUniform = NULL;
   }
   return 0;

}

static int blit_prg = -1;
static int u_w;
static int u_h;

#if defined(YGL_REAL_GL)
static const char vblit_img[] =
#if defined (_OGLES3_)
      "#version 300 es \n"
#else
      "#version 330 \n"
#endif
"layout (location = 0) in vec2 a_Position; \n"
"layout (location = 1) in vec2 a_Uv;       \n"
"uniform float u_w; \n"
"uniform float u_h; \n"
"out vec2	v_Uv;                    \n"  
"void main()                              \n"
"{                                        \n"
"   gl_Position = vec4((a_Position.x*u_w)-1.0, (a_Position.y*u_h)-1.0, 0.0, 1.0);  \n" 
"   v_Uv = a_Uv;                          \n"
"}";
#else
static const char vblit_img[] = YGLM_HLSL_BLIT_V;
#endif

#if defined(YGL_REAL_GL)
static const char fblit_img[] =
#if defined (_OGLES3_)
      "#version 300 es \n"
#else
      "#version 330 \n"
#endif
"precision mediump float;     \n"
"uniform sampler2D u_Src; \n"
"in vec2  v_Uv;          \n"
"out vec4 fragColor;            \n"
"void main () \n"
"{ \n"
"  vec4 src = texture2D( u_Src, v_Uv ); \n"
"  fragColor = src; \n"
"}\n";
#else
static const char fblit_img[] = YGLM_HLSL_BLIT_F;
#endif




int YglBlitFramebuffer(u32 srcTexture, u32 targetFbo, float w, float h) {

  float vb[] = { 0, 0, 
    2.0, 0.0, 
    2.0, 2.0, 
    0, 2.0, };

  float tb[] = { 0.0, 0.0,
    1.0, 0.0,
    1.0, 1.0,
    0.0, 1.0 };

  glBindFramebuffer(GL_FRAMEBUFFER, targetFbo);

  if (blit_prg == -1){
    GLuint vshader;
    GLuint fshader;
    GLint compiled, linked;

    const GLchar * vblit_img_v[] = { vblit_img, NULL };
    const GLchar * fblit_img_v[] = { fblit_img, NULL };

    blit_prg = glCreateProgram();
    if (blit_prg == 0) return -1;

    glUseProgram(blit_prg);
    vshader = glCreateShader(GL_VERTEX_SHADER);
    fshader = glCreateShader(GL_FRAGMENT_SHADER);

    glShaderSource(vshader, 1, vblit_img_v, NULL);
    glCompileShader(vshader);
    glGetShaderiv(vshader, GL_COMPILE_STATUS, &compiled);
    if (compiled == GL_FALSE) {
      YGLLOG("Compile error in vertex shader.\n");
      Ygl_printShaderError(vshader);
      blit_prg = -1;
      return -1;
    }

    glShaderSource(fshader, 1, fblit_img_v, NULL);
    glCompileShader(fshader);
    glGetShaderiv(fshader, GL_COMPILE_STATUS, &compiled);
    if (compiled == GL_FALSE) {
      YGLLOG("Compile error in fragment shader.\n");
      Ygl_printShaderError(fshader);
      blit_prg = -1;
      return -1;
    }

    glAttachShader(blit_prg, vshader);
    glAttachShader(blit_prg, fshader);
    glLinkProgram(blit_prg);
    glGetProgramiv(blit_prg, GL_LINK_STATUS, &linked);
    if (linked == GL_FALSE) {
      YGLLOG("Link error..\n");
      Ygl_printShaderError(blit_prg);
      blit_prg = -1;
      return -1;
    }

     glUniform1i(glGetUniformLocation(blit_prg, "u_Src"), 0);
     u_w = glGetUniformLocation(blit_prg, "u_w");
     u_h = glGetUniformLocation(blit_prg, "u_h");

  }
  else{
    glUseProgram(blit_prg);
  }


  glDisable(GL_DEPTH_TEST);
  glDisable(GL_BLEND);

  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, vb);
  glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, tb);
  glUniform1f(u_w, w);
  glUniform1f(u_h, h);

  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, srcTexture);
  glDrawArrays(GL_TRIANGLE_FAN, 0, 4);

  // Clean up
  glActiveTexture(GL_TEXTURE0);
  glDisableVertexAttribArray(0);
  glDisableVertexAttribArray(1);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glEnable(GL_DEPTH_TEST);
  glEnable(GL_BLEND);

  return 0;
}
/* [yabause] Program of YglBlitRects: as the one of YglBlitFramebuffer, but its sources are textures
   written by the CPU. With glsub (Direct3D 9) those keep the bytes R, G, B, A in memory and the HLSL
   reads them through glsub_cpu (with the plain blit, red and blue come out swapped); in OpenGL it is
   the same shader as the blit. */
static int blitcpu_prg = -1;
static int blitcpu_u_w;
static int blitcpu_u_h;

#if defined(YGL_REAL_GL)
#define YGL_BLITCPU_F fblit_img
#else
static const char fblitcpu_img[] = YGLM_HLSL_BLITCPU_F;
#define YGL_BLITCPU_F fblitcpu_img
#endif

/* [yabause] YglInit: the programs of the previous GL context are gone (a game launched again) */
void YglBlitResetPrograms(void)
{
  blit_prg = -1;
  blitcpu_prg = -1;
}

static int YglBlitCpuProgram(void)
{
  GLuint vshader;
  GLuint fshader;
  GLint compiled, linked;
  GLuint prg;
  const GLchar * v_src[] = { vblit_img, NULL };
  const GLchar * f_src[] = { YGL_BLITCPU_F, NULL };

  if (blitcpu_prg != -1)
    return 0;
  prg = glCreateProgram();
  if (prg == 0)
    return -1;
  vshader = glCreateShader(GL_VERTEX_SHADER);
  fshader = glCreateShader(GL_FRAGMENT_SHADER);
  glShaderSource(vshader, 1, v_src, NULL);
  glCompileShader(vshader);
  glGetShaderiv(vshader, GL_COMPILE_STATUS, &compiled);
  if (compiled == GL_FALSE) {
    YuiMsg("[ygl] YglBlitRects: vertex shader rejected\n");
    Ygl_printShaderError(vshader);
    return -1;
  }
  glShaderSource(fshader, 1, f_src, NULL);
  glCompileShader(fshader);
  glGetShaderiv(fshader, GL_COMPILE_STATUS, &compiled);
  if (compiled == GL_FALSE) {
    YuiMsg("[ygl] YglBlitRects: fragment shader rejected\n");
    Ygl_printShaderError(fshader);
    return -1;
  }
  glAttachShader(prg, vshader);
  glAttachShader(prg, fshader);
  glLinkProgram(prg);
  glGetProgramiv(prg, GL_LINK_STATUS, &linked);
  if (linked == GL_FALSE) {
    YuiMsg("[ygl] YglBlitRects: link error\n");
    Ygl_printShaderError(prg);
    return -1;
  }
  glUseProgram(prg);
  glUniform1i(glGetUniformLocation(prg, "u_Src"), 0);
  blitcpu_u_w = glGetUniformLocation(prg, "u_w");
  blitcpu_u_h = glGetUniformLocation(prg, "u_h");
  blitcpu_prg = (int)prg;
  return 0;
}


/* [yabause] Copies rectangles of srcTexture onto the same places of the frame buffer object (the dots
   the CPU wrote into the VDP1 frame buffer, YglV1CpuWriteFlush in vidogl.c): pos and uv per vertex, six
   vertices a rectangle, positions from 0 to 2 over the whole target, as YglBlitFramebuffer. */
int YglBlitRects(u32 srcTexture, u32 targetFbo, const float *pos, const float *uv, int nvert)
{
  if (nvert <= 0)
    return 0;
  if (YglBlitCpuProgram() != 0)
    return -1;
  glBindFramebuffer(GL_FRAMEBUFFER, targetFbo);
  glUseProgram(blitcpu_prg);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_BLEND);
  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, pos);
  glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, uv);
  glUniform1f(blitcpu_u_w, 1.0f);
  glUniform1f(blitcpu_u_h, 1.0f);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, srcTexture);
  glDrawArrays(GL_TRIANGLES, 0, nvert);
  glBindTexture(GL_TEXTURE_2D, _Ygl->texture);   /* unit 0 back on the texture atlas */
  glDisableVertexAttribArray(0);
  glDisableVertexAttribArray(1);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glEnable(GL_DEPTH_TEST);
  glEnable(GL_BLEND);
  return 0;
}

#endif
