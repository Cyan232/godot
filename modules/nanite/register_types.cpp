/**************************************************************************/
/*  register_types.cpp                                                    */
/**************************************************************************/

#include "register_types.h"

#include "core/object/class_db.h"

#include "nanite_builder.h"
#include "nanite_instance_3d.h"
#include "nanite_mesh.h"

#ifdef TOOLS_ENABLED
#include "editor/nanite_editor_plugin.h"
#endif

void initialize_nanite_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		GDREGISTER_CLASS(NaniteMesh);
		GDREGISTER_CLASS(NaniteInstance3D);
		GDREGISTER_ABSTRACT_CLASS(NaniteBuilder);
	}
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_VIRTUAL_CLASS(NaniteEditorPlugin);
		EditorPlugins::add_by_type<NaniteEditorPlugin>();
	}
#endif
}

void uninitialize_nanite_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	NaniteInstance3D::free_shared_resources();
}
