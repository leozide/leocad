import leocad


def print_inventory(model: leocad.Model) -> None:
    print(model.name, len(model.pieces), len(model.cameras), len(model.lights))
    for part in model.pieces:
        print(part.part_id, part.color_code, part.position)


document = leocad.get_current_file()
if document is not None:
    print(document.path, leocad.__version__)
    for model in document.models:
        print_inventory(model)
