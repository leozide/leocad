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

LC_SHADER_PRECISION vec3 DioramaSky(LC_SHADER_PRECISION vec3 Direction)
{
	return mix(DioramaGroundColor, DioramaSkyColor, smoothstep(-0.3, 0.5, Direction.z));
}

LC_SHADER_PRECISION vec3 DioramaShade(LC_SHADER_PRECISION vec3 Albedo, LC_SHADER_PRECISION vec3 Position, LC_SHADER_PRECISION vec3 GeometryNormal, LC_SHADER_PRECISION vec3 Eye)
{
	LC_SHADER_PRECISION vec3 View = normalize(Eye - Position);
	LC_SHADER_PRECISION vec3 Normal = normalize(GeometryNormal);

	// LDraw winding is not reliable.
	if (dot(Normal, View) < 0.0)
		Normal = -Normal;

	LC_SHADER_PRECISION vec3 Sun = normalize(SunDirection);
	LC_SHADER_PRECISION float SunDiffuse = max(dot(Normal, Sun), 0.0);
	LC_SHADER_PRECISION float NormalDotView = max(dot(Normal, View), 0.0);
	LC_SHADER_PRECISION float Fresnel = DioramaPlasticF0 + (1.0 - DioramaPlasticF0) * pow(1.0 - NormalDotView, 5.0);

	LC_SHADER_PRECISION vec3 Ambient = DioramaSky(Normal);
	LC_SHADER_PRECISION vec3 Diffuse = Albedo * (DioramaSunColor * SunDiffuse + Ambient) * (1.0 - Fresnel);

	// Normalized Blinn-Phong.
	LC_SHADER_PRECISION vec3 Half = normalize(Sun + View);
	LC_SHADER_PRECISION float HalfFresnel = DioramaPlasticF0 + (1.0 - DioramaPlasticF0) * pow(1.0 - max(dot(View, Half), 0.0), 5.0);
	LC_SHADER_PRECISION float Highlight = pow(max(dot(Normal, Half), 0.0), DioramaPlasticShininess) * (DioramaPlasticShininess + 8.0) / 25.13;
	LC_SHADER_PRECISION vec3 Specular = DioramaSunColor * Highlight * HalfFresnel * SunDiffuse;

	LC_SHADER_PRECISION vec3 Reflection = DioramaSky(reflect(-View, Normal)) * Fresnel;

	return DioramaToneMap(Diffuse + Specular + Reflection);
}
