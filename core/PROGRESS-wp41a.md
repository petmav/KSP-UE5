# PROGRESS WP-41a (editor scene in the game host, core side)

- 1 scene: open from the space centre / main menu, restore, load, exit, launch, revert: done, gate capi.editor.
- 2 part list: categories, search, sorting, availability: done; checked against the .cfg files.
- 3 building with mouse and keys: pick, attach (node, surface), detach, delete, copy, rotation keys, symmetry (radial, mirror), angle snap, offset, rotate,
  root tool, undo / redo: done, gate capi.editor.
- 4 view for drawing: done (kspcore_editor_view, staging view, part window with switches and sliders through WP-UE-04d's setter); resource amounts and variants cannot be changed yet.
- 5 save / load, crew, engineer's report, launch checks: done.
- WP-40b's Python simulator had the same fault as the port (children did not follow a moved part): corrected, reference regenerated.
- found and fixed: engines, RCS, pods, wheels were no IResourceConsumer; kerbals and the flag had a part category; undo kept destroyed parts.
- open: see STATUS.md "WP-41a", "Not done".
