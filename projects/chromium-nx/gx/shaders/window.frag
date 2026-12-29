#version 450
#extension GL_GOOGLE_include_directive : require
#include "look.glsl"
layout(binding = 3) uniform sampler2D window;
layout(push_constant) uniform numbers {
	vec2 enlarged;
	float see_through;      /* 1 if what is behind it is to be seen */
	float light;            /* how much of it there is */
};
layout(location = 0) in vec2 t;
layout(location = 0) out vec4 colour;

void main()
{
	vec4 c = look(window, t, enlarged);

	colour = vec4(c.rgb * light, mix(1.0, c.a, see_through));
}
