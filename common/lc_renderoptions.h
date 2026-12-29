#pragma once

enum class lcShadingMode;

// How a view draws a model. Everything that isn't set comes from the preferences.
struct lcRenderOptions
{
	std::optional<lcShadingMode> ShadingMode;
	std::optional<bool> DrawEdgeLines;
	std::optional<bool> HighlightNewParts;
	lcStep HighlightFirstStep = LC_STEP_MAX; // Pieces since this step are new too.
	std::optional<bool> FadeSteps;
	std::optional<float> LineWidth;
	std::optional<bool> DrawConditionalLines;
	bool Multisample = true; // As in the preferences.

	// Lets images of large models use simplified geometry like the window does. Other ones have all details.
	bool Simplify = false;

	// Images with all details that would take minutes aren't made.
	bool LimitCost = false;

	bool HighlightMask = false; // Draws only what can be seen of the new pieces, in blue, and everything else in black.
};
