#include "lc_global.h"
#include "lc_mcpcommands.h"
#include "lc_mcphelpers.h"
#include "lc_mcptask.h"
#include "lc_application.h"
#include "lc_doublespinbox.h"
#include "lc_instructionsrenderer.h"
#include "lc_mainwindow.h"
#include "lc_mcpruntime.h"
#include "lc_model.h"
#include "lc_modelproxy.h"
#include "lc_piecedata.h"
#include "lc_propertieswidget.h"
#include "lc_view.h"
#include "project.h"

constexpr int LC_MCP_SEARCH_MAX_LIMIT = 200;
constexpr int LC_MCP_PIECES_MAX_LIMIT = 5000;
constexpr int LC_MCP_MAX_EDIT_OPS = 100;
constexpr int LC_MCP_MAX_EDIT_PIECES = 10000;
constexpr int LC_MCP_TASK_WAIT_TIME = 500; // Milliseconds that other tools wait for one that takes longer, before they return an error.
constexpr int LC_MCP_TASK_STATUS_TIME = 1000; // Until a tool is shown in the window.
constexpr int LC_MCP_SNAPSHOT_MIN_SIZE = 16;
constexpr int LC_MCP_SNAPSHOT_MAX_SIZE = 2048;

static QJsonObject lcMcpMakeSchema(const QJsonObject& Properties, const QJsonArray& Required = QJsonArray())
{
	QJsonObject Schema{ { "type", "object" }, { "properties", Properties }, { "additionalProperties", false } };

	if (!Required.isEmpty())
		Schema.insert(QLatin1String("required"), Required);

	return Schema;
}

