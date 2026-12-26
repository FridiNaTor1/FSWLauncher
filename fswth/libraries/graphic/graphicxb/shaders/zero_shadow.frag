#version 450
// The shadow volumes (PSH_S): only the stencil buffer counts them.
layout(location = 0) out vec4 outColour;
void main() { outColour = vec4(0); }
