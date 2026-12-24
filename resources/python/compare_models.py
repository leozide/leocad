"""Compare piece counts in the window with the saved file without switching."""

import leocad


def piece_counts(document: leocad.File) -> dict[str, int]:
    return {model.name: len(model.pieces) for model in document.models}


def main() -> None:
    current = leocad.get_current_file()
    if current is None or current.path is None:
        print("Open or save a file first.")
        return

    live = piece_counts(current)
    with leocad.File(current.path) as saved:
        disk = piece_counts(saved)

    for name in sorted(disk.keys() | live.keys()):
        print(f"{name}: saved {disk.get(name, 'absent')}, current {live.get(name, 'absent')}")


if __name__ == "__main__":
    main()