lcMcpCommands::lcMcpCommands()
{
	QObject::connect(&mStatusTimer, &QTimer::timeout, &mStatusTimer, [this]() { UpdateStatus(); });

	const auto Describe = [](QJsonObject Property, const QString& Description)
	{
		Property.insert(QLatin1String("description"), Description);

		return Property;
	};

	const QJsonObject BooleanProperty{ { "type", "boolean" } };

	const QJsonObject ModelProperty{ { "type", "string" }, { "maxLength", 255 }, { "description", "Name of a model in the project, see list_models. Default: the active model." } };
	const double MaxStep = LC_STEP_MAX - 1; // The tools also compare it with the last step of the model.

	mCommands.push_back(lcMcpCommand{ "search_parts", "Search parts",
		"Search the parts library. Returns the part file names to use in a model with their descriptions, best matches first.",
		lcMcpMakeSchema(QJsonObject{
			{ "query", QJsonObject{ { "type", "string" }, { "maxLength", 256 }, { "description", "Words that must all appear in the description, or in the file name, for example: brick 2 x 4. Put \"a phrase\" in quotes, exclude words with a leading -, use * and ? as wildcards. Can be empty to list a category." } } },
			{ "category", QJsonObject{ { "type", "string" }, { "maxLength", 256 }, { "description", "Only search in this category, for example Brick, Plate, Tile or Slope." } } },
			{ "limit", QJsonObject{ { "type", "integer" }, { "minimum", 1 }, { "maximum", LC_MCP_SEARCH_MAX_LIMIT }, { "description", QString::fromLatin1("Maximum number of parts to return. Default: %1.").arg(LC_MCP_SEARCH_DEFAULT_LIMIT) } } }
		}, QJsonArray{ "query" }),
		lcMcpAccess::Read, false, &lcMcpCommands::SearchParts });

	mCommands.push_back(lcMcpCommand{ "get_part", "Get part",
		"Get the description, size and bounding box of a part, or of a submodel, in LDraw units relative to its origin.",
		lcMcpMakeSchema(QJsonObject{
			{ "part", QJsonObject{ { "type", "string" }, { "maxLength", LC_PIECE_NAME_LEN - 1 }, { "description", "Part file name, for example 3001.dat." } } }
		}, QJsonArray{ "part" }),
		lcMcpAccess::Read, false, &lcMcpCommands::GetPart });

	mCommands.push_back(lcMcpCommand{ "find_sets", "Find sets",
		"Find LEGO sets that contain a part, in the notes of the parts library. They mostly have printed parts, stickers and rare parts, and are never complete. There is nothing about ordinary bricks: no result doesn't mean that the part isn't in any set. Works offline.",
		lcMcpMakeSchema(QJsonObject{
			{ "part", QJsonObject{ { "type", "string" }, { "maxLength", LC_PIECE_NAME_LEN - 1 }, { "description", "Part file name, for example 3626bp01.dat." } } },
			{ "offset", QJsonObject{ { "type", "integer" }, { "minimum", 0 }, { "description", "Number of sets to skip. Default: 0." } } },
			{ "limit", QJsonObject{ { "type", "integer" }, { "minimum", 1 }, { "maximum", LC_MCP_SETS_MAX_LIMIT }, { "description", QString::fromLatin1("Maximum number of sets to return. Default: %1.").arg(LC_MCP_SETS_DEFAULT_LIMIT) } } }
		}, QJsonArray{ "part" }),
		lcMcpAccess::Read, false, &lcMcpCommands::FindSets });

	mCommands.push_back(lcMcpCommand{ "list_colors", "List colors",
		"List the available LDraw colors with their code, name and RGB value.",
		lcMcpMakeSchema(QJsonObject{
			{ "query", QJsonObject{ { "type", "string" }, { "maxLength", 256 }, { "description", "Only list colors with this code, or with this text in their name." } } }
		}),
		lcMcpAccess::Read, false, &lcMcpCommands::ListColors });

	mCommands.push_back(lcMcpCommand{ "get_project", "Get project",
		"Get the file name and state of the open project, its models, the active model and the current step.",
		lcMcpMakeSchema(QJsonObject()),
		lcMcpAccess::Read, false, &lcMcpCommands::GetProject });

	mCommands.push_back(lcMcpCommand{ "list_models", "List models",
		"List the models in the project. The first one is the main model, any model can be placed in another one as a submodel.",
		lcMcpMakeSchema(QJsonObject()),
		lcMcpAccess::Read, false, &lcMcpCommands::ListModels });

	mCommands.push_back(lcMcpCommand{ "get_model", "Get model",
		"List the pieces in a model with their id, part, color, step, position, rotation and group. Use summary for an overview of a large model: number of pieces per part and color, bounding box and submodels.",
		lcMcpMakeSchema(QJsonObject{
			{ "model", ModelProperty },
			{ "step", QJsonObject{ { "type", "integer" }, { "minimum", 1 }, { "maximum", MaxStep }, { "description", "Only include the pieces that are part of the model at this step, where they are at this step. Default: all pieces, where they are now." } } },
			{ "offset", QJsonObject{ { "type", "integer" }, { "minimum", 0 }, { "description", "Number of pieces to skip. Default: 0." } } },
			{ "limit", QJsonObject{ { "type", "integer" }, { "minimum", 1 }, { "maximum", LC_MCP_PIECES_MAX_LIMIT }, { "description", QString::fromLatin1("Maximum number of pieces to return. Default: %1.").arg(LC_MCP_PIECES_DEFAULT_LIMIT) } } },
			{ "summary", QJsonObject{ { "type", "boolean" }, { "description", "Return an overview instead of the list of pieces. Default: false." } } }
		}),
		lcMcpAccess::Read, false, &lcMcpCommands::GetModel });

	mCommands.push_back(lcMcpCommand{ "get_ldraw", "Get LDraw text",
		"Get a model as LDraw text, followed by the submodels that it uses. Files outside of the project are only mentioned by their name, and the pictures of decorated parts are left out: put_model accepts the text as it is.",
		lcMcpMakeSchema(QJsonObject{
			{ "model", ModelProperty }
		}),
		lcMcpAccess::Read, false, &lcMcpCommands::GetLDraw });

	mCommands.push_back(lcMcpCommand{ "get_parts_list", "Get parts list",
		"Count the parts that are needed to build a model by part and color, including the parts in its submodels. With check it also finds the ones that can't be ordered at BrickLink as they are.",
		lcMcpMakeSchema(QJsonObject{
			{ "model", ModelProperty },
			{ "step", QJsonObject{ { "type", "integer" }, { "minimum", 1 }, { "maximum", MaxStep }, { "description", "Only count the pieces that are added in this step, with each submodel counted as one part." } } },
			{ "check", Describe(BooleanProperty, "Also return wanted_list, which has the problems that the parts have in a BrickLink Wanted List: parts that are missing or drawn in the project, parts and colors without a known BrickLink number, and single pieces of a part. Default: false.") }
		}),
		lcMcpAccess::Read, false, &lcMcpCommands::GetPartsList });

	mCommands.push_back(lcMcpCommand{ "check_model", "Check model",
		"Find mistakes that make a model impossible to build, also inside of its submodels: pairs of parts that overlap, and loose parts that no connection holds. "
		"Parts are held if studs or other connections lead from them to the ground. Many parts have no connection data, what these hold is counted as not checked instead of loose. "
		"Doesn't find parts that are too weak or impossible to put in place. Not all parts were looked at if the result says that complete is false.",
		lcMcpMakeSchema(QJsonObject{
			{ "model", ModelProperty },
			{ "limit", QJsonObject{ { "type", "integer" }, { "minimum", 0 }, { "maximum", LC_MCP_CHECK_MAX_LIMIT }, { "description", QString::fromLatin1("Maximum number of results of each type to return, the counts include all of them. Default: %1.").arg(LC_MCP_CHECK_DEFAULT_LIMIT) } } },
			{ "ground", QJsonObject{ { "type", "number" }, { "minimum", -LC_MCP_MAX_POSITION }, { "maximum", LC_MCP_MAX_POSITION }, { "description", "Level that the model stands on as a y position, everything that reaches down to it is held. Default: the lowest point of the model, use another one if parts of it are deeper than the ground." } } }
		}),
		lcMcpAccess::Read, false, nullptr, nullptr, &lcMcpCommands::CheckModel });

	mCommands.push_back(lcMcpCommand{ "list_connectors", "List connectors",
		"List the places where a piece can be connected to others: index, type, position, axis, and the pieces that are connected there. For attach, and to find the axis of a hinge to turn it with edit_model. "
		"Use piece for a piece in a model, with positions in the model, or part for a part that isn't in one yet, with positions relative to its origin. "
		"Fits: stud in tube (any place that holds a stud), pin in pin_hole, axle in axle_hole and pin_hole, bar in bar_hole and clip, fingers with fingers and click_fingers with click_fingers (the two halves of a hinge), ball in socket. "
		"shaft and hole are other round shapes such as the ones of turntables and doors. A ball turns freely, the other round ones around their axis.",
		lcMcpMakeSchema(QJsonObject{
			{ "model", ModelProperty },
			{ "piece", QJsonObject{ { "type", "integer" }, { "minimum", 0 }, { "description", "Id of a piece in the model." } } },
			{ "part", QJsonObject{ { "type", "string" }, { "maxLength", LC_PIECE_NAME_LEN - 1 }, { "description", "Part file name such as 3001.dat, or the name of a model in the project." } } },
			{ "type", QJsonObject{ { "type", "string" }, { "enum", lcMcpGetConnectorTypes() }, { "description", "Only this type. Default: all." } } },
			{ "free_only", QJsonObject{ { "type", "boolean" }, { "description", "Leave out the ones that have no room for another piece. Default: false." } } },
			{ "offset", QJsonObject{ { "type", "integer" }, { "minimum", 0 }, { "description", "Number of connectors to skip. Default: 0." } } },
			{ "limit", QJsonObject{ { "type", "integer" }, { "minimum", 1 }, { "maximum", LC_MCP_CONNECTORS_MAX_LIMIT }, { "description", QString::fromLatin1("Maximum number of connectors to return. Default: %1.").arg(LC_MCP_CONNECTORS_DEFAULT_LIMIT) } } }
		}),
		lcMcpAccess::Read, false, &lcMcpCommands::ListConnectors });

	const QString DiscardDescription = QLatin1String("Must be true to lose the unsaved changes of the project that is open. Default: false, which fails if there are any.");
	const QString OverwriteDescription = QLatin1String("Must be true to replace a file that already exists. Default: false.");
	const QJsonObject PathProperty{ { "type", "string" }, { "maxLength", LC_MAXPATH } };

	const QJsonObject StepProperty{ { "type", "integer" }, { "minimum", 1 }, { "maximum", MaxStep } };
	const QJsonObject VectorProperty{ { "type", "array" }, { "items", QJsonObject{ { "type", "number" } } }, { "maxItems", 3 } };
	const QJsonObject MatrixProperty{ { "type", "array" }, { "items", QJsonObject{ { "type", "number" } } }, { "maxItems", 9 } };
	const QJsonObject PiecesProperty{ { "type", "array" }, { "items", QJsonObject{ { "type", "integer" }, { "minimum", 0 } } }, { "maxItems", LC_MCP_MAX_EDIT_PIECES } };
	const QJsonObject NameProperty{ { "type", "string" }, { "maxLength", LC_PIECE_NAME_LEN - 1 } };

	mCommands.push_back(lcMcpCommand{ "get_snapshot", "Get snapshot",
		"Render a model to a PNG image to check what it looks like. Doesn't change the view of the user. The image doesn't show the selection. By default it looks from the same side as the user and fits all pieces in the image.",
		lcMcpMakeSchema(QJsonObject{
			{ "model", ModelProperty },
			{ "width", QJsonObject{ { "type", "integer" }, { "minimum", LC_MCP_SNAPSHOT_MIN_SIZE }, { "maximum", LC_MCP_SNAPSHOT_MAX_SIZE }, { "description", QString::fromLatin1("Width in pixels. Default: %1.").arg(LC_MCP_SNAPSHOT_DEFAULT_WIDTH) } } },
			{ "height", QJsonObject{ { "type", "integer" }, { "minimum", LC_MCP_SNAPSHOT_MIN_SIZE }, { "maximum", LC_MCP_SNAPSHOT_MAX_SIZE }, { "description", QString::fromLatin1("Height in pixels. Default: %1.").arg(LC_MCP_SNAPSHOT_DEFAULT_HEIGHT) } } },
			{ "step", Describe(StepProperty, "Show the model as it is at this step. Default: the current step of the model.") },
			{ "viewpoint", QJsonObject{ { "type", "string" }, { "enum", QJsonArray{ "front", "back", "left", "right", "top", "bottom", "home" } }, { "description", "Side to look from, with the names that LeoCAD uses: front looks from -z to +z, back from +z, left from +x, right from -x, top from above (-y), bottom from below, and home looks down from the corner at +x and -z. Default: the camera of the view that the user is looking at if it shows this model, otherwise home." } } },
			{ "zoom_extents", Describe(BooleanProperty, "Move the camera to fit all pieces in the image. Default: true. Use false without a viewpoint to see the same as the user.") },
			{ "edges", QJsonObject{ { "type", QJsonArray{ "boolean", "string" } }, { "enum", QJsonArray{ "auto", true, false } }, { "description", QString::fromLatin1("Draw lines on the edges of the parts. Default: auto, which uses the preferences of the user, but draws no lines if all pieces are fit in the image and it has less than %1 pixels for each part. The lines of parts that small would cover all colors.").arg(LC_MCP_SNAPSHOT_EDGE_PIXELS) } } },
			{ "detail", QJsonObject{ { "type", "string" }, { "enum", QJsonArray{ "auto", "exact" } }, { "description", QString::fromLatin1("Default: auto, which draws models with %1 parts or more like the window does: submodels whose parts are only a few pixels large are simplified, without studs and lines and with average colors. If there is still too much to draw, the smallest parts are left out. The result says what was done, also with the fields simplified and left_out_pieces. Use exact to draw all parts with all details, which can take minutes for millions of parts.").arg(lcModelProxy::GetLargeModelSize()) } } }
		}),
		lcMcpAccess::Read, false, &lcMcpCommands::GetSnapshot });

	mCommands.push_back(lcMcpCommand{ "new_project", "New project",
		"Close the open project and create an empty one. Fails if the open project has unsaved changes, unless discard_changes is true.",
		lcMcpMakeSchema(QJsonObject{
			{ "discard_changes", Describe(BooleanProperty, DiscardDescription) }
		}),
		lcMcpAccess::Change, true, &lcMcpCommands::NewProject });

	mCommands.push_back(lcMcpCommand{ "open_project", "Open project",
		"Close the open project and open an LDraw file (.ldr, .mpd or .dat), or import a BrickLink Studio file (.io). Fails if the open project has unsaved changes, unless discard_changes is true. "
		"BrickLink didn't publish a description of .io files. The import was tried on files of Studio 1.0 to 2.26, but check the result. It leaves out instructions and pictures on custom parts, lists what is missing, and gives a project without a file name.",
		lcMcpMakeSchema(QJsonObject{
			{ "path", Describe(PathProperty, "Absolute path of the file.") },
			{ "discard_changes", Describe(BooleanProperty, DiscardDescription) }
		}, QJsonArray{ "path" }),
		lcMcpAccess::Change, true, &lcMcpCommands::OpenProject });

	mCommands.push_back(lcMcpCommand{ "save_project", "Save project",
		"Save the project to its file, or to another file which then becomes the file of the project. Use the .mpd extension for a project with more than one model.",
		lcMcpMakeSchema(QJsonObject{
			{ "path", Describe(PathProperty, "Absolute path of the file, in an existing directory and with the extension .ldr, .mpd or .dat. Default: the file that the project was opened from or last saved to.") },
			{ "overwrite", Describe(BooleanProperty, OverwriteDescription + QLatin1String(" Not needed for the file of the project itself, unless another program changed it.")) }
		}),
		lcMcpAccess::WriteFiles, true, &lcMcpCommands::SaveProject });

	mCommands.push_back(lcMcpCommand{ "export", "Export",
		"Export the main model of the project, which is the first one in list_models, with all its submodels to a file. The project itself is still saved with save_project.",
		lcMcpMakeSchema(QJsonObject{
			{ "format", QJsonObject{ { "type", "string" }, { "enum", QJsonArray{ "obj", "dae", "csv", "pov", "ldr", "bricklink" } }, { "description", "obj: Wavefront, also writes a .mtl file next to it. dae: COLLADA. csv: parts list. pov: POV-Ray, also writes the pictures on the parts as .png files next to it. ldr: a copy as an LDraw file. bricklink: a Wanted List as .xml for BrickLink, the result has the same wanted_list as get_parts_list with check; tell the user what is in it." } } },
			{ "path", Describe(PathProperty, "Absolute path of the file, in an existing directory. The extension must match the format, ldr also accepts .mpd, and bricklink needs .xml.") },
			{ "overwrite", Describe(BooleanProperty, OverwriteDescription) }
		}, QJsonArray{ "format", "path" }),
		lcMcpAccess::WriteFiles, true, &lcMcpCommands::Export });

	mCommands.push_back(lcMcpCommand{ "set_active_model", "Set active model",
		"Show another model of the project to the user. It becomes the default for the tools that have a model argument.",
		lcMcpMakeSchema(QJsonObject{
			{ "model", Describe(NameProperty, "Name of a model in the project, see list_models.") }
		}, QJsonArray{ "model" }),
		lcMcpAccess::Change, false, &lcMcpCommands::SetActiveModel });

	mCommands.push_back(lcMcpCommand{ "add_model", "Add model",
		"Add an empty model to the project and make it the active one. Place it in another model by using its name as the part. Can't be undone.",
		lcMcpMakeSchema(QJsonObject{
			{ "name", Describe(NameProperty, "Name of the new model, must end in .ldr, .mpd or .dat.") }
		}, QJsonArray{ "name" }),
		lcMcpAccess::Change, false, &lcMcpCommands::AddModel });

	mCommands.push_back(lcMcpCommand{ "put_model", "Put model",
		"Create one model of the project from LDraw text, or replace all of its contents. The fastest way to build large models: send one call per submodel, with the submodels before the models that use them. "
		"Doesn't change the active model. Can't be undone, and replacing a model also clears the undo history of that model.",
		lcMcpMakeSchema(QJsonObject{
			{ "name", Describe(NameProperty, "Name of the model, must end in .ldr, .mpd or .dat.") },
			{ "ldraw", QJsonObject{ { "type", "string" }, { "description", "Lines of this model only, without the ones of its submodels. A piece is one line \"1 color x y z a b c d e f g h i part\", for example \"1 4 0 -24 0 1 0 0 0 1 0 0 0 1 3001.dat\", with a line \"0 STEP\" between building steps. The part can be the name of another model of the project, also of one that is created later, but not of other files. Write a direct color as 0x2RRGGBB." } } },
			{ "replace", Describe(BooleanProperty, "Must be true to replace a model that already exists. Default: false.") }
		}, QJsonArray{ "name", "ldraw" }),
		lcMcpAccess::Change, true, &lcMcpCommands::PutModel });

	mCommands.push_back(lcMcpCommand{ "import_models", "Import models",
		"Add all models of an LDraw file (.ldr, .mpd or .dat) or a BrickLink Studio file (.io) to the open project. Fails without a change if one of them already exists, unless replace is true. "
		"Accepts the same lines as put_model in files of up to 2 GB, so use it for models that are too large for a message. Doesn't change the active model and doesn't place the models: add them to another model with edit_model or put_model. Can't be undone.",
		lcMcpMakeSchema(QJsonObject{
			{ "path", Describe(PathProperty, "Absolute path of the file.") },
			{ "replace", Describe(BooleanProperty, "Must be true to replace the contents of models that already exist. Default: false.") }
		}, QJsonArray{ "path" }),
		lcMcpAccess::Change, true, &lcMcpCommands::ImportModels });

	const QJsonObject PartProperty{ { "type", "string" }, { "maxLength", LC_PIECE_NAME_LEN - 1 }, { "description", "File name of a part in the library, for example 3068b.dat for a 2 x 2 tile." } };

	mCommands.push_back(lcMcpCommand{ "list_part_faces", "List part faces",
		"List the flat faces of a part that decorate_part can put a picture on, the largest one first: id such as top, front or front2, width and height, center, normal and the direction that is up in the picture, in LDraw units and axes. "
		"front is the side towards the default camera (-z). Curved faces such as minifig heads and round bricks, faces with studs and faces inside of a part are not in the list.",
		lcMcpMakeSchema(QJsonObject{
			{ "part", PartProperty }
		}, QJsonArray{ "part" }),
		lcMcpAccess::Read, false, &lcMcpCommands::ListPartFaces });

	mCommands.push_back(lcMcpCommand{ "decorate_part", "Decorate part",
		"Make a new part from one of the library with a picture on one of its flat faces, such as a sign on a tile, a grille on a slope or a print on a minifig torso. The part and the picture are saved in the project once a piece uses the part. Transparent pixels show the color of the piece. "
		"Doesn't place it: use its name as the part in edit_model or attach. Only one picture per part. The part itself can't be undone, only placing it. With remove it removes a decorated part that no piece uses.",
		lcMcpMakeSchema(QJsonObject{
			{ "part", PartProperty },
			{ "face", QJsonObject{ { "type", "string" }, { "maxLength", 32 }, { "description", "Id of the face from list_part_faces, for example top. Required without remove." } } },
			{ "image_path", Describe(PathProperty, "Absolute path of a .png or .jpg file on the computer of LeoCAD. Use this or image_base64.") },
			{ "image_base64", QJsonObject{ { "type", "string" }, { "description", QString::fromLatin1("The PNG or JPEG file as Base64 text, up to %1 MiB. The picture gets 8 pixels per LDraw unit but not more than 1024, so there is no need for a large one.").arg(LC_MCP_MAX_PICTURE_SIZE / (1024 * 1024)) } } },
			{ "fit", QJsonObject{ { "type", "string" }, { "enum", QJsonArray{ "contain", "cover", "stretch" } }, { "description", "contain: the whole picture is on the face. cover: it covers all of the face and is cut off. stretch: it gets the proportions of the face. Default: contain." } } },
			{ "scale", QJsonObject{ { "type", "number" }, { "minimum", 0.01 }, { "maximum", 100 }, { "description", "Size of the picture, 1 is the size from fit. Default: 1." } } },
			{ "position", QJsonObject{ { "type", "array" }, { "items", QJsonObject{ { "type", "number" }, { "minimum", 0 }, { "maximum", 1 } } }, { "minItems", 2 }, { "maxItems", 2 }, { "description", "Place of the center of the picture on the face, from [0, 0] for the top left corner to [1, 1] for the bottom right one. Default: [0.5, 0.5]." } } },
			{ "rotation", QJsonObject{ { "type", "number" }, { "minimum", -360 }, { "maximum", 360 }, { "description", "Turns the picture clockwise, in degrees. Default: 0." } } },
			{ "color", QJsonObject{ { "type", QJsonArray{ "integer", "string" } }, { "maxLength", 64 }, { "description", "Color for the op in the result, that can be used to place the part. The part itself works in all colors." } } },
			{ "title", QJsonObject{ { "type", "string" }, { "maxLength", 200 }, { "description", "Description of the part, for example Tile 2 x 2 with Stop Sign." } } },
			{ "name", Describe(NameProperty, "File name of the new part, must end in .dat. Default: a name made from the one of the part and the picture.") },
			{ "replace", Describe(BooleanProperty, "Must be true to replace a decorated part with the same name, in all places where it's used. Default: false.") },
			{ "remove", Describe(BooleanProperty, "Set to true to remove the decorated part with the name in part, and its picture, from the project instead. No piece may use it. No other arguments are allowed then. Default: false.") }
		}, QJsonArray{ "part" }),
		lcMcpAccess::Change, true, &lcMcpCommands::DecoratePart });

	const QJsonObject OpSchema = lcMcpMakeSchema(QJsonObject{
		{ "op", QJsonObject{ { "type", "string" }, { "enum", QJsonArray{ "add", "move", "rotate", "mirror", "set", "remove", "group", "ungroup" } } } },
		{ "pieces", Describe(PiecesProperty, "All ops except add: ids of the pieces to change, from get_model or from the result of an earlier call.") },
		{ "part", Describe(NameProperty, "add, set: part file name such as 3001.dat, or the name of a model in the project to place it as a submodel.") },
		{ "color", QJsonObject{ { "type", QJsonArray{ "integer", "string" } }, { "maxLength", 64 }, { "description", "add, set: LDraw color code or name, or \"#RRGGBB\"." } } },
		{ "position", Describe(VectorProperty, "add, move: position [x, y, z] of the origin of the piece. y points down. With move only for a single piece.") },
		{ "by", Describe(VectorProperty, "move: distance [x, y, z] to move the pieces, instead of position.") },
		{ "rotation", Describe(MatrixProperty, "add, rotate: orientation as a row-major 3x3 matrix [a, b, c, d, e, f, g, h, i], the same as in get_model and in LDraw files. With rotate it replaces the current orientation of the pieces and keeps their position. Default for add: not rotated.") },
		{ "axis", Describe(VectorProperty, "rotate: axis [x, y, z] to turn the pieces around from their current orientation, instead of rotation. Follows the right-hand rule in LDraw axes: 90 degrees around [0, 1, 0] turns what points to +x to -z, which is clockwise seen from above. mirror: direction [x, y, z] that is flipped, [1, 0, 0] swaps left and right.") },
		{ "angle", QJsonObject{ { "type", "number" }, { "description", "rotate: angle in degrees, required with axis." } } },
		{ "center", Describe(VectorProperty, "rotate: point [x, y, z] that the axis goes through, the pieces move around it. Default: each piece turns around its own origin. mirror: a point [x, y, z] on the mirror plane, required with copy. Default: the center of the pieces, rounded to 10 units horizontally and 4 vertically.") },
		{ "copy", Describe(BooleanProperty, "mirror: keep the pieces and mirror copies of them, in the same steps. Default: false.") },
		{ "step", Describe(StepProperty, "add, set: step in which the piece is added. Default for add: the current step of the model.") },
		{ "group", QJsonObject{ { "type", "string" }, { "maxLength", 255 }, { "description", "add: name of a group for the piece, created if it doesn't exist." } } },
		{ "name", QJsonObject{ { "type", "string" }, { "maxLength", 255 }, { "description", "group: name of the group, the pieces join it if it already exists. Default: a new name." } } }
	}, QJsonArray{ "op" });

	mCommands.push_back(lcMcpCommand{ "edit_model", "Edit model",
		"Change the pieces of a model with a list of ops that are applied in order: add {part, color, position, rotation?, step?, group?}, move {pieces, by or position}, rotate {pieces, rotation or axis + angle + center?}, "
		"mirror {pieces, axis, center?, copy?}, "
		"set {pieces, color?, step?, part?}, remove {pieces}, group {pieces, name?} and ungroup {pieces}. Pieces that are already in a group bring the whole group into the new one, ungroup dissolves the outermost group of the pieces. "
		"All or none: if one op is wrong nothing changes and the error names it. A call is a single undo step. Returns the ids of the added pieces in the order of the ops, they can only be used in later calls. "
		"mirror turns parts that are symmetric, replaces the other ones with their mirror image such as the left wing with the right one, and never mirrors the matrix of a part because it couldn't be built. A submodel that isn't symmetric is replaced with a mirrored copy of the model. The result lists what was replaced, and the pieces that have no mirror image or were skipped. "
		"Positions and rotations are in LDraw units and axes.",
		lcMcpMakeSchema(QJsonObject{
			{ "model", ModelProperty },
			{ "ops", QJsonObject{ { "type", "array" }, { "items", OpSchema }, { "maxItems", LC_MCP_MAX_EDIT_OPS }, { "description", QString::fromLatin1("Up to %1 ops.").arg(LC_MCP_MAX_EDIT_OPS) } } }
		}, QJsonArray{ "ops" }),
		lcMcpAccess::Change, true, &lcMcpCommands::EditModel });

	const QJsonObject ConnectorProperty{ { "type", QJsonArray{ "integer", "array" } }, { "minimum", 0 }, { "items", QJsonObject{ { "type", "number" } } }, { "maxItems", 3 } };

	mCommands.push_back(lcMcpCommand{ "attach", "Attach piece",
		"Connect a piece to another one: LeoCAD computes the position and rotation so that a connector of the piece meets one of the target. Better than computing coordinates for edit_model, above all for hinges, clips, balls, pins and parts that are turned. "
		"Adds a new part {part, color, to}, or moves a piece that is already in the model {piece, to}, without the rest of its group. Pieces that were connected to a moved piece stay behind and are listed as disconnected, use with_connected to move them too. "
		"Without connector, to_connector and type it puts the piece on top of the target, studs up, where it has the most connections. Name the connectors by index from list_connectors or by a point next to them, or use type to connect by the hinge instead of a stud. "
		"It never uses connectors that are taken, and never a place where the piece overlaps others, which also finds a hinge that is turned too far: if there is no other place nothing changes and the error says why. "
		"If several places are possible it uses the best one: next to the given points, then on top of the target, then with most connections, then turned as little as possible (a new part starts with the direction of the target). The result lists up to 5 others as alternatives. "
		"A call is a single undo step. To turn a hinge later, use edit_model with rotate, the axis and position of the connector as axis and center, and all pieces on that side of the hinge.",
		lcMcpMakeSchema(QJsonObject{
			{ "model", ModelProperty },
			{ "piece", QJsonObject{ { "type", "integer" }, { "minimum", 0 }, { "description", "Id of the piece to move, instead of part." } } },
			{ "part", Describe(NameProperty, "Part file name of a new piece such as 3001.dat, or the name of a model in the project.") },
			{ "color", QJsonObject{ { "type", QJsonArray{ "integer", "string" } }, { "maxLength", 64 }, { "description", "Required with part: LDraw color code or name, or \"#RRGGBB\"." } } },
			{ "step", Describe(StepProperty, "With part: step in which the piece is added. Default: the current step of the model.") },
			{ "to", QJsonObject{ { "type", "integer" }, { "minimum", 0 }, { "description", "Id of the piece to attach to." } } },
			{ "connector", Describe(ConnectorProperty, "Connector of the piece that is attached: its index, or a point [x, y, z] next to it. The point is relative to the origin of a new part, or a place in the model with piece, the same as in list_connectors.") },
			{ "to_connector", Describe(ConnectorProperty, "Connector of the target: its index, or a point [x, y, z] in the model next to it. On a bar or an axle the point also chooses the place along it.") },
			{ "type", QJsonObject{ { "type", "string" }, { "enum", lcMcpGetConnectorTypes() }, { "description", "Only use pairs of connectors where one is of this type." } } },
			{ "angle", QJsonObject{ { "type", "number" }, { "description", "Turn the piece by this angle in degrees around the axis of the connector of the target, from its current direction or from the direction of the target for a new part. Follows the right-hand rule like edit_model. Default: the best direction, which is often another one than angle 0. A ball only turns around the axis of its connector, use rotation for other directions." } } },
			{ "rotation", Describe(MatrixProperty, "The exact rotation of the piece in the model, instead of angle: a matrix of 9 numbers like in edit_model. A ball in a socket can have any rotation, other connections only the ones that keep their axes parallel.") },
			{ "seat", QJsonObject{ { "type", "integer" }, { "minimum", 0 }, { "maximum", LC_MCP_CONNECTORS_MAX_LIMIT }, { "description", "Use another place, 0 is the best one and seat_count in the result of the same call says how many there are. Default: 0." } } },
			{ "with_connected", Describe(BooleanProperty, "With piece: also move everything that hangs on it, which are all pieces that are connected to it and not to the target in another way. Default: false.") },
			{ "allow_overlap", Describe(BooleanProperty, "Also place the piece if it's inside of other pieces everywhere, such as a hinge that is folded too far. Default: false.") },
			{ "dry_run", Describe(BooleanProperty, "Only return the places, without a change. Default: false.") }
		}, QJsonArray{ "to" }),
		lcMcpAccess::Change, false, &lcMcpCommands::Attach });

	mCommands.push_back(lcMcpCommand{ "select", "Select pieces",
		"Select pieces of the active model, to show them to the user. Replaces the current selection. A piece in a group selects the whole group.",
		lcMcpMakeSchema(QJsonObject{
			{ "pieces", Describe(PiecesProperty, "Ids of the pieces to select. An empty list clears the selection.") }
		}, QJsonArray{ "pieces" }),
		lcMcpAccess::Change, false, &lcMcpCommands::Select });

	mCommands.push_back(lcMcpCommand{ "set_step", "Set step",
		"Show the active model as it is at a building step. New pieces are added to this step by default.",
		lcMcpMakeSchema(QJsonObject{
			{ "step", Describe(StepProperty, "Step to show, at most one after the last one.") }
		}, QJsonArray{ "step" }),
		lcMcpAccess::Change, false, &lcMcpCommands::SetStep });

	mCommands.push_back(lcMcpCommand{ "insert_step", "Insert step",
		"Insert an empty building step in the active model, the pieces in this step and the later ones move one step further.",
		lcMcpMakeSchema(QJsonObject{
			{ "step", Describe(StepProperty, "Number of the new step, at most one after the last one. Default: the current step.") }
		}),
		lcMcpAccess::Change, false, &lcMcpCommands::InsertStep });

	mCommands.push_back(lcMcpCommand{ "remove_step", "Remove step",
		"Remove a building step from the active model without removing pieces: the pieces in this step and the later ones move one step back, so the ones in this step join the previous step.",
		lcMcpMakeSchema(QJsonObject{
			{ "step", Describe(StepProperty, "Number of the step to remove. Default: the current step.") }
		}),
		lcMcpAccess::Change, false, &lcMcpCommands::RemoveStep });

	mCommands.push_back(lcMcpCommand{ "suggest_steps", "Suggest steps",
		"Sort the pieces of one model into building steps from the bottom to the top, with connected and equal pieces together. Changes nothing unless apply is true. "
		"A submodel is one piece here, so call it for each submodel that needs steps. It's a first draft: blocked are the pieces that are placed below or into others that are already there, floating the ones that nothing holds in their step. "
		"Callouts, views and other settings of the instructions for the old steps are removed with them, the warnings say which. Look at the steps with get_snapshot and move pieces with op set of edit_model.",
		lcMcpMakeSchema(QJsonObject{
			{ "model", ModelProperty },
			{ "max_per_step", QJsonObject{ { "type", "integer" }, { "minimum", 1 }, { "maximum", 100 }, { "description", "Largest number of pieces in a step. Default: 8." } } },
			{ "use_connections", QJsonObject{ { "type", "boolean" }, { "description", "Only add pieces that are connected to others that are already there, and build groups that aren't connected one after the other. If false, pieces are only sorted by height. Default: true." } } },
			{ "apply", QJsonObject{ { "type", "boolean" }, { "description", "Put the pieces into these steps, as one undo step. Replaces all steps of the model. If you cancel the call too late the steps are changed nevertheless, then use undo. Default: false." } } },
			{ "first_step", Describe(StepProperty, "First step to list the pieces of. Default: 1.") },
			{ "limit", QJsonObject{ { "type", "integer" }, { "minimum", 0 }, { "maximum", LC_MCP_STEPS_MAX_LIMIT }, { "description", QString::fromLatin1("Maximum number of steps to list. Default: %1.").arg(LC_MCP_STEPS_DEFAULT_LIMIT) } } }
		}),
		lcMcpAccess::Change, false, nullptr, [](const QJsonObject& Arguments)
		{
			return Arguments.value(QLatin1String("apply")).toBool() ? lcMcpAccess::Change : lcMcpAccess::Read;
		}, &lcMcpCommands::SuggestSteps });

	const QJsonObject AngleProperty{ { "type", "number" }, { "minimum", -lcInstructionsMaxAngle }, { "maximum", lcInstructionsMaxAngle } };
	const QJsonObject PageProperty{ { "type", "integer" }, { "minimum", 1 }, { "maximum", 1000000 } };

	mCommands.push_back(lcMcpCommand{ "get_instructions", "Get building instructions",
		"List the pages of the building instructions of the project, with the steps on each of them: model, step, view and new parts. The pages are made from the steps of the models. "
		"A submodel has pages of its own before the step that uses it first, or is a callout: a box next to the step, with the steps of the submodel. The last pages list all parts.",
		lcMcpMakeSchema(QJsonObject{
			{ "first_page", Describe(PageProperty, "First page to list. Default: 1.") },
			{ "limit", QJsonObject{ { "type", "integer" }, { "minimum", 1 }, { "maximum", LC_MCP_INSTRUCTIONS_MAX_LIMIT }, { "description", QString::fromLatin1("Maximum number of pages to list. Default: %1.").arg(LC_MCP_INSTRUCTIONS_DEFAULT_LIMIT) } } }
		}),
		lcMcpAccess::Read, false, &lcMcpCommands::GetInstructionsPages });

	mCommands.push_back(lcMcpCommand{ "get_instructions_page", "Get page of the building instructions",
		"Get a picture of a page of the building instructions, as it is printed and exported. New pieces have an orange outline. The result also has the places of the items of each step, which edit_instructions can move.",
		lcMcpMakeSchema(QJsonObject{
			{ "page", Describe(PageProperty, "Number of the page, see get_instructions.") },
			{ "width", QJsonObject{ { "type", "integer" }, { "minimum", LC_MCP_INSTRUCTIONS_MIN_WIDTH }, { "maximum", LC_MCP_INSTRUCTIONS_MAX_WIDTH }, { "description", QString::fromLatin1("Width in pixels, less for a page that would be higher than %1. Default: %2.").arg(LC_MCP_INSTRUCTIONS_MAX_WIDTH).arg(LC_MCP_INSTRUCTIONS_DEFAULT_WIDTH) } } }
		}, QJsonArray{ "page" }),
		lcMcpAccess::Read, false, &lcMcpCommands::GetInstructionsPage });

	mCommands.push_back(lcMcpCommand{ "edit_instructions", "Edit building instructions",
		"Change the page setup of the building instructions, or how they show a step: its view, a page break before it, its pieces together with the ones of the next step, its submodels as callouts, or where the picture, the parts list, the number and the callouts are. "
		"The pieces themselves are changed with edit_model. All ops of a call must be for the same model and are one undo step of it, nothing is changed if one of them fails.",
		lcMcpMakeSchema(QJsonObject{
			{ "ops", QJsonObject{ { "type", "array" }, { "maxItems", LC_MCP_MAX_EDIT_OPS }, { "items", lcMcpMakeSchema(QJsonObject{
				{ "op", QJsonObject{ { "type", "string" }, { "enum", QJsonArray{ "page_setup", "step", "callout", "move_item", "reset_items", "clear" } }, { "description", "page_setup changes the pages of the project, step how a step is shown, callout if a submodel is built in a box next to the steps that use it instead of on pages of its own, "
					"move_item gives something on the page of a step another place and size, reset_items makes the places of a step automatic again, clear removes everything that was set for the steps of a model." } } },
				{ "model", ModelProperty },
				{ "step", QJsonObject{ { "type", "integer" }, { "minimum", 1 }, { "maximum", MaxStep }, { "description", "For step. For callout: default is all steps that use the submodel. Required for move_item and reset_items." } } },
				{ "view", Describe(lcMcpMakeSchema(QJsonObject{
					{ "latitude", QJsonObject{ { "type", "number" }, { "minimum", -lcInstructionsMaxLatitude }, { "maximum", lcInstructionsMaxLatitude }, { "description", "Degrees above the ground, negative to look from below. Default: 30." } } },
					{ "longitude", Describe(AngleProperty, "Degrees around the model, 0 looks from the front. Default: 45.") },
					{ "roll", Describe(AngleProperty, "Degrees around the direction of view. Default: 0.") },
					{ "zoom", QJsonObject{ { "type", "number" }, { "minimum", lcInstructionsMinZoom }, { "maximum", lcInstructionsMaxZoom }, { "description", "1 fits the model, more can cut it off." } } },
					{ "this_step_only", Describe(BooleanProperty, "Otherwise the next steps have the same view, until one with a view of its own.") }
				}), "For step: the direction that it's seen from. What is left out stays as it is.") },
				{ "reset_view", Describe(BooleanProperty, "For step: remove its own view.") },
				{ "page_break", Describe(BooleanProperty, "For step: start a new page.") },
				{ "hidden", Describe(BooleanProperty, "For step: leave it out, its pieces are added in the next step that is shown.") },
				{ "submodel", QJsonObject{ { "type", "string" }, { "description", "For callout, and for the item callout: name of the submodel. The model is the one that uses it." } } },
				{ "item", QJsonObject{ { "type", "string" }, { "enum", QJsonArray{ "picture", "step_number", "parts_list", "callout" } }, { "description", "For move_item and reset_items. Default for reset_items: all of the step." } } },
				{ "rect", QJsonObject{ { "type", "array" }, { "maxItems", 4 }, { "items", QJsonObject{ { "type", "number" }, { "minimum", -lcInstructionsMaxRect }, { "maximum", lcInstructionsMaxRect } } },
					{ "description", "For move_item: left, top, width and height as parts of the room for the step, 0 0 1 1 is all of it. Other items don't make room, so look at the warnings and at the page." } } },
				{ "callout", Describe(BooleanProperty, "For callout: false gives the submodel pages of its own again. Default: true.") },
				{ "paper", QJsonObject{ { "type", "string" }, { "enum", QJsonArray{ "a4", "a5", "letter" } }, { "description", "For page_setup." } } },
				{ "landscape", Describe(BooleanProperty, "For page_setup.") },
				{ "size", QJsonObject{ { "type", "array" }, { "maxItems", 2 }, { "items", QJsonObject{ { "type", "number" }, { "minimum", lcInstructionsMinPageSize }, { "maximum", lcInstructionsMaxPageSize } } }, { "description", "For page_setup: width and height in millimeters, instead of paper." } } },
				{ "margins", QJsonObject{ { "type", "array" }, { "maxItems", 4 }, { "items", QJsonObject{ { "type", "number" }, { "minimum", 0 }, { "maximum", lcInstructionsMaxPageSize } } }, { "description", "For page_setup: left, top, right and bottom in millimeters." } } },
				{ "rows", QJsonObject{ { "type", "integer" }, { "minimum", 1 }, { "maximum", lcInstructionsMaxRows }, { "description", "For page_setup: rows of steps on a page." } } },
				{ "columns", QJsonObject{ { "type", "integer" }, { "minimum", 1 }, { "maximum", lcInstructionsMaxRows }, { "description", "For page_setup: columns of steps on a page." } } },
				{ "vertical", Describe(BooleanProperty, "For page_setup: go down a column before the next one, instead of across.") },
				{ "step_numbers", Describe(BooleanProperty, "For page_setup: show the numbers of the steps.") },
				{ "parts_list", Describe(BooleanProperty, "For page_setup: show the new parts of each step.") },
				{ "bom", Describe(BooleanProperty, "For page_setup: add pages with all parts at the end.") },
				{ "highlight", Describe(BooleanProperty, "For page_setup: draw an outline around new pieces.") }
			}, QJsonArray{ "op" }) } } }
		}, QJsonArray{ "ops" }),
		lcMcpAccess::Change, false, &lcMcpCommands::EditInstructions });

	mCommands.push_back(lcMcpCommand{ "export_instructions", "Export building instructions",
		"Write the building instructions to a PDF file, or to a PNG file for each page: with the path /home/me/house.png they are house-001.png and so on. Look at the pages with get_instructions_page first.",
		lcMcpMakeSchema(QJsonObject{
			{ "path", QJsonObject{ { "type", "string" }, { "maxLength", 4096 }, { "description", "Absolute path of the file, with the extension .pdf or .png." } } },
			{ "format", QJsonObject{ { "type", "string" }, { "enum", QJsonArray{ "pdf", "png" } } } },
			{ "first_page", Describe(PageProperty, "Default: 1.") },
			{ "last_page", Describe(PageProperty, "Default: the last one.") },
			{ "dpi", QJsonObject{ { "type", "integer" }, { "minimum", lcInstructionsMinDpi }, { "maximum", lcInstructionsMaxDpi }, { "description", "Resolution of the pictures, texts in a PDF file are always sharp. Default: 300 for pdf, 150 for png." } } },
			{ "overwrite", Describe(BooleanProperty, "Replace files that already exist. Only use this if the user agrees to it. Default: false.") }
		}, QJsonArray{ "path", "format" }),
		lcMcpAccess::WriteFiles, true, nullptr, nullptr, &lcMcpCommands::ExportInstructions });

	mCommands.push_back(lcMcpCommand{ "undo", "Undo",
		"Undo the last change to a model, no matter if it was made by a tool or by the user. Each model has its own history, which includes changes of the selection.",
		lcMcpMakeSchema(QJsonObject{
			{ "model", ModelProperty }
		}),
		lcMcpAccess::Change, false, &lcMcpCommands::Undo });

	mCommands.push_back(lcMcpCommand{ "redo", "Redo",
		"Repeat the last change to a model that was undone.",
		lcMcpMakeSchema(QJsonObject{
			{ "model", ModelProperty }
		}),
		lcMcpAccess::Change, false, &lcMcpCommands::Redo });
}

