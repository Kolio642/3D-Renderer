#version 450

layout(location = 0) out vec2 outUV;

// Bufferless fullscreen triangle: gl_VertexIndex 0..2 spans (-1,-1)..(3,3)
void main() {
    vec2 uv = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    outUV = uv;
    gl_Position = vec4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
}
