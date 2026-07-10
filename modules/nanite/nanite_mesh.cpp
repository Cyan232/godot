/**************************************************************************/
/*  nanite_mesh.cpp                                                       */
/**************************************************************************/

#include "nanite_mesh.h"

#include "core/io/image.h"
#include "core/object/class_db.h"

void NaniteMesh::set_cluster_count(int p_count) {
	cluster_count = p_count;
	data_texture.unref();
}

void NaniteMesh::set_vertex_blob(const Vector<float> &p_blob) {
	vertex_blob = p_blob;
	data_texture.unref();
}

Ref<ImageTexture> NaniteMesh::get_data_texture() {
	if (data_texture.is_valid()) {
		return data_texture;
	}
	ERR_FAIL_COND_V(cluster_count <= 0, Ref<ImageTexture>());
	ERR_FAIL_COND_V(vertex_blob.size() != cluster_count * FLOATS_PER_CLUSTER, Ref<ImageTexture>());

	Vector<uint8_t> bytes;
	bytes.resize(vertex_blob.size() * sizeof(float));
	memcpy(bytes.ptrw(), vertex_blob.ptr(), bytes.size());

	Ref<Image> img = Image::create_from_data(TEX_WIDTH, cluster_count, false, Image::FORMAT_RGBAF, bytes);
	ERR_FAIL_COND_V(img.is_null(), Ref<ImageTexture>());
	data_texture = ImageTexture::create_from_image(img);
	return data_texture;
}

int NaniteMesh::get_total_tri_count() const {
	int total = 0;
	for (int i = 0; i < tri_counts.size(); i++) {
		total += tri_counts[i];
	}
	return total;
}

void NaniteMesh::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_cluster_count", "count"), &NaniteMesh::set_cluster_count);
	ClassDB::bind_method(D_METHOD("get_cluster_count"), &NaniteMesh::get_cluster_count);
	ClassDB::bind_method(D_METHOD("set_leaf_cluster_count", "count"), &NaniteMesh::set_leaf_cluster_count);
	ClassDB::bind_method(D_METHOD("get_leaf_cluster_count"), &NaniteMesh::get_leaf_cluster_count);
	ClassDB::bind_method(D_METHOD("set_leaf_tri_count", "count"), &NaniteMesh::set_leaf_tri_count);
	ClassDB::bind_method(D_METHOD("get_leaf_tri_count"), &NaniteMesh::get_leaf_tri_count);
	ClassDB::bind_method(D_METHOD("set_level_count", "count"), &NaniteMesh::set_level_count);
	ClassDB::bind_method(D_METHOD("get_level_count"), &NaniteMesh::get_level_count);
	ClassDB::bind_method(D_METHOD("set_source_aabb", "aabb"), &NaniteMesh::set_source_aabb);
	ClassDB::bind_method(D_METHOD("get_source_aabb"), &NaniteMesh::get_source_aabb);
	ClassDB::bind_method(D_METHOD("set_source_mesh_path", "path"), &NaniteMesh::set_source_mesh_path);
	ClassDB::bind_method(D_METHOD("get_source_mesh_path"), &NaniteMesh::get_source_mesh_path);
	ClassDB::bind_method(D_METHOD("set_vertex_blob", "blob"), &NaniteMesh::set_vertex_blob);
	ClassDB::bind_method(D_METHOD("get_vertex_blob"), &NaniteMesh::get_vertex_blob);
	ClassDB::bind_method(D_METHOD("set_tri_counts", "v"), &NaniteMesh::set_tri_counts);
	ClassDB::bind_method(D_METHOD("get_tri_counts"), &NaniteMesh::get_tri_counts);
	ClassDB::bind_method(D_METHOD("set_lod_levels", "v"), &NaniteMesh::set_lod_levels);
	ClassDB::bind_method(D_METHOD("get_lod_levels"), &NaniteMesh::get_lod_levels);
	ClassDB::bind_method(D_METHOD("set_self_error", "v"), &NaniteMesh::set_self_error);
	ClassDB::bind_method(D_METHOD("get_self_error"), &NaniteMesh::get_self_error);
	ClassDB::bind_method(D_METHOD("set_parent_error", "v"), &NaniteMesh::set_parent_error);
	ClassDB::bind_method(D_METHOD("get_parent_error"), &NaniteMesh::get_parent_error);
	ClassDB::bind_method(D_METHOD("set_self_sphere", "v"), &NaniteMesh::set_self_sphere);
	ClassDB::bind_method(D_METHOD("get_self_sphere"), &NaniteMesh::get_self_sphere);
	ClassDB::bind_method(D_METHOD("set_parent_sphere", "v"), &NaniteMesh::set_parent_sphere);
	ClassDB::bind_method(D_METHOD("get_parent_sphere"), &NaniteMesh::get_parent_sphere);
	ClassDB::bind_method(D_METHOD("set_bound_sphere", "v"), &NaniteMesh::set_bound_sphere);
	ClassDB::bind_method(D_METHOD("get_bound_sphere"), &NaniteMesh::get_bound_sphere);

	ClassDB::bind_method(D_METHOD("get_data_texture"), &NaniteMesh::get_data_texture);
	ClassDB::bind_method(D_METHOD("get_total_tri_count"), &NaniteMesh::get_total_tri_count);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "cluster_count", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_cluster_count", "get_cluster_count");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "leaf_cluster_count", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_leaf_cluster_count", "get_leaf_cluster_count");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "leaf_tri_count", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_leaf_tri_count", "get_leaf_tri_count");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "level_count", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_level_count", "get_level_count");
	ADD_PROPERTY(PropertyInfo(Variant::AABB, "source_aabb", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_source_aabb", "get_source_aabb");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "source_mesh_path", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_source_mesh_path", "get_source_mesh_path");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "vertex_blob", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_vertex_blob", "get_vertex_blob");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT32_ARRAY, "tri_counts", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_tri_counts", "get_tri_counts");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT32_ARRAY, "lod_levels", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_lod_levels", "get_lod_levels");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "self_error", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_self_error", "get_self_error");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "parent_error", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_parent_error", "get_parent_error");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "self_sphere", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_self_sphere", "get_self_sphere");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "parent_sphere", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_parent_sphere", "get_parent_sphere");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "bound_sphere", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_bound_sphere", "get_bound_sphere");

	BIND_CONSTANT(CLUSTER_TRIS);
	BIND_CONSTANT(TEX_WIDTH);
	BIND_CONSTANT(FLOATS_PER_CLUSTER);
}
