#version 450
#extension GL_GOOGLE_include_directive : require
#include "film.glsl"
/* A film at its place. With HDR the whole screen, and t is outside of 0 to 1
 * where the film is not. */
layout(location = 0) out vec2 t;
layout(location = 1) out vec2 at;

void main()
{
	vec2 p = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);

#ifdef HDR
	at = p;
	p = (at - place.xy) / (place.zw - place.xy);
#else
	at = mix(place.xy, place.zw, p);
#endif
	t = mat2(turn.xy, turn.zw) * (p - 0.5) + 0.5;
	gl_Position = vec4(2.0 * at - 1.0, 0.0, 1.0);
}
