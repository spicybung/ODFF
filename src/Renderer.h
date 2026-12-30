#pragma once
#if defined(_WIN32) && !defined(ODFF_OPENGL)
#define ODFF_DX9
#include "DX9Renderer.h"
using Renderer = DX9Renderer;
#else
#include "OpenGLRenderer.h"
using Renderer = OpenGLRenderer;
#endif
