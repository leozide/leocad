#pragma once

void lcInitializeGLExtensions(const QOpenGLContext* Context);

extern bool gSupportsVertexBufferObject;
extern bool gSupportsFramebufferObject;
extern bool gSupportsBlendFuncSeparate;
extern bool gSupportsAnisotropic;
extern bool gSupportsElementIndexUint;
extern GLfloat gMaxAnisotropy;
