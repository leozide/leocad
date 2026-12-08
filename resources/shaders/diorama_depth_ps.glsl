LC_PIXEL_OUTPUT

// Alpha identifies the piece.
uniform mediump vec4 MaterialColor;

void main()
{
	gl_FragColor = vec4(DioramaPackDepth(gl_FragCoord.z), MaterialColor.a);
}
