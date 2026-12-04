extends Node3D

const ROW_HEADER := "step,time_ns,chest_mm,tumour_mm,target_low_mm,target_high_mm,beam_on,dose_inside_ns,dose_outside_ns"
const IMAGE_SIZE := Vector2i(960, 540)
const TORSO_X := -1.05
const TARGET_BASE := -0.13
const POSITION_SCALE := 0.26
# The look: a calm treatment room. Same palette as the console (src/console/web/ui.css).
const TEXT := Color("#12302b")
const SOFT := Color("#4a625d")
const GREEN := Color("#1f9d84")   # target window
const AMBER := Color("#e0a526")   # beam
const AMBER_SOFT := Color("#f1cf7e")
const INK := Color("#12302b")     # tumour
const LINE := Color("#d3e2de")
const PANEL := Color("#ffffff")
const WASH := Color("#e7f2ef")
const CHEST := Color("#4aa797")

var steps: Array[PackedStringArray] = []
var next_step := 0
var chest: MeshInstance3D
var tumour: MeshInstance3D
var target: Node3D
var beam: Node3D
var overlay: CanvasLayer
var beam_status: Label
var chest_value: Label
var tumour_value: Label
var target_value: Label
var dose_value: Label
var elapsed: ColorRect
var beam_pill: ColorRect


func _ready() -> void:
	AudioServer.set_bus_mute(0, true)
	var args := OS.get_cmdline_user_args()
	if args.size() != 2 or not args[0].is_valid_int() or not args[1].is_valid_int():
		abort_capture("missing capture window position")
		return
	var position := Vector2i(int(args[0]), int(args[1]))
	var left_edge := -2048
	for screen in DisplayServer.get_screen_count():
		left_edge = mini(left_edge, DisplayServer.screen_get_position(screen).x)
	if position.x + IMAGE_SIZE.x + 100 >= left_edge:
		abort_capture("capture window position is too close to a screen")
		return
	DisplayServer.window_set_position(position)
	if DisplayServer.window_get_position().x + IMAGE_SIZE.x + 100 >= left_edge:
		abort_capture("capture window did not move away from the screens")
		return
	DisplayServer.window_set_size(IMAGE_SIZE)

	if not read_steps():
		return
	build_scene()
	build_overlay()


func abort_capture(message: String) -> void:
	push_error(message)
	set_process(false)
	get_tree().quit(1)


func read_steps() -> bool:
	var file := FileAccess.open("res://steps.csv", FileAccess.READ)
	if file == null or file.get_line() != ROW_HEADER:
		abort_capture("missing patient step header")
		return false
	while file.get_position() < file.get_length():
		var row := file.get_csv_line()
		if row.size() != 9 or not row[0].is_valid_int() or int(row[0]) != steps.size() + 1:
			abort_capture("invalid patient step number or column count")
			return false
		for field in [1, 6, 7, 8]:
			if not row[field].is_valid_int():
				abort_capture("invalid time, dose or beam state")
				return false
		for field in [2, 3, 4, 5]:
			if not row[field].is_valid_float() or not is_finite(float(row[field])):
				abort_capture("invalid patient position")
				return false
		if row[6] not in ["0", "1"] or float(row[4]) > float(row[5]):
			abort_capture("invalid beam state or target bounds")
			return false
		steps.append(row)
	if steps.is_empty():
		abort_capture("no patient steps")
		return false
	return true


func _process(_delta: float) -> void:
	if next_step >= steps.size():
		return
	var row := steps[next_step]
	next_step += 1
	var chest_mm := float(row[2])
	var tumour_mm := float(row[3])
	chest.position.y = chest_mm * 0.09
	chest.scale.x = 1.0 + chest_mm * 0.026
	chest.scale.z = 1.0 + chest_mm * 0.05
	tumour.position.y = TARGET_BASE + tumour_mm * POSITION_SCALE
	target.get_child(0).position.y = TARGET_BASE + float(row[4]) * POSITION_SCALE
	target.get_child(1).position.y = TARGET_BASE + float(row[5]) * POSITION_SCALE
	beam.position.y = (target.get_child(0).position.y + target.get_child(1).position.y) * 0.5
	beam.visible = row[6] == "1"
	beam_status.text = "BEAM ON" if beam.visible else "BEAM HOLD"
	beam_pill.color = AMBER if beam.visible else WASH
	chest_value.text = "%+.2f mm" % chest_mm
	tumour_value.text = "%+.2f mm" % tumour_mm
	target_value.text = "%+.2f to %+.2f mm" % [float(row[4]), float(row[5])]
	dose_value.text = "%d ms in   /   %d ms out" % [
		int(row[7]) / 1000000, int(row[8]) / 1000000,
	]
	elapsed.size.x = 222.0 * next_step / steps.size()


