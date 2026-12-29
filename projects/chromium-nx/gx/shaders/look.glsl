/* A texture at t. Enlarged (z is its size then, else 0) it follows a curve
 * through four of its dots each way (Catmull-Rom) and not a straight
 * line through two, which makes text and films soft on a TV of 4K. The
 * two in the middle are had with one look: nine looks, not sixteen. */
vec4 row(sampler2D s, vec3 x, float y, vec3 w)
{
	return texture(s, vec2(x.x, y)) * w.x + texture(s, vec2(x.y, y)) * w.y + texture(s, vec2(x.z, y)) * w.z;
}

vec4 look(sampler2D s, vec2 t, vec2 z)
{
	if (z.x == 0.0)
		return texture(s, t);
	vec2 f = fract(t * z - 0.5), a = t * z - f;
	vec2 w0 = f * (f * (1.0 - 0.5 * f) - 0.5), w3 = f * f * (0.5 * f - 0.5), w = 1.0 - w0 - w3;
	vec2 t0 = (a - 1.0) / z, t1 = (a + f * (0.5 + f * (2.0 - 1.5 * f)) / w) / z, t3 = (a + 2.0) / z;
	vec3 x = vec3(t0.x, t1.x, t3.x), wx = vec3(w0.x, w.x, w3.x);
	return clamp(row(s, x, t0.y, wx) * w0.y + row(s, x, t1.y, wx) * w.y + row(s, x, t3.y, wx) * w3.y, 0.0, 1.0);
}
