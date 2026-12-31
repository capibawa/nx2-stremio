#version 450
#extension GL_GOOGLE_include_directive : require
#include "film.glsl"
#include "look.glsl"
/* kind says how the colours are coded: 0 as the screen shows them, 1 as PQ
 * (HDR10), 2 as HLG, 3 with a TV's gamma. All but 0 are made light first,
 * of which 1 is the white of an ordinary picture (203 nits, ITU-R
 * BT.2408), brought into the screen's colours with gamut, and what is
 * brighter than the screen can be (peak) is pressed together: it stays as it
 * is up to 0.6 of that, and 1000 nits (h, of 0.6 to 1) become the peak, if
 * they are more than that.
 * With DOVI, for Dolby Vision's profile 5, struct dovi says how Y, U and V are
 * bent before matrix; its numbers count the ends of 10 bits, a picture's those
 * of 8.
 * With HDR the whole screen is made at once, the window over the film: what
 * it writes is not colours but the bits of RGB10A2, which the GPU cannot blend.
 * They are blended as on a screen without HDR, with a gamma of 2.2, and then
 * coded as PQ, where 1 becomes the screen's white.
 * A dark sky would fall into steps at the end, as the screen has no more than
 * 8 or 10 bits: what they lose is spread over the neighbours (steps(), with
 * interleaved gradient noise). */
layout(binding = 1) uniform sampler2D y;
layout(binding = 2) uniform sampler2D uv;
layout(binding = 3) uniform sampler2D window;
layout(location = 0) in vec2 t;
layout(location = 1) in vec2 at;
layout(location = 0) out vec4 colour;

/* Whole numbers, of colours that have been made as large as those. What is whole already stays, black too. */
vec3 steps(vec3 e)
{
	return floor(e + 0.999 * fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))));
}

vec3 light(vec3 e)
{
	if (kind == 1.0) {
		vec3 p = pow(e, vec3(1.0 / 78.84375));

		return 10000.0 / 203.0 * pow(max(p - 0.8359375, 0.0) / (18.8515625 - 18.6875 * p), vec3(1.0 / 0.1593017578125));
	}
	if (kind == 2.0) {
		vec3 l = mix(e * e / 3.0, (exp((e - 0.55991073) / 0.17883277) + 0.28466892) / 12.0, step(0.5, e));

		return 1000.0 / 203.0 * pow(dot(l, vec3(0.2627, 0.678, 0.0593)), 0.2) * l;
	}
	return pow(e, vec3(2.2));
}

#ifdef DOVI
float mixture(int i, vec3 v, vec4 w)
{
	return mixes[i].x + dot(mixes[i].yzw, v) + dot(mixes[i + 1], w) + dot(mixes[i + 2].yzw, v * v) + dot(mixes[i + 3], w * w) +
	       dot(mixes[i + 4].yzw, v * v * v) + dot(mixes[i + 5], w * w * w);
}

vec3 bend(vec3 v)
{
	v = min(v * (1020.0 / 1023.0), 1.0);
	vec4 w = vec4(v.xxy * v.yzz, v.x * v.y * v.z), b0 = bends[0], b1 = bends[8], b2 = bends[16];
	for (int i = 1; i < 8; i++) {
		if (v.x >= bends[i].x)
			b0 = bends[i];
		if (v.y >= bends[8 + i].x)
			b1 = bends[8 + i];
		if (v.z >= bends[16 + i].x)
			b2 = bends[16 + i];
	}
	vec3 bent = vec3(b0.y, b1.y, b2.y) + v * (vec3(b0.z, b1.z, b2.z) + v * vec3(b0.w, b1.w, b2.w));
	return clamp(mix(bent, vec3(mixture(0, v, w), mixture(6, v, w), mixture(12, v, w)), mixed), 0.0, 1.0);
}
#else
#define bend(v) v
#endif

vec3 film()
{
	vec3 e = matrix * (bend(vec3(look(y, t, enlarged).r, texture(uv, t).rg)) - offset);

	if (kind == 0.0)
		return e;
	vec3 l = max(gamut * light(clamp(e, 0.0, 1.0)), 0.0);
	float x = max(max(l.r, l.g), l.b) / peak, s = (x - 0.6) / 0.4, h = max((1000.0 / 203.0 / peak - 0.6) / 0.4, 1.0);
	if (kind != 3.0 && s > 0.0)
		l *= (0.6 + 0.4 * s * (1.0 + s / (h * h)) / (1.0 + s)) / x;
	return pow(min(l, peak), vec3(1.0 / 2.2));
}

#ifdef HDR
const mat3 to_bt2020 = mat3(0.6274, 0.0691, 0.0164, 0.3293, 0.9195, 0.0880, 0.0433, 0.0114, 0.8956);

void main()
{
	vec4 over = look(window, at, window_enlarged);
	vec2 away = abs(t - 0.5);
	vec3 e = max(away.x, away.y) > 0.5 ? vec3(0.0) : max(film(), 0.0);

	if (over.a > 0.0)
		e = mix(e, pow(to_bt2020 * pow(min(over.rgb / over.a, 1.0), vec3(2.2)), vec3(1.0 / 2.2)), over.a);
	vec3 p = pow(pow(e, vec3(2.2)) * white / 10000.0, vec3(0.1593017578125));
	vec3 n = steps(1023.0 * pow((0.8359375 + 18.8515625 * p) / (1.0 + 18.6875 * p), vec3(78.84375)));
	colour = vec4(mod(n.r, 256.0), floor(n.r / 256.0) + 4.0 * mod(n.g, 64.0),
		      floor(n.g / 64.0) + 16.0 * mod(n.b, 16.0), floor(n.b / 16.0) + 192.0) / 255.0;
}
#else
void main()
{
	colour = vec4(steps(255.0 * film()) / 255.0, 1.0);
}
#endif
