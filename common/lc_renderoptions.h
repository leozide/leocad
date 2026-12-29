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

// How a picture is different from one with everything in it.
struct lcRenderInfo
{
	bool Simplified = false;    // Some parts have less details.
	int LimitLevel = 0;         // See lcSceneLimiter.
	bool SkippedCopies = false; // Copies in the same place were drawn once, which looks the same.
	qint64 LeftOutCount = 0;    // Pieces that are missing. An image with all details isn't made then.
};
