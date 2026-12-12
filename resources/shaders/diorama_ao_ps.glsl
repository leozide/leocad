LC_PIXEL_INPUT vec2 PixelTexCoord;
LC_PIXEL_OUTPUT

// Scalable Ambient Obscurance (McGuire et al. 2012) from the camera's depth.
const LC_SHADER_PRECISION float DioramaAOStrength = 3.0;
const LC_SHADER_PRECISION float DioramaAOBias = 0.4;

void main()
{
	if (DioramaUnpackDepth(texture2D(DepthTexture, PixelTexCoord)) > 0.9999)
	{
		gl_FragColor = vec4(1.0);
		return;
	}

	LC_SHADER_PRECISION vec2 Texel = ScreenParams.xy;
	LC_SHADER_PRECISION vec3 Position = DioramaViewPosition(PixelTexCoord);

	// The normal from the nearer neighbor on each axis, so it does not bend across silhouettes.
	LC_SHADER_PRECISION vec3 Right = DioramaViewPosition(PixelTexCoord + vec2(Texel.x, 0.0)) - Position;
	LC_SHADER_PRECISION vec3 Left = Position - DioramaViewPosition(PixelTexCoord - vec2(Texel.x, 0.0));
	LC_SHADER_PRECISION vec3 Up = DioramaViewPosition(PixelTexCoord + vec2(0.0, Texel.y)) - Position;
	LC_SHADER_PRECISION vec3 Down = Position - DioramaViewPosition(PixelTexCoord - vec2(0.0, Texel.y));
	LC_SHADER_PRECISION vec3 DeltaX = abs(Right.z) < abs(Left.z) ? Right : Left;
	LC_SHADER_PRECISION vec3 DeltaY = abs(Up.z) < abs(Down.z) ? Up : Down;

	if (PixelTexCoord.x + Texel.x > 1.0)
		DeltaX = Left;
	else if (PixelTexCoord.x - Texel.x < 0.0)
		DeltaX = Right;

	if (PixelTexCoord.y + Texel.y > 1.0)
		DeltaY = Down;
	else if (PixelTexCoord.y - Texel.y < 0.0)
		DeltaY = Up;

	LC_SHADER_PRECISION vec3 Normal = normalize(cross(DeltaX, DeltaY));

	if (dot(Normal, Position) > 0.0)
		Normal = -Normal;

	LC_SHADER_PRECISION float Radius = AOParams.x;
	LC_SHADER_PRECISION float Radius2 = Radius * Radius;
	LC_SHADER_PRECISION float PixelsPerUnit = DioramaPixelsPerUnit(Position.z);
	LC_SHADER_PRECISION float RadiusPixels = clamp(Radius * PixelsPerUnit, 2.0, 80.0);
	LC_SHADER_PRECISION float Angle = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) * 6.2832;

	// Ignore heights within a few pixels, so that ground seen at a grazing angle does not occlude itself.
	LC_SHADER_PRECISION float Bias = DioramaAOBias + 2.0 / PixelsPerUnit;
	LC_SHADER_PRECISION float Sum = 0.0;

	for (int Sample = 0; Sample < 12; Sample++)
	{
		LC_SHADER_PRECISION float Distance = (float(Sample) + 0.5) / 12.0;
		LC_SHADER_PRECISION float SampleAngle = Angle + float(Sample) * 2.39996;
		LC_SHADER_PRECISION vec2 Coord = PixelTexCoord + vec2(cos(SampleAngle), sin(SampleAngle)) * Distance * RadiusPixels * Texel;

		if (!DioramaInView(Coord))
			continue;

		LC_SHADER_PRECISION vec3 Vector = DioramaViewPosition(Coord) - Position;
		LC_SHADER_PRECISION float Vector2 = dot(Vector, Vector);
		LC_SHADER_PRECISION float Falloff = max(Radius2 - Vector2, 0.0) / Radius2;

		Sum += Falloff * Falloff * Falloff * max(dot(Vector, Normal) - Bias, 0.0) / (Vector2 + 0.01 * Radius2) * Radius;
	}

	gl_FragColor = vec4(max(1.0 - Sum * DioramaAOStrength / 12.0, 0.0), 0.0, 0.0, 1.0);
}
