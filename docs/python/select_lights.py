import leocad

document = leocad.get_current_file()
model = document.active_model if document is not None else None

if model is not None:
    lights = model.lights
    model.set_selection(lights, focus=lights[0] if lights else None)
