#include "lc_global.h"
#include "lc_bricklinkdialog.h"
#include "ui_lc_bricklinkdialog.h"
#include "lc_colors.h"
#include "lc_piecedata.h"
#include "lc_qutils.h"

lcBrickLinkDialog::lcBrickLinkDialog(QWidget* Parent, const lcBrickLinkReport& Report)
	: QDialog(Parent), mReport(Report), ui(new Ui::lcBrickLinkDialog)
{
	ui->setupUi(this);
	lcSetupDialogHelp(this, ui->buttonBox);

	QPushButton* const ExportButton = ui->buttonBox->addButton(tr("&Export Anyway"), QDialogButtonBox::AcceptRole);
	QPushButton* const SelectButton = ui->buttonBox->addButton(tr("&Select Pieces"), QDialogButtonBox::ActionRole);

	ExportButton->setEnabled(!Report.Items.empty());
	SelectButton->setToolTip(tr("Close this window without exporting the list, and select the pieces of the selected rows, or of all rows. Submodels are selected if the pieces are inside of them."));

	connect(SelectButton, &QPushButton::clicked, this, [this]() { done(SelectPieces); });

	AddIssues();

	SelectButton->setEnabled(!GetSelectedPieces().empty());
	ui->summary->setText(Report.Items.empty() ? tr("None of the parts can be ordered at BrickLink.") : tr("Some of the parts can't be ordered at BrickLink as they are."));
	ui->unconfirmed->setText(tr("%n items in the list have the LDraw number, because LeoCAD doesn't know if BrickLink uses another one. For ordinary parts both are nearly always the same.", nullptr, Report.Unconfirmed));
	ui->unconfirmed->setVisible(Report.Unconfirmed != 0);
}

lcBrickLinkDialog::~lcBrickLinkDialog()
{
	delete ui;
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

	ui->issues->header()->setStretchLastSection(false);
	ui->issues->header()->setSectionResizeMode(0, QHeaderView::Stretch);
	ui->issues->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	ui->issues->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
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
