#include "lc_global.h"
#include "lc_partkeywords.h"

lcPartKeywords lcParsePartKeywords(const QByteArray& Header)
{
	// Several of them can be in one keyword, such as "Set 71285 Rebrickable 970c05pat10pr0001".
	static const QRegularExpression Reference(QLatin1String("\\b(bricklink|rebrickable|sets?)\\s+(?!sets?\\b)([a-z0-9][a-z0-9._/-]*)"), QRegularExpression::CaseInsensitiveOption);
	static const QRegularExpression Name(QLatin1String("^[A-Z][a-z]+$"));
	// Most sets have 3 to 7 digits, sometimes with a letter for one of several versions, and old ones can have less. Catalogs have names like "comcon023-1" or "BL19003" for sets without a number.
	// Everything else is the number of a part or a book, or the name of an event.
	static const QRegularExpression SetNumber(QLatin1String("^(K?\\d{1,7}(\\.\\d|[A-D])?(-\\d{1,2})?|[A-Za-z]{2,8}\\d+(-\\d{1,2})?|[A-Za-z]{3,8}-\\d{1,2})$"));
	lcPartKeywords Keywords;

	const auto Add = [](QStringList& List, const QString& Number)
	{
		if (!List.contains(Number, Qt::CaseInsensitive))
			List.append(Number);
	};

	const auto HasDigit = [](const QString& Number)
	{
		return std::any_of(Number.begin(), Number.end(), [](QChar Character) { return Character.isDigit(); });
	};

	for (const QByteArray& HeaderLine : Header.split('\n'))
	{
		const QString Line = QString::fromUtf8(HeaderLine).simplified();

		if (Line.isEmpty())
			continue;

		if (Line != QLatin1String("0") && !Line.startsWith(QLatin1String("0 ")))
			break;

		const QString Meta = Line.section(QLatin1Char(' '), 1, 1);

		if (Meta != QLatin1String("!KEYWORDS") && Meta != QLatin1String("KEYWORDS"))
			continue;

		for (const QString& Keyword : Line.section(QLatin1Char(' '), 2).split(QLatin1Char(',')))
		{
			// "Set" can also be a normal word, but not at the beginning.
			const bool HasSets = Keyword.trimmed().startsWith(QLatin1String("set"), Qt::CaseInsensitive);
			QRegularExpressionMatchIterator Matches = Reference.globalMatch(Keyword);

			while (Matches.hasNext())
			{
				const QRegularExpressionMatch Match = Matches.next();
				const QString Catalog = Match.captured(1).toLower();
				QString Number = Match.captured(2);

				while (Number.endsWith(QLatin1Char('.')) || Number.endsWith(QLatin1Char('-')) || Number.endsWith(QLatin1Char('/')))
					Number.chop(1);

				if (!HasDigit(Number))
				{
					// A few parts have a name instead of a number, such as "BrickLink trainrim", but "Bricklink Chevrolet" isn't one.
					if (Catalog != QLatin1String("bricklink") || Match.capturedLength() != Keyword.trimmed().size() || Name.match(Number).hasMatch())
						continue;
				}

				if (Catalog == QLatin1String("bricklink"))
					Add(Keywords.BrickLink, Number);
				else if (Catalog == QLatin1String("rebrickable"))
					Add(Keywords.Rebrickable, Number);
				else if (HasSets && !Number.startsWith(QLatin1String("dbase"), Qt::CaseInsensitive) && !Number.startsWith(QLatin1String("database"), Qt::CaseInsensitive))
				{
					// DATABASE stands for sets that have no number.
					if (Number.endsWith(QLatin1String("-dbase"), Qt::CaseInsensitive))
						Number.chop(6);

					for (const QString& Set : Number.split(QLatin1Char('/')))
					{
						// The second model of a set.
						const QString SetName = Set.endsWith(QLatin1String("-B")) ? Set.left(Set.size() - 2) : Set;

						if (SetNumber.match(SetName).hasMatch())
							Add(Keywords.Sets, SetName);
					}
				}
			}
		}
	}

	return Keywords;
}
