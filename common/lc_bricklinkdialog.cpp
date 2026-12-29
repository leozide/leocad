#include "lc_global.h"
#include "lc_bricklinkdialog.h"
#include "ui_lc_bricklinkdialog.h"
#include "lc_colors.h"
#include "lc_piecedata.h"
#include "lc_qutils.h"

lcBrickLinkDialog::lcBrickLinkDialog(QWidget* Parent, const lcBrickLinkReport& Report, const std::function<lcBrickLinkReport()>& GetReport)
	: QDialog(Parent), mReport(Report), mGetReport(GetReport), ui(new Ui::lcBrickLinkDialog)
{
	ui->setupUi(this);
	lcSetupDialogHelp(this, ui->buttonBox);

	mExportButton = ui->buttonBox->addButton(tr("&Export Anyway"), QDialogButtonBox::AcceptRole);
	mSelectButton = ui->buttonBox->addButton(tr("&Select Pieces"), QDialogButtonBox::ActionRole);

	mSelectButton->setToolTip(tr("Close this window without exporting the list, and select the pieces of the selected rows, or of all rows. Submodels are selected if the pieces are inside of them."));

	connect(mSelectButton, &QPushButton::clicked, this, [this]() { done(SelectPieces); });

	ui->issues->header()->setStretchLastSection(false);
	ui->issues->header()->setSectionResizeMode(0, QHeaderView::Stretch);
	ui->issues->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	ui->issues->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);

	ShowReport();
}

lcBrickLinkDialog::~lcBrickLinkDialog()
{
	delete ui;
}

void lcBrickLinkDialog::done(int Result)
{
	if (Result != QDialog::Rejected && mGetReport)
	{
		const lcBrickLinkReport Report = mGetReport();

		if (GetContents(Report) != mContents)
		{
			mReport = Report;
			ShowReport();
			ui->summary->setText(tr("The model has changed while this window was open. This is the new result, so please choose again.") + QLatin1Char(' ') + ui->summary->text());
			return;
		}
	}

	QDialog::done(Result);
}

QStringList lcBrickLinkDialog::GetContents(const lcBrickLinkReport& Report)
{
	const auto GetIds = [](const std::vector<lcObjectId>& Ids)
	{
		QStringList Texts;

		for (const lcObjectId Id : Ids)
			Texts.append(QString::number(static_cast<uint32_t>(Id)));

		return Texts.join(QLatin1Char(','));
	};

	QStringList Contents{ QString::number(Report.Items.empty()), QString::number(Report.Unconfirmed) };

	for (const lcBrickLinkIssue& Issue : Report.Issues)
		Contents << QString::number(static_cast<int>(Issue.Type)) << QString::fromLatin1(Issue.PieceData->mFileName) << QString::number(Issue.ColorIndex) << QString::number(Issue.Count) << GetIds(Issue.Pieces) << GetIds(Issue.Submodels);

	return Contents;
}

void lcBrickLinkDialog::ShowReport()
{
	mContents = GetContents(mReport);
	ui->issues->clear();

	AddIssues();

	mExportButton->setEnabled(!mReport.Items.empty());
	mSelectButton->setEnabled(!GetSelectedPieces().empty());

	if (mReport.Items.empty())
		ui->summary->setText(tr("None of the parts can be ordered at BrickLink."));
	else if (mReport.HasWarnings())
		ui->summary->setText(tr("Some of the parts can't be ordered at BrickLink as they are."));
	else
		ui->summary->setText(tr("All parts can be ordered at BrickLink."));

	ui->unconfirmed->setText(tr("%n items in the list have the LDraw number, because LeoCAD doesn't know if BrickLink uses another one. For ordinary parts both are nearly always the same.", nullptr, mReport.Unconfirmed));
	ui->unconfirmed->setVisible(mReport.Unconfirmed != 0);
}

void lcBrickLinkDialog::AddIssues()
{
	const auto GetDescription = [](lcBrickLinkIssueType Type)
	{
		switch (Type)
		{
		case lcBrickLinkIssueType::MissingPart:
			return tr("Not exported: not in the parts library");

		case lcBrickLinkIssueType::CustomPart:
			return tr("Not exported: drawn in the project");

		case lcBrickLinkIssueType::NoNumber:
			return tr("Probably has another number at BrickLink");

		case lcBrickLinkIssueType::HelperPart:
			return tr("Only a piece of another part, or an obsolete one");

		case lcBrickLinkIssueType::OtherBrand:
			return tr("Not made by LEGO");

		case lcBrickLinkIssueType::NoColor:
			return tr("Exported without a color: the BrickLink number of the color isn't known");

		case lcBrickLinkIssueType::ColorUnknown:
			return tr("Not in any known set in this color");

		case lcBrickLinkIssueType::Sticker:
		case lcBrickLinkIssueType::Count:
			break;
		}

		return tr("Exported as the complete sheet of stickers");
	};

	QTreeWidgetItem* Parent = nullptr;
	const lcBrickLinkIssue* Previous = nullptr;

	for (size_t Index = 0; Index < mReport.Issues.size(); Index++)
	{
		const lcBrickLinkIssue& Issue = mReport.Issues[Index];
		const lcColor& Color = gColorList[Issue.ColorIndex];
		const QString FileName = QString::fromLatin1(Issue.PieceData->mFileName);
		// Says which plain part could be ordered instead of a decorated one.
		const QString Description = (Issue.PieceData->GetBasePart() ? Issue.PieceData->GetPartsListDescription() : Issue.PieceData->GetDescription()).simplified();

		if (!Previous || Previous->Type != Issue.Type)
		{
			Parent = new QTreeWidgetItem(ui->issues, { GetDescription(Issue.Type) });
			Parent->setFirstColumnSpanned(true);
			Parent->setExpanded(true);
		}

		QTreeWidgetItem* const Item = new QTreeWidgetItem(Parent, { Description.isEmpty() || Description == FileName ? FileName : tr("%1 (%2)").arg(Description, FileName), QString::fromLatin1(Color.Name), QString::number(Issue.Count) });
		QPixmap Pixmap(12, 12);

		Pixmap.fill(QColor::fromRgbF(Color.Value[0], Color.Value[1], Color.Value[2]));
		Item->setIcon(1, QIcon(Pixmap));
		Item->setToolTip(0, Item->text(0));
		Item->setData(0, Qt::UserRole, static_cast<int>(Index));

		Previous = &Issue;
	}
}

std::vector<lcObjectId> lcBrickLinkDialog::GetSelectedPieces() const
{
	std::set<lcObjectId> Pieces;

	const auto AddIssue = [this, &Pieces](const QTreeWidgetItem* Item)
	{
		const lcBrickLinkIssue& Issue = mReport.Issues[Item->data(0, Qt::UserRole).toInt()];

		Pieces.insert(Issue.Pieces.begin(), Issue.Pieces.end());
		Pieces.insert(Issue.Submodels.begin(), Issue.Submodels.end());
	};

	const bool AddAll = ui->issues->selectedItems().isEmpty();

	for (int ParentIndex = 0; ParentIndex < ui->issues->topLevelItemCount(); ParentIndex++)
	{
		const QTreeWidgetItem* const Parent = ui->issues->topLevelItem(ParentIndex);

		for (int ItemIndex = 0; ItemIndex < Parent->childCount(); ItemIndex++)
			if (AddAll || Parent->isSelected() || Parent->child(ItemIndex)->isSelected())
				AddIssue(Parent->child(ItemIndex));
	}

	return std::vector<lcObjectId>(Pieces.begin(), Pieces.end());
}
