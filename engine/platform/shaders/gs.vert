#version 450
#ifdef FSW_MULTIVIEW
#extension GL_EXT_multiview : require
#endif
// The renderer core's vertex draws (engine/render display list, DrawKind::Vertices: the 2D path and the overlays):
// draw-target pixels -> clip space through the frame layout (render/frame_layout.h: the one place the output aspect
// enters), colour / STQ / fog passed on. Vertices may come homogeneous (x, y, z multiplied by w; 2D vertices have
// w = 1). Colour and fog are interpolated linearly in screen space as the GS does (noperspective); STQ
// perspective-correctly. Mesh draws use mesh.vert with the same outputs.
layout(location = 0) in vec3 aPos;     // frame x, y; z normalised (larger = nearer); times aW
layout(location = 1) in vec4 aColor;   // RGBAQ bytes / 255
layout(location = 2) in vec3 aSTQ;
layout(location = 3) in float aFog;    // FOG / 255
layout(location = 4) in float aW;      // clip w (1 for 2D)
layout(push_constant) uniform PC {
    vec4 map;      // ndc.xy = pos.xy * map.xy + map.zw
    vec4 fogcol;   // FOGCOL, 0..255
    vec4 region;   // REGION_CLAMP / REGION_REPEAT: MINU, MAXU, MINV, MAXV (texels)
    vec4 lod;      // GS mip LOD: K, 2^L, max level
    vec2 texSize;
    int flags;
    int tfx;
    int atst;
    int aref;
#ifdef FSW_MULTIVIEW
    // Both eyes in one pass: the right one's picture from the left one's (vk_gs PushConstants, render/eye_step.h)
    layout(offset = 96) vec4 eyeScale;
    vec4 eyeShift;
#endif
} pc;
layout(location = 0) noperspective out vec4 vColor;
layout(location = 1) out vec3 vSTQ;
layout(location = 2) noperspective out float vFog;
// The same, perspective-correct, for a triangle with a corner behind the camera (vFogNear.y > 0 on it): its corners have no
// place on the screen to interpolate between, and the hardware's result runs away towards the camera.
layout(location = 4) out vec4 vColorNear;
layout(location = 5) out vec2 vFogNear;
layout(location = 3) out vec2 vSecondUV;
void main() {
    vColor = aColor;
    vSecondUV = vec2(0.0);
    vSTQ = aSTQ;
    vFog = aFog;
    vColorNear = aColor;
    vFogNear = vec2(aFog, aW > 0.0 ? 0.0 : 1.0);
    gl_Position = vec4(aPos.xy * pc.map.xy + pc.map.zw * aW, aPos.z, aW);
#ifdef FSW_MULTIVIEW
    if (gl_ViewIndex != 0)
        gl_Position.xy = gl_Position.xy * pc.eyeScale.xy + pc.eyeScale.zw * gl_Position.w + pc.eyeShift.xy;
#endif
}
