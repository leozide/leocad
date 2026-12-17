// Shared by the Diorama shaders. Lighting is computed in linear light, in world space with Z up.

uniform mediump vec3 SunDirection;

const LC_SHADER_PRECISION vec3 DioramaSunColor = vec3(1.00, 0.93, 0.82) * 1.15;
const LC_SHADER_PRECISION vec3 DioramaSkyColor = vec3(0.62, 0.72, 0.92) * 0.50;
const LC_SHADER_PRECISION vec3 DioramaGroundColor = vec3(0.46, 0.40, 0.35) * 0.28;

// ABS plastic, with an index of refraction near 1.55.
const LC_SHADER_PRECISION float DioramaPlasticF0 = 0.045;
const LC_SHADER_PRECISION float DioramaPlasticShininess = 90.0;

LC_SHADER_PRECISION vec3 DioramaToLinear(LC_SHADER_PRECISION vec3 Color)
{
	return pow(max(Color, vec3(0.0)), vec3(2.2));
}

// Narkowicz's fit of the ACES filmic curve, then sRGB gamma.
LC_SHADER_PRECISION vec3 DioramaToneMap(LC_SHADER_PRECISION vec3 Color)
{
	Color = clamp((Color * (2.51 * Color + 0.03)) / (Color * (2.43 * Color + 0.59) + 0.14), 0.0, 1.0);

	return pow(Color, vec3(1.0 / 2.2));
}

// Depth in the RGB channels of an RGBA8 texture.
LC_SHADER_PRECISION vec3 DioramaPackDepth(LC_SHADER_PRECISION float Depth)
{
	LC_SHADER_PRECISION vec3 Packed = fract(vec3(1.0, 255.0, 65025.0) * Depth);

	return Packed - Packed.yzz * vec3(1.0 / 255.0, 1.0 / 255.0, 0.0);
}

LC_SHADER_PRECISION float DioramaUnpackDepth(LC_SHADER_PRECISION vec4 Packed)
{
	return dot(Packed.rgb, vec3(1.0, 1.0 / 255.0, 1.0 / 65025.0));
}

// ShadowMatrix maps world positions to shadow map coordinates and depth.
// ShadowParams: one texel in texture coordinates, one texel in LDU, the depth of one LDU, 1 when valid.
uniform mediump mat4 ShadowMatrix;
uniform mediump vec4 ShadowParams;
uniform sampler2D ShadowTexture;

LC_SHADER_PRECISION float DioramaShadowTap(LC_SHADER_PRECISION vec3 Coord, LC_SHADER_PRECISION vec2 Offset)
{
	return Coord.z <= DioramaUnpackDepth(texture2D(ShadowTexture, Coord.xy + Offset * ShadowParams.x)) ? 1.0 : 0.0;
}

// Percentage-closer filtering over a Poisson disk, unrolled because GLSL 1.10 has no constant arrays.
LC_SHADER_PRECISION float DioramaSunVisibility(LC_SHADER_PRECISION vec3 Position, LC_SHADER_PRECISION vec3 Normal)
{
	if (ShadowParams.w < 0.5)
		return 1.0;

	// Offset the receiver along its normal, more at grazing angles, to avoid shadow acne.
	LC_SHADER_PRECISION float Grazing = 1.0 - abs(dot(Normal, normalize(SunDirection)));
	LC_SHADER_PRECISION vec3 Offset = Normal * ShadowParams.y * (1.0 + 2.0 * Grazing);
	LC_SHADER_PRECISION vec4 Coord = ShadowMatrix * vec4(Position + Offset, 1.0);

	if (Coord.x <= 0.0 || Coord.y <= 0.0 || Coord.x >= 1.0 || Coord.y >= 1.0 || Coord.z >= 1.0)
		return 1.0;

	LC_SHADER_PRECISION vec3 Receiver = vec3(Coord.xy, Coord.z - ShadowParams.z * 0.5);
	const LC_SHADER_PRECISION float Radius = 2.2;
	LC_SHADER_PRECISION float Sum = 0.0;

	Sum += DioramaShadowTap(Receiver, Radius * vec2(-0.326, -0.406));
	Sum += DioramaShadowTap(Receiver, Radius * vec2(-0.840, -0.074));
	Sum += DioramaShadowTap(Receiver, Radius * vec2(-0.696, 0.457));
	Sum += DioramaShadowTap(Receiver, Radius * vec2(-0.203, 0.621));
	Sum += DioramaShadowTap(Receiver, Radius * vec2(0.962, -0.195));
	Sum += DioramaShadowTap(Receiver, Radius * vec2(0.473, -0.480));
	Sum += DioramaShadowTap(Receiver, Radius * vec2(0.519, 0.767));
	Sum += DioramaShadowTap(Receiver, Radius * vec2(0.185, -0.893));
	Sum += DioramaShadowTap(Receiver, Radius * vec2(0.507, 0.064));
	Sum += DioramaShadowTap(Receiver, Radius * vec2(0.896, 0.412));
	Sum += DioramaShadowTap(Receiver, Radius * vec2(-0.322, -0.933));
	Sum += DioramaShadowTap(Receiver, Radius * vec2(-0.792, -0.598));

	return Sum / 12.0;
}

