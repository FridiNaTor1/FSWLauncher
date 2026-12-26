// The full-screen passes for one picture, or (FSW_MULTIVIEW) for both eyes at once: every image has a layer for each eye.
#ifdef FSW_MULTIVIEW
#extension GL_EXT_multiview : require
#define SOURCE sampler2DArray
#define TEXEL(image, p) texelFetch(image, ivec3(p, gl_ViewIndex), 0)
#define LEVEL0(image, uv) textureLod(image, vec3(uv, gl_ViewIndex), 0.0)
#else
#define SOURCE sampler2D
#define TEXEL(image, p) texelFetch(image, p, 0)
#define LEVEL0(image, uv) textureLod(image, uv, 0.0)
#endif
#define SIZE(image) textureSize(image, 0).xy
