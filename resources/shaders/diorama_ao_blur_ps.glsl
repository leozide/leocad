LC_PIXEL_INPUT vec2 PixelTexCoord;
LC_PIXEL_OUTPUT

// Blurs the ambient occlusion in Texture, without crossing depth discontinuities, and marks seams
// between pieces.
uniform sampler2D Texture;

// The ground is 0 and the background 255.
bool DioramaIsPiece(LC_SHADER_PRECISION float Id)
{
	return Id > 0.5 / 255.0 && Id < 254.5 / 255.0;
}

// 1 when the neighbor in Direction is a piece with a lower id that touches this one, rather than
// one seen behind it. Marking one side only keeps seams one pixel wide.
LC_SHADER_PRECISION float DioramaSeamTap(LC_SHADER_PRECISION vec2 Direction, LC_SHADER_PRECISION float Id, LC_SHADER_PRECISION float Center, LC_SHADER_PRECISION float Touching)
{
	LC_SHADER_PRECISION vec2 Offset = Direction * ScreenParams.xy;
	LC_SHADER_PRECISION vec2 Coord = PixelTexCoord + Offset;

	if (!DioramaInView(Coord))
		return 0.0;

	LC_SHADER_PRECISION float NeighborId = texture2D(DepthTexture, Coord).a;

	if (!DioramaIsPiece(NeighborId) || NeighborId > Id - 0.5 / 255.0)
		return 0.0;

	LC_SHADER_PRECISION float Neighbor = DioramaViewPosition(Coord).z;

	// Where this surface would be, continued past the pixel.
	LC_SHADER_PRECISION float Expected = 2.0 * Center - DioramaViewPosition(PixelTexCoord - Offset).z;

	return min(abs(Neighbor - Center), abs(Neighbor - Expected)) < Touching ? 1.0 : 0.0;
}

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

	LC_SHADER_PRECISION float Id = texture2D(DepthTexture, PixelTexCoord).a;
	LC_SHADER_PRECISION float Seam = 0.0;

	if (AOParams.w > 0.5 && DioramaIsPiece(Id))
	{
		LC_SHADER_PRECISION float Touching = 1.0 + 2.0 / DioramaPixelsPerUnit(Center);

		Seam = max(max(DioramaSeamTap(vec2(1.0, 0.0), Id, Center, Touching), DioramaSeamTap(vec2(-1.0, 0.0), Id, Center, Touching)),
		           max(DioramaSeamTap(vec2(0.0, 1.0), Id, Center, Touching), DioramaSeamTap(vec2(0.0, -1.0), Id, Center, Touching)));
	}

	gl_FragColor = vec4(Weights > 0.0 ? Sum / Weights : 1.0, Seam, 0.0, 1.0);
}