QString lcMcpCommands::GetInstructions()
{
	return QString::fromLatin1(
		"LeoCAD is a CAD program for LEGO models. These tools work on the project that is open in it.\n"
		"\n"
		"Units and axes are those of LDraw: x points right, y points DOWN, z points back. A stud is 20 units wide, a brick is 24 high and a plate or tile is 8 high. "
		"The origin of most bricks and plates is in the center of their top face, without the studs. To stand on the ground (y = 0) a brick is placed at y = -24, a second brick on top of it at y = -48 and a plate on top of that at y = -56. "
		"A part with an odd number of studs along an axis has a stud at its center, one with an even number doesn't, so shift it by 10 to line up the studs.\n"
		"\n"
		"Pieces are addressed by the numeric id that get_model returns. Ids don't change when pieces are edited or with undo and redo, but they do when a file is loaded again. "
		"Parts are LDraw file names such as 3001.dat. Colors are LDraw codes or names, such as 4 or Red, or any other color as \"#RRGGBB\"; a piece with color 16 takes the color of the submodel it is in.\n"
		"\n"
		"Routine: find parts with search_parts and check their size with get_part, build with attach and edit_model, look at the result with get_snapshot, find overlapping and loose parts with check_model and correct what is wrong. "
		"Don't guess part numbers. Start with get_project, and use get_model with summary for a large model. "
		"Each edit_model call is one undo step and changes nothing if one of its ops fails.\n"
		"\n"
		"Connecting pieces: attach puts a part on another piece and computes the position and rotation from the connectors of both, and list_connectors shows where these are. "
		"Prefer them to computing coordinates yourself, always for hinges, clips, bars, balls, pins, axles, turntables and everything on a part that is turned or tilted. "
		"edit_model is faster for many bricks and plates in a regular pattern.\n"
		"\n"
		"Models of more than a few hundred pieces: write the LDraw text yourself and send it with put_model, one submodel per call, with the submodels before the models that use them. "
		"Repeat a part of the design by placing the same submodel several times. If you can write files, import_models reads any number of models from one.\n"
		"\n"
		"Prints: list_part_faces shows where decorate_part can put a picture on a part. Make a simple picture with a transparent background and large shapes, place the new part with edit_model and look at it with get_snapshot.\n"
		"\n"
		"Building instructions: use submodels for the parts of a model that are built on their own. If a model has no steps, call suggest_steps for it and for its submodels, with apply once the result looks right, "
		"then look at some steps with get_snapshot and correct them with op set of edit_model. "
		"get_instructions lists the pages. Look at some of them with get_instructions_page before export_instructions, and turn the view with edit_instructions if the new pieces of a step can't be seen. "
		"Show small submodels with up to 6 steps as callouts, next to the step that uses them, with op callout of edit_instructions. "
		"The user can watch in the instructions window, which can stay open and goes to the pages that you change. Tools that change something only have to wait while pages are exported from it or printed.\n"
		"\n"
		"The user can work on the project at the same time. If a tool reports that LeoCAD is busy, wait a moment and try again. If it names a window that is open in LeoCAD, tell the user to finish or close that window, "
		"tools that only read work until then. get_project has the state of the window. If it names a tool, another call is still running and yours was not put in a queue: send it again after the reply of the other one, or cancel that one if it isn't needed anymore. Never discard unsaved changes or overwrite a file unless the user agreed to it.\n"
		"\n"
		"Example, two red 2 x 4 bricks on top of each other: edit_model with ops "
		"[{\"op\": \"add\", \"part\": \"3001.dat\", \"color\": 4, \"position\": [0, -24, 0]}, {\"op\": \"add\", \"part\": \"3001.dat\", \"color\": 4, \"position\": [0, -48, 0]}], then get_snapshot. "
		"The same without coordinates: add the first brick, then attach with {\"part\": \"3001.dat\", \"color\": 4, \"to\": <id of the first one>, \"connector\": [0, 24, 0]}, which uses the bottom of the new brick.\n");
}

