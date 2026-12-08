LC_PIXEL_INPUT vec2 PixelTexCoord;
LC_PIXEL_OUTPUT

// Blurs the ambient occlusion in Texture, without crossing depth discontinuities.
uniform sampler2D Texture;

void main()
{
	LC_SHADER_PRECISION float Center = DioramaViewPosition(PixelTexCoord).z;
	LC_SHADER_PRECISION float Tolerance = 0.02 * abs(Center) + AOParams.x * 0.25;
	LC_SHADER_PRECISION float Sum = 0.0;
	LC_SHADER_PRECISION float Weights = 0.0;

	for (int Y = -2; Y <= 2; Y++)
	{
		for (int X = -2; X <= 2; X++)
		{
			LC_SHADER_PRECISION vec2 Coord = PixelTexCoord + vec2(float(X), float(Y)) * ScreenParams.xy;
			LC_SHADER_PRECISION float Weight = max(1.0 - abs(DioramaViewPosition(Coord).z - Center) / Tolerance, 0.0);

			Sum += texture2D(Texture, Coord).r * Weight;
			Weights += Weight;
		}
	}

	gl_FragColor = vec4(Weights > 0.0 ? Sum / Weights : 1.0, 0.0, 0.0, 1.0);
}
