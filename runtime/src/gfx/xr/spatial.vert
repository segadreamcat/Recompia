#version 450
layout(location=0) in vec4 position;
layout(location=1) in vec4 color;
layout(location=2) in vec3 uv_picture;
layout(location=0) out vec4 tint;
layout(location=1) out vec3 sample_uv;
layout(push_constant) uniform Projection { mat4 reference_to_clip; } projection;
void main() { gl_Position=projection.reference_to_clip*position; tint=color; sample_uv=uv_picture; }
