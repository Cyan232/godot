/**************************************************************************/
/*  nanite_editor_plugin.cpp                                              */
/**************************************************************************/

#ifdef TOOLS_ENABLED

#include "nanite_editor_plugin.h"

#include "../nanite_instance_3d.h"

#include "core/object/callable_mp.h"
#include "editor/editor_data.h"
#include "editor/editor_interface.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/3d/physics/static_body_3d.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/resources/3d/concave_polygon_shape_3d.h"
#include "scene/resources/3d/convex_polygon_shape_3d.h"

NaniteEditorPlugin::NaniteEditorPlugin() {
	menu = memnew(MenuButton);
	menu->set_text(TTR("Nanite"));
	menu->set_switch_on_hover(true);
	menu->get_popup()->connect("id_pressed", callable_mp(this, &NaniteEditorPlugin::_menu_pressed));
	add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU, menu);
	menu->hide();
}

bool NaniteEditorPlugin::handles(Object *p_object) const {
	if (Object::cast_to<NaniteInstance3D>(p_object)) {
		return true;
	}
	MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(p_object);
	return mi != nullptr && mi->get_mesh().is_valid();
}

void NaniteEditorPlugin::edit(Object *p_object) {
	edited_id = p_object ? p_object->get_instance_id() : ObjectID();
	_rebuild_menu();
}

void NaniteEditorPlugin::make_visible(bool p_visible) {
	menu->set_visible(p_visible);
}

void NaniteEditorPlugin::_rebuild_menu() {
	PopupMenu *popup = menu->get_popup();
	popup->clear();

	Object *obj = ObjectDB::get_instance(edited_id);
	NaniteInstance3D *nanite = Object::cast_to<NaniteInstance3D>(obj);
	if (nanite != nullptr) {
		popup->add_item(TTR("Rebake From Source Mesh"), MENU_REBAKE);
		popup->set_item_disabled(popup->get_item_count() - 1, nanite->get_source_mesh().is_null());
		popup->add_separator();
		popup->add_item(TTR("Create Trimesh Static Body (Child)"), MENU_CREATE_TRIMESH_STATIC_BODY);
		popup->add_item(TTR("Create Convex Collision Sibling"), MENU_CREATE_CONVEX_SIBLING);
		popup->add_separator(TTR("Debug View"));
		popup->add_radio_check_item(TTR("Shaded"), MENU_VIEW_SHADED);
		popup->add_radio_check_item(TTR("LOD Levels"), MENU_VIEW_LOD);
		popup->add_radio_check_item(TTR("Clusters"), MENU_VIEW_CLUSTERS);
		int mode = (int)nanite->get_debug_mode();
		popup->set_item_checked(popup->get_item_index(MENU_VIEW_SHADED), mode == 0);
		popup->set_item_checked(popup->get_item_index(MENU_VIEW_LOD), mode == 1);
		popup->set_item_checked(popup->get_item_index(MENU_VIEW_CLUSTERS), mode == 2);
		popup->add_item(TTR("Apply Current View to All Instances"), MENU_VIEW_APPLY_ALL);
		return;
	}
	MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(obj);
	if (mi != nullptr) {
		popup->add_item(TTR("Convert to NaniteInstance3D"), MENU_CONVERT_MESH_INSTANCE);
	}
}

void NaniteEditorPlugin::_apply_view_to_children(Node *p_node, int p_mode) {
	NaniteInstance3D *nanite = Object::cast_to<NaniteInstance3D>(p_node);
	if (nanite != nullptr) {
		nanite->set_debug_mode((NaniteInstance3D::DebugMode)p_mode);
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_apply_view_to_children(p_node->get_child(i), p_mode);
	}
}

void NaniteEditorPlugin::_menu_pressed(int p_id) {
	Object *obj = ObjectDB::get_instance(edited_id);
	Node *scene_root = EditorInterface::get_singleton()->get_edited_scene_root();
	NaniteInstance3D *nanite = Object::cast_to<NaniteInstance3D>(obj);

	switch (p_id) {
		case MENU_REBAKE: {
			ERR_FAIL_NULL(nanite);
			nanite->rebake_from_source(true);
		} break;

		case MENU_CREATE_TRIMESH_STATIC_BODY: {
			ERR_FAIL_NULL(nanite);
			Ref<Mesh> src = nanite->get_source_mesh();
			ERR_FAIL_COND_MSG(src.is_null(), "Assign a source_mesh first - collision shapes are generated from the source triangles.");
			Ref<ConcavePolygonShape3D> shape = src->create_trimesh_shape();
			ERR_FAIL_COND(shape.is_null());
			StaticBody3D *body = memnew(StaticBody3D);
			body->set_name(String(nanite->get_name()) + "_body");
			CollisionShape3D *cshape = memnew(CollisionShape3D);
			cshape->set_name("CollisionShape3D");
			cshape->set_shape(shape);
			body->add_child(cshape);
			nanite->add_child(body);
			if (scene_root != nullptr) {
				body->set_owner(scene_root);
				cshape->set_owner(scene_root);
			}
		} break;

		case MENU_CREATE_CONVEX_SIBLING: {
			ERR_FAIL_NULL(nanite);
			Ref<Mesh> src = nanite->get_source_mesh();
			ERR_FAIL_COND_MSG(src.is_null(), "Assign a source_mesh first - collision shapes are generated from the source triangles.");
			Node *parent = nanite->get_parent();
			ERR_FAIL_NULL_MSG(parent, "The NaniteInstance3D needs a parent (e.g. a RigidBody3D) for a collision sibling.");
			Ref<ConvexPolygonShape3D> shape = src->create_convex_shape(true, false);
			ERR_FAIL_COND(shape.is_null());
			CollisionShape3D *cshape = memnew(CollisionShape3D);
			cshape->set_name(String(nanite->get_name()) + "_colshape");
			cshape->set_shape(shape);
			parent->add_child(cshape);
			cshape->set_transform(nanite->get_transform());
			if (scene_root != nullptr) {
				cshape->set_owner(scene_root);
			}
		} break;

		case MENU_VIEW_SHADED:
		case MENU_VIEW_LOD:
		case MENU_VIEW_CLUSTERS: {
			ERR_FAIL_NULL(nanite);
			int mode = 0;
			if (p_id == MENU_VIEW_LOD) {
				mode = 1;
			} else if (p_id == MENU_VIEW_CLUSTERS) {
				mode = 2;
			}
			nanite->set_debug_mode((NaniteInstance3D::DebugMode)mode);
			_rebuild_menu();
		} break;

		case MENU_VIEW_APPLY_ALL: {
			ERR_FAIL_NULL(nanite);
			if (scene_root != nullptr) {
				_apply_view_to_children(scene_root, (int)nanite->get_debug_mode());
			}
		} break;

		case MENU_CONVERT_MESH_INSTANCE: {
			MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(obj);
			ERR_FAIL_NULL(mi);
			Ref<Mesh> mesh = mi->get_mesh();
			ERR_FAIL_COND(mesh.is_null());
			NaniteInstance3D *ni = memnew(NaniteInstance3D);
			ni->set_name(mi->get_name());
			ni->set_transform(mi->get_transform());
			mi->replace_by(ni, true);
			if (scene_root != nullptr) {
				ni->set_owner(scene_root);
			}
			// bake after entering the tree so resource saving and logs behave
			ni->set_source_mesh(mesh);
			memdelete(mi);
			EditorInterface::get_singleton()->get_selection()->clear();
			EditorInterface::get_singleton()->get_selection()->add_node(ni);
		} break;
	}
}

#endif // TOOLS_ENABLED