const lcMcpCommand* lcMcpCommands::FindCommand(const QString& Name) const
{
	const auto Command = std::find_if(mCommands.begin(), mCommands.end(), [&Name](const lcMcpCommand& Existing) { return Existing.Name == Name; });

	return Command != mCommands.end() ? &*Command : nullptr;
}

QJsonArray lcMcpCommands::ListTools() const
{
	QJsonArray Tools;

	for (const lcMcpCommand& Command : mCommands)
	{
		const QJsonObject Annotations{
			{ "title", Command.Title },
			{ "readOnlyHint", Command.IsReadOnly() },
			{ "destructiveHint", !Command.IsReadOnly() && Command.Destructive },
			{ "openWorldHint", false }
		};

		Tools.append(QJsonObject{
			{ "name", Command.Name },
			{ "title", Command.Title },
			{ "description", Command.Description },
			{ "inputSchema", Command.InputSchema },
			{ "annotations", Annotations }
		});
	}

	return Tools;
}

bool lcMcpCommands::HasTool(const QString& Name) const
{
	return FindCommand(Name) != nullptr;
}

lcMcpToolResult lcMcpCommands::CallTool(const QString& Name, const QJsonObject& Arguments)
{
	const lcMcpStartedTool Tool = StartTool(Name, Arguments);

	return Tool.Task ? Tool.Task->Run() : Tool.Result;
}

