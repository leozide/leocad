#pragma once

lcResult<void> lcExport3DStudio(const QString& SaveFileName, const std::vector<lcModelPartsEntry>& ModelParts, const lcVector3& AmbientColor);
lcResult<void> lcExportBrickLink(const QString& FileName, const lcPartsList& PartsList);
lcResult<void> lcExportCSV(const QString& SaveFileName, const lcPartsList& PartsList);
lcResult<void> lcExportWavefront(const QString& SaveFileName, const std::vector<lcModelPartsEntry>& ModelParts);
