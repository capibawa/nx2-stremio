#version 450
/* All of the screen. */
layout(location = 0) out vec2 t;

void main()
{
	t = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
	gl_Position = vec4(2.0 * t - 1.0, 0.0, 1.0);
}
