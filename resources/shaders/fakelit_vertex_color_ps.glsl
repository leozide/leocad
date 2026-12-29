LC_PIXEL_INPUT vec3 PixelPosition;
LC_PIXEL_INPUT vec3 PixelNormal;
LC_PIXEL_INPUT vec4 PixelColor;
LC_PIXEL_OUTPUT

uniform mediump vec4 MaterialColor;
uniform mediump vec4 TintParams; // Color that is added to the product of the other ones, and 1 to use the lights.
uniform mediump vec3 LightPosition;
uniform mediump vec3 EyePosition;

void main()
{
	LC_PIXEL_FAKE_LIGHTING
	LC_SHADER_PRECISION vec4 Color = PixelColor * MaterialColor + vec4(TintParams.rgb, 0.0);
	gl_FragColor = vec4(Color.rgb * mix(1.0, Diffuse, TintParams.a) + SpecularColor * TintParams.a, Color.a);
}
