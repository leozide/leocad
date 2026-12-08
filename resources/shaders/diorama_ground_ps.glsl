LC_PIXEL_INPUT vec3 PixelPosition;
LC_PIXEL_OUTPUT

// Blended over the background, showing only shadows and ambient occlusion.
const LC_SHADER_PRECISION vec3 DioramaShadowColor = vec3(0.10, 0.12, 0.18);
const LC_SHADER_PRECISION float DioramaShadowOpacity = 0.45;

void main()
{
	LC_SHADER_PRECISION float Shadow = (1.0 - DioramaSunVisibility(PixelPosition, vec3(0.0, 0.0, 1.0))) * DioramaShadowOpacity;

	LC_SHADER_PRECISION float Occlusion = (1.0 - DioramaAmbientVisibility()) * 0.8;

	gl_FragColor = vec4(DioramaShadowColor, 1.0 - (1.0 - Shadow) * (1.0 - Occlusion));
}
