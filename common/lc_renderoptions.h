#pragma once

enum class lcShadingMode;

// How a view draws a model. Everything that isn't set comes from the preferences.
struct lcRenderOptions
{
	std::optional<lcShadingMode> ShadingMode;
	std::optional<bool> DrawEdgeLines;
	std::optional<bool> HighlightNewParts;
	std::optional<bool> FadeSteps;
	std::optional<float> LineWidth;
	std::optional<bool> DrawConditionalLines;
	bool Multisample = true; // As in the preferences.

	// Lets images of large models use simplified geometry like the window does. Other ones have all details.
	bool Simplify = false;
};
