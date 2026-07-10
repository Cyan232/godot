/**************************************************************************/
/*  nanite_editor_plugin.h                                                */
/**************************************************************************/
/* Editor toolbar menu for NaniteInstance3D (and MeshInstance3D           */
/* conversion): rebake, collision generation, and debug view switching.   */
/**************************************************************************/

#pragma once

#ifdef TOOLS_ENABLED

#include "editor/plugins/editor_plugin.h"

class MenuButton;

class NaniteEditorPlugin : public EditorPlugin {
	GDCLASS(NaniteEditorPlugin, EditorPlugin);

	enum {
		MENU_REBAKE,
		MENU_CREATE_TRIMESH_STATIC_BODY,
		MENU_CREATE_CONVEX_SIBLING,
		MENU_VIEW_SHADED,
		MENU_VIEW_LOD,
		MENU_VIEW_CLUSTERS,
		MENU_VIEW_APPLY_ALL,
		MENU_CONVERT_MESH_INSTANCE,
	};

	MenuButton *menu = nullptr;
	ObjectID edited_id;

	void _menu_pressed(int p_id);
	void _rebuild_menu();
	void _apply_view_to_children(Node *p_node, int p_mode);

protected:
	static void _bind_methods() {}

public:
	virtual String get_plugin_name() const override { return "Nanite"; }
	virtual bool handles(Object *p_object) const override;
	virtual void edit(Object *p_object) override;
	virtual void make_visible(bool p_visible) override;

	NaniteEditorPlugin();
};

#endif // TOOLS_ENABLED
