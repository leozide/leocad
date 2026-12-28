"""Build a three-step bridge with two instances of a reusable pier."""

import leocad


def main() -> None:
    document = leocad.new_file()
    if document is None:
        return

    model = document.main_model
    if model is None:
        return

    pier = document.models.add("Pier")
    pier.pieces.add("3003.dat", color=1, position=(0, 0, 24))

    with model.edit("Build brick bridge"):
        # Place both piers in step 1, then add the deck and its top plate.
        for x in (-40, 40):
            model.pieces.add(pier, position=(x, 0, 0))
        model.pieces.add("3001.dat", color=4, position=(0, 0, 48), step_show=2)
        model.pieces.add("3020.dat", color=14, position=(0, 0, 56), step_show=3)

        model.cameras.add(name="Overview", position=(160, -240, 150), target=(0, 0, 24))
        model.lights.add(leocad.Light.Type.POINT, name="Key", position=(-100, -100, 180))
        model.lights.add(leocad.Light.Type.POINT, name="Fill", position=(120, 40, 100))

    model.current_step = 3


if __name__ == "__main__":
    main()
