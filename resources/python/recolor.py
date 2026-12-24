"""Recolor red pieces in the active model as one undoable action."""

import leocad

document = leocad.get_current_file()
if document is not None:
    model = document.active_model
    if model is not None:
        with model.edit("Recolor red pieces yellow"):
            for piece in model.pieces:
                if piece.color == 4:
                    piece.color = 14
