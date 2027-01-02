#pragma once

class lcPOVRayOptions;

lcResult<void> lcExportCOLLADA(const QString& SaveFileName, const std::vector<lcModelPartsEntry>& ModelParts);
lcResult<void> lcExport3DStudio(const QString& SaveFileName, const std::vector<lcModelPartsEntry>& ModelParts, const lcVector3& AmbientColor);
lcResult<void> lcExportBrickLink(const QString& FileName, const lcPartsList& PartsList);
lcResult<void> lcExportCSV(const QString& SaveFileName, const lcPartsList& PartsList);
lcResult<void> lcExportPOVRay(const QString& SaveFileName, const QString& ModelFileName, const std::vector<lcModelPartsEntry>& ModelParts,
	const lcPOVRayOptions& POVRayOptions, const lcCamera& Camera, const std::vector<std::unique_ptr<lcLight>>& Lights, const lcMatrix44& ActiveSubmodelTransform);
lcResult<void> lcExportWavefront(const QString& SaveFileName, const std::vector<lcModelPartsEntry>& ModelParts);
