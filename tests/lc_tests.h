#pragma once

#include <QtTest/QtTest>

class lcTests : public QObject
{
	Q_OBJECT

private slots:
	void BoundingBoxVolumeIntersection();
	void MathMatrixRoundTrips();
	void MathTriangleIntersections();
	void MathTriangleClipping();
	void MathRayIntersections();
	void MathSphereRayDistances();
	void MathSphereSurfaceIntersections();
	void MathClosestPointDegenerateSegment();
	void MathZoomTranslation();
	void McpInvalidMessages_data();
	void McpInvalidMessages();
	void McpNotificationsGetNoReply();
	void McpBatches();
	void McpInitialize_data();
	void McpInitialize();
	void McpPingAndToolsList();
	void McpToolCalls();
	void McpToolImages();
	void McpSchemaValidation_data();
	void McpSchemaValidation();
	void McpHttpParser();
	void McpHttpParserErrors_data();
	void McpHttpParserErrors();
	void McpHttpParserLimits();
	void McpHttpPolicy_data();
	void McpHttpPolicy();
	void McpHttpResponses();
	void McpHttpResponseParser();
	void McpServerRequests();
	void McpServerRejectsRequests_data();
	void McpServerRejectsRequests();
	void McpServerSessions();
	void McpServerSessionFlood();
	void McpServerToken();
	void McpServerFragmentsAndPipelining();
	void McpServerDisconnects();
	void McpServerTimeoutsAndLimits();
	void McpServerSilentClients();
	void McpServerChallenge();
	void McpServerFullWithRequest();
	void McpServerStalledClient();
	void McpServerNestedEvents();
	void McpServerPortInUse();
	void McpErrorReplies();
	void McpStdioLines_data();
	void McpStdioLines();
	void McpStdioLineLimit();
	void McpStdioQueue();
	void McpStdioMessages();
	void McpStdioNestedEvents();
	void McpStdioAndServer();
	void McpStdioClosedOutput();
	void McpProxy();
	void McpProxyErrors();
	void McpProxyReplyIds();
	void McpProxyProbe();
	void McpRuntimeFile();
	void McpSignals();
	void PropertyKeysAffectEquality();
	void LastKeyFrameTracksTimeEdits();
	void PropertyEvaluationDoesNotChangeCurrentValue();
	void HistoryStoresOnlyChangedObjects();
	void HistoryCancelsPendingEdit();
	void HistoryReplaysAndMergesEdits();
	void HistoryDropsRevertedMerge();
	void PartKeywords_data();
	void PartKeywords();
	void PartKeywordsHeader();
};
