/*  glsub with real OpenGL (YGL_REAL_GL): the renderer calls OpenGL directly.
    Only used to validate the renderer against a real OpenGL implementation
    (test harness with OSMesa); the build for Salvia uses glsub_d3d9. */
#if defined(YAB_YGL_RENDER) && defined(YGL_REAL_GL)

#include <stddef.h>
#include "glsub.h"
#include "vidogl.h"

int YglSubAttach(void *device)
{
   (void)device;
   return glGetString(GL_VERSION) != NULL;
}

void *YglSubOutputTexture(unsigned *width, unsigned *height, int *changed)
{
   *width = 0;
   *height = 0;
   *changed = 0;
   return NULL;
}
void YglSubRelease(void)
{
}
void YglSubDetach(void)
{
}


#endif