lcMcpAccess lcMcpCommands::GetAccess(const lcMcpCommand& Command, const QJsonObject& Arguments)
{
	return Command.GetCallAccess ? Command.GetCallAccess(Arguments) : Command.Access;
}

lcMcpStartedTool lcMcpCommands::StartTool(const QString& Name, const QJsonObject& Arguments)
{
	Q_ASSERT(QThread::currentThread() == QCoreApplication::instance()->thread());

	const auto MakeError = [](const QString& Error)
	{
		return lcMcpStartedTool{ lcMcpToolResult::Error(Error), nullptr };
	};

	const lcMcpCommand* Command = FindCommand(Name);

	if (!Command)
		return MakeError(QLatin1String("Unknown tool: ") + Name);

	// Tools don't process events, so this can only happen if one of them does something wrong. Two of them at once would be worse.
	if (!mRunningTool.isEmpty())
		return MakeError(QString::fromLatin1("LeoCAD is busy with %1. Try again when it's done.").arg(mRunningTool));

	const QString Error = lcMcpValidateSchema(Arguments, Command->InputSchema);

	if (!Error.isEmpty())
		return MakeError(QLatin1String("Invalid arguments: ") + Error);

	const lcMcpAccess Access = GetAccess(*Command, Arguments);

	if (mTask && (Access != lcMcpAccess::Read || Command->Starter))
		return MakeError(GetToolState(mTaskName, mTaskTimer).Message);

	if (Access != lcMcpAccess::Read)
	{
		if (const std::optional<lcMcpBusyState> State = GetBusyState())
			return MakeError(State->Message);

		EndUnchangedEdits();
	}

	lcMcpStartedTool Tool;

	Tool.Result = RunGuarded(Command->Name, Access, [this, Command, &Arguments, &Tool]()
	{
		if (!Command->Starter)
			return (this->*Command->Handler)(Arguments);

		Tool = (this->*Command->Starter)(Arguments);

		return Tool.Result;
	});

	if (Tool.Task)
	{
		mTask = Tool.Task.get();
		mTaskName = Command->Name;
		mTaskTimer.start();
		mStatusTimer.start(LC_MCP_TASK_STATUS_TIME);

		// This is the first receiver, so another tool can be used as soon as the client has the reply.
		QObject::connect(mTask, &lcMcpTask::Finished, &mStatusTimer, [this]()
		{
			mTask.clear();
			UpdateStatus();
		});

		QObject::connect(mTask, &QObject::destroyed, &mStatusTimer, [this]() { UpdateStatus(); });
	}

	return Tool;
}

