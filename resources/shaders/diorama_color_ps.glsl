LC_PIXEL_INPUT vec3 PixelPosition;
LC_PIXEL_INPUT vec3 PixelNormal;
LC_PIXEL_OUTPUT

uniform mediump vec4 MaterialColor;
uniform mediump vec3 EyePosition;

void main()
{
	LC_SHADER_PRECISION vec3 Albedo = DioramaToLinear(MaterialColor.rgb);

	gl_FragColor = vec4(DioramaShade(Albedo, PixelPosition, PixelNormal, EyePosition), MaterialColor.a);
}
