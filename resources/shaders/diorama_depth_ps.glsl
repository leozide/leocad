LC_PIXEL_OUTPUT

void main()
{
	gl_FragColor = vec4(DioramaPackDepth(gl_FragCoord.z), 1.0);
}
