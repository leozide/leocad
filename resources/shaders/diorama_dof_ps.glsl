LC_PIXEL_INPUT vec2 PixelTexCoord;
LC_PIXEL_OUTPUT

// Gathers samples whose circle of confusion reaches this pixel. Samples behind it use the smaller
// of the two circles, so that a blurred background does not spill over sharp pieces in front.
uniform sampler2D Texture;

// DoFParams: the view depth in focus, the depth range in focus, the depth over which the blur grows
// to its largest, the largest blur radius in pixels.
uniform mediump vec4 DoFParams;

LC_SHADER_PRECISION float DioramaCircleOfConfusion(LC_SHADER_PRECISION float ViewDepth)
{
	return clamp((abs(ViewDepth - DoFParams.x) - DoFParams.y) / DoFParams.z, 0.0, 1.0) * DoFParams.w;
}

void main()
{
	LC_SHADER_PRECISION float CenterDepth = DioramaViewPosition(PixelTexCoord).z;
	LC_SHADER_PRECISION float CenterCircle = DioramaCircleOfConfusion(CenterDepth);
	LC_SHADER_PRECISION vec4 Sum = texture2D(Texture, PixelTexCoord);
	LC_SHADER_PRECISION float Weights = 1.0;

	for (int Sample = 0; Sample < 24; Sample++)
	{
		LC_SHADER_PRECISION float Distance = sqrt((float(Sample) + 0.5) / 24.0) * DoFParams.w;
		LC_SHADER_PRECISION float Angle = float(Sample) * 2.39996;
		LC_SHADER_PRECISION vec2 Coord = PixelTexCoord + vec2(cos(Angle), sin(Angle)) * Distance * ScreenParams.xy;

		if (!DioramaInView(Coord))
			continue;

		LC_SHADER_PRECISION float Depth = DioramaViewPosition(Coord).z;
		LC_SHADER_PRECISION float Circle = DioramaCircleOfConfusion(Depth);

		if (Depth < CenterDepth)
			Circle = min(Circle, CenterCircle);

		LC_SHADER_PRECISION float Weight = clamp(Circle - Distance + 1.0, 0.0, 1.0);

		Sum += texture2D(Texture, Coord) * Weight;
		Weights += Weight;
	}

	gl_FragColor = Sum / Weights;
}