lcMcpToolResult lcMcpCommands::RunGuarded(const QString& Name, lcMcpAccess Access, const std::function<lcMcpToolResult()>& Function)
{
	const QScopedValueRollback<QString> RunningTool(mRunningTool, Name);

	mRunningTimer.start();

	try
	{
		return Function();
	}
	catch (const std::bad_alloc&)
	{
		// Everything that the tool used is free again, so there is enough memory for the answer.
		return lcMcpToolResult::Error(QString::fromLatin1("There is not enough memory for this.%1").arg(Access != lcMcpAccess::Read ? QLatin1String(" The project can be changed in part, look at it before you go on.") : QLatin1String()));
	}
}

std::function<bool()> lcMcpCommands::GetPollFunction()
{
	mPollTimer.start();

	return [this]()
	{
		// Calls that are sent in the first moment wait, like they do for a task that was just started.
		if (mRunningTimer.elapsed() < mPollDelay || mPollTimer.elapsed() < mPollInterval)
			return true;

		const bool Continue = !lcMcpIsQuitRequested() && (!mPollFunction || mPollFunction());

		mPollTimer.start();

		return Continue;
	};
}

std::unique_ptr<lcMcpTask> lcMcpCommands::StartModelTask(const QString& Name, lcMcpAccess Access, const lcModel* Model, lcMcpModelWork Work)
{
	Work.RunGuarded = [this, Name, Access](const std::function<lcMcpToolResult()>& Function) { return RunGuarded(Name, Access, Function); };

	std::unique_ptr<lcMcpModelTask> Task = std::make_unique<lcMcpModelTask>(Model, Name, std::move(Work));

	Task->Start();

	return Task;
}

