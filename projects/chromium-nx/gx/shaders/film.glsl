/* What draw.c says of a film: struct film there. */
layout(binding = 0, std140) uniform numbers {
	vec4 place;             /* its left, top, right and bottom edge, 0 to 1 */
	vec4 turn;              /* back to where its picture is: a matrix */
	mat3 matrix, gamut;
	vec3 offset;
	float kind;
	vec2 enlarged, window_enlarged;
	float peak, white;
	vec4 bends[24], mixes[18];
	vec3 mixed;
};