// ScreenParams: one pixel in texture coordinates, 1 in z when AOTexture is valid.
// AOTexture holds ambient visibility in red and seams in green.
// AOParams: the radius in LDU, pixels per LDU (at 1 LDU when perspective), 1 when perspective,
// 1 when seams are drawn.
uniform mediump vec4 ScreenParams;
uniform mediump vec4 AOParams;
uniform mediump mat4 InverseProjectionMatrix;
uniform sampler2D DepthTexture;
uniform sampler2D AOTexture;

bool DioramaInView(LC_SHADER_PRECISION vec2 Coord)
{
	return Coord == clamp(Coord, 0.0, 1.0);
}

LC_SHADER_PRECISION vec3 DioramaViewPosition(LC_SHADER_PRECISION vec2 Coord)
{
	LC_SHADER_PRECISION float Depth = DioramaUnpackDepth(texture2D(DepthTexture, Coord));
	LC_SHADER_PRECISION vec4 Position = InverseProjectionMatrix * vec4(Coord * 2.0 - 1.0, Depth * 2.0 - 1.0, 1.0);

	return Position.xyz / Position.w;
}

LC_SHADER_PRECISION float DioramaPixelsPerUnit(LC_SHADER_PRECISION float ViewDepth)
{
	return AOParams.z > 0.5 ? AOParams.y / max(-ViewDepth, 1.0) : AOParams.y;
}

LC_SHADER_PRECISION float DioramaAmbientVisibility()
{
	if (ScreenParams.z < 0.5)
		return 1.0;

	return texture2D(AOTexture, gl_FragCoord.xy * ScreenParams.xy).r;
}

// A darker, more saturated shade of the albedo, so that seams keep the piece's hue.
const LC_SHADER_PRECISION float DioramaSeamBrightest = 0.78;
const LC_SHADER_PRECISION float DioramaSeamDarkest = 0.66;

LC_SHADER_PRECISION vec3 DioramaSeamColor(LC_SHADER_PRECISION vec3 Albedo)
{
	if (ScreenParams.z < 0.5)
		return Albedo;

	LC_SHADER_PRECISION float Seam = texture2D(AOTexture, gl_FragCoord.xy * ScreenParams.xy).g;
	LC_SHADER_PRECISION float Strongest = max(max(Albedo.r, Albedo.g), max(Albedo.b, 0.0001));
	LC_SHADER_PRECISION vec3 Shade = mix(vec3(DioramaSeamDarkest), vec3(DioramaSeamBrightest), Albedo / Strongest);

	return Albedo * mix(vec3(1.0), Shade, Seam);
}

LC_SHADER_PRECISION vec3 DioramaSky(LC_SHADER_PRECISION vec3 Direction)
{
	return mix(DioramaGroundColor, DioramaSkyColor, smoothstep(-0.3, 0.5, Direction.z));
}

LC_SHADER_PRECISION vec3 DioramaShade(LC_SHADER_PRECISION vec3 Albedo, LC_SHADER_PRECISION vec3 Position, LC_SHADER_PRECISION vec3 GeometryNormal, LC_SHADER_PRECISION vec3 Eye, LC_SHADER_PRECISION float AmbientVisibility)
{
	LC_SHADER_PRECISION vec3 View = normalize(Eye - Position);
	LC_SHADER_PRECISION vec3 Normal = normalize(GeometryNormal);

	// LDraw winding is not reliable.
	if (dot(Normal, View) < 0.0)
		Normal = -Normal;

	LC_SHADER_PRECISION vec3 Sun = normalize(SunDirection);
	LC_SHADER_PRECISION float SunDiffuse = max(dot(Normal, Sun), 0.0);

	if (SunDiffuse > 0.0)
		SunDiffuse *= DioramaSunVisibility(Position, Normal);

	LC_SHADER_PRECISION float NormalDotView = max(dot(Normal, View), 0.0);
	LC_SHADER_PRECISION float Fresnel = DioramaPlasticF0 + (1.0 - DioramaPlasticF0) * pow(1.0 - NormalDotView, 5.0);

	LC_SHADER_PRECISION vec3 Ambient = DioramaSky(Normal) * AmbientVisibility;
	LC_SHADER_PRECISION vec3 Diffuse = Albedo * (DioramaSunColor * SunDiffuse + Ambient) * (1.0 - Fresnel);

	// Normalized Blinn-Phong.
	LC_SHADER_PRECISION vec3 Half = normalize(Sun + View);
	LC_SHADER_PRECISION float HalfFresnel = DioramaPlasticF0 + (1.0 - DioramaPlasticF0) * pow(1.0 - max(dot(View, Half), 0.0), 5.0);
	LC_SHADER_PRECISION float Highlight = pow(max(dot(Normal, Half), 0.0), DioramaPlasticShininess) * (DioramaPlasticShininess + 8.0) / 25.13;
	LC_SHADER_PRECISION vec3 Specular = DioramaSunColor * Highlight * HalfFresnel * SunDiffuse;

	LC_SHADER_PRECISION vec3 Reflection = DioramaSky(reflect(-View, Normal)) * Fresnel * mix(0.35, 1.0, AmbientVisibility);

	return DioramaToneMap(Diffuse + Specular + Reflection);
}
