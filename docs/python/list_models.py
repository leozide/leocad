"""List document models in order and mark the active one."""

from leocad import get_current_file


def main() -> None:
    document = get_current_file()
    if document is None:
        print("No open document")
        return

    print(document.path or document.title)
    active = document.active_model
    for model in document.models:
        marker = "*" if model == active else " "
        print(f"{marker} {model.name} (step {model.current_step})")


if __name__ == "__main__":
    main()