bool lcMcpCommands::MustWait(const QString& Name, const QJsonObject& Arguments) const
{
	if (!mRunningTool.isEmpty())
		return true;

	if (!mTask || mTaskTimer.hasExpired(LC_MCP_TASK_WAIT_TIME))
		return false;

	const lcMcpCommand* const Command = FindCommand(Name);

	return Command && (Command->Starter || GetAccess(*Command, Arguments) != lcMcpAccess::Read);
}

lcMcpBusyState lcMcpCommands::GetToolState(const QString& Name, const QElapsedTimer& Timer)
{
	const QString Message = QString::fromLatin1("LeoCAD is busy with %1, which has been running for %2 seconds. Try again when it's done, or cancel it. get_project says if it's still running.").arg(Name, QString::number(Timer.elapsed() / 1000));

	return lcMcpBusyState{ lcMcpBusyReason::Tool, Message, QString() };
}

QJsonObject lcMcpCommands::GetToolData(const QString& Name, const QElapsedTimer& Timer) const
{
	QJsonObject Data{ { "name", Name }, { "seconds", Timer.elapsed() / 1000.0 } };

	if (const std::optional<lcMcpTask::lcProgress> Progress = mTask ? mTask->GetProgress() : std::nullopt)
	{
		Data.insert(QLatin1String("done"), Progress->Done);
		Data.insert(QLatin1String("total"), Progress->Total);
	}

	return Data;
}

lcMcpToolResult lcMcpCommands::CallToolWhilePolling(const QString& Name, const QJsonObject& Arguments)
{
	Q_UNUSED(Arguments);

	const lcMcpBusyState State = GetToolState(mRunningTool, mRunningTimer);

	if (Name != QLatin1String("get_project"))
		return lcMcpToolResult::Error(State.Message);

	// The project is being changed, so nothing about it is certain.
	return lcMcpToolResult::Success(State.Message + QLatin1String(" The project can't be described before that.\n"),
		QJsonObject{ { "state", QJsonObject{ { "accepts_changes", false }, { "reason", "tool" }, { "message", State.Message }, { "tool", GetToolData(mRunningTool, mRunningTimer) } } } });
}

void lcMcpCommands::UpdateStatus()
{
	if (!mTask)
		mStatusTimer.stop();

	if (!gMainWindow)
		return;

	QString Text;

	if (mTask)
	{
		const std::optional<lcMcpTask::lcProgress> Progress = mTask->GetProgress();
		const QString Seconds = QString::number(mTaskTimer.elapsed() / 1000);

		if (Progress)
			Text = QCoreApplication::translate("lcMcpCommands", "MCP: %1, %2 of %3, %4 s").arg(mTaskName, QString::number(Progress->Done), QString::number(Progress->Total), Seconds);
		else
			Text = QCoreApplication::translate("lcMcpCommands", "MCP: %1, %2 s").arg(mTaskName, Seconds);
	}

	gMainWindow->SetMcpTool(Text, [Task = mTask]()
	{
		if (Task)
			Task->Stop(QLatin1String("The user canceled this in the window of LeoCAD. Ask before you try it again."));
	});
}

bool lcMcpCommands::IsProjectInUse()
{
	const std::optional<lcMcpBusyState> State = GetBusyState();

	return State && (State->Reason == lcMcpBusyReason::Exporting || State->Reason == lcMcpBusyReason::Mouse || State->Reason == lcMcpBusyReason::Editing);
}

// Returns true if a widget needs all mouse events, for example while the user drags something out of it.
static bool lcMcpIsMouseGrabbed()
{
	if (QWidget::mouseGrabber())
		return true;

	// The widget where a drag started owns it until it ends.
	const QWidgetList Widgets = QApplication::topLevelWidgets();

	return std::any_of(Widgets.begin(), Widgets.end(), [](const QWidget* Widget) { return Widget->findChild<QDrag*>() != nullptr; });
}

static constexpr char gMcpIndependentDialog[] = "lcMcpIndependentDialog";

void lcMcpSetIndependentDialog(QDialog* Dialog)
{
	Dialog->setProperty(gMcpIndependentDialog, true);
}

