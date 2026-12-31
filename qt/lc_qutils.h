#pragma once

class QLocale;
class QScreen;

constexpr int LC_MAX_IMAGE_DIMENSION = 32768;
constexpr int LC_MAX_GRID_LINE_SPACING = 10000;
constexpr int LC_MAX_AREA_LIGHT_GRID = 64;

QString lcFormatValue(float Value, int Precision);
QString lcFormatFloatLocalized(float Value, QLocale Locale);
QString lcFormatDoubleLocalized(double Value, QLocale Locale, char Format, int Precision);
QString lcFormatIntegerLocalized(qlonglong Value, QLocale Locale);
std::optional<float> lcParseFloatLocalized(const QString& Value, QLocale Locale);

void lcSetupDialogHelp(QDialog* Dialog, QDialogButtonBox* ButtonBox);
void lcSetupWidgetHelp(QWidget* Root, QDialogButtonBox* ButtonBox);
QString lcGetSaveFileName(QWidget* Parent, const QString& Title, const QString& FileName, const QString& Filter, const QString& DefaultSuffix);
QScreen* lcScreenAt(const QPoint& Position);

// ScreenPosition selects the monitor independently of the desired popup position.
QPoint lcGetPopupPosition(const QPoint& Position, const QSize& Size, const QPoint& ScreenPosition);

#ifdef Q_OS_WIN

#include <windows.h>

int lcTerminateChildProcess(QWidget* Parent, const qint64 Pid, const qint64 Ppid);
bool lcRunElevatedProcess(const LPCWSTR ExeName, const LPCWSTR Arguments, const LPCWSTR WorkingFolder);

#endif

class lcTreeWidgetColumnStretcher : public QObject
{
	Q_OBJECT

public:
	lcTreeWidgetColumnStretcher(QTreeWidget* TreeWidget, int ColumnToStretch);

	bool eventFilter(QObject* Object, QEvent* Event) override;

private slots:
	void SectionResized(int LogicalIndex, int OldSize, int NewSize);

private:
	const int mColumnToStretch;
	bool mInteractiveResize;
	int mStretchWidth;
};

class lcSmallLineEdit : public QLineEdit
{
	Q_OBJECT

public:
	QSize sizeHint() const override;
};

class lcTransformLineEdit : public lcSmallLineEdit
{
	Q_OBJECT

protected:
	bool event(QEvent* Event) override;
};

class lcStepValidator : public QIntValidator
{
	Q_OBJECT

public:
	lcStepValidator(lcStep Min, lcStep Max, bool AllowEmpty, QObject* Parent);

	QValidator::State validate(QString& Input, int& Pos) const override;

protected:
	lcStep mMin;
	lcStep mMax;
	bool mAllowEmpty;
};

class lcElidableToolButton : public QToolButton
{
	Q_OBJECT

public:
	lcElidableToolButton(QWidget* Parent);

	QSize sizeHint() const override;

protected:
	void paintEvent(QPaintEvent*) override;
};

class lcPieceIdStringModel : public QAbstractListModel
{
	Q_OBJECT

public:
	lcPieceIdStringModel(lcModel* Model, QObject* Parent);

	QModelIndex Index(lcPieceData* PieceData) const;
	std::vector<bool> GetFilteredRows(const QString& FilterText) const;

	int rowCount(const QModelIndex& Parent = QModelIndex()) const override;
	QVariant data(const QModelIndex& Index, int Role = Qt::DisplayRole) const override;

protected:
	std::vector<lcPieceData*> mSortedPieces;
};

class lcColorDialogPopup : public QWidget
{
	Q_OBJECT

public:
	lcColorDialogPopup(const QColor& InitialColor, QWidget* Parent);

signals:
	void ColorSelected(QColor Color);

protected slots:
	void Accept();
	void Reject();

protected:
	void Close();

	QColorDialog* mColorDialog = nullptr;
};