func material(colour: Color) -> StandardMaterial3D:
	var paint := StandardMaterial3D.new()
	paint.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	paint.albedo_color = colour
	return paint


func shape(parent: Node3D, mesh: Mesh, location: Vector3, paint: Material) -> MeshInstance3D:
	var item := MeshInstance3D.new()
	item.mesh = mesh
	item.position = location
	item.material_override = paint
	parent.add_child(item)
	return item


func box(parent: Node3D, location: Vector3, size: Vector3, paint: Material) -> MeshInstance3D:
	var mesh := BoxMesh.new()
	mesh.size = size
	return shape(parent, mesh, location, paint)


func build_scene() -> void:
	var grid := material(Color("#dbe8e4"))
	for index in range(13):
		box(self, Vector3(-4.55 + index * 0.5, -0.1, -1.0), Vector3(0.008, 3.2, 0.01), grid)
	for index in range(7):
		box(self, Vector3(-1.55, -1.6 + index * 0.5, -1.0), Vector3(6.0, 0.008, 0.01), grid)

	var tissue := material(Color.WHITE)
	tissue.vertex_color_use_as_albedo = true
	tissue.vertex_color_is_srgb = true
	tissue.cull_mode = BaseMaterial3D.CULL_DISABLED
	chest = shape(self, torso_mesh(), Vector3(TORSO_X, 0, 0), tissue)

	var guide := material(Color("#9db5ae"))
	box(self, Vector3(TORSO_X, TARGET_BASE, 1.03), Vector3(0.013, 1.7, 0.018), guide)
	target = Node3D.new()
	target.position = Vector3(TORSO_X, 0, 1.11)
	add_child(target)
	for side in [-1, 1]:
		var rail := Node3D.new()
		target.add_child(rail)
		var green_paint := material(GREEN)
		box(rail, Vector3.ZERO, Vector3(1.06, 0.027, 0.02), green_paint)
		for end in [-1, 1]:
			box(rail, Vector3(end * 0.52, -side * 0.062, 0), Vector3(0.024, 0.11, 0.02), green_paint)

	beam = Node3D.new()
	beam.position = Vector3(TORSO_X, TARGET_BASE, 1.19)
	add_child(beam)
	box(beam, Vector3(-1.52, 0, 0), Vector3(3.03, 0.135, 0.02), material(AMBER_SOFT))
	box(beam, Vector3(-1.52, 0, 0.015), Vector3(3.03, 0.047, 0.02), material(AMBER))
	box(self, Vector3(-4.08, TARGET_BASE, 1.23), Vector3(0.11, 0.28, 0.08), material(Color("#6c817c")))

	var nodule := SphereMesh.new()
	nodule.radius = 0.125
	nodule.height = 0.25
	tumour = shape(self, nodule, Vector3(TORSO_X, TARGET_BASE, 1.30), material(INK))