bool lcMcpCommands::AreDialogsIndependent()
{
	// A dialog of the system without a widget can belong to anything.
	if (!QApplication::activeModalWidget())
		return false;

	const auto IsIndependent = [](const QWidget* Dialog)
	{
		const QWidget* Outermost = Dialog;

		for (const QWidget* Parent = Dialog->parentWidget(); Parent; Parent = Parent->parentWidget())
			if (Parent->isWindow() && Parent->isModal())
				Outermost = Parent;

		return Outermost->property(gMcpIndependentDialog).toBool();
	};

	const QWidgetList Widgets = QApplication::topLevelWidgets();

	return std::all_of(Widgets.begin(), Widgets.end(), [&IsIndependent](const QWidget* Widget) { return !Widget->isVisible() || !Widget->isModal() || IsIndependent(Widget); });
}

std::optional<lcMcpBusyState> lcMcpCommands::GetDialogState()
{
	// Some systems have dialogs of their own, which can be a window without a widget.
	const QWidget* const Dialog = QApplication::activeModalWidget();
	const QWindow* const Window = QGuiApplication::modalWindow();

	if (!Dialog && !Window)
		return std::nullopt;

	const auto GetText = [](const QString& Text)
	{
		constexpr int MaxLength = 200;
		const QString Plain = (Qt::mightBeRichText(Text) ? QTextDocumentFragment::fromHtml(Text).toPlainText() : Text).simplified();

		return Plain.size() > MaxLength ? Plain.left(MaxLength) + QLatin1String("...") : Plain;
	};

	QString Title = Dialog ? Dialog->windowTitle() : Window->title();
	Title = GetText(Title.remove(QLatin1String("[*]")));

	if (const QProgressDialog* const Progress = qobject_cast<const QProgressDialog*>(Dialog))
	{
		if (Title.isEmpty())
			Title = GetText(Progress->labelText());

		return lcMcpBusyState{ lcMcpBusyReason::Progress, QString::fromLatin1("LeoCAD is busy with '%1'. Try again when it's done. Tools that only read work meanwhile.").arg(Title), Title };
	}

	const QMessageBox* const MessageBox = qobject_cast<const QMessageBox*>(Dialog);

	if (MessageBox || Title.isEmpty())
	{
		// Some systems don't show the title of a message.
		const QString Question = MessageBox ? GetText(MessageBox->text()) : QString();
		const QString Message = QString::fromLatin1("This tool can't be used while LeoCAD waits for an answer of the user to %1. Ask the user to answer it, then try again. Tools that only read work meanwhile.");

		return lcMcpBusyState{ lcMcpBusyReason::Dialog, Message.arg(Question.isEmpty() ? QString::fromLatin1("a dialog") : QString::fromLatin1("'%1'").arg(Title.isEmpty() ? Question : Title + QLatin1String(": ") + Question)), Title.isEmpty() ? Question : Title };
	}

	return lcMcpBusyState{ lcMcpBusyReason::Dialog, QString::fromLatin1("This tool can't be used while the window '%1' is open in LeoCAD. Ask the user to finish or close it, then try again. Tools that only read work meanwhile.").arg(Title), Title };
}

std::optional<lcMcpBusyState> lcMcpCommands::GetBusyState()
{
	if (const lcMcpProjectUse* const ProjectUse = lcMcpProjectUse::GetCurrent())
	{
		const QString Task = ProjectUse->GetStatus().isEmpty() ? ProjectUse->GetTitle() : ProjectUse->GetTitle() + QLatin1String(": ") + ProjectUse->GetStatus();
		const QString Message = QString::fromLatin1("LeoCAD has been exporting or printing the building instructions for %1 seconds ('%2'). The project can't be changed meanwhile. Try again when it's done. Tools that only read work meanwhile.");

		return lcMcpBusyState{ lcMcpBusyReason::Exporting, Message.arg(QString::number(ProjectUse->GetSeconds()), Task), ProjectUse->GetTitle() };
	}

	if (const std::optional<lcMcpBusyState> State = GetDialogState(); State && !AreDialogsIndependent())
		return State;

	const Project* CurrentProject = lcGetActiveProject();

	if (!CurrentProject)
		return lcMcpBusyState{ lcMcpBusyReason::NoProject, QLatin1String("No project is open."), QString() };

	if (!gMainWindow || !gMainWindow->GetActiveView())
		return lcMcpBusyState{ lcMcpBusyReason::NoWindow, QLatin1String("This tool needs the LeoCAD window, which is not open."), QString() };

	const bool PointerInWindow = QGuiApplication::applicationState() == Qt::ApplicationActive && QApplication::topLevelAt(QCursor::pos());

	if (lcView::IsAnyViewTracking() || lcMcpIsMouseGrabbed() || IsMouseBusy(QGuiApplication::mouseButtons(), QCursor::pos(), GetMouseTimeout(PointerInWindow)))
		return lcMcpBusyState{ lcMcpBusyReason::Mouse, QLatin1String("LeoCAD is busy because the user is using the mouse in it. Try again in a moment."), QString() };

	if (QApplication::activePopupWidget())
		return lcMcpBusyState{ lcMcpBusyReason::Menu, QLatin1String("LeoCAD is busy because the user has a menu open. Try again in a moment."), QString() };

	const lcMcpBusyState FieldState{ lcMcpBusyReason::Editing, QLatin1String("LeoCAD is busy because the user is changing a number in the properties. Ask the user to press Return or Escape or to leave the field, then try again."), QString() };

	// Tools update the fields, which would replace a text that isn't complete.
	const QList<lcDoubleSpinBox*> Fields = gMainWindow->findChildren<lcDoubleSpinBox*>();

	if (std::any_of(Fields.begin(), Fields.end(), [](const lcDoubleSpinBox* Field) { return Field->HasIncompleteText(); }))
		return FieldState;

	if (const lcPropertiesWidget* const Properties = gMainWindow->findChild<lcPropertiesWidget*>(); Properties && Properties->HasUnfinishedText())
		return lcMcpBusyState{ lcMcpBusyReason::Editing, QLatin1String("LeoCAD is busy because the user is typing in the properties. Ask the user to press Return or to leave the field, then try again."), QString() };

	for (const std::unique_ptr<lcModel>& Model : CurrentProject->GetModels())
	{
		if (!Model->IsEditActive() || Model->IsPropertyEditUnchanged())
			continue;

		if (Model->IsEditingProperty())
			return FieldState;

		return lcMcpBusyState{ lcMcpBusyReason::Editing, QString::fromLatin1("LeoCAD is busy because the user is changing a value in model '%1'. Try again in a moment.").arg(Model->GetFileName()), QString() };
	}

	return std::nullopt;
}

void lcMcpCommands::EndUnchangedEdits()
{
	gMainWindow->FinishInstructionsChanges();

	for (const std::unique_ptr<lcModel>& Model : lcGetActiveProject()->GetModels())
		if (Model->IsEditActive())
			Model->DiscardUnchangedPropertyEdit();
}

bool lcMcpCommands::IsMouseBusy(Qt::MouseButtons Buttons, const QPoint& Position, int Timeout)
{
	// The views, dragging and the properties that are being edited are checked on their own, this is only needed for other widgets that are being used.
	// Qt never finds out about a button that is released over the window of another program, so stop believing it when the mouse doesn't move.
	static QElapsedTimer Timer;
	static Qt::MouseButtons LastButtons = Qt::NoButton;
	static QPoint LastPosition;

	if (Buttons == Qt::NoButton)
	{
		LastButtons = Qt::NoButton;
		return false;
	}

	if (Buttons != LastButtons || Position != LastPosition)
	{
		LastButtons = Buttons;
		LastPosition = Position;
		Timer.start();
	}

	return !Timer.hasExpired(Timeout);
}

int lcMcpCommands::GetMouseTimeout(bool PointerInWindow)
{
	// The release can only be missed over another window. Over one of LeoCAD the next move of the mouse corrects the state, so the user is probably holding
	// a scroll bar or an item of a list. There is still a limit, because some systems don't update the position outside of the window.
	return PointerInWindow ? 60000 : 10000;
}

lcResult<lcModel*> lcMcpCommands::GetModelArgument(const QJsonObject& Arguments)
{
	const Project* CurrentProject = lcGetActiveProject();

	if (!CurrentProject || !CurrentProject->GetActiveModel())
		return lcUnexpected(QLatin1String("No project is open."));

	const QJsonValue Name = Arguments.value(QLatin1String("model"));

	if (Name.isUndefined())
		return CurrentProject->GetActiveModel();

	if (lcModel* Model = CurrentProject->GetModel(Name.toString()))
		return Model;

	for (const std::unique_ptr<lcModel>& Model : CurrentProject->GetModels())
		if (!Model->GetFileName().compare(Name.toString(), Qt::CaseInsensitive))
			return Model.get();

	return lcUnexpected(QString::fromLatin1("There is no model named '%1' in the project, use list_models to see their names.").arg(Name.toString()));
}
