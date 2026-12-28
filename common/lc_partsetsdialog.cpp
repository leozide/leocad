#include "lc_global.h"
#include "lc_partsetsdialog.h"
#include "ui_lc_partsetsdialog.h"
#include "lc_application.h"
#include "lc_library.h"
#include "lc_mcpcommands.h"
#include "lc_piecedata.h"
#include "lc_qutils.h"

lcPartSetsDialog::lcPartSetsDialog(QWidget* Parent, const lcPieceData* PieceData)
	: QDialog(Parent), ui(new Ui::lcPartSetsDialog)
{
	ui->setupUi(this);
	lcSetupDialogHelp(this, ui->buttonBox);

	const QStringList Sets = lcGetPiecesLibrary()->FindPartSets(PieceData);

	ui->part->setText(tr("%1 (%2)").arg(QString::fromLatin1(PieceData->m_strDescription).simplified(), QString::fromLatin1(PieceData->mFileName)));
	ui->sets->addItems(Sets);
	ui->sets->setVisible(!Sets.isEmpty());

	if (!PieceData->IsLibraryPiece())
		ui->note->setText(tr("This isn't a part of the parts library, so LeoCAD doesn't know any sets with it."));
	else if (Sets.isEmpty())
		ui->note->setText(tr("The parts library has no notes about the sets of this part. This doesn't mean that there are none: it only has them for some parts, mostly for printed ones and stickers, and not for ordinary bricks."));
	else
		ui->note->setText(tr("%n sets from the notes in the parts library, which are not complete. There can be more sets with this part.", nullptr, static_cast<int>(Sets.size())));

	QPushButton* const CopyButton = ui->buttonBox->addButton(tr("C&opy"), QDialogButtonBox::ActionRole);

	CopyButton->setToolTip(tr("Copy the numbers of the selected sets, or of all sets."));
	CopyButton->setEnabled(!Sets.isEmpty());
	connect(CopyButton, &QPushButton::clicked, this, &lcPartSetsDialog::Copy);

	adjustSize();
}

lcPartSetsDialog::~lcPartSetsDialog()
{
	delete ui;
}

void lcPartSetsDialog::Open(QWidget* Parent, const lcPieceData* PieceData)
{
	lcPartSetsDialog* const Dialog = new lcPartSetsDialog(Parent, PieceData);

	Dialog->setAttribute(Qt::WA_DeleteOnClose);
	Dialog->setWindowModality(Qt::ApplicationModal);
	lcMcpSetIndependentDialog(Dialog);
	Dialog->show();
}

void lcPartSetsDialog::Copy() const
{
	const bool CopyAll = ui->sets->selectedItems().isEmpty();
	QStringList Sets;

	for (int Row = 0; Row < ui->sets->count(); Row++)
		if (CopyAll || ui->sets->item(Row)->isSelected())
			Sets.append(ui->sets->item(Row)->text());

	QGuiApplication::clipboard()->setText(Sets.join(QLatin1Char('\n')));
}