func torso_mesh() -> ArrayMesh:
	# Cross sections give the neck, shoulders, rib cage and waist different profiles.
	var rings := [
		Vector3(-1.49, 0.55, 0.27), Vector3(-1.35, 0.77, 0.34),
		Vector3(-1.0, 0.78, 0.37), Vector3(-0.56, 0.96, 0.45),
		Vector3(-0.12, 1.15, 0.52), Vector3(0.33, 1.32, 0.52),
		Vector3(0.72, 1.4, 0.47), Vector3(0.97, 1.26, 0.40),
		Vector3(1.10, 0.69, 0.31), Vector3(1.18, 0.41, 0.24),
		Vector3(1.25, 0.36, 0.23),
	]
	var surface := SurfaceTool.new()
	surface.begin(Mesh.PRIMITIVE_TRIANGLES)
	const SEGMENTS := 80
	const RING_STEPS := 8
	var rows := (rings.size() - 1) * RING_STEPS + 1
	for row in rows:
		var segment := mini(row / RING_STEPS, rings.size() - 2)
		var fraction := float(row - segment * RING_STEPS) / RING_STEPS
		var ring: Vector3 = rings[segment].cubic_interpolate(
			rings[segment + 1], rings[maxi(0, segment - 1)],
			rings[mini(rings.size() - 1, segment + 2)], fraction,
		)
		for side in SEGMENTS:
			var angle := TAU * side / SEGMENTS
			var front := cos(angle)
			var shine := clampf(0.30 + 0.44 * front - 0.24 * sin(angle), 0.0, 1.0)
			var rib := pow(0.5 + 0.5 * cos((ring.x + 0.19 * absf(sin(angle))) * 25.0), 9.0)
			var rib_mask := smoothstep(-1.03, -0.6, ring.x) * (1.0 - smoothstep(0.38, 0.87, ring.x))
			var tone := Color("#5db3a3").lerp(Color("#cdeee6"), shine)
			tone = tone.lerp(Color("#f1fbf8"), rib * rib_mask * maxf(front, 0.0) * 0.6)
			surface.set_color(tone)
			surface.add_vertex(Vector3(sin(angle) * ring.y, ring.x, front * ring.z))
	for row in rows - 1:
		for side in SEGMENTS:
			var a := row * SEGMENTS + side
			var b := row * SEGMENTS + (side + 1) % SEGMENTS
			for index in [a, b, a + SEGMENTS, b, b + SEGMENTS, a + SEGMENTS]:
				surface.add_index(index)
	return surface.commit()


func rect(location: Vector2, size: Vector2, colour: Color) -> ColorRect:
	var item := ColorRect.new()
	item.position = location
	item.size = size
	item.color = colour
	overlay.add_child(item)
	return item


func label(content: String, location: Vector2, size: int, colour: Color) -> Label:
	var item := Label.new()
	item.text = content
	item.position = location
	item.add_theme_font_size_override("font_size", size)
	item.add_theme_color_override("font_color", colour)
	overlay.add_child(item)
	return item


func build_overlay() -> void:
	overlay = CanvasLayer.new()
	add_child(overlay)
	label("EXHALE GATE  /  PATIENT VIEW", Vector2(42, 28), 15, SOFT)
	label("The beam waits for the breath.", Vector2(40, 53), 37, TEXT)
	rect(Vector2(40, 110), Vector2(880, 1), LINE)
	rect(Vector2(665, 135), Vector2(255, 314), LINE)
	rect(Vector2(666, 136), Vector2(253, 312), PANEL)
	beam_pill = rect(Vector2(682, 148), Vector2(222, 44), WASH)
	beam_status = label("", Vector2(694, 153), 27, TEXT)
	rect(Vector2(682, 202), Vector2(222, 1), LINE)
	label("CHEST POSITION", Vector2(682, 218), 13, SOFT)
	chest_value = label("", Vector2(682, 236), 22, TEXT)
	label("TUMOUR POSITION", Vector2(682, 270), 13, SOFT)
	tumour_value = label("", Vector2(682, 288), 22, TEXT)
	label("TARGET WINDOW", Vector2(682, 321), 13, SOFT)
	target_value = label("", Vector2(682, 337), 21, TEXT)
	label("MODEL DOSE", Vector2(682, 369), 13, SOFT)
	dose_value = label("", Vector2(682, 386), 21, TEXT)
	rect(Vector2(682, 428), Vector2(222, 3), LINE)
	elapsed = rect(Vector2(682, 428), Vector2(0, 3), GREEN)
	rect(Vector2(40, 471), Vector2(880, 1), LINE)
	var entries := [["Chest", CHEST], ["Tumour", INK],
		["Target window", GREEN], ["Beam path", AMBER]]
	for index in entries.size():
		var x: int = [42, 179, 318, 489][index]
		rect(Vector2(x, 498), Vector2(12, 5), entries[index][1])
		label(entries[index][0], Vector2(x + 21, 486), 17, TEXT)
	label("Motion enlarged for clarity", Vector2(700, 489), 15, SOFT)
