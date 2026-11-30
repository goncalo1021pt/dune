extends SceneTree

# Compiles every committed GDScript inside a running project, so autoload
# globals (Settings, Router) resolve the way they do in the game.
# `godot --check-only` can't do this: it compiles scripts in isolation and
# rejects any reference to an autoload.
#   godot --headless --path godot -s res://tests/scripts_compile_test.gd

const SKIP_DIRS := ["res://addons", "res://assets", "res://.godot"]

func _initialize() -> void:
	_run()

func _run() -> void:
	await process_frame   # autoloads join the tree after _initialize
	var scripts := _find_scripts("res://")
	var failed: Array[String] = []
	for path in scripts:
		# Default cache mode: scripts already running (this test, the
		# autoloads) are reused. Bypassing the cache would replace the running
		# script and crash the VM.
		var s := ResourceLoader.load(path) as GDScript
		if s == null or not s.can_instantiate():
			failed.append(path)
	for f in failed:
		printerr("  FAIL: does not compile: ", f)
	print("scripts_compile_test: %d scripts, %d failed" % [scripts.size(), failed.size()])
	print("PASS" if failed.is_empty() else "FAIL")
	quit(0 if failed.is_empty() else 1)

func _find_scripts(dir_path: String) -> Array[String]:
	var out: Array[String] = []
	if dir_path.trim_suffix("/") in SKIP_DIRS:
		return out
	var dir := DirAccess.open(dir_path)
	if dir == null:
		return out
	for f in dir.get_files():
		if f.ends_with(".gd"):
			out.append(dir_path.path_join(f))
	for d in dir.get_directories():
		out.append_array(_find_scripts(dir_path.path_join(d)))
	out.sort()
	return out
