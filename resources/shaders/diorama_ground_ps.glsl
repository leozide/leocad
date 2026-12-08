LC_PIXEL_INPUT vec3 PixelPosition;
LC_PIXEL_OUTPUT

// Blended over the background, showing only the shadows.
const LC_SHADER_PRECISION vec3 DioramaShadowColor = vec3(0.10, 0.12, 0.18);
const LC_SHADER_PRECISION float DioramaShadowOpacity = 0.45;

void main()
{
	LC_SHADER_PRECISION float Shadow = (1.0 - DioramaSunVisibility(PixelPosition, vec3(0.0, 0.0, 1.0))) * DioramaShadowOpacity;

	gl_FragColor = vec4(DioramaShadowColor, Shadow);
}
