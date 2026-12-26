#version 450
// The start-up film's pieces: rectangles with two pairs of coordinates, four numbers and two colours for the pixels.
layout(location = 0) in vec4 inPlace;  // in clip space; w: how far a piece of the turned plate is
layout(location = 1) in vec4 inUv;
layout(location = 2) in vec4 inNumbers;
layout(location = 3) in vec4 inFirst;
layout(location = 4) in vec4 inSecond;
layout(location = 0) out vec4 uv;
layout(location = 1) out vec4 k;
layout(location = 2) out vec4 first;
layout(location = 3) out vec4 second;

void main() {
    gl_Position = vec4(inPlace.xy, 0.0, inPlace.w);
    uv = inUv;
    k = inNumbers;
    first = inFirst;
    second = inSecond;
}
